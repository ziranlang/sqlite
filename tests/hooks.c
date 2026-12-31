/* Connection hooks on private databases in SQLITE_TEST_DIR. The same program runs with
 * the native library and on ZX, and both must print the same. */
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

/* A file in the empty directory that the caller made for this run. */
static const char *place(const char *name) {
  static char path[512];
  const char *root = getenv("SQLITE_TEST_DIR");
  assert(root && *root);
  snprintf(path, sizeof path, "%s/%s", root, name);
  return path;
}

/* ---- transactions ---- */

typedef struct {
  const char *name;
  int count, stop;
} Counter;

static int on_commit(void *data) {
  Counter *c = data;
  printf("commit %s %d\n", c->name, ++c->count);
  return c->stop;
}

static void on_rollback(void *data) {
  Counter *c = data;
  printf("rollback %s %d\n", c->name, ++c->count);
}

static void on_update(void *data, int op, const char *schema, const char *table,
                      sqlite3_int64 row) {
  printf("update %s %d %s.%s %lld\n", ((Counter *)data)->name, op, schema, table,
         (long long)row);
}

static void test_transactions(void) {
  sqlite3 *db = NULL;
  Counter a = {"a", 0, 0}, b = {"b", 0, 1};
  assert(!sqlite3_open(":memory:", &db));
  run(db, "CREATE TABLE t(id INTEGER PRIMARY KEY, x)");
  assert(!sqlite3_commit_hook(db, on_commit, &a));
  assert(!sqlite3_rollback_hook(db, on_rollback, &a));
  assert(!sqlite3_update_hook(db, on_update, &a));
  run(db, "INSERT INTO t VALUES(5000000000, 'big')");
  run(db, "BEGIN; UPDATE t SET x = 1; ROLLBACK");
  assert(sqlite3_update_hook(db, on_update, &b) == &a);
  run(db, "INSERT INTO t(x) VALUES('more'); DELETE FROM t WHERE id = 5000000000");
  assert(sqlite3_commit_hook(db, on_commit, &b) == &a);
  run(db, "DELETE FROM t WHERE x = 'more'");
  assert(sqlite3_commit_hook(db, NULL, NULL) == &b);
  assert(sqlite3_rollback_hook(db, NULL, NULL) == &a);
  assert(sqlite3_update_hook(db, NULL, NULL) == &b);
  run(db, "DELETE FROM t");
  assert(!sqlite3_commit_hook(db, on_commit, &a));
  assert(!sqlite3_close(db));
}

/* ---- old and new rows ---- */

static void print_value(const char *name, int rc, sqlite3_value *v) {
  printf(" %s=", name);
  if (rc) {
    printf("error %d", rc);
  } else {
    const unsigned char *text = sqlite3_value_text(v);
    printf("%s", text ? (const char *)text : "NULL");
  }
}

static void on_change(void *data, sqlite3 *db, int op, const char *schema,
                      const char *table, sqlite3_int64 from, sqlite3_int64 to) {
  printf("change %s %d %s.%s", (char *)data, op, schema, table);
  if (op != SQLITE_INSERT) {
    printf(" from %lld", (long long)from);
  }
  if (op != SQLITE_DELETE) {
    printf(" to %lld", (long long)to);
  }
  printf(" columns %d depth %d blob %d", sqlite3_preupdate_count(db),
         sqlite3_preupdate_depth(db), sqlite3_preupdate_blobwrite(db));
  for (int i = 0; i < sqlite3_preupdate_count(db); i++) {
    sqlite3_value *v = NULL;
    if (op != SQLITE_INSERT) {
      int rc = sqlite3_preupdate_old(db, i, &v);
      print_value("old", rc, v);
    }
    if (op != SQLITE_DELETE) {
      int rc = sqlite3_preupdate_new(db, i, &v);
      print_value("new", rc, v);
    }
  }
  puts("");
}

