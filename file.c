#include "database.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

/* The caller owns this directory and keeps its contents stable while opening.
   Do not open/close an existing database fd here: POSIX close would release
   other connections' process-wide SQLite locks on that inode. */
void sqlite_host_open_at(SqliteDatabase *database, const char *root, const char *name,
                         int read_only, int create, int busy_timeout_ms) {
  database->open_errno = 0;
  int directory = open(root, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  if (directory < 0) {
    database->open_errno = errno;
    sqlite_database_fail(database, "cannot open database directory");
    return;
  }
  struct stat info;
  int status = fstatat(directory, name, &info, AT_SYMLINK_NOFOLLOW);
  if ((status == 0 && !S_ISREG(info.st_mode)) ||
      (status != 0 && (errno != ENOENT || !create))) {
    database->open_errno = status != 0 ? errno : S_ISDIR(info.st_mode) ? EISDIR : 0;
    close(directory);
    sqlite_database_fail(
        database, "database must be an existing regular file unless create is true");
    return;
  }
  /* SQLITE_OPEN_NOFOLLOW refuses links anywhere in the path. Parents may be links, as
     Android's /data/user/0 is, so open the directory by its real path. */
  char real[PATH_MAX], path[PATH_MAX + 256];
  if (!realpath(root, real)) {
    database->open_errno = errno;
    close(directory);
    sqlite_database_fail(database, "cannot resolve database directory");
    return;
  }
  int size = snprintf(path, sizeof path, "%s/%s", real, name);
  if (size < 0 || (size_t)size >= sizeof path) {
    database->open_errno = ENAMETOOLONG;
    close(directory);
    sqlite_database_fail(database, "database path is too long");
    return;
  }
  /* A new database is private whatever the umask is, and SQLite copies its mode to the
     journal files. No connection can hold a lock on an inode created just now. */
  if (status != 0) {
    int made = openat(directory, name,
                      O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (made >= 0) {
      close(made);
    } else if (errno != EEXIST) {
      database->open_errno = errno;
      close(directory);
      sqlite_database_fail(database, "cannot create database file");
      return;
    }
  }
  int flags = (read_only ? SQLITE_OPEN_READONLY : SQLITE_OPEN_READWRITE) |
              (create ? SQLITE_OPEN_CREATE : 0) | SQLITE_OPEN_NOMUTEX |
              SQLITE_OPEN_NOFOLLOW;
  int opened = sqlite3_open_v2(path, &database->connection, flags, NULL);
  close(directory);
  if (opened == SQLITE_OK && !read_only &&
      sqlite3_db_readonly(database->connection, "main") != 0) {
    sqlite_database_fail(database, "database is not writable");
    return;
  }
  if (opened != SQLITE_OK ||
      sqlite3_busy_timeout(database->connection, busy_timeout_ms) != SQLITE_OK) {
    sqlite_database_fail(database, database->connection
                                       ? sqlite3_errmsg(database->connection)
                                       : "cannot open database");
    return;
  }
  database->state = SQLITE_DATABASE_READY;
}
