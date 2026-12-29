/* Real SQLite + real ZX values, without rebuilding the shared compiler. */
#include "../database.c"
#include <assert.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static double now(void) {
  struct timespec time;
  clock_gettime(CLOCK_MONOTONIC, &time);
  return time.tv_sec + time.tv_nsec / 1e9;
}

static void close_db(SqliteDatabase *db) {
  sqlite_host_close(db);
  sqlite3_close_v2(db->connection);
  db->connection = NULL;
}

int main(int argc, char **argv) {
  assert(argc == 3);
  const char *root = argv[1];
  if (strcmp(argv[2], "--busy") == 0) {
    SqliteDatabase probe = {0};
    sqlite_host_open_at(&probe, root, "test.db", 0, 0, 0);
    assert(probe.state == SQLITE_DATABASE_READY);
    int status = sqlite3_exec(probe.connection, "BEGIN IMMEDIATE", NULL, NULL, NULL);
    close_db(&probe);
    return status == SQLITE_BUSY ? 0 : 1;
  }
  ZxRuntime runtime = {0};
  ZxRuntime *r = &runtime;
  SqliteDatabase missing = {0};
  sqlite_host_open_at(&missing, root, "missing.db", 0, 0, 0);
  assert(missing.state == SQLITE_DATABASE_FAILED);
  char path[4352];
  snprintf(path, sizeof path, "%s/missing.db", root);
  assert(access(path, F_OK) != 0);
  SqliteDatabase first = {0}, second = {0};
  zx_sqlite_register(r, NULL);
  ZxValue open_fn = zx_native(r, zx_utf8(r, "sqlite.openAt"));
  ZxValue options_key = zx_utf8(r, "create"), options_value = zx_boolean(1);
  ZxValue open_args[] = {zx_utf8(r, root), zx_utf8(r, "api.db"),
                         zx_object(r, &options_key, &options_value, 1)};
  ZxValue api;
  assert(zx_protected_call(r, open_fn, open_args, 3, &api));
  assert(zx_method(r, api, zx_utf8(r, "ready"), NULL, 0).number == 1);
  ZxValue query = zx_utf8(r, "with words(s) as (values('amy'),('Amy'),('May')) "
                             "select sum(s regexp '^[Aa]my$') + (soundex(NULL)='?000') "
                             "+ (soundex('123.bbbb')='B000') + (soundex('Rupert')='R163') "
                             "+ (char(65,0,66) regexp '^A.B$') as n from words");
  ZxValue rows = zx_method(r, api, zx_utf8(r, "query"), &query, 1);
  assert(zx_get(r, zx_get(r, rows, zx_number(0)), zx_utf8(r, "n")).number == 6);
  zx_method(r, api, zx_utf8(r, "close"), NULL, 0);
  snprintf(path, sizeof path, "%s/api.db", root);
  unlink(path);
  open_args[1] = zx_utf8(r, "../bad");
  assert(!zx_protected_call(r, open_fn, open_args, 3, &api));
  open_args[1] = zx_utf8(r, "api.db");
  options_key = zx_utf8(r, "busyTimeoutMs");
  options_value = zx_number(-1);
  open_args[2] = zx_object(r, &options_key, &options_value, 1);
  assert(!zx_protected_call(r, open_fn, open_args, 3, &api));
  /* A parent link, as in Android's /data/user/0, and a permissive umask. */
  char parent[4096], linked[4096];
  snprintf(parent, sizeof parent, "%s/parent", root);
  snprintf(linked, sizeof linked, "%s/parent%s", root, strrchr(root, '/'));
  snprintf(path, sizeof path, "%s/..", root);
  assert(symlink(path, parent) == 0);
  mode_t mask = umask(022);
  sqlite_host_open_at(&first, linked, "test.db", 0, 1, 0);
  umask(mask);
  struct stat created;
  snprintf(path, sizeof path, "%s/test.db", root);
  assert(stat(path, &created) == 0 && (created.st_mode & 0777) == 0600);
  assert(first.state == SQLITE_DATABASE_READY);
  assert(sqlite3_exec(first.connection, "CREATE TABLE t(b BLOB, n INTEGER)", NULL, NULL,
                      NULL) == SQLITE_OK);
  sqlite_host_open_at(&second, root, "test.db", 0, 0, 70);
  assert(second.state == SQLITE_DATABASE_READY);
  assert(first.connection != second.connection);
  assert(sqlite3_exec(first.connection, "BEGIN IMMEDIATE", NULL, NULL, NULL) ==
         SQLITE_OK);
  double start = now();
  assert(sqlite3_exec(second.connection, "BEGIN IMMEDIATE", NULL, NULL, NULL) ==
         SQLITE_BUSY);
  assert(now() - start >= 0.04 && now() - start < 3.0);
  /* A third open must not release the first connection's POSIX locks. */
  SqliteDatabase third = {0};
  sqlite_host_open_at(&third, root, "test.db", 0, 0, 0);
  assert(third.state == SQLITE_DATABASE_READY);
  assert(sqlite3_exec(third.connection, "BEGIN IMMEDIATE", NULL, NULL, NULL) ==
         SQLITE_BUSY);
  close_db(&third);
  pid_t child = fork();
  assert(child >= 0);
  if (child == 0) {
    execl(argv[0], argv[0], root, "--busy", (char *)NULL);
    _exit(127);
  }
  int child_status;
  assert(waitpid(child, &child_status, 0) == child && WIFEXITED(child_status) &&
         WEXITSTATUS(child_status) == 0);
  assert(sqlite3_exec(second.connection, "BEGIN IMMEDIATE", NULL, NULL, NULL) ==
         SQLITE_BUSY);
  assert(sqlite3_exec(first.connection, "ROLLBACK", NULL, NULL, NULL) == SQLITE_OK);
  assert(sqlite3_exec(second.connection, "BEGIN IMMEDIATE; COMMIT", NULL, NULL, NULL) ==
         SQLITE_OK);

  unsigned char data[] = {9, 0, 255, 7};
  ZxValue blob = zx_numeric_array(r, ZX_TA_U8, data, sizeof data);
  sqlite3_stmt *insert;
  assert(sqlite3_prepare_v2(first.connection, "INSERT INTO t VALUES (?, ?)", -1,
                            &insert, NULL) == SQLITE_OK);
  assert(bind_value(insert, 1, r, blob) == SQLITE_OK);
  int kind;
  size_t length;
  unsigned char *mutable = (unsigned char *)zx_numeric_elements(blob, &kind, &length);
  mutable[0] = 42;
  zx_buffer_detach(zx_view_storage(blob));
  ZxValue integer = int64_value(r, INT64_MIN);
  assert(bind_value(insert, 2, r, integer) == SQLITE_OK);
  assert(sqlite3_step(insert) == SQLITE_DONE);
  sqlite3_finalize(insert);
  /* Subarray storage starts at its own byte offset, never the backing origin. */
  blob = zx_numeric_array(r, ZX_TA_U8, data, sizeof data);
  ZxValue subarray[] = {zx_number(232), zx_utf8(r, "subarray"), zx_number(2),
                        zx_void()};
  zx_call(r, zx_builtin(r, ZX_BUILTIN_METHOD_DEFINE), subarray, 4);
  ZxValue slice_args[] = {zx_number(1), zx_number(3)};
  ZxValue slice = zx_method(r, blob, zx_utf8(r, "subarray"), slice_args, 2);
  assert(sqlite3_prepare_v2(first.connection, "SELECT ?", -1, &insert, NULL) ==
         SQLITE_OK);
  assert(bind_value(insert, 1, r, slice) == SQLITE_OK);
  mutable = (unsigned char *)zx_numeric_elements(blob, &kind, &length);
  mutable[1] = 99;
  assert(sqlite3_step(insert) == SQLITE_ROW);
  assert(sqlite3_column_bytes(insert, 0) == 2);
  const unsigned char expected[] = {0, 255};
  assert(memcmp(sqlite3_column_blob(insert, 0), expected, 2) == 0);
  sqlite3_finalize(insert);
  sqlite3_stmt *select;
  assert(sqlite3_prepare_v2(first.connection, "SELECT b,n FROM t", -1, &select, NULL) ==
         SQLITE_OK);
  assert(sqlite3_step(select) == SQLITE_ROW);
  ZxValue owned = column_value(r, select, 0);
  ZxValue exact = column_value(r, select, 1);
  sqlite3_finalize(select);
  assert(sqlite3_prepare_v2(first.connection, "SELECT ?", -1, &select, NULL) ==
         SQLITE_OK);
  assert(bind_value(select, 1, r, exact) == SQLITE_OK);
  assert(sqlite3_step(select) == SQLITE_ROW &&
         sqlite3_column_int64(select, 0) == INT64_MIN);
  sqlite3_finalize(select);
  assert(
      sqlite3_prepare_v2(
          first.connection,
          "SELECT x'', NULL, 9007199254740991, 9007199254740992, 9223372036854775807",
          -1, &select, NULL) == SQLITE_OK);
  assert(sqlite3_step(select) == SQLITE_ROW);
  assert(column_value(r, select, 1).type == ZX_NULL);
  assert(column_value(r, select, 2).number == 9007199254740991.0);
  assert(column_value(r, select, 3).type == ZX_OBJECT);
  assert(column_value(r, select, 4).type == ZX_OBJECT);
  ZxValue empty = column_value(r, select, 0);
  assert(zx_numeric_elements(empty, &kind, &length) && kind == ZX_TA_U8 && length == 0);
  sqlite3_finalize(select);
  assert(sqlite3_prepare_v2(first.connection, "SELECT ?", -1, &insert, NULL) ==
         SQLITE_OK);
  assert(bind_value(insert, 1, r, empty) == SQLITE_OK);
  assert(sqlite3_step(insert) == SQLITE_ROW &&
         sqlite3_column_type(insert, 0) == SQLITE_BLOB &&
         sqlite3_column_bytes(insert, 0) == 0);
  sqlite3_finalize(insert);
  const char *valid[] = {"0", "-1", "9007199254740993", "9223372036854775807",
                         "-9223372036854775808"};
  const char *invalid[] = {
      "",  "-", "-0", "+1", "01", "1.0", "9223372036854775808", "-9223372036854775809",
      "1x"};
  sqlite3_int64 value;
  for (size_t i = 0; i < sizeof valid / sizeof *valid; i++) {
    assert(parse_int64(valid[i], strlen(valid[i]), &value));
  }
  for (size_t i = 0; i < sizeof invalid / sizeof *invalid; i++) {
    assert(!parse_int64(invalid[i], strlen(invalid[i]), &value));
  }
  assert(!parse_int64("1\0x", 3, &value));

  SqliteDatabase *wrapped = malloc(sizeof *wrapped);
  *wrapped = first;
  ZxValue db = database_object(r, wrapped);
  ZxValue args[] = {db};
  assert(method_autocommit(r, zx_void(), args, 1).number == 1);
  sqlite3_exec(first.connection, "BEGIN", NULL, NULL, NULL);
  assert(method_autocommit(r, zx_void(), args, 1).number == 0);
  sqlite3_exec(first.connection,
               "CREATE TEMP TABLE page(n); INSERT INTO page VALUES (17)", NULL, NULL,
               NULL);
  ZxValue bad_arg = zx_utf8(r, "9223372036854775808"), result;
  assert(!zx_protected_call(r, zx_native(r, zx_utf8(r, "sqlite.int64")), &bad_arg, 1,
                            &result));
  ZxValue bad_tag_key = zx_utf8(r, "int64"),
          bad_tag = zx_object(r, &bad_tag_key, &bad_arg, 1);
  ZxValue run_args[] = {zx_utf8(r, "INSERT INTO t VALUES(NULL,?)"),
                        zx_array(r, &bad_tag, 1)};
  assert(!zx_protected_call(r, zx_get(r, db, zx_utf8(r, "run")), run_args, 2, &result));
  assert(sqlite3_prepare_v2(first.connection, "INSERT INTO t VALUES(NULL,?)", -1,
                            &insert, NULL) == SQLITE_OK);
  ZxValue bad_key = zx_utf8(r, "int64"), bad_text = zx_utf8(r, "9223372036854775808");
  ZxValue bad_integer = zx_object(r, &bad_key, &bad_text, 1);
  assert(bind_value(insert, 1, r, bad_integer) == SQLITE_MISMATCH);
  sqlite3_finalize(insert);
  assert(method_autocommit(r, zx_void(), args, 1).number == 0);
  assert(sqlite3_prepare_v2(first.connection, "SELECT n FROM page", -1, &select,
                            NULL) == SQLITE_OK);
  assert(sqlite3_step(select) == SQLITE_ROW && sqlite3_column_int(select, 0) == 17);
  sqlite3_finalize(select);
  sqlite3_exec(first.connection, "ROLLBACK", NULL, NULL, NULL);
  assert(method_autocommit(r, zx_void(), args, 1).number == 1);
  wrapped->connection = NULL;
  wrapped->state = SQLITE_DATABASE_CLOSED;
  close_db(&second);
  close_db(&first);
  const unsigned char *read = zx_numeric_elements(owned, &kind, &length);
  assert(read && kind == ZX_TA_U8 && length == sizeof data &&
         memcmp(read, data, length) == 0);
  SqliteDatabase ro = {0};
  sqlite_host_open_at(&ro, root, "test.db", 1, 0, 0);
  assert(ro.state == SQLITE_DATABASE_READY);
  assert(sqlite3_exec(ro.connection, "INSERT INTO t VALUES(NULL,1)", NULL, NULL,
                      NULL) == SQLITE_READONLY);
  close_db(&ro);
  snprintf(path, sizeof path, "%s/link.db", root);
  assert(symlink("test.db", path) == 0);
  SqliteDatabase link = {0};
  sqlite_host_open_at(&link, root, "link.db", 0, 0, 0);
  assert(link.state == SQLITE_DATABASE_FAILED);
  unlink(path);
  snprintf(path, sizeof path, "%s/pipe.db", root);
  assert(mkfifo(path, 0600) == 0);
  SqliteDatabase fifo = {0};
  sqlite_host_open_at(&fifo, root, "pipe.db", 0, 0, 0);
  assert(fifo.state == SQLITE_DATABASE_FAILED);
  unlink(path);
  snprintf(path, sizeof path, "%s/test.db", root);
  unlink(path);
  puts("PASS SQLite owned BLOB lifetimes, exact int64, autocommit, existing-only RW, "
       "read-only, safe files and contention");
  zx_dispose(r);
  FILE *image = fopen(argv[2], "rb");
  assert(image && fseek(image, 0, SEEK_END) == 0);
  long size = ftell(image);
  assert(size > 0 && fseek(image, 0, SEEK_SET) == 0);
  unsigned char *bytes = malloc((size_t)size);
  assert(bytes && fread(bytes, 1, (size_t)size, image) == (size_t)size);
  fclose(image);
  ZxRuntime typed = {0};
  char message[256];
  assert(zx_protected_load(&typed, bytes, (size_t)size, message, sizeof message));
  free(bytes);
  zx_sqlite_register(&typed, NULL);
  zx_initialize(&typed);
  if (typed.program.entry >= 0) {
    ZxValue entry =
        *zx_global(&typed, typed.program.root, (uint32_t)typed.program.entry);
    assert(zx_protected_call(&typed, entry, NULL, 0, &result));
  }
  char *module = zx_to_utf8(
      &typed, typed.program.strings[typed.program.modules[typed.program.root].id]);
  ZxValue function = zx_export(&typed, module, "roundTrip");
  free(module);
  ZxValue root_arg = zx_utf8(&typed, root);
  if (!zx_protected_call(&typed, function, &root_arg, 1, &result)) {
    char *error = zx_to_utf8(&typed, result);
    fprintf(stderr, "%s\n", error);
    free(error);
    return 1;
  }
  zx_dispose(&typed);
  snprintf(path, sizeof path, "%s/typed.db", root);
  unlink(path);
  puts("PASS compiled TypeScript SQLite round-trip on the real ZX runtime");
  return 0;
}
