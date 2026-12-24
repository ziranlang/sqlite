#ifndef ZIRAN_SQLITE_JOURNAL_H
#define ZIRAN_SQLITE_JOURNAL_H

/* Linux/Android, POSIX.1-2008. The caller holds the namespace lock and
 * keeps the private directory stable through replay and projection. */
#include <errno.h>
#include <sqlite3.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* Check components and SQLite sidecars without opening another descriptor
 * for the database (closing it would release POSIX record locks). */
static inline int zx_journal_check_path(const char *path) {
  char file[4096];
  struct stat st;
  const char *suffixes[] = {"", "-journal", "-wal", "-shm"};
  if (!path || !*path || !strncmp(path, "file:", 5) || !strcmp(path, ":memory:")) {
    return -1;
  }
  size_t n = strlen(path);
  if (n > sizeof file - sizeof "-journal" || path[n - 1] == '/') {
    return -1;
  }
  memcpy(file, path, n + 1);
  for (size_t i = 1; i < n; i++) {
    if (file[i] != '/') {
      continue;
    }
    file[i] = 0;
    if (lstat(file, &st)) {
      return errno == ENOENT ? 0 : -1;
    }
    if (!S_ISDIR(st.st_mode)) {
      return -1;
    }
    file[i] = '/';
  }
  int exists = 0;
  for (size_t i = 0; i < 4; i++) {
    strcpy(file + n, suffixes[i]);
    if (lstat(file, &st)) {
      if (errno != ENOENT) {
        return -1;
      }
    } else {
      if (!S_ISREG(st.st_mode) || st.st_nlink != 1 || (i && !exists)) {
        return -1;
      }
      exists = 1;
    }
  }
  return exists;
}

static inline int zx_journal_stop(void *budget) {
  return --*(int *)budget <= 0;
}

/* A dedicated database has exactly one schema object. An empty schema is
 * possible after rollback of the first stage. Reject unexpected schemas
 * before executing any DML, including triggers or views. */
static inline int zx_journal_schema(sqlite3 *db, int create) {
  const char *ddl = "CREATE TABLE pending(name TEXT PRIMARY KEY,version TEXT "
                    "NOT NULL,payload BLOB NOT NULL) WITHOUT ROWID";
  sqlite3_stmt *s = NULL;
  if (sqlite3_prepare_v2(db, "SELECT sql FROM sqlite_master LIMIT 2", -1, &s, NULL) !=
      SQLITE_OK) {
    return -1;
  }
  int rc = sqlite3_step(s), result = -1;
  if (rc == SQLITE_ROW) {
    const unsigned char *sql = sqlite3_column_text(s, 0);
    if (sql && (size_t)sqlite3_column_bytes(s, 0) == strlen(ddl) &&
        !memcmp(sql, ddl, strlen(ddl)) && sqlite3_step(s) == SQLITE_DONE) {
      result = 1;
    }
  }
  if (sqlite3_finalize(s) != SQLITE_OK) {
    return -1;
  }
  if (rc != SQLITE_DONE) {
    return result;
  }
  if (!create) {
    return 0;
  }
  return sqlite3_exec(db, ddl, NULL, NULL, NULL) == SQLITE_OK ? 1 : -1;
}

static inline int zx_journal_open(const char *path, int create, int write, int *budget,
                                  sqlite3 **out) {
  int exists = zx_journal_check_path(path);
  if (exists < 0 || (!exists && !create)) {
    return exists;
  }
  sqlite3 *db = NULL;
  int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_PRIVATECACHE | SQLITE_OPEN_NOFOLLOW;
  if (create) {
    flags |= SQLITE_OPEN_CREATE;
  }
  int rc = sqlite3_open_v2(path, &db, flags, NULL);
  int result = -1;
  if (rc == SQLITE_OK) {
    sqlite3_limit(db, SQLITE_LIMIT_LENGTH, 17 * 1024 * 1024);
    sqlite3_limit(db, SQLITE_LIMIT_SQL_LENGTH, 4096);
    *budget = 1000;
    sqlite3_progress_handler(db, 1000, zx_journal_stop, budget);
    if (!write || sqlite3_exec(db, "PRAGMA synchronous=FULL; BEGIN IMMEDIATE", NULL,
                               NULL, NULL) == SQLITE_OK) {
      result = zx_journal_schema(db, create);
    }
  }
  if (result == 1) {
    *out = db;
  } else {
    sqlite3_close(db);
  }
  return result;
}

