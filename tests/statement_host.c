#include "../database.c"
#include <assert.h>

/* Exercise the native entry directly with malformed calls and stale handles. */
static ZxValue request(ZxRuntime *r, int op, ZxValue handle, int i, ZxValue payload) {
  ZxValue args[] = {zx_number(op), handle, zx_number(i), payload};
  return zx_call(r, zx_native(r, zx_utf8(r, "sqlite.statement")), args, 4);
}

static ZxValue open_request(ZxRuntime *r, int flags, ZxValue path) {
  char *name = zx_to_utf8(r, path);
  EngineFrame f;
  engine_enter(r, &f);
  int error = 0;
  ZxValue result = connection_start(r, name, 0, flags, NULL, 0, &error);
  engine_leave(&f);
  free(name);
  return result;
}

static void check_values(ZxRuntime *r) {
  ZxValue empty = zx_void();
  ZxValue db = open_request(r, SQLITE_OPEN_READWRITE, zx_byte_string(r, ":memory:", 8));
  const char *sql = "select 11, 22 union all select 33, 44";
  ZxValue reply = request(r, ZSQL_PREPARE, db, 0, zx_byte_string(r, sql, strlen(sql)));
  ZxValue stmt = zx_get(r, reply, zx_number(1));
  ZxValue names[] = {zx_null(), zx_byte_string(r, "sqlite_schema", 13), zx_null()};
  ZxValue lookup = zx_array(r, names, 3);
  assert(request(r, ZSQL_TABLE_COLUMN_METADATA, stmt, 0, lookup).number ==
         SQLITE_MISUSE);
  assert(request(r, ZSQL_TABLE_COLUMN_METADATA, db, 0, empty).number == SQLITE_MISUSE);
  names[1] = zx_null();
  assert(request(r, ZSQL_TABLE_COLUMN_METADATA, db, 0, zx_array(r, names, 3)).number ==
         SQLITE_MISUSE);
  names[1] = zx_byte_string(r, "a\0b", 3);
  assert(request(r, ZSQL_TABLE_COLUMN_METADATA, db, 0, zx_array(r, names, 3)).number ==
         SQLITE_MISUSE);
  assert(request(r, ZSQL_DB_CONFIG, stmt, SQLITE_DBCONFIG_ENABLE_FKEY, zx_number(1))
             .number == SQLITE_MISUSE);
  assert(request(r, ZSQL_DB_CONFIG, db, SQLITE_DBCONFIG_ENABLE_FKEY, zx_number(0.5))
             .number == SQLITE_MISUSE);
  assert(
      request(r, ZSQL_DB_CONFIG, db, SQLITE_DBCONFIG_LOOKASIDE, zx_number(0)).number ==
      SQLITE_ERROR);
  assert(request(r, ZSQL_SCANSTATUS_RESET, db, 0, empty).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_STMT_EXPLAIN, stmt, 3, empty).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_SCANSTATUS, stmt, 0, empty).number == SQLITE_MISUSE);
  ZxValue invalid[] = {zx_number(-1), zx_number(0)};
  assert(request(r, ZSQL_SCANSTATUS, stmt, 0, zx_array(r, invalid, 2)).number ==
         SQLITE_MISUSE);
  invalid[0] = zx_number(SQLITE_SCANSTAT_NVISIT);
  invalid[1] = zx_number(2);
  assert(request(r, ZSQL_SCANSTATUS, stmt, 0, zx_array(r, invalid, 2)).number ==
         SQLITE_MISUSE);
  assert(request(r, ZSQL_SYSTEM_ERRNO, stmt, 0, empty).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_MESSAGE16, stmt, 0, empty).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_DB_NAME, stmt, 0, empty).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_COMPILEOPTION_USED, empty, 0, db).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_COMPLETE16, empty, 0, zx_byte_string(r, "a", 1)).number ==
         SQLITE_MISUSE);
  assert(request(r, ZSQL_COLUMN_VALUE, stmt, 0, empty).number == SQLITE_RANGE);
  assert(request(r, ZSQL_STEP, stmt, 0, empty).number == SQLITE_ROW);
  assert(request(r, ZSQL_COLUMN_VALUE, stmt, 2, empty).number == SQLITE_RANGE);
  ZxValue first = request(r, ZSQL_COLUMN_VALUE, stmt, 0, empty);
  ZxValue second = request(r, ZSQL_COLUMN_VALUE, stmt, 1, empty);
  assert(request(r, ZSQL_BIND_VALUE, stmt, 1, db).number == SQLITE_MISUSE);
  assert(
      request(r, ZSQL_SET_LAST_INSERT_ROWID, db, 0, zx_byte_string(r, "x", 1)).number ==
      SQLITE_MISUSE);
  assert(request(r, ZSQL_BIND_ZEROBLOB64, stmt, 1, empty).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_DB_STATUS, db, 1, empty).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_STATUS, empty, 0, db).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_STATUS64, empty, 0, zx_number(1.5)).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_INTERRUPT, stmt, 0, empty).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_VALUE_FREE, first, 0, empty).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_VALUE_INT, first, 0, empty).number == 11);
  assert(request(r, ZSQL_VALUE_DUP, stmt, 0, empty).number == SQLITE_MISUSE);
  ZxValue copy = request(r, ZSQL_VALUE_DUP, second, 0, empty);
  assert(request(r, ZSQL_STEP, stmt, 0, empty).number == SQLITE_ROW);
  assert(request(r, ZSQL_VALUE_INT, first, 0, empty).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_VALUE_DUP, second, 0, empty).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_BIND_VALUE, stmt, 1, second).number == SQLITE_MISUSE);
  first = request(r, ZSQL_COLUMN_VALUE, stmt, 0, empty);
  assert(request(r, ZSQL_RESET, stmt, 0, empty).number == SQLITE_OK);
  assert(request(r, ZSQL_VALUE_TEXT, first, 0, empty).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_STEP, stmt, 0, empty).number == SQLITE_ROW);
  first = request(r, ZSQL_COLUMN_VALUE, stmt, 0, empty);
  assert(request(r, ZSQL_CLOSE_V2, db, 0, empty).number == SQLITE_OK);
  assert(request(r, ZSQL_TABLE_COLUMN_METADATA, db, 0, lookup).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_VALUE_INT, first, 0, empty).number == 11);
  assert(request(r, ZSQL_FINALIZE, stmt, 0, empty).number == SQLITE_OK);
  assert(request(r, ZSQL_VALUE_INT, first, 0, empty).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_VALUE_INT, copy, 0, empty).number == 22);
  assert(request(r, ZSQL_VALUE_FREE, copy, 0, empty).number == SQLITE_OK);
  assert(request(r, ZSQL_VALUE_FREE, copy, 0, empty).number == SQLITE_MISUSE);
}

