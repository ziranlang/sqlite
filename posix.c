#include "database.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int make_directories(char *path) {
  for (char *cursor = path + 1; *cursor; cursor++) {
    if (*cursor != '/') {
      continue;
    }
    *cursor = '\0';
    int made = mkdir(path, 0700) == 0 || errno == EEXIST;
    *cursor = '/';
    if (!made) {
      return 0;
    }
  }
  return mkdir(path, 0700) == 0 || errno == EEXIST;
}

static int database_directory(char *buffer, size_t size) {
  const char *data = getenv("XDG_DATA_HOME");
  const char *home = getenv("HOME");
  int written;
  if (data && data[0] == '/') {
    written = snprintf(buffer, size, "%s/ziran/sqlite", data);
  } else if (home && home[0] == '/') {
    written = snprintf(buffer, size, "%s/.local/share/ziran/sqlite", home);
  } else {
    return 0;
  }
  if (written < 0 || (size_t)written >= size) {
    return 0;
  }
  return make_directories(buffer);
}

void sqlite_host_open(SqliteDatabase *database) {
  char directory[4096];
  char path[4352];
  if (!database_directory(directory, sizeof directory)) {
    sqlite_database_fail(database, "no writable data directory");
    return;
  }
  snprintf(path, sizeof path, "%s/%s.db", directory, database->name);
  int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX;
  if (sqlite3_open_v2(path, &database->connection, flags, NULL) != SQLITE_OK) {
    sqlite_database_fail(database, database->connection
                                       ? sqlite3_errmsg(database->connection)
                                       : "cannot open database");
    return;
  }
  database->state = SQLITE_DATABASE_READY;
}

void sqlite_host_commit(SqliteDatabase *database) {
  (void)database;
}

void sqlite_host_open_readonly(SqliteDatabase *database, const char *root,
                               const char *name) {
  int directory = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
  if (directory < 0) {
    sqlite_database_fail(database, "cannot open import directory");
    return;
  }
  int descriptor =
      openat(directory, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
  close(directory);
  struct stat information;
  if (descriptor < 0 || fstat(descriptor, &information) != 0 ||
      !S_ISREG(information.st_mode)) {
    if (descriptor >= 0) {
      close(descriptor);
    }
    sqlite_database_fail(database, "import must be an existing regular file");
    return;
  }

  /* Keep the selected inode alive until the connection closes. The import
     directory is owned by the caller and the snapshot remains immutable. */
  database->imported_descriptor = descriptor + 1;
  char uri[96];
  snprintf(uri, sizeof uri, "file:/proc/self/fd/%d?immutable=1", descriptor);
  int flags = SQLITE_OPEN_READONLY | SQLITE_OPEN_URI | SQLITE_OPEN_NOMUTEX;
  if (sqlite3_open_v2(uri, &database->connection, flags, NULL) != SQLITE_OK ||
      sqlite3_db_readonly(database->connection, "main") != 1) {
    sqlite_database_fail(database, database->connection
                                       ? sqlite3_errmsg(database->connection)
                                       : "cannot open imported database");
    return;
  }
  database->state = SQLITE_DATABASE_READY;
}

void sqlite_host_close(SqliteDatabase *database) {
  if (database->imported_descriptor > 0) {
    close(database->imported_descriptor - 1);
    database->imported_descriptor = 0;
  }
}