static void test_preupdate(void) {
  sqlite3 *db = NULL;
  sqlite3_blob *blob = NULL;
  char label[] = "watch";
  assert(!sqlite3_open(":memory:", &db));
  run(db,
      "CREATE TABLE t(id INTEGER PRIMARY KEY, x, y);"
      "CREATE TABLE log(x);"
      "CREATE TRIGGER tr AFTER INSERT ON t BEGIN INSERT INTO log VALUES(new.x); END");
  assert(!sqlite3_preupdate_hook(db, on_change, label));
  run(db, "INSERT INTO t VALUES(1, 'one', 1.5), (2, NULL, x'6162')");
  run(db, "UPDATE t SET id = 7, x = 'seven' WHERE id = 1");
  run(db, "DELETE FROM t WHERE id = 7");
  assert(!sqlite3_blob_open(db, "main", "t", "y", 2, 1, &blob));
  assert(!sqlite3_blob_write(blob, "z", 1, 0) && !sqlite3_blob_close(blob));
  assert(sqlite3_preupdate_hook(db, NULL, NULL) == label);
  run(db, "DELETE FROM t");
  assert(!sqlite3_close(db));
}

/* ---- running statements ---- */

static int on_progress(void *data) {
  Counter *c = data;
  return ++c->count >= c->stop;
}

static int allow(void *data, int action, const char *a, const char *b,
                 const char *schema, const char *trigger) {
  Counter *c = data;
  if (action == SQLITE_READ || action == SQLITE_FUNCTION ||
      action == SQLITE_DROP_TABLE) {
    printf("authorize %d %s %s %s %s\n", action, a ? a : "-", b ? b : "-",
           schema ? schema : "-", trigger ? trigger : "-");
  }
  c->count++;
  return action == SQLITE_READ && !strcmp(b, "secret") ? SQLITE_IGNORE
         : action == SQLITE_DROP_TABLE                 ? SQLITE_DENY
                                                       : SQLITE_OK;
}

static int print_row(void *data, int count, char **values, char **names) {
  (void)data;
  for (int i = 0; i < count; i++) {
    printf("%s%s=%s", i ? " " : "", names[i], values[i] ? values[i] : "NULL");
  }
  puts("");
  return 0;
}

static void test_control(void) {
  sqlite3 *db = NULL;
  Counter steps = {"steps", 0, 3}, rules = {"rules", 0, 0};
  const char *loop = "WITH RECURSIVE n(i) AS (VALUES(1) UNION ALL SELECT i + 1 FROM n "
                     "LIMIT 100000) SELECT count(*) FROM n";
  assert(!sqlite3_open(":memory:", &db));
  sqlite3_progress_handler(db, 100, on_progress, &steps);
  run(db, loop);
  printf("steps %d\n", steps.count);
  sqlite3_progress_handler(db, 0, NULL, NULL);
  assert(!sqlite3_exec(db, loop, print_row, NULL, NULL));
  run(db, "CREATE TABLE users(name, secret); INSERT INTO users VALUES('ann', 'hush')");
  assert(!sqlite3_set_authorizer(db, allow, &rules));
  assert(!sqlite3_exec(db, "SELECT upper(name) AS name, secret FROM users", print_row,
                       NULL, NULL));
  run(db, "DROP TABLE users");
  assert(!sqlite3_set_authorizer(db, NULL, NULL));
  assert(!sqlite3_exec(db, "SELECT name, secret FROM users", print_row, NULL, NULL));
  printf("rules %d\n", rules.count > 4);
  assert(!sqlite3_close(db));
}

/* ---- tracing ---- */

static void on_trace(void *data, const char *sql) {
  printf("trace %s %s\n", ((Counter *)data)->name, sql);
}

static void on_profile(void *data, const char *sql, sqlite3_uint64 time) {
  printf("profile %s %s %d\n", ((Counter *)data)->name, sql, time < 5000000000u);
}

