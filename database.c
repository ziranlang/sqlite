#include "engine_optional.h"
#include "database.h"
#include "sql_text.h"

#include "zx/runtime.h"
#include "zx/numeric_views.h"
#include <inttypes.h>
#include <limits.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "extension_rules.h"

static void database_finalize(void *data);

static const ZxClass database_class = {.name = "SqliteDatabase",
                                       .finalize = database_finalize};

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
  /* A web connection can finish opening between ready() and the first query. */
  if (!database->functions_ready) {
    if (sql_text_register(database->connection) != SQLITE_OK ||
        extension_rules(r, database->connection, database->load_extensions)) {
      fail(r, function, sqlite3_errmsg(database->connection));
    }
    database->functions_ready = 1;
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
#ifdef _WIN32
  if (length < 3 || length > 4096 || root[1] != ':' ||
      !((root[0] >= 'A' && root[0] <= 'Z') || (root[0] >= 'a' && root[0] <= 'z')) ||
      memchr(root, '\\', length) || memchr(root + 2, ':', length - 2)) {
    return 0;
  }
  root += 2;
  length -= 2;
#endif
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

/* Canonical decimal transfers preserve every signed 64-bit integer. */
static int parse_int64(const char *text, size_t length, sqlite3_int64 *result) {
  size_t index = length && text[0] == '-' ? 1 : 0;
  int negative = index != 0;
  if (index == length || (text[index] == '0' && length - index != 1) ||
      (negative && length == 2 && text[1] == '0')) {
    return 0;
  }
  uint64_t value = 0;
  uint64_t limit = negative ? UINT64_C(9223372036854775808) : INT64_MAX;
  for (; index < length; index++) {
    unsigned digit = (unsigned)(text[index] - '0');
    if (digit > 9 || value > (limit - digit) / 10) {
      return 0;
    }
    value = value * 10 + digit;
  }
  *result = negative
                ? (value == UINT64_C(9223372036854775808) ? INT64_MIN : -(int64_t)value)
                : (int64_t)value;
  return 1;
}

static ZxValue int64_value(ZxRuntime *r, sqlite3_int64 integer) {
  char text[32];
  snprintf(text, sizeof text, "%" PRId64, (int64_t)integer);
  ZxValue key = zx_utf8(r, "int64"), value = zx_utf8(r, text);
  return zx_object(r, &key, &value, 1);
}

static ZxValue sqlite_make_int64(ZxRuntime *r, ZxValue self, const ZxValue *args,
                                 size_t count) {
  (void)self;
  size_t length;
  char *text = zx_check_string(r, args, count, 0, &length, "sqlite.int64");
  sqlite3_int64 integer;
  int valid = parse_int64(text, length, &integer);
  free(text);
  if (!valid) {
    fail(r, "int64", "expected a canonical signed 64-bit decimal");
  }
  return int64_value(r, integer);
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
  int kind;
  size_t length;
  const void *bytes = zx_numeric_elements(value, &kind, &length);
  if (bytes && kind == ZX_TA_U8) {
    return sqlite3_bind_blob64(statement, position, bytes, length, SQLITE_TRANSIENT);
  }
  if (value.type == ZX_OBJECT) {
    ZxValue decimal = zx_get(r, value, zx_utf8(r, "int64"));
    if (decimal.type == ZX_STRING) {
      char *text = zx_to_utf8_bytes(r, decimal, &length);
      sqlite3_int64 integer;
      int valid = parse_int64(text, length, &integer);
      free(text);
      if (valid) {
        return sqlite3_bind_int64(statement, position, integer);
      }
    }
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
  case SQLITE_INTEGER: {
    sqlite3_int64 value = sqlite3_column_int64(statement, column);
    if (value < -INT64_C(9007199254740991) || value > INT64_C(9007199254740991)) {
      return int64_value(r, value);
    }
    return zx_number((double)value);
  }
  case SQLITE_BLOB:
    return zx_numeric_array(r, ZX_TA_U8, sqlite3_column_blob(statement, column),
                            (size_t)sqlite3_column_bytes(statement, column));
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
  int status;
  while ((status = sqlite3_step(statement)) == SQLITE_ROW) {
    for (int column = 0; column < columns; column++) {
      values[column] = column_value(r, statement, column);
      if (values[column].type == ZX_VOID) {
        free(keys);
        free(values);
        sqlite3_finalize(statement);
        fail(r, "query", "unsupported column type");
      }
    }
    ZxValue row = zx_object(r, keys, values, (size_t)columns);
    zx_array_push(r, rows, row);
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

static ZxValue method_autocommit(ZxRuntime *r, ZxValue self, const ZxValue *args,
                                 size_t count) {
  (void)self;
  SqliteDatabase *database = ready_database(r, args, count, "autocommit");
  return zx_boolean(sqlite3_get_autocommit(database->connection));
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
  bind(r, methods, "autocommit", method_autocommit);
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

static ZxValue sqlite_open_at(ZxRuntime *r, ZxValue self, const ZxValue *args,
                              size_t count) {
  (void)self;
  if (count < 2 || args[0].type != ZX_STRING || args[1].type != ZX_STRING) {
    fail(r, "openAt", "expected an absolute directory and a basename");
  }
  int read_only = 0, create = 0, timeout = 0, extensions = 0;
  if (count > 2 && args[2].type != ZX_VOID) {
    if (args[2].type != ZX_OBJECT) {
      fail(r, "openAt", "options must be an object");
    }
    ZxValue ro = zx_get(r, args[2], zx_utf8(r, "readOnly"));
    ZxValue cr = zx_get(r, args[2], zx_utf8(r, "create"));
    ZxValue busy = zx_get(r, args[2], zx_utf8(r, "busyTimeoutMs"));
    ZxValue load = zx_get(r, args[2], zx_utf8(r, "nativeExtensions"));
    if ((ro.type != ZX_VOID && ro.type != ZX_BOOLEAN) ||
        (load.type != ZX_VOID && load.type != ZX_BOOLEAN) ||
        (cr.type != ZX_VOID && cr.type != ZX_BOOLEAN) ||
        (busy.type != ZX_VOID &&
         (busy.type != ZX_NUMBER || !isfinite(busy.number) || busy.number < 0 ||
          busy.number > INT_MAX || floor(busy.number) != busy.number))) {
      fail(r, "openAt", "invalid open options");
    }
    read_only = ro.type == ZX_BOOLEAN && ro.number != 0;
    create = cr.type == ZX_BOOLEAN && cr.number != 0;
    timeout = busy.type == ZX_NUMBER ? (int)busy.number : 0;
    if (read_only && create) {
      fail(r, "openAt", "readOnly and create cannot both be true");
    }
    extensions = load.type == ZX_BOOLEAN && load.number != 0;
    if (extensions && extension_refusal(r)) {
      fail(r, "openAt", extension_refusal(r));
    }
  }
  size_t root_length, name_length;
  char *root = zx_to_utf8_bytes(r, args[0], &root_length);
  char *name = zx_to_utf8_bytes(r, args[1], &name_length);
  if (!valid_root(root, root_length) || !valid_name(name, name_length)) {
    free(root);
    free(name);
    fail(r, "openAt", "expected an absolute directory and a safe basename");
  }
  SqliteDatabase *database = calloc(1, sizeof *database);
  if (!database) {
    free(root);
    free(name);
    fail(r, "openAt", "out of memory");
  }
  database->name = name;
  database->load_extensions = extensions;
  sqlite_host_open_at(database, root, name, read_only, create, timeout);
  free(root);
  return database_object(r, database);
}

#include "statement_provider.h"
#include "engine_provider.h"
#include "row_provider.h"
#include "function_provider.h"
#include "vfs_provider.h"
#include "open_provider.h"
#include "process_provider.h"
#include "vtab_provider.h"
#include "session_provider.h"

static ZxValue statement_native(ZxRuntime *r, ZxValue self, const ZxValue *args,
                                size_t count) {
  EngineFrame f;
  engine_enter(r, &f);
  ZxValue result = statement_call(r, self, args, count);
  engine_leave(&f);
  return result;
}

/* sqlite.call(operation * 2^32 + index, capability, payload): the same with fewer
 * arguments, so that the app needs no list for them. */
static ZxValue call_native(ZxRuntime *r, ZxValue self, const ZxValue *args,
                           size_t count) {
  if (count != 3 || args[0].type != ZX_NUMBER ||
      !(args[0].number >= 0 && args[0].number < 1099511627776.0)) {
    return zx_number(SQLITE_MISUSE);
  }
  uint64_t packed = (uint64_t)args[0].number;
  ZxValue list[] = {zx_number((double)(packed >> 32)), args[1],
                    zx_number((int32_t)(uint32_t)packed), args[2]};
  return statement_native(r, self, list, 4);
}

static ZxValue engine_native(ZxRuntime *r, ZxValue self, const ZxValue *args,
                             size_t count) {
#define ENGINE_ENTRY(name, function) op_##function,
  static void (*const operations[])(int64_t *) = {ZSQL_ENGINE_OPERATIONS(ENGINE_ENTRY)};
#undef ENGINE_ENTRY
  (void)self;
  int64_t at[ZSQL_SLOTS];
  EngineFrame f;
  int operation = engine_begin(&f, r, args, count, ZSQL_ENGINE_COUNT, at, sizeof at);
  operations[operation](at);
  return engine_end(&f, args, at, sizeof at);
}

void zx_sqlite_register(ZxRuntime *r, void *platform) {
  (void)platform;
  zx_register_native(r, "sqlite.statement", statement_native);
  zx_register_native(r, "sqlite.call", call_native);
  zx_register_native(r, "sqlite.rows", rows_native);
  zx_register_native(r, "sqlite.engine", engine_native);
  zx_register_native(r, "sqlite.open", sqlite_open);
  zx_register_native(r, "sqlite.int64", sqlite_make_int64);
  zx_register_native(r, "sqlite.openAt", sqlite_open_at);
  zx_register_native(r, "sqlite.openReadOnly", sqlite_open_readonly);
}