static void check_backup(ZxRuntime *r, ZxValue file) {
  ZxValue none = zx_void();
  ZxValue memory =
      open_request(r, SQLITE_OPEN_READWRITE, zx_byte_string(r, ":memory:", 8));
  ZxValue main_name = zx_byte_string(r, "main", 4);
  ZxValue parts[] = {file, main_name, main_name};
  ZxValue info = zx_array(r, parts, 3);
  ZxValue sql = zx_byte_string(r, "select 1", 8);
  ZxValue stmt = zx_get(r, request(r, ZSQL_PREPARE, memory, 0, sql), zx_number(1));
  assert(request(r, ZSQL_BACKUP_STEP, memory, 1, none).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_BACKUP_INIT, stmt, 0, info).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_BACKUP_INIT, memory, 0, none).number == SQLITE_MISUSE);
  ZxValue b = request(r, ZSQL_BACKUP_INIT, memory, 0, info);
  assert(zx_userdata_data(b, &c_backup));
  assert(request(r, ZSQL_CLOSE_V2, memory, 0, none).number == SQLITE_BUSY);
  assert(request(r, ZSQL_TABLE_COLUMN_METADATA, memory, 0, none).number == SQLITE_BUSY);
  assert(request(r, ZSQL_SERIALIZE, memory, 0, main_name).number == SQLITE_BUSY);
  assert(request(r, ZSQL_DESERIALIZE, memory, 0, info).number == SQLITE_BUSY);
  assert(request(r, ZSQL_STEP, stmt, 0, none).number == SQLITE_BUSY);
  assert(request(r, ZSQL_PREPARE, memory, 0, sql).number == SQLITE_BUSY);
  assert(request(r, ZSQL_BACKUP_INIT, memory, 0, info).number == SQLITE_BUSY);
  assert(request(r, ZSQL_BACKUP_STEP, b, -1, none).number == SQLITE_DONE);
  assert(request(r, ZSQL_BACKUP_FINISH, b, 0, none).number == SQLITE_OK);
  assert(request(r, ZSQL_BACKUP_STEP, b, -1, none).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_BACKUP_FINISH, b, 0, none).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_STEP, stmt, 0, none).number == SQLITE_ROW);
  assert(request(r, ZSQL_FINALIZE, stmt, 0, none).number == SQLITE_OK);
  parts[0] = memory;
  b = request(r, ZSQL_BACKUP_INIT, file, 0, zx_array(r, parts, 3));
  assert(zx_userdata_data(b, &c_backup));
  assert(request(r, ZSQL_BACKUP_STEP, b, -1, none).number == SQLITE_READONLY);
  assert(request(r, ZSQL_BACKUP_FINISH, b, 0, none).number == SQLITE_READONLY);
  assert(request(r, ZSQL_ERROR, file, 0, none).number == SQLITE_READONLY);
  assert(request(r, ZSQL_CLOSE, memory, 0, none).number == SQLITE_OK);
  assert(request(r, ZSQL_BACKUP_INIT, file, 0, zx_array(r, parts, 3)).number ==
         SQLITE_MISUSE);
}

