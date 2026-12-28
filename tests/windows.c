#define WIN32_LEAN_AND_MEAN
#include "../database.c"
#include <windows.h>
#include <assert.h>

static void query(SqliteDatabase *db, const char *sql, int expected) {
  assert(db->state == SQLITE_DATABASE_READY);
  assert(sqlite3_exec(db->connection, sql, NULL, NULL, NULL) == expected);
}

int main(void) {
  assert(valid_root("P:/", 3) && valid_root("P:/folder", 9));
  assert(!valid_root("P:/..", 5) && !valid_root("P:/a\\b", 6));
  assert(!valid_root("P:dir", 5) && !valid_root("P:/a:x", 6));
  assert(CreateDirectoryW(L"P:/catalog#%23", NULL));
  const char *root = "P:/catalog#%23";
  SqliteDatabase db = {0};
  sqlite_host_open_at(&db, root, "data.db", 0, 0, 0);
  assert(db.state == SQLITE_DATABASE_FAILED);
  database_release(&db);
  db = (SqliteDatabase){0};
  sqlite_host_open_at(&db, root, "data.db", 0, 1, 32);
  query(&db, "CREATE TABLE t(id);INSERT INTO t VALUES(1)", SQLITE_OK);
  database_release(&db);
  db = (SqliteDatabase){0};
  sqlite_host_open_readonly(&db, root, "data.db");
  query(&db, "SELECT * FROM t", SQLITE_OK);
  query(&db, "DELETE FROM t", SQLITE_READONLY);
  database_release(&db);
  assert(GetFileAttributesW(L"P:/catalog#%23/data.db-wal") == INVALID_FILE_ATTRIBUTES);
  db = (SqliteDatabase){0};
  sqlite_host_open_at(&db, root, "data.db", 1, 0, 8);
  query(&db, "SELECT * FROM t", SQLITE_OK);
  query(&db, "DROP TABLE t", SQLITE_READONLY);
  database_release(&db);
  db = (SqliteDatabase){0};
  sqlite_host_open_at(&db, root, "../outside.db", 0, 1, 8);
  assert(db.state == SQLITE_DATABASE_FAILED);
  database_release(&db);
  db = (SqliteDatabase){.name = "sample"};
  sqlite_host_open(&db);
  query(&db, "CREATE TABLE s(id)", SQLITE_OK);
  database_release(&db);
  puts("PASS Windows SQLite named databases, explicit creation, read-only snapshot, "
       "reserved URI characters and traversal");
}
