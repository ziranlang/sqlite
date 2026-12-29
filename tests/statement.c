#include <sqlite3.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int row(void *p, int n, char **values, char **names) {
  assert(n == 2 && !strcmp(names[0], "v") && !strcmp(values[0], "42") && !values[1]);
  ++*(int *)p;
  return 0;
}

int main(void) {
  sqlite3 *db = NULL;
  sqlite3_stmt *s = NULL;
  const char *tail = NULL;
  int rows = 0;
  assert(sqlite3_open(":memory:", &db) == SQLITE_OK);
  assert(!sqlite3_busy_timeout(db, 50));
  int limit = sqlite3_limit(db, SQLITE_LIMIT_LENGTH, 32);
  sqlite3_str *builder = sqlite3_str_new(db);
  sqlite3_str_appendchar(builder, 40, 'x');
  assert(sqlite3_str_errcode(builder) == SQLITE_TOOBIG);
  assert(!sqlite3_str_finish(builder));
  sqlite3_limit(db, SQLITE_LIMIT_LENGTH, limit);
  assert(!sqlite3_exec(
      db, "create table t(v); insert into t values(42); select v,NULL from t", row,
      &rows, NULL));
  assert(rows == 1);
  char *msg = NULL;
  assert(sqlite3_exec(db, "select bad from t", NULL, NULL, &msg) == SQLITE_ERROR);
  assert(msg && strstr(msg, "bad"));
  sqlite3_free(msg);
  assert(sqlite3_errcode(db) == SQLITE_ERROR && strstr(sqlite3_errmsg(db), "bad"));
  assert(!sqlite3_prepare_v2(db, "select :id,?, ?,?,?;next", -1, &s, &tail));
  assert(!strcmp(tail, "next"));
  assert(sqlite3_close(db) == SQLITE_BUSY);
  assert(sqlite3_bind_parameter_index(s, ":id") == 1);
  assert(sqlite3_bind_int(s, 6, 123) == SQLITE_RANGE);
  assert(!sqlite3_bind_int64(s, 1, 9223372036854775807LL));
  assert(!sqlite3_bind_text(s, 2, "a\0b!", 3, SQLITE_STATIC));
  assert(!sqlite3_bind_blob(s, 3, "\377\0x", 3, SQLITE_TRANSIENT));
  assert(!sqlite3_bind_double(s, 4, 2.25));
  assert(!sqlite3_bind_text(s, 5, "", 0, SQLITE_STATIC));
  assert(sqlite3_step(s) == SQLITE_ROW);
  assert(sqlite3_column_int64(s, 0) == 9223372036854775807LL);
  assert(sqlite3_column_bytes(s, 1) == 3 &&
         !memcmp(sqlite3_column_text(s, 1), "a\0b", 4));
  assert(!memcmp(sqlite3_column_blob(s, 2), "\377\0x", 3));
  assert(sqlite3_column_double(s, 3) == 2.25);
  assert(sqlite3_column_text(s, 4) && !*sqlite3_column_text(s, 4));
  assert(sqlite3_step(s) == SQLITE_DONE);
  assert(!sqlite3_reset(s));
  assert(!sqlite3_bind_int64(s, 1, -9223372036854775807LL - 1));
  assert(sqlite3_step(s) == SQLITE_ROW);
  assert(sqlite3_column_int64(s, 0) == -9223372036854775807LL - 1 &&
         sqlite3_column_bytes(s, 1) == 3);
  assert(!sqlite3_reset(s));
  assert(!sqlite3_bind_int64(s, 1, 9007199254740993LL));
  assert(sqlite3_step(s) == SQLITE_ROW &&
         sqlite3_column_int64(s, 0) == 9007199254740993LL);
  assert(!sqlite3_reset(s));
  assert(!sqlite3_clear_bindings(s));
  assert(sqlite3_step(s) == SQLITE_ROW && !sqlite3_column_text(s, 1));
  assert(!sqlite3_finalize(s));
  assert(!sqlite3_prepare_v2(db, "select 7xxx", 8, &s, NULL));
  assert(sqlite3_step(s) == SQLITE_ROW && sqlite3_column_int(s, 0) == 7);
  sqlite3_finalize(s);
#ifndef NATIVE_REFERENCE
  assert(sqlite3_exec(db, "attach 'escape.db' as other", NULL, NULL, NULL) ==
         SQLITE_AUTH);
#endif
  assert(!sqlite3_close(db));
  puts("PASS SQLite statements");
  return 0;
}