/* Leave a partially stepped backup for the runtime finalizers. */
static void unfinished_backup(ZxRuntime *r) {
  ZxValue path = zx_byte_string(r, ":memory:", 8);
  ZxValue src = open_request(r, SQLITE_OPEN_READWRITE, path);
  ZxValue dest = open_request(r, SQLITE_OPEN_READWRITE, path);
  ZxValue sql = zx_byte_string(r, "create table t(x)", 17);
  ZxValue stmt = zx_get(r, request(r, ZSQL_PREPARE, src, 0, sql), zx_number(1));
  assert(request(r, ZSQL_STEP, stmt, 0, zx_void()).number == SQLITE_DONE);
  assert(request(r, ZSQL_FINALIZE, stmt, 0, zx_void()).number == SQLITE_OK);
  ZxValue name = zx_byte_string(r, "main", 4);
  ZxValue parts[] = {src, name, name};
  ZxValue b = request(r, ZSQL_BACKUP_INIT, dest, 0, zx_array(r, parts, 3));
  assert(request(r, ZSQL_BACKUP_STEP, b, 1, zx_void()).number == SQLITE_OK);
}

static void check_images(ZxRuntime *r, ZxValue file) {
  /* A policy-only callback has no active deserialize operation. */
  assert(statement_authorize(NULL, SQLITE_ATTACH, "x", NULL, NULL, NULL) ==
         SQLITE_DENY);
  StatementConnection conn = {0};
  conn.reopening = 1;
  assert(statement_authorize(&conn, SQLITE_ATTACH, "x", NULL, NULL, "trigger") ==
         SQLITE_DENY);
  assert(statement_authorize(&conn, SQLITE_ATTACH, "x", NULL, NULL, NULL) == SQLITE_OK);
  assert(statement_authorize(&conn, SQLITE_ATTACH, "x", NULL, NULL, NULL) ==
         SQLITE_DENY);
  ZxValue none = zx_void();
  ZxValue db = open_request(r, SQLITE_OPEN_READWRITE, zx_byte_string(r, ":memory:", 8));
  ZxValue main_name = zx_byte_string(r, "main", 4);
  ZxValue parts[] = {main_name, zx_byte_string(r, "bad", 3), zx_number(3)};
  ZxValue payload = zx_array(r, parts, 3);
  assert(request(r, ZSQL_SERIALIZE, file, 0, main_name).number == SQLITE_AUTH);
  assert(request(r, ZSQL_DESERIALIZE, file, 0, payload).number == SQLITE_AUTH);
  assert(request(r, ZSQL_SERIALIZE, db, 2, main_name).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_SERIALIZE, db, 0, zx_byte_string(r, "main\0x", 6)).number ==
         SQLITE_MISUSE);
  assert(request(r, ZSQL_DESERIALIZE, db, 0, main_name).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_DESERIALIZE, db, 8, payload).number == SQLITE_MISUSE);
  assert(
      request(r, ZSQL_DESERIALIZE, db, SQLITE_DESERIALIZE_RESIZEABLE, payload).number ==
      SQLITE_MISUSE);
  parts[2] = zx_number(2);
  assert(request(r, ZSQL_DESERIALIZE, db, 0, zx_array(r, parts, 3)).number ==
         SQLITE_MISUSE);
  parts[2] = zx_number(3.5);
  assert(request(r, ZSQL_DESERIALIZE, db, 0, zx_array(r, parts, 3)).number ==
         SQLITE_MISUSE);
  parts[2] = zx_number(ZSQL_IMAGE_LIMIT + 1);
  assert(request(r, ZSQL_DESERIALIZE, db, 0, zx_array(r, parts, 3)).number ==
         SQLITE_TOOBIG);
  parts[2] = zx_number(3);
  parts[1] = zx_utf8(r, "bad");
  assert(request(r, ZSQL_DESERIALIZE, db, 0, zx_array(r, parts, 3)).number ==
         SQLITE_MISUSE);
  ZxValue ro = open_request(r, SQLITE_OPEN_READONLY, zx_byte_string(r, ":memory:", 8));
  assert(request(r, ZSQL_DESERIALIZE, ro, 0, payload).number == SQLITE_READONLY);
  assert(request(r, ZSQL_CLOSE, ro, 0, none).number == SQLITE_OK);
  const char *sql = "select * from sqlite_schema";
  ZxValue read = zx_byte_string(r, sql, strlen(sql));
  ZxValue stmt = zx_get(r, request(r, ZSQL_PREPARE, db, 0, read), zx_number(1));
  assert(request(r, ZSQL_DESERIALIZE, stmt, 0, payload).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_FINALIZE, stmt, 0, none).number == SQLITE_OK);
  int grow = SQLITE_DESERIALIZE_FREEONCLOSE | SQLITE_DESERIALIZE_RESIZEABLE;
  assert(request(r, ZSQL_DESERIALIZE, db, grow, payload).number == SQLITE_OK);
  StatementConnection *owner = zx_userdata_data(db, &c_connection);
  sqlite3_int64 limit = -1;
  assert(sqlite3_file_control(owner->db.connection, "main", SQLITE_FCNTL_SIZE_LIMIT,
                              &limit) == SQLITE_OK);
  assert(limit == ZSQL_IMAGE_LIMIT);
  ZxValue reply = request(r, ZSQL_PREPARE, db, 0, read);
  assert(zx_get(r, reply, zx_number(0)).number == SQLITE_NOTADB);
  assert(request(r, ZSQL_CLOSE, db, 0, none).number == SQLITE_OK);
  assert(request(r, ZSQL_DESERIALIZE, db, 0, payload).number == SQLITE_MISUSE);
  assert(request(r, ZSQL_SERIALIZE, db, 0, main_name).number == SQLITE_MISUSE);
}

