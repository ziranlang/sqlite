/* Native extensions loaded by a program whose ziran.toml allows them. The same program
 * runs with the native library and on ZX, and both must print the same. Run it with
 * extension.py, which builds the extensions. */
#include <assert.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Messages name files. Hide the folder, which differs between runs. */
static void say(const char *text) {
  const char *folder = getenv("SQLITE_TEST_EXTENSIONS");
  size_t size = strlen(folder);
  while (*text) {
    if (!strncmp(text, folder, size)) {
      printf("FOLDER");
      text += size;
    } else {
      putchar(*text++);
    }
  }
}

static const char *file(const char *name, const char *suffix) {
  static char path[512];
  snprintf(path, sizeof path, "%s/%s%s", getenv("SQLITE_TEST_EXTENSIONS"), name,
           suffix);
  return path;
}

/* The same image runs on every system, so extension-windows.sh gives the suffix. */
static const char *library(const char *name) {
  const char *suffix = getenv("SQLITE_TEST_SUFFIX");
  return file(name, suffix ? suffix : ".so");
}

static void load_file(sqlite3 *db, const char *path, const char *entry) {
  char *error = "unset";
  int rc = sqlite3_load_extension(db, path, entry, &error);
  printf("load ");
  say(path);
  printf(" %s: %d ", entry ? entry : "", rc);
  say(error ? error : "no message");
  putchar('\n');
  assert(!rc == !error);
  sqlite3_free(error);
}

static void load(sqlite3 *db, const char *name, const char *entry) {
  load_file(db, library(name), entry);
}

static void run(sqlite3 *db, const char *sql) {
  sqlite3_stmt *s = NULL;
  int rc = sqlite3_prepare_v2(db, sql, -1, &s, NULL);
  say(sql);
  printf(" =>");
  while (!rc && (rc = sqlite3_step(s)) == SQLITE_ROW) {
    for (int i = 0; i < sqlite3_column_count(s); i++) {
      const char *text = (const char *)sqlite3_column_text(s, i);
      printf(" %s", text ? text : "NULL");
    }
    rc = SQLITE_OK;
  }
  if (rc != SQLITE_DONE) {
    printf(" %d ", rc);
    say(sqlite3_errmsg(db));
  }
  putchar('\n');
  sqlite3_finalize(s);
}

/* The SQL function with the path of a test library. */
static void select_load(sqlite3 *db, const char *name, const char *entry) {
  char *sql =
      entry ? sqlite3_mprintf("SELECT load_extension(%Q, %Q)", library(name), entry)
            : sqlite3_mprintf("SELECT load_extension(%Q)", library(name));
  run(db, sql);
  sqlite3_free(sql);
}

static sqlite3 *database(void) {
  sqlite3 *db = NULL;
  assert(!sqlite3_open(":memory:", &db));
  return db;
}

static void guest_add(sqlite3_context *context, int count, sqlite3_value **values) {
  (void)count;
  sqlite3_result_int(context,
                     sqlite3_value_int(values[0]) + sqlite3_value_int(values[1]));
}

/* The connection starts with loading off, as SQLite does. */
static void test_switches(void) {
  sqlite3 *db = database();
  int on = -1;
  assert(!sqlite3_db_config(db, SQLITE_DBCONFIG_ENABLE_LOAD_EXTENSION, -1, &on) && !on);
  load(db, "library", NULL);
  select_load(db, "library", NULL);

  /* This switch covers only the C function. */
  assert(!sqlite3_db_config(db, SQLITE_DBCONFIG_ENABLE_LOAD_EXTENSION, 1, &on) && on);
  select_load(db, "library", NULL);
  run(db, "SELECT twice(4)");
  load(db, "library", NULL);
  run(db, "SELECT twice(4)");
  assert(!sqlite3_db_config(db, SQLITE_DBCONFIG_ENABLE_LOAD_EXTENSION, 0, &on) && !on);
  load(db, "library", "countdown_init");

  /* This one covers both. */
  assert(!sqlite3_enable_load_extension(db, 1));
  assert(!sqlite3_db_config(db, SQLITE_DBCONFIG_ENABLE_LOAD_EXTENSION, -1, &on) && on);
  select_load(db, "library", "countdown_init");
  run(db, "SELECT value FROM countdown(3)");
  assert(!sqlite3_enable_load_extension(db, 0));
  select_load(db, "library", "countdown_init");
  load(db, "library", NULL);

  /* What is loaded stays, and only in this connection. */
  run(db, "SELECT twice(5)");
  sqlite3 *other = database();
  run(other, "SELECT twice(5)");
  load(other, "library", NULL);
  assert(!sqlite3_close(other));
  assert(!sqlite3_close(db));
}

