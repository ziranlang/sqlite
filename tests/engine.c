/* Settings, mutexes, files, snapshots and automatic extensions of the engine. The same
 * program runs with the native library and on ZX, and both must print the same. */
#include <assert.h>
#include <sqlite3.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void run(sqlite3 *db, const char *sql) {
  char *error = NULL;
  int rc = sqlite3_exec(db, sql, NULL, NULL, &error);
  if (rc) {
    printf("%s: %d %s\n", sql, rc, error ? error : "");
  }
  sqlite3_free(error);
}

static int number(sqlite3 *db, const char *sql) {
  sqlite3_stmt *s = NULL;
  int value = -1;
  if (!sqlite3_prepare_v2(db, sql, -1, &s, NULL) && sqlite3_step(s) == SQLITE_ROW) {
    value = sqlite3_column_int(s, 0);
  }
  sqlite3_finalize(s);
  return value;
}

/* A file in the empty directory that the caller made for this run. */
static const char *place(const char *name) {
  static char path[512];
  const char *root = getenv("SQLITE_TEST_DIR");
  assert(root && *root);
  snprintf(path, sizeof path, "%s/%s", root, name);
  return path;
}

static const char *base(const char *path) {
  const char *slash = strrchr(path, '/');
  return slash ? slash + 1 : path;
}

/* ---- the whole engine ---- */

typedef struct {
  int count;
} Log;

static void on_log(void *data, int code, const char *text) {
  ((Log *)data)->count++;
  printf("log %d %s\n", code, text);
}

static void test_settings(void) {
  static Log log;
  int size = 0;
  assert(!sqlite3_shutdown());
  assert(!sqlite3_config(SQLITE_CONFIG_SERIALIZED));
  assert(!sqlite3_config(SQLITE_CONFIG_MEMSTATUS, 1));
  assert(!sqlite3_config(SQLITE_CONFIG_LOOKASIDE, 512, 64));
  assert(!sqlite3_config(SQLITE_CONFIG_MMAP_SIZE, (sqlite3_int64)0,
                         (sqlite3_int64)1 << 20));
  assert(!sqlite3_config(SQLITE_CONFIG_STMTJRNL_SPILL, 32768));
  assert(!sqlite3_config(SQLITE_CONFIG_MEMDB_MAXSIZE, (sqlite3_int64)1 << 30));
  assert(!sqlite3_config(SQLITE_CONFIG_PCACHE_HDRSZ, &size) && size > 0);
  assert(!sqlite3_config(SQLITE_CONFIG_LOG, on_log, &log));
  assert(!sqlite3_os_init() && !sqlite3_os_end());
  assert(!sqlite3_initialize());
  printf("configure late %d\n", sqlite3_config(SQLITE_CONFIG_MEMSTATUS, 1));
  sqlite3_log(SQLITE_NOTICE, "%s has %d rows", "table", 5);
  sqlite3 *db = NULL;
  assert(!sqlite3_open(":memory:", &db));
  run(db, "SELECT nothing");
  printf("logged %d\n", log.count);
  assert(!sqlite3_close(db));

  printf("heap %lld", (long long)sqlite3_soft_heap_limit64(50000000));
  printf(" %lld", (long long)sqlite3_soft_heap_limit64(-1));
  sqlite3_soft_heap_limit(40000000);
  printf(" %lld", (long long)sqlite3_soft_heap_limit64(0));
  printf(" hard %lld", (long long)sqlite3_hard_heap_limit64(90000000));
  printf(" %lld", (long long)sqlite3_hard_heap_limit64(0));
  printf(" %lld\n", (long long)sqlite3_hard_heap_limit64(-1));
  assert(!sqlite3_enable_shared_cache(1) && !sqlite3_enable_shared_cache(0));

  void *block = sqlite3_malloc(100);
  assert(sqlite3_msize(block) >= 100 && !sqlite3_msize(NULL));
  sqlite3_free(block);

  unsigned char a[16], b[16], c[16];
  assert(!sqlite3_test_control(SQLITE_TESTCTRL_PRNG_SEED, 1234, NULL));
  sqlite3_randomness(sizeof a, a);
  sqlite3_test_control(SQLITE_TESTCTRL_PRNG_SAVE);
  sqlite3_randomness(sizeof b, b);
  sqlite3_test_control(SQLITE_TESTCTRL_PRNG_RESTORE);
  sqlite3_randomness(sizeof c, c);
  printf("random");
  for (int i = 0; i < 16; i++) {
    printf(" %02x", a[i]);
  }
  printf(" repeats %d\n", !memcmp(b, c, sizeof b) && memcmp(a, b, sizeof a));
  sqlite3_test_control(SQLITE_TESTCTRL_PRNG_SEED, 0, NULL);
  sqlite3_randomness(0, NULL);
  sqlite3_randomness(sizeof b, b);
  assert(memcmp(a, b, sizeof a));
  assert(sqlite3_test_control(SQLITE_TESTCTRL_ALWAYS, 5) == 5);
}

