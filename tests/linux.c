#include <assert.h>
#include <sqlite3.h>
#include <stdio.h>
#include <string.h>

int main(void) {
  sqlite3 *db = NULL;
  assert(!strcmp(sqlite3_libversion(), "3.50.4"));
  assert(sqlite3_open(":memory:", &db) == SQLITE_OK);
  int defensive = 0;
  assert(sqlite3_db_config(db, SQLITE_DBCONFIG_DEFENSIVE, -1, &defensive) == SQLITE_OK);
  assert(defensive == 1);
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
  puts("PASS SQLite 3.50.4 Linux full-text, spatial and inspection queries");
  return 0;
}
