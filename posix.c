#include "database.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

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

void sqlite_host_close(SqliteDatabase *database) {
  (void)database;
}