/* They exist for old programs and do nothing. */
static void test_deprecated(void) {
  sqlite3_thread_cleanup();
  printf("deprecated %d %d\n", sqlite3_global_recover(),
         sqlite3_memory_alarm(NULL, NULL, 0));
}

static void test_mutexes(void) {
  sqlite3_mutex *fast = sqlite3_mutex_alloc(SQLITE_MUTEX_FAST);
  sqlite3_mutex *again = sqlite3_mutex_alloc(SQLITE_MUTEX_RECURSIVE);
  assert(fast && again && fast != again);
  assert(sqlite3_mutex_alloc(SQLITE_MUTEX_STATIC_APP1) ==
         sqlite3_mutex_alloc(SQLITE_MUTEX_STATIC_APP1));
  assert(sqlite3_mutex_alloc(SQLITE_MUTEX_STATIC_APP1) !=
         sqlite3_mutex_alloc(SQLITE_MUTEX_STATIC_APP2));
  sqlite3_mutex_enter(fast);
  printf("fast %d", sqlite3_mutex_try(fast));
  sqlite3_mutex_leave(fast);
  printf(" %d", sqlite3_mutex_try(fast));
  sqlite3_mutex_leave(fast);
  sqlite3_mutex_enter(again);
  printf(" recursive %d\n", sqlite3_mutex_try(again));
  sqlite3_mutex_leave(again);
  sqlite3_mutex_leave(again);
  sqlite3_mutex_free(fast);
  sqlite3_mutex_free(again);
  sqlite3 *db = NULL, *plain = NULL;
  assert(!sqlite3_open(":memory:", &db));
  sqlite3_mutex *held = sqlite3_db_mutex(db);
  sqlite3_mutex_enter(held);
  assert(held && sqlite3_db_mutex(db) == held && sqlite3_mutex_try(held) == SQLITE_OK);
  run(db, "CREATE TABLE t(x)");
  sqlite3_mutex_leave(held);
  sqlite3_mutex_leave(held);
  assert(!sqlite3_open_v2(":memory:", &plain,
                          SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOMUTEX, NULL));
  assert(!sqlite3_db_mutex(plain));
  assert(!sqlite3_close(db) && !sqlite3_close(plain));
}

/* ---- statements ---- */

static int allow(void *data, int action, const char *a, const char *b,
                 const char *schema, const char *trigger) {
  (void)data;
  (void)action;
  (void)a;
  (void)b;
  (void)schema;
  (void)trigger;
  return SQLITE_OK;
}