/* Only the host can supply a writable file connection. Pin an older snapshot
 * so a FULL checkpoint reports partial progress even with SQLITE_BUSY. */
static void check_wal(ZxRuntime *r, const char *path) {
  StatementConnection *owner = calloc(1, sizeof *owner);
  assert(owner);
  owner->references = 1;
  assert(!sqlite3_open(path, &owner->db.connection));
  owner->db.state = SQLITE_DATABASE_READY;
  sqlite3 *writer = owner->db.connection, *reader = NULL;
  ZxValue db = zx_userdata(r, &c_connection, owner, zx_void());
  ZxValue schema = zx_byte_string(r, "main", 4);
  assert(!request(r, ZSQL_WAL_AUTOCHECKPOINT, db, 0, zx_void()).number);
  assert(!sqlite3_exec(writer, "PRAGMA journal_mode=WAL; INSERT INTO logs VALUES(1)",
                       NULL, NULL, NULL));
  assert(!sqlite3_open(path, &reader));
  assert(!sqlite3_exec(reader, "BEGIN; SELECT * FROM logs", NULL, NULL, NULL));
  assert(!sqlite3_exec(writer, "INSERT INTO logs VALUES(2)", NULL, NULL, NULL));
  ZxValue reply =
      request(r, ZSQL_WAL_CHECKPOINT_V2, db, SQLITE_CHECKPOINT_FULL, schema);
  assert(zx_get(r, reply, zx_number(0)).number == SQLITE_BUSY);
  int log = (int)zx_get(r, reply, zx_number(1)).number;
  int done = (int)zx_get(r, reply, zx_number(2)).number;
  assert(log > done && done > 0);
  assert(!sqlite3_close(reader));
  assert(!request(r, ZSQL_WAL_CHECKPOINT, db, 0, schema).number);
  reply = request(r, ZSQL_WAL_CHECKPOINT_V2, db, SQLITE_CHECKPOINT_TRUNCATE, schema);
  assert(zx_get(r, reply, zx_number(0)).number == SQLITE_OK);
  assert(zx_get(r, reply, zx_number(1)).number == 0);
  assert(zx_get(r, reply, zx_number(2)).number == 0);
  assert(!request(r, ZSQL_CLOSE, db, 0, zx_void()).number);
}