static int on_event(unsigned event, void *data, void *subject, void *detail) {
  Counter *c = data;
  if (event == SQLITE_TRACE_STMT) {
    printf("statement %s | %s\n", sqlite3_sql(subject), (char *)detail);
  } else if (event == SQLITE_TRACE_PROFILE) {
    printf("time %s %d\n", sqlite3_sql(subject),
           *(sqlite3_int64 *)detail >= 0 && *(sqlite3_int64 *)detail < 5000000000);
  } else if (event == SQLITE_TRACE_ROW) {
    printf("row %d\n", sqlite3_column_int(subject, 0));
  } else {
    printf("close %d\n", subject == (void *)*(sqlite3 **)c->name);
  }
  c->count++;
  return 0;
}

static void test_trace(void) {
  sqlite3 *db = NULL;
  Counter a = {"a", 0, 0}, b = {"b", 0, 0};
  assert(!sqlite3_open(":memory:", &db));
  assert(!sqlite3_trace(db, on_trace, &a));
  sqlite3_stmt *s = NULL;
  assert(!sqlite3_prepare_v2(db, "SELECT ?1 + 1", -1, &s, NULL));
  assert(!sqlite3_bind_int(s, 1, 41) && sqlite3_step(s) == SQLITE_ROW);
  assert(!sqlite3_reset(s));
  assert(sqlite3_trace(db, on_trace, &b) == &a);
  assert(sqlite3_step(s) == SQLITE_ROW && !sqlite3_reset(s));
  assert(sqlite3_trace(db, NULL, NULL) == &b);
  assert(!sqlite3_profile(db, on_profile, &a));
  assert(sqlite3_step(s) == SQLITE_ROW && !sqlite3_reset(s));
  assert(sqlite3_profile(db, NULL, NULL) == &a);
  Counter events = {(const char *)&db, 0, 0};
  assert(!sqlite3_trace_v2(db, 15, on_event, &events));
  assert(sqlite3_step(s) == SQLITE_ROW && sqlite3_step(s) == SQLITE_DONE);
  assert(!sqlite3_finalize(s));
  run(db, "CREATE TABLE t(x); CREATE TRIGGER tr AFTER INSERT ON t BEGIN "
          "SELECT 1; END; INSERT INTO t VALUES(1)");
  assert(!sqlite3_close(db));
  printf("events %d\n", events.count);
}

/* ---- several connections ---- */

static int on_wal(void *data, sqlite3 *db, const char *schema, int pages) {
  Counter *c = data;
  printf("wal %s %s %d\n", c->name, schema, pages > 0);
  if (++c->count == 2) {
    assert(
        !sqlite3_wal_checkpoint_v2(db, schema, SQLITE_CHECKPOINT_PASSIVE, NULL, NULL));
  }
  return c->stop;
}

static int on_busy(void *data, int count) {
  Counter *c = data;
  c->count++;
  return count < c->stop;
}

static void test_files(void) {
  sqlite3 *db = NULL, *other = NULL;
  const char *missing = place("missing.sqlite");
  assert(sqlite3_open_v2(missing, &db, SQLITE_OPEN_READONLY, NULL) == SQLITE_CANTOPEN);
  assert(db && sqlite3_extended_errcode(db) == SQLITE_CANTOPEN);
  printf("missing file errno %d\n", sqlite3_system_errno(db));
  assert(!sqlite3_close(db));
  const char *path = place("hooks.sqlite");
  const int create = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE;
  Counter wal = {"w", 0, 0}, busy = {"busy", 0, 3};
  assert(!sqlite3_open_v2(path, &db, create, NULL));
  run(db, "PRAGMA journal_mode = WAL");
  printf("default hook %d\n", (int)(intptr_t)sqlite3_wal_hook(db, on_wal, &wal));
  run(db, "CREATE TABLE t(x); INSERT INTO t VALUES(1)");
  wal.stop = SQLITE_FULL;
  run(db, "INSERT INTO t VALUES(2)");
  assert(sqlite3_wal_hook(db, NULL, NULL) == &wal);
  assert(!sqlite3_open_v2(path, &other, SQLITE_OPEN_READWRITE, NULL));
  assert(!sqlite3_busy_handler(other, on_busy, &busy));
  run(db, "BEGIN IMMEDIATE");
  run(other, "INSERT INTO t VALUES(3)");
  printf("busy %d\n", busy.count);
  assert(!sqlite3_busy_handler(other, NULL, NULL));
  run(other, "INSERT INTO t VALUES(3)");
  printf("busy %d\n", busy.count);
  run(db, "COMMIT");
  assert(!sqlite3_close(other) && !sqlite3_close(db));
}

