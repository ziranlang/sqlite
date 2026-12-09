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
  int saved_changes;
  unsigned handle;
} SqliteDatabase;

/* Opens the connection for DATABASE->name. A host that loads its image
   asynchronously leaves the state at SQLITE_DATABASE_LOADING. */
void sqlite_host_open(SqliteDatabase *database);

/* Persists committed changes when the host keeps the database in memory. */
void sqlite_host_commit(SqliteDatabase *database);

/* Releases host state before the connection closes. */
void sqlite_host_close(SqliteDatabase *database);

void sqlite_database_fail(SqliteDatabase *database, const char *message);

#endif