static void test_statements(void) {
  sqlite3 *db = NULL;
  sqlite3_stmt *a = NULL, *b = NULL;
  assert(!sqlite3_open(":memory:", &db));
  assert(!sqlite3_prepare_v3(db, "select  ?1, 'text',\n 42 -- note", -1,
                             SQLITE_PREPARE_NORMALIZE, &a, NULL));
  printf("normalized %s\n", sqlite3_normalized_sql(a));
  assert(!sqlite3_finalize(a));
  assert(!sqlite3_prepare(db, "SELECT ?1 || ?2", -1, &a, NULL));
  assert(!sqlite3_prepare(db, "SELECT ?1 || '-' || ?2", -1, &b, NULL));
  assert(!sqlite3_bind_text(a, 1, "left", -1, SQLITE_STATIC) &&
         !sqlite3_bind_int(a, 2, 9));
  assert(!sqlite3_transfer_bindings(a, b));
  assert(sqlite3_step(b) == SQLITE_ROW);
  printf("moved %s\n", sqlite3_column_text(b, 0));
  assert(sqlite3_step(a) == SQLITE_ROW && !sqlite3_column_text(a, 0));
  printf("expired %d", sqlite3_expired(a));
  assert(!sqlite3_create_function(db, "f", 0, SQLITE_UTF8, NULL, NULL, NULL, NULL));
  assert(!sqlite3_reset(a) && !sqlite3_set_authorizer(db, NULL, NULL));
  printf(" %d", sqlite3_expired(a));
  assert(!sqlite3_set_authorizer(db, allow, NULL));
  printf(" %d %d\n", sqlite3_expired(a), sqlite3_expired(NULL));
  assert(!sqlite3_finalize(a) && !sqlite3_finalize(b) && !sqlite3_close(db));
}

/* ---- files ---- */

static void test_files(void) {
  sqlite3 *db = NULL;
  const int create = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE;
  assert(!sqlite3_open_v2(place("engine.sqlite"), &db, create, NULL));
  run(db, "PRAGMA journal_mode = WAL; CREATE TABLE t(x); INSERT INTO t VALUES(1)");
  const char *name = sqlite3_db_filename(db, "main");
  printf("names %s %s %s\n", base(name), base(sqlite3_filename_journal(name)),
         base(sqlite3_filename_wal(name)));
  assert(sqlite3_db_filename(db, NULL) && !sqlite3_db_filename(db, "absent"));
  assert(!strcmp(sqlite3_db_filename(db, "main"), name));
  int value = -1, before = 0, after = 0;
  printf("persist %d",
         sqlite3_file_control(db, "main", SQLITE_FCNTL_PERSIST_WAL, &value));
  printf(" %d", value);
  value = 1;
  assert(!sqlite3_file_control(db, "main", SQLITE_FCNTL_PERSIST_WAL, &value));
  value = -1;
  assert(!sqlite3_file_control(db, "main", SQLITE_FCNTL_PERSIST_WAL, &value));
  printf(" %d\n", value);
  assert(!sqlite3_file_control(db, NULL, SQLITE_FCNTL_DATA_VERSION, &before));
  sqlite3 *other = NULL;
  assert(!sqlite3_open_v2(place("engine.sqlite"), &other, SQLITE_OPEN_READWRITE, NULL));
  run(other, "INSERT INTO t VALUES(2)");
  assert(number(db, "SELECT count(*) FROM t") == 2);
  assert(!sqlite3_file_control(db, NULL, SQLITE_FCNTL_DATA_VERSION, &after));
  char *vfs = NULL;
  assert(!sqlite3_file_control(db, "main", SQLITE_FCNTL_VFSNAME, &vfs));
  printf("changed %d vfs %s\n", before != after, vfs);
  sqlite3_free(vfs);
  sqlite3_int64 limit = -1;
  assert(!sqlite3_file_control(db, "main", SQLITE_FCNTL_MMAP_SIZE, &limit));
  printf("map %lld unknown %d\n", (long long)limit,
         sqlite3_file_control(db, "main", 9999, NULL));

  printf("lock timeout %d\n", sqlite3_setlk_timeout(other, 20, 0));
  run(db, "BEGIN IMMEDIATE");
  run(other, "INSERT INTO t VALUES(3)");
  run(db, "ROLLBACK");
  int rc = sqlite3_setlk_timeout(other, 5, SQLITE_SETLK_BLOCK_ON_CONNECT);
  printf("block on connect %d negative %d\n", rc, sqlite3_setlk_timeout(other, -9, 0));
  assert(!sqlite3_close(other) && !sqlite3_close(db));
}

