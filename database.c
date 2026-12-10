#include "database.h"

#include "zx/runtime.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void database_finalize(void *data);

static const ZxClass database_class = {"SqliteDatabase", database_finalize, NULL};

void sqlite_database_fail(SqliteDatabase *database, const char *message) {
  snprintf(database->error, sizeof database->error, "%s", message);
  database->state = SQLITE_DATABASE_FAILED;
}

static void database_release(SqliteDatabase *database) {
  if (database->state == SQLITE_DATABASE_CLOSED) {
    return;
  }
  sqlite_host_close(database);
  if (database->connection) {
    sqlite3_close_v2(database->connection);
    database->connection = NULL;
  }
  database->state = SQLITE_DATABASE_CLOSED;
}

static void database_finalize(void *data) {
  SqliteDatabase *database = data;
  database_release(database);
  free(database->name);
  free(database);
}

static _Noreturn void fail(ZxRuntime *r, const char *function, const char *message) {
  char text[512];
  snprintf(text, sizeof text, "sqlite.%s: %s", function, message);
  zx_throw(r, zx_utf8(r, text));
}

static SqliteDatabase *ready_database(ZxRuntime *r, const ZxValue *args, size_t count,
                                      const char *function) {
  SqliteDatabase *database =
      zx_check_userdata(args, count, 0, &database_class, function);
  if (database->state == SQLITE_DATABASE_LOADING) {
    fail(r, function, "database is still loading");
  }
  if (database->state == SQLITE_DATABASE_FAILED) {
    fail(r, function, database->error);
  }
  if (database->state == SQLITE_DATABASE_CLOSED) {
    fail(r, function, "database is closed");
  }
  return database;
}

static int valid_name(const char *name, size_t length) {
  if (length == 0 || length > 128 || strcmp(name, ".") == 0 ||
      strcmp(name, "..") == 0) {
    return 0;
  }
  for (size_t index = 0; index < length; index++) {
    char c = name[index];
    int letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    int digit = c >= '0' && c <= '9';
    if (!letter && !digit && c != '_' && c != '-' && c != '.') {
      return 0;
    }
  }
  return 1;
}

static int valid_root(const char *root, size_t length) {
  if (length == 0 || length > 4096 || root[0] != '/' || memchr(root, '\0', length)) {
    return 0;
  }
  for (size_t start = 1; start < length;) {
    size_t end = start;
    while (end < length && root[end] != '/') {
      end++;
    }
    size_t size = end - start;
    if (size == 0 || (size == 1 && root[start] == '.') ||
        (size == 2 && root[start] == '.' && root[start + 1] == '.')) {
      return 0;
    }
    start = end + 1;
  }
  return length == 1 || root[length - 1] != '/';
}

static int bind_value(sqlite3_stmt *statement, int position, ZxRuntime *r,
                      ZxValue value) {
  if (value.type == ZX_NULL || value.type == ZX_VOID) {
    return sqlite3_bind_null(statement, position);
  }
  if (value.type == ZX_BOOLEAN) {
    return sqlite3_bind_int(statement, position, value.number != 0);
  }
  if (value.type == ZX_NUMBER) {
    double number = value.number;
    if (number == floor(number) && fabs(number) < 9007199254740992.0) {
      return sqlite3_bind_int64(statement, position, (sqlite3_int64)number);
    }
    return sqlite3_bind_double(statement, position, number);
  }
  if (value.type == ZX_STRING) {
    size_t length;
    char *text = zx_to_utf8_bytes(r, value, &length);
    return sqlite3_bind_text64(statement, position, text, length, free, SQLITE_UTF8);
  }
  return SQLITE_MISMATCH;
}

