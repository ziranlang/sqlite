#ifndef ZIRAN_SQLITE_DATABASE_H
#define ZIRAN_SQLITE_DATABASE_H

#include <sqlite3.h>

enum {
  SQLITE_DATABASE_LOADING,
  SQLITE_DATABASE_READY,
  SQLITE_DATABASE_FAILED,
  SQLITE_DATABASE_CLOSED
};

typedef struct {
  sqlite3 *connection;
  char *name;
  int state;
  char error[256];
  int functions_ready;
  int load_extensions;
  int saved_changes;
  unsigned handle;
  int imported_descriptor;
  int open_errno; /* File checks can fail before SQLite creates a handle. */
} SqliteDatabase;

/* Opens the connection for DATABASE->name. A host that loads its image
   asynchronously leaves the state at SQLITE_DATABASE_LOADING. */
void sqlite_host_open(SqliteDatabase *database);
void sqlite_host_open_at(SqliteDatabase *database, const char *root, const char *name,
                         int read_only, int create, int busy_timeout_ms);

/* Opens an existing regular file without changing it or creating sidecars. */
void sqlite_host_open_readonly(SqliteDatabase *database, const char *root,
                               const char *name);

/* Persists committed changes when the host keeps the database in memory. */
void sqlite_host_commit(SqliteDatabase *database);

/* Releases host state before the connection closes. */
void sqlite_host_close(SqliteDatabase *database);

void sqlite_database_fail(SqliteDatabase *database, const char *message);

#endif