static inline int zx_journal_write(const char *path, const char *name,
                                   const char *version, const char *text,
                                   size_t length) {
  sqlite3 *db = NULL;
  sqlite3_stmt *s = NULL;
  int budget;
  if (!name || !*name || strlen(name) > 65536) {
    return 0;
  }
  int rc = zx_journal_open(path, version != NULL, 1, &budget, &db);
  if (rc != 1) {
    return rc == 0 && !version;
  }
  const char *sql =
      version ? "INSERT INTO pending VALUES(?,?,?) ON CONFLICT(name) DO UPDATE "
                "SET version=excluded.version,payload=excluded.payload"
              : "DELETE FROM pending WHERE name=?";
  int ok =
      sqlite3_prepare_v2(db, sql, -1, &s, NULL) == SQLITE_OK &&
      sqlite3_bind_text(s, 1, name, -1, SQLITE_STATIC) == SQLITE_OK &&
      (!version || (sqlite3_bind_text(s, 2, version, -1, SQLITE_STATIC) == SQLITE_OK &&
                    sqlite3_bind_blob(s, 3, text ? text : "", (int)length,
                                      SQLITE_STATIC) == SQLITE_OK)) &&
      sqlite3_step(s) == SQLITE_DONE;
  if (sqlite3_finalize(s) != SQLITE_OK) {
    ok = 0;
  }
  if (ok) {
    ok = sqlite3_exec(db, "COMMIT", NULL, NULL, NULL) == SQLITE_OK;
  }
  sqlite3_close(db); /* Rolls back any unfinished transaction. */
  return ok;
}

static inline int zx_journal_stage(const char *database_path, const char *name,
                                   const char *source_version, const char *text,
                                   size_t length) {
  if (!source_version || !*source_version || strlen(source_version) > 65536 ||
      (!text && length) || length > 16 * 1024 * 1024) {
    return 0;
  }
  return zx_journal_write(database_path, name, source_version, text, length);
}

static inline int zx_journal_clear(const char *database_path, const char *name) {
  return zx_journal_write(database_path, name, NULL, NULL, 0);
}

static inline int zx_journal_pending(const char *database_path, const char *name,
                                     char **version, char **text, size_t *length) {
  sqlite3 *db = NULL;
  sqlite3_stmt *s = NULL;
  int budget;
  if (!version || !text || version == text || !length) {
    return -1;
  }
  *version = *text = NULL;
  *length = 0;
  if (!name || !*name || strlen(name) > 65536) {
    return -1;
  }
  int rc = zx_journal_open(database_path, 0, 0, &budget, &db);
  if (rc != 1) {
    return rc;
  }
  int result = -1;
  char *v = NULL, *t = NULL;
  size_t n = 0;
  if (sqlite3_prepare_v2(db, "SELECT version,payload FROM pending WHERE name=?", -1, &s,
                         NULL) != SQLITE_OK ||
      sqlite3_bind_text(s, 1, name, -1, SQLITE_STATIC) != SQLITE_OK) {
    goto done;
  }
  rc = sqlite3_step(s);
  if (rc == SQLITE_DONE) {
    result = 0;
  }
  if (rc != SQLITE_ROW || sqlite3_column_type(s, 0) != SQLITE_TEXT ||
      sqlite3_column_type(s, 1) != SQLITE_BLOB) {
    goto done;
  }
  const unsigned char *token = sqlite3_column_text(s, 0);
  size_t m = (size_t)sqlite3_column_bytes(s, 0);
  const void *bytes = sqlite3_column_blob(s, 1);
  n = (size_t)sqlite3_column_bytes(s, 1);
  if (!token || !m || m > 65536 || memchr(token, 0, m) || n > 16 * 1024 * 1024 ||
      (!bytes && (n || sqlite3_errcode(db) == SQLITE_NOMEM))) {
    goto done;
  }
  v = malloc(m + 1);
  t = malloc(n + 1);
  if (!v || !t) {
    goto done;
  }
  memcpy(v, token, m + 1);
  if (n) {
    memcpy(t, bytes, n);
  }
  t[n] = 0;
  if (sqlite3_step(s) == SQLITE_DONE) {
    result = 1;
  }
done:
  if (sqlite3_finalize(s) != SQLITE_OK) {
    result = -1;
  }
  sqlite3_close(db);
  if (result == 1) {
    *version = v;
    *text = t;
    *length = n;
  } else {
    free(v);
    free(t);
  }
  return result;
}
#endif