static sqlite3_stmt *prepare(ZxRuntime *r, SqliteDatabase *database,
                             const ZxValue *args, size_t count, const char *function) {
  size_t length;
  char *sql = zx_check_string(r, args, count, 1, &length, function);
  sqlite3_stmt *statement = NULL;
  int status =
      sqlite3_prepare_v2(database->connection, sql, (int)length, &statement, NULL);
  free(sql);
  if (status != SQLITE_OK) {
    fail(r, function, sqlite3_errmsg(database->connection));
  }
  if (!statement) {
    fail(r, function, "empty statement");
  }
  ZxValue parameters = count > 2 ? args[2] : zx_void();
  if (parameters.type == ZX_VOID) {
    return statement;
  }
  if (parameters.type != ZX_ARRAY) {
    sqlite3_finalize(statement);
    fail(r, function, "parameters must be an array");
  }
  for (size_t index = 0; index < parameters.heap->length; index++) {
    status = bind_value(statement, (int)index + 1, r, parameters.heap->items[index]);
    if (status != SQLITE_OK) {
      sqlite3_finalize(statement);
      fail(r, function,
           status == SQLITE_MISMATCH ? "unsupported parameter type"
                                     : sqlite3_errmsg(database->connection));
    }
  }
  return statement;
}

static ZxValue column_value(ZxRuntime *r, sqlite3_stmt *statement, int column) {
  switch (sqlite3_column_type(statement, column)) {
  case SQLITE_INTEGER:
    return zx_number((double)sqlite3_column_int64(statement, column));
  case SQLITE_FLOAT:
    return zx_number(sqlite3_column_double(statement, column));
  case SQLITE_TEXT: {
    const unsigned char *text = sqlite3_column_text(statement, column);
    int length = sqlite3_column_bytes(statement, column);
    return zx_utf8_bytes(r, (const char *)text, (size_t)length);
  }
  case SQLITE_NULL:
    return zx_null();
  default:
    return zx_void();
  }
}

static ZxValue method_ready(ZxRuntime *r, ZxValue self, const ZxValue *args,
                            size_t count) {
  (void)r;
  (void)self;
  SqliteDatabase *database =
      zx_check_userdata(args, count, 0, &database_class, "ready");
  return zx_boolean(database->state == SQLITE_DATABASE_READY);
}

static ZxValue method_error(ZxRuntime *r, ZxValue self, const ZxValue *args,
                            size_t count) {
  (void)self;
  SqliteDatabase *database =
      zx_check_userdata(args, count, 0, &database_class, "error");
  if (database->state == SQLITE_DATABASE_FAILED) {
    return zx_utf8(r, database->error);
  }
  return zx_utf8(r, "");
}

static ZxValue method_exec(ZxRuntime *r, ZxValue self, const ZxValue *args,
                           size_t count) {
  (void)self;
  SqliteDatabase *database = ready_database(r, args, count, "exec");
  char *sql = zx_check_string(r, args, count, 1, NULL, "exec");
  char *message = NULL;
  int status = sqlite3_exec(database->connection, sql, NULL, NULL, &message);
  free(sql);
  if (status != SQLITE_OK) {
    char text[256];
    snprintf(text, sizeof text, "%s",
             message ? message : sqlite3_errmsg(database->connection));
    sqlite3_free(message);
    fail(r, "exec", text);
  }
  sqlite_host_commit(database);
  return zx_void();
}

static ZxValue method_run(ZxRuntime *r, ZxValue self, const ZxValue *args,
                          size_t count) {
  (void)self;
  SqliteDatabase *database = ready_database(r, args, count, "run");
  sqlite3_stmt *statement = prepare(r, database, args, count, "run");
  int status;
  while ((status = sqlite3_step(statement)) == SQLITE_ROW) {
  }
  sqlite3_finalize(statement);
  if (status != SQLITE_DONE) {
    fail(r, "run", sqlite3_errmsg(database->connection));
  }
  sqlite_host_commit(database);
  return zx_number(sqlite3_changes(database->connection));
}

