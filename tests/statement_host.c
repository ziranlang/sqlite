#include "../database.c"
#include <assert.h>

/* Exercise the native entry directly with malformed calls and stale handles. */
static ZxValue request(ZxRuntime *r, int op, ZxValue handle, int i, ZxValue payload) {
  ZxValue args[] = {zx_number(op), handle, zx_number(i), payload};
  return zx_call(r, zx_native(r, zx_utf8(r, "sqlite.statement")), args, 4);
}

static void check_values(ZxRuntime *r) {
  ZxValue empty = zx_void();
  ZxValue db = request(r, ZSQL_OPEN, empty, SQLITE_OPEN_READWRITE,
                       zx_byte_string(r, ":memory:", 8));
  const char *sql = "select 11, 22 union all select 33, 44";
  ZxValue reply = request(r, ZSQL_PREPARE, db, 0, zx_byte_string(r, sql, strlen(sql)));
  ZxValue stmt = zx_get(r, reply, zx_number(1));
  assert(request(r, ZSQL_COLUMN_VALUE, stmt, 0, empty).number == SQLITE_RANGE);
  assert(request(r, ZSQL_STEP, stmt, 0, empty).number == SQLITE_ROW);
  assert(request(r, ZSQL_COLUMN_VALUE, stmt, 2, empty).number == SQLITE_RANGE);
  ZxValue first = request(r, ZSQL_COLUMN_VALUE, stmt, 0, empty);
  ZxValue second = request(r, ZSQL_COLUMN_VALUE, stmt, 1, empty);
  assert(request(r, ZSQL_VALUE_FREE, first, 0, empty).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_VALUE_INT, first, 0, empty).number == 11);
  assert(request(r, ZSQL_VALUE_DUP, stmt, 0, empty).number == SQLITE_MISUSE);
  ZxValue copy = request(r, ZSQL_VALUE_DUP, second, 0, empty);
  assert(request(r, ZSQL_STEP, stmt, 0, empty).number == SQLITE_ROW);
  assert(request(r, ZSQL_VALUE_INT, first, 0, empty).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_VALUE_DUP, second, 0, empty).number == SQLITE_MISUSE);
  first = request(r, ZSQL_COLUMN_VALUE, stmt, 0, empty);
  assert(request(r, ZSQL_RESET, stmt, 0, empty).number == SQLITE_OK);
  assert(request(r, ZSQL_VALUE_TEXT, first, 0, empty).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_STEP, stmt, 0, empty).number == SQLITE_ROW);
  first = request(r, ZSQL_COLUMN_VALUE, stmt, 0, empty);
  assert(request(r, ZSQL_CLOSE_V2, db, 0, empty).number == SQLITE_OK);
  assert(request(r, ZSQL_VALUE_INT, first, 0, empty).number == 11);
  assert(request(r, ZSQL_FINALIZE, stmt, 0, empty).number == SQLITE_OK);
  assert(request(r, ZSQL_VALUE_INT, first, 0, empty).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_VALUE_INT, copy, 0, empty).number == 22);
  assert(request(r, ZSQL_VALUE_FREE, copy, 0, empty).number == SQLITE_OK);
  assert(request(r, ZSQL_VALUE_FREE, copy, 0, empty).number == SQLITE_MISUSE);
}

static void check_file(ZxRuntime *r, const char *path) {
  sqlite3 *fixture = NULL;
  assert(sqlite3_open(path, &fixture) == SQLITE_OK);
  assert(sqlite3_exec(fixture, "create table logs(id); insert into logs values(zeroblob(4))",
                      NULL, NULL, NULL) == SQLITE_OK);
  assert(!sqlite3_close(fixture));
  ZxValue name = zx_byte_string(r, path, strlen(path));
  assert(request(r, ZSQL_OPEN, zx_void(), SQLITE_OPEN_READWRITE, name).number ==
         SQLITE_CANTOPEN);
  ZxValue db = request(r, ZSQL_OPEN, zx_void(), SQLITE_OPEN_READONLY, name);
  assert(zx_userdata_data(db, &c_connection));
  assert(request(r, ZSQL_STEP, db, 0, zx_void()).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_PREPARE, db, 0, zx_number(1)).number == SQLITE_MISUSE);
  ZxValue parts[] = {zx_byte_string(r, "main", 4), zx_byte_string(r, "logs", 4),
                     zx_byte_string(r, "id", 2),
                     zx_byte_string(r, "\1\0\0\0\0\0\0\0", 8)};
  ZxValue info = zx_array(r, parts, 4);
  assert(request(r, ZSQL_BLOB_OPEN, db, 1, info).number == SQLITE_READONLY);
  ZxValue blob = request(r, ZSQL_BLOB_OPEN, db, 0, info);
  assert(zx_userdata_data(blob, &c_blob));
  assert(request(r, ZSQL_BLOB_READ, blob, INT_MAX, zx_number(INT_MAX)).number ==
         SQLITE_ERROR);
  assert(request(r, ZSQL_BLOB_WRITE, blob, 0, zx_number(1)).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_BLOB_REOPEN, blob, 0, parts[0]).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_BLOB_BYTES, db, 0, zx_void()).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_FINALIZE, blob, 0, zx_void()).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_BLOB_CLOSE, blob, 0, zx_void()).number == SQLITE_OK);
  assert(request(r, ZSQL_BLOB_CLOSE, blob, 0, zx_void()).number == SQLITE_MISUSE);
  parts[2] = zx_byte_string(r, "id\0bad", 6);
  assert(request(r, ZSQL_BLOB_OPEN, db, 0, zx_array(r, parts, 4)).number ==
         SQLITE_MISUSE);
  const char *sql = "delete from logs";
  ZxValue reply = request(r, ZSQL_PREPARE, db, 0, zx_byte_string(r, sql, strlen(sql)));
  ZxValue stmt = zx_get(r, reply, zx_number(1));
  assert(request(r, ZSQL_STMT_BUSY, db, 0, zx_void()).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_CLOSE_V2, stmt, 0, zx_void()).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_STMT_STATUS, stmt, -1, zx_number(0)).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_PREPARE, db, 128, name).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_INT64, stmt, 1, zx_byte_string(r, "x", 1)).number ==
         SQLITE_MISUSE);
  assert(request(r, ZSQL_STEP, stmt, 0, zx_void()).number == SQLITE_READONLY);
  assert(request(r, ZSQL_FINALIZE, stmt, 0, zx_void()).number == SQLITE_READONLY);
  assert(request(r, ZSQL_FINALIZE, stmt, 0, zx_void()).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_CLOSE, db, 0, zx_void()).number == SQLITE_OK);
  assert(request(r, ZSQL_CLOSE, db, 0, zx_void()).number == SQLITE_MISUSE);
}

int main(int argc, char **argv) {
  assert(argc == 3);
  FILE *f = fopen(argv[1], "rb");
  assert(f);
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  rewind(f);
  unsigned char *bytes = malloc(n);
  assert(fread(bytes, 1, n, f) == (size_t)n);
  fclose(f);
  ZxRuntime r = {0};
  char error[256];
  assert(zx_protected_load(&r, bytes, n, error, sizeof error));
  free(bytes);
  zx_sqlite_register(&r, NULL);
  zx_start(&r);
  check_values(&r);
  check_file(&r, argv[2]);
  zx_dispose(&r);
  return 0;
}