static void test_functions(void) {
  sqlite3 *db = database();
  assert(!sqlite3_enable_load_extension(db, 1));
  load(db, "library", NULL);
  run(db,
      "SELECT twice(9007199254740993), twice(1.25), twice('ab'), hex(twice(x'00ff'))");
  run(db, "SELECT twice(NULL)");
  run(db, "SELECT twice()");
  run(db, "WITH n(x) AS (VALUES(2),(3),(7)) SELECT product(x), sum(twice(x)) FROM n");
  run(db, "SELECT value FROM json_each('[\"abz\",\"zba\",\"mmm\"]') "
          "ORDER BY value COLLATE backwards");
  /* Native code calls the program, and the program's SQL calls native code. */
  assert(!sqlite3_create_function(db, "guest_add", 2, SQLITE_UTF8, NULL, guest_add,
                                  NULL, NULL));
  run(db, "SELECT evaluate('SELECT guest_add(20, twice(11))')");
  run(db, "SELECT evaluate('SELECT missing')");
  assert(!sqlite3_close(db));
}

static void test_table(void) {
  sqlite3 *db = database();
  assert(!sqlite3_enable_load_extension(db, 1));
  load(db, "library", "countdown_init");
  run(db, "SELECT sum(value), count(*) FROM countdown(100)");
  run(db, "SELECT a.value * b.value FROM countdown(2) a, countdown(a.value) b");
  run(db, "SELECT * FROM countdown");
  run(db, "CREATE VIRTUAL TABLE t USING countdown");
  run(db, "SELECT twice(1)");
  assert(!sqlite3_close(db));
}

static void test_failures(void) {
  sqlite3 *db = database();
  assert(!sqlite3_enable_load_extension(db, 1));
  load(db, "missing", NULL);
  load(db, "library", "wrong_init");
  load(db, "library", "message_init");
  load(db, "library", "silent_init");
  load_file(db, "", NULL);
  select_load(db, "missing", NULL);
  select_load(db, "library", "wrong_init");
  select_load(db, "library", "message_init");
  run(db, "SELECT load_extension()");
  /* A failure can go without a message. */
  assert(sqlite3_load_extension(db, library("missing"), NULL, NULL) == SQLITE_ERROR);
  /* Neither the suffix nor the entry point has to be given. */
  load_file(db, file("library", ""), NULL);
  load(db, "libNamed-2", NULL);
  run(db, "SELECT named(), twice(1)");
  assert(!sqlite3_close(db));
}

/* A file system stays when the connection that loaded it closes. */
static void test_files(void) {
  sqlite3 *db = database();
  char path[512];
  snprintf(path, sizeof path, "%s/counted.db", getenv("SQLITE_TEST_DIR"));
  assert(sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
                         "counted") != SQLITE_OK);
  sqlite3_close(db);
  db = database();
  assert(!sqlite3_enable_load_extension(db, 1));
  load(db, "library", "files_init");
  assert(!sqlite3_close(db));
  assert(sqlite3_vfs_find("counted"));
  assert(!sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
                          "counted"));
  run(db, "CREATE TABLE t(x)");
  run(db, "INSERT INTO t VALUES(41),(1)");
  run(db, "SELECT sum(x) FROM t");
  assert(!sqlite3_enable_load_extension(db, 1));
  load(db, "library", "files_init");
  run(db, "SELECT files_opened() > 0");
  assert(!sqlite3_close(db));
}

int main(void) {
  assert(getenv("SQLITE_TEST_EXTENSIONS") && getenv("SQLITE_TEST_DIR"));
  test_switches();
  test_functions();
  test_table();
  test_failures();
  test_files();
  puts("PASS native SQLite extensions");
  return 0;
}