static ZxValue method_query(ZxRuntime *r, ZxValue self, const ZxValue *args,
                            size_t count) {
  (void)self;
  SqliteDatabase *database = ready_database(r, args, count, "query");
  sqlite3_stmt *statement = prepare(r, database, args, count, "query");
  int columns = sqlite3_column_count(statement);
  ZxValue *keys = calloc(columns > 0 ? (size_t)columns : 1, sizeof *keys);
  ZxValue *values = calloc(columns > 0 ? (size_t)columns : 1, sizeof *values);
  if (!keys || !values) {
    free(keys);
    free(values);
    sqlite3_finalize(statement);
    fail(r, "query", "out of memory");
  }
  for (int column = 0; column < columns; column++) {
    keys[column] = zx_utf8(r, sqlite3_column_name(statement, column));
  }
  ZxValue rows = zx_array(r, NULL, 0);
  ZxValue push = zx_utf8(r, "push");
  int status;
  while ((status = sqlite3_step(statement)) == SQLITE_ROW) {
    for (int column = 0; column < columns; column++) {
      values[column] = column_value(r, statement, column);
      if (values[column].type == ZX_VOID) {
        free(keys);
        free(values);
        sqlite3_finalize(statement);
        fail(r, "query", "blob columns are not supported");
      }
    }
    ZxValue row = zx_object(r, keys, values, (size_t)columns);
    zx_method(r, rows, push, &row, 1);
  }
  free(keys);
  free(values);
  sqlite3_finalize(statement);
  if (status != SQLITE_DONE) {
    fail(r, "query", sqlite3_errmsg(database->connection));
  }
  sqlite_host_commit(database);
  return rows;
}

static ZxValue method_close(ZxRuntime *r, ZxValue self, const ZxValue *args,
                            size_t count) {
  (void)r;
  (void)self;
  SqliteDatabase *database =
      zx_check_userdata(args, count, 0, &database_class, "close");
  database_release(database);
  return zx_void();
}

static void bind(ZxRuntime *r, ZxValue methods, const char *name, ZxNative function) {
  zx_set(r, methods, zx_utf8(r, name), zx_native_closure(r, function, NULL, 0));
}

static ZxValue database_object(ZxRuntime *r, SqliteDatabase *database) {
  ZxValue methods = zx_object(r, NULL, NULL, 0);
  bind(r, methods, "ready", method_ready);
  bind(r, methods, "error", method_error);
  bind(r, methods, "exec", method_exec);
  bind(r, methods, "run", method_run);
  bind(r, methods, "query", method_query);
  bind(r, methods, "close", method_close);
  return zx_userdata(r, &database_class, database, methods);
}

static ZxValue sqlite_open(ZxRuntime *r, ZxValue self, const ZxValue *args,
                           size_t count) {
  (void)self;
  size_t length;
  char *name = zx_check_string(r, args, count, 0, &length, "sqlite.open");
  if (!valid_name(name, length)) {
    free(name);
    fail(r, "open", "names use letters, digits, '_', '-' and '.'");
  }
  SqliteDatabase *database = calloc(1, sizeof *database);
  if (!database) {
    free(name);
    fail(r, "open", "out of memory");
  }
  database->name = name;
  sqlite_host_open(database);
  return database_object(r, database);
}

static ZxValue sqlite_open_readonly(ZxRuntime *r, ZxValue self, const ZxValue *args,
                                    size_t count) {
  (void)self;
  size_t root_length, name_length;
  /* Check both types before allocating either argument. */
  if (count < 2 || args[0].type != ZX_STRING || args[1].type != ZX_STRING) {
    fail(r, "openReadOnly", "expected an absolute directory and a basename");
  }
  char *root = zx_to_utf8_bytes(r, args[0], &root_length);
  char *name = zx_to_utf8_bytes(r, args[1], &name_length);
  if (!valid_root(root, root_length) || !valid_name(name, name_length)) {
    free(root);
    free(name);
    fail(r, "openReadOnly", "expected an absolute directory and a safe basename");
  }
  SqliteDatabase *database = calloc(1, sizeof *database);
  if (!database) {
    free(root);
    free(name);
    fail(r, "openReadOnly", "out of memory");
  }
  database->name = name;
  sqlite_host_open_readonly(database, root, name);
  free(root);
  return database_object(r, database);
}

void zx_sqlite_register(ZxRuntime *r, void *platform) {
  (void)platform;
  zx_register_native(r, "sqlite.open", sqlite_open);
  zx_register_native(r, "sqlite.openReadOnly", sqlite_open_readonly);
}