static void on_unlock(void **data, int count) {
  for (int i = 0; i < count; i++) {
    Counter *c = data[i];
    printf("unlocked %s %d of %d\n", c->name, ++c->count, count);
  }
}

static void test_unlock(void) {
  sqlite3 *dbs[3] = {NULL};
  const char *uri = "file:hooks?mode=memory&cache=shared";
  const int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_URI;
  Counter a = {"a", 0, 0}, b = {"b", 0, 0};
  for (int i = 0; i < 3; i++) {
    assert(!sqlite3_open_v2(uri, &dbs[i], flags, NULL));
  }
  run(dbs[0], "CREATE TABLE t(x)");
  assert(!sqlite3_unlock_notify(dbs[1], on_unlock, &a));
  run(dbs[0], "BEGIN; INSERT INTO t VALUES(1)");
  for (int i = 1; i < 3; i++) {
    sqlite3_stmt *s = NULL;
    int rc = sqlite3_prepare_v2(dbs[i], "SELECT * FROM t", -1, &s, NULL);
    rc = rc ? rc : sqlite3_step(s);
    printf("locked %d %d\n", rc, sqlite3_extended_errcode(dbs[i]));
    sqlite3_finalize(s);
    assert(!sqlite3_unlock_notify(dbs[i], on_unlock, i == 1 ? &a : &b));
  }
  run(dbs[0], "COMMIT");
  assert(!sqlite3_exec(dbs[2], "SELECT x FROM t", print_row, NULL, NULL));
  for (int i = 0; i < 3; i++) {
    assert(!sqlite3_close(dbs[i]));
  }
}

static int vacuums;

static unsigned on_vacuum(void *data, const char *schema, unsigned pages,
                          unsigned unused, unsigned size) {
  printf("vacuum %s %s %d %d %u\n", (char *)data, schema, pages > unused, unused > 0,
         size);
  vacuums++;
  return unused / 2;
}

static void forget(void *data) {
  printf("forget %s\n", (char *)data);
}

static void test_vacuum(void) {
  sqlite3 *db = NULL;
  char label[] = "half";
  assert(!sqlite3_open_v2(place("vacuum.sqlite"), &db,
                          SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL));
  run(db, "PRAGMA auto_vacuum = FULL; CREATE TABLE t(x);"
          "INSERT INTO t VALUES(randomblob(40000))");
  assert(!sqlite3_autovacuum_pages(db, on_vacuum, label, forget));
  run(db, "DELETE FROM t");
  assert(!sqlite3_exec(db, "PRAGMA freelist_count", print_row, NULL, NULL));
  assert(!sqlite3_autovacuum_pages(db, NULL, NULL, NULL));
  run(db, "INSERT INTO t VALUES(1)");
  assert(!sqlite3_exec(db, "PRAGMA freelist_count", print_row, NULL, NULL));
  assert(vacuums == 1 && !sqlite3_close(db));
}

int main(void) {
  test_transactions();
  test_preupdate();
  test_control();
  test_trace();
  test_files();
  test_unlock();
  test_vacuum();
  return 0;
}
