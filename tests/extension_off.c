/* A program without native_extensions in its ziran.toml. Every way to a native
 * extension fails and names the setting. There is no native counterpart. */
#include <assert.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void refused(sqlite3 *db, int rc) {
  assert(rc == SQLITE_AUTH);
  assert(sqlite3_errcode(db) == SQLITE_AUTH);
  assert(sqlite3_extended_errcode(db) == SQLITE_AUTH);
  assert(strstr(sqlite3_errmsg(db), "native_extensions = \"sqlite\""));
  const unsigned short *wide = sqlite3_errmsg16(db);
  const char *text = sqlite3_errmsg(db);
  for (size_t i = 0; i <= strlen(text); i++) {
    assert(wide[i] == (unsigned char)text[i]);
  }
}

int main(void) {
  sqlite3 *db = NULL;
  int on = 7;
  assert(!sqlite3_open(":memory:", &db));
  refused(db, sqlite3_enable_load_extension(db, 1));
  puts(sqlite3_errmsg(db));
  /* The next call has its own result. */
  assert(!sqlite3_exec(db, "SELECT 1", NULL, NULL, NULL) && !sqlite3_errcode(db));
  refused(db, sqlite3_db_config(db, SQLITE_DBCONFIG_ENABLE_LOAD_EXTENSION, 1, &on));
  assert(on == 7 && !sqlite3_enable_load_extension(db, 0) && !sqlite3_errcode(db));
  assert(!sqlite3_db_config(db, SQLITE_DBCONFIG_ENABLE_LOAD_EXTENSION, 0, &on) && !on);

  char *error = NULL;
  refused(db, sqlite3_load_extension(db, "/missing.so", NULL, &error));
  assert(!strcmp(error, sqlite3_errmsg(db)));
  sqlite3_free(error);
  refused(db, sqlite3_load_extension(db, "/missing.so", "start", NULL));
  const char *queries[] = {"SELECT load_extension('/missing.so')",
                           "SELECT load_extension('/missing.so', 'start')"};
  for (int i = 0; i < 2; i++) {
    assert(sqlite3_exec(db, queries[i], NULL, NULL, &error) == SQLITE_AUTH);
    assert(strstr(error, "native_extensions = \"sqlite\""));
    sqlite3_free(error);
    refused(db, SQLITE_AUTH);
  }
  /* Removing the function that explains this does not open the way. */
  assert(!sqlite3_create_function(db, "load_extension", 1, SQLITE_UTF8, NULL, NULL,
                                  NULL, NULL));
  assert(sqlite3_exec(db, queries[0], NULL, NULL, NULL) != SQLITE_OK);
  assert(!sqlite3_close(db));
  puts("PASS native SQLite extensions stay off");
  return 0;
}