static void check_file(ZxRuntime *r, const char *path) {
  sqlite3 *fixture = NULL;
  assert(sqlite3_open(path, &fixture) == SQLITE_OK);
  assert(sqlite3_exec(fixture,
                      "create table logs(id); insert into logs values(zeroblob(4))",
                      NULL, NULL, NULL) == SQLITE_OK);
  assert(!sqlite3_close(fixture));
  ZxValue name = zx_byte_string(r, path, strlen(path));
  const int unknown = SQLITE_OPEN_READWRITE | SQLITE_OPEN_WAL;
  assert(open_request(r, unknown, name).number == SQLITE_MISUSE);
  assert(open_request(r, SQLITE_OPEN_READWRITE, zx_utf8(r, "relative")).number ==
         SQLITE_CANTOPEN);
  assert(open_request(r, SQLITE_OPEN_READWRITE, zx_utf8(r, "/missing/file")).number ==
         SQLITE_CANTOPEN);
  ZxValue writer = open_request(r, SQLITE_OPEN_READWRITE, name);
  assert(!((StatementConnection *)zx_userdata_data(writer, &c_connection))->memory);
  assert(!request(r, ZSQL_CLOSE, writer, 0, zx_void()).number);
  ZxValue db = open_request(r, SQLITE_OPEN_READONLY, name);
  assert(zx_userdata_data(db, &c_connection));
  check_images(r, db);
  check_backup(r, db);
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
  assert(request(r, ZSQL_DB_CONFIG, db, SQLITE_DBCONFIG_ENABLE_FKEY, zx_number(-1))
             .number == SQLITE_MISUSE);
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
  check_wal(&r, argv[2]);
  unfinished_backup(&r);
  zx_dispose(&r);
  return 0;
}