static void test_snapshots(void) {
  sqlite3 *writer = NULL, *reader = NULL;
  sqlite3_snapshot *first = NULL, *second = NULL;
  const int create = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE;
  assert(!sqlite3_open_v2(place("snapshot.sqlite"), &writer, create, NULL));
  run(writer, "PRAGMA journal_mode = WAL; CREATE TABLE t(x); INSERT INTO t VALUES(1)");
  assert(
      !sqlite3_open_v2(place("snapshot.sqlite"), &reader, SQLITE_OPEN_READWRITE, NULL));
  run(reader, "BEGIN");
  assert(number(reader, "SELECT count(*) FROM t") == 1);
  assert(!sqlite3_snapshot_get(reader, "main", &first));
  run(writer, "INSERT INTO t VALUES(2)");
  run(reader, "COMMIT; BEGIN");
  assert(number(reader, "SELECT count(*) FROM t") == 2);
  assert(!sqlite3_snapshot_get(reader, "main", &second));
  printf("order %d %d %d\n", sqlite3_snapshot_cmp(first, second) < 0,
         sqlite3_snapshot_cmp(second, first) > 0, sqlite3_snapshot_cmp(first, first));
  run(reader, "COMMIT; BEGIN");
  printf("open %d", sqlite3_snapshot_open(reader, "main", first));
  printf(" sees %d", number(reader, "SELECT count(*) FROM t"));
  run(reader, "COMMIT; BEGIN");
  printf(" then %d", sqlite3_snapshot_open(reader, "main", second));
  printf(" sees %d\n", number(reader, "SELECT count(*) FROM t"));
  run(reader, "COMMIT");
  printf("recover %d\n", sqlite3_snapshot_recover(reader, "main"));
  assert(!sqlite3_wal_checkpoint_v2(writer, "main", SQLITE_CHECKPOINT_TRUNCATE, NULL,
                                    NULL));
  run(writer, "INSERT INTO t VALUES(3)");
  run(reader, "BEGIN");
  printf("gone %d\n",
         sqlite3_snapshot_open(reader, "main", first) == SQLITE_ERROR_SNAPSHOT);
  run(reader, "COMMIT");
  sqlite3_snapshot_free(first);
  sqlite3_snapshot_free(second);
  assert(!sqlite3_close(reader) && !sqlite3_close(writer));
}

/* ---- automatic extensions ---- */

static void answer(sqlite3_context *context, int count, sqlite3_value **values) {
  (void)count;
  (void)values;
  sqlite3_result_int(context, 42);
}

struct sqlite3_api_routines;

static int add_answer(sqlite3 *db, char **error,
                      const struct sqlite3_api_routines *api) {
  (void)error;
  (void)api;
  return sqlite3_create_function(db, "answer", 0, SQLITE_UTF8, NULL, answer, NULL,
                                 NULL);
}

static int refuse(sqlite3 *db, char **error, const struct sqlite3_api_routines *api) {
  (void)db;
  (void)api;
  *error = sqlite3_mprintf("refused");
  return SQLITE_ERROR;
}

static void test_automatic(void) {
  sqlite3 *db = NULL;
  void (*first)(void) = (void (*)(void))add_answer;
  void (*second)(void) = (void (*)(void))refuse;
  assert(!sqlite3_auto_extension(first) && !sqlite3_auto_extension(first));
  assert(!sqlite3_open(":memory:", &db));
  printf("answer %d\n", number(db, "SELECT answer()"));
  assert(!sqlite3_close(db));
  assert(!sqlite3_auto_extension(second));
  printf("refused %d\n", sqlite3_open(":memory:", &db));
  sqlite3_close(db);
  printf("cancel %d", sqlite3_cancel_auto_extension(second));
  printf(" %d\n", sqlite3_cancel_auto_extension(second));
  assert(!sqlite3_open(":memory:", &db));
  printf("answer %d\n", number(db, "SELECT answer()"));
  assert(!sqlite3_close(db));
  sqlite3_reset_auto_extension();
  assert(!sqlite3_open(":memory:", &db));
  printf("answer %d\n", number(db, "SELECT answer()"));
  assert(!sqlite3_close(db));
}

int main(void) {
  test_settings();
  test_deprecated();
  test_mutexes();
  test_statements();
  test_files();
  test_snapshots();
  test_automatic();
  return 0;
}
