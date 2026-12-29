#include <assert.h>
#include <sqlite3.h>
#include <stdio.h>
#include <string.h>

static void ordered_changes(sqlite3 *db) {
  assert(sqlite3_compileoption_used("ENABLE_UPDATE_DELETE_LIMIT"));
  const char *setup =
      "CREATE TABLE queue(id INTEGER PRIMARY KEY, priority, done);"
      "INSERT INTO queue VALUES(1,20,0),(2,30,0),(3,20,0),(4,40,1),(5,10,0)";
  assert(sqlite3_exec(db, setup, NULL, NULL, NULL) == SQLITE_OK);
  sqlite3_stmt *stmt = NULL;
  const char *update = "UPDATE queue SET done=1 WHERE done=0 "
                       "ORDER BY priority DESC, id LIMIT ?1 OFFSET ?2";
  assert(sqlite3_prepare_v2(db, update, -1, &stmt, NULL) == SQLITE_OK);
  assert(sqlite3_bind_int(stmt, 1, 2) == SQLITE_OK);
  assert(sqlite3_bind_int(stmt, 2, 1) == SQLITE_OK);
  assert(sqlite3_step(stmt) == SQLITE_DONE && sqlite3_changes(db) == 2);
  assert(sqlite3_finalize(stmt) == SQLITE_OK);
  const char *del = "DELETE FROM queue WHERE done=1 ORDER BY priority, id DESC LIMIT 1";
  assert(sqlite3_exec(db, del, NULL, NULL, NULL) == SQLITE_OK);
  assert(sqlite3_changes(db) == 1);
  assert(sqlite3_prepare_v2(db, "SELECT id,done FROM queue ORDER BY id", -1, &stmt,
                            NULL) == SQLITE_OK);
  const int ids[] = {1, 2, 4, 5};
  const int done[] = {1, 0, 1, 0};
  for (int i = 0; i < 4; i++) {
    assert(sqlite3_step(stmt) == SQLITE_ROW);
    assert(sqlite3_column_int(stmt, 0) == ids[i]);
    assert(sqlite3_column_int(stmt, 1) == done[i]);
  }
  assert(sqlite3_step(stmt) == SQLITE_DONE);
  assert(sqlite3_finalize(stmt) == SQLITE_OK);
  assert(sqlite3_exec(db, "DELETE FROM queue ORDER BY id", NULL, NULL, NULL) ==
         SQLITE_ERROR);
}

int main(void) {
  sqlite3 *db = NULL;
  assert(!strcmp(sqlite3_libversion(), "3.50.4"));
  assert(sqlite3_open(":memory:", &db) == SQLITE_OK);
  int defensive = 0;
  assert(sqlite3_db_config(db, SQLITE_DBCONFIG_DEFENSIVE, -1, &defensive) == SQLITE_OK);
  assert(defensive == 1);
  ordered_changes(db);
  char *denied = NULL;
  assert(sqlite3_exec(db, "SELECT load_extension('disabled')", NULL, NULL, &denied) ==
         SQLITE_ERROR);
  assert(denied && strstr(denied, "not authorized"));
  sqlite3_free(denied);
  const char *queries[] = {
      "CREATE VIRTUAL TABLE docs USING fts5(body)",
      "INSERT INTO docs VALUES('one two'),('two three')",
      "CREATE VIRTUAL TABLE bounds USING rtree(id,x1,x2)",
      "INSERT INTO bounds VALUES(7,1,3)",
      "CREATE VIRTUAL TABLE shapes USING geopoly(label)",
      "INSERT INTO shapes(_shape,label) VALUES('[[0,0],[2,0],[0,2],[0,0]]','a')",
      "CREATE VIRTUAL TABLE words USING fts4(word)",
      "CREATE VIRTUAL TABLE legacy USING fts3(word)"};
  for (size_t i = 0; i < sizeof queries / sizeof queries[0]; i++) {
    assert(sqlite3_exec(db, queries[i], NULL, NULL, NULL) == SQLITE_OK);
  }
  sqlite3_stmt *stmt = NULL;
  const char *sql = "SELECT (SELECT count(*) FROM docs WHERE docs MATCH 'one')=1 "
                    "AND (SELECT id FROM bounds WHERE x1<=2 AND x2>=2)=7 "
                    "AND (SELECT geopoly_area(_shape) FROM shapes)=2 "
                    "AND EXISTS(SELECT * FROM sqlite_stmt WHERE busy) "
                    "AND EXISTS(SELECT * FROM dbstat WHERE name='docs_data') "
                    "AND (SELECT length(data) FROM sqlite_dbpage WHERE pgno=1)="
                    "(SELECT page_size FROM pragma_page_size)";
  assert(sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK);
  assert(sqlite3_step(stmt) == SQLITE_ROW && sqlite3_column_int(stmt, 0));
  assert(!sqlite3_finalize(stmt));
  /* Even a no-op page update must be denied. Exercise a fresh connection's
   * default policy, without enabling defensive mode in the test itself. */
  char *error = NULL;
  assert(sqlite3_exec(db, "UPDATE sqlite_dbpage SET data=data WHERE pgno=1",
                      NULL, NULL, &error) == SQLITE_ERROR);
  assert(error && strstr(error, "read-only"));
  sqlite3_free(error);
  assert(!sqlite3_close(db));
  puts("PASS SQLite 3.50.4 Linux full-text, spatial, inspection and ordered limited writes");
  return 0;
}
