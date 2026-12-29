#ifndef ZIRAN_SQLITE_STATEMENT_H
#define ZIRAN_SQLITE_STATEMENT_H
#include <ziran_value.h>
#include <string.h>
#include <stdint.h>
#include "statement_ops.h"
#define SQLITE_ABORT 4
#define SQLITE_BUSY 5
#define SQLITE_NOMEM 7
#define SQLITE_READONLY 8
#define SQLITE_IOERR 10
#define SQLITE_IOERR_WRITE (SQLITE_IOERR | (3 << 8))
#define SQLITE_CANTOPEN 14
#define SQLITE_TOOBIG 18
#define SQLITE_CONSTRAINT 19
#define SQLITE_MISMATCH 20
#define SQLITE_MISUSE 21
#define SQLITE_AUTH 23
#define SQLITE_RANGE 25
#define SQLITE_ROW 100
#define SQLITE_DONE 101
#define SQLITE_OPEN_READONLY 1
#define SQLITE_OPEN_READWRITE 2
#define SQLITE_OPEN_CREATE 4
#define SQLITE_LIMIT_LENGTH 0
#define SQLITE_INTEGER 1
#define SQLITE_FLOAT 2
#define SQLITE_TEXT 3
#define SQLITE_BLOB 4
#define SQLITE_NULL 5
#define SQLITE_STATIC ((sqlite3_destructor_type)0)

static inline void zsql_transient(void *unused) {
  (void)unused;
}

#define SQLITE_TRANSIENT zsql_transient
typedef void (*sqlite3_destructor_type)(void *);
typedef long long sqlite3_int64;

typedef struct sqlite3 {
  zx_value handle;
  char *message;
  int error;
} sqlite3;

typedef struct sqlite3_stmt {
  zx_value handle;
  int count;
  char **columns;
} sqlite3_stmt;

static inline zx_value zsql_call(int op, zx_value h, int i, zx_value data) {
  zx_value args[4] = {zxv_number(op), h, zxv_number(i), data};
  return zxv_call(zxv_native("sqlite.statement"), zxv_array_from(args, 4));
}

static inline int zsql_status(int op, zx_value h, int i) {
  return (int)zxv_as_number(zsql_call(op, h, i, zxv_null()));
}

static inline zx_value zsql_item(zx_value result, int i) {
  return zxv_get(result, zxv_number(i));
}

static inline zx_value zsql_send(int op, zx_value h, int i, const void *p, int n) {
  size_t len = n < 0 ? strlen(p) : (size_t)n;
  if (len > 2147483647) {
    return zxv_number(SQLITE_TOOBIG);
  }
  return zsql_call(op, h, i, zxv_bytes_from(p, len));
}

static inline int sqlite3_open_v2(const char *path, sqlite3 **out, int flags,
                                  const char *vfs) {
  if (!out) {
    return SQLITE_MISUSE;
  }
  *out = NULL;
  if (!path || vfs) {
    return SQLITE_CANTOPEN;
  }
  sqlite3 *db = calloc(1, sizeof(sqlite3));
  if (!db) {
    return SQLITE_NOMEM;
  }
  *out = db;
  db->handle = zsql_send(ZSQL_OPEN, zxv_null(), flags, path, -1);
  if (zxv_is_number(db->handle)) {
    db->error = (int)zxv_as_number(db->handle);
  }
  return db->error;
}

static inline int sqlite3_open(const char *path, sqlite3 **out) {
  return sqlite3_open_v2(path, out, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL);
}

static inline int sqlite3_close(sqlite3 *db) {
  if (!db) {
    return SQLITE_OK;
  }
  int rc = db->error ? SQLITE_OK : zsql_status(ZSQL_CLOSE, db->handle, 0);
  if (!rc) {
    free(db->message);
    free(db);
  }
  return rc;
}

static inline int sqlite3_sleep(int ms) {
  return zsql_status(ZSQL_SLEEP, zxv_null(), ms);
}

static inline int sqlite3_busy_timeout(sqlite3 *db, int ms) {
  return zsql_status(ZSQL_TIMEOUT, db->handle, ms);
}

static inline int sqlite3_limit(sqlite3 *db, int id, int limit) {
  return (int)zxv_as_number(zsql_call(ZSQL_LIMIT, db->handle, id, zxv_number(limit)));
}

static inline int sqlite3_errcode(sqlite3 *db) {
  return !db         ? SQLITE_NOMEM
         : db->error ? db->error
                     : zsql_status(ZSQL_ERROR, db->handle, 0);
}

static inline const char *sqlite3_errstr(int rc) {
  static char *messages[256];
  int k = rc & 255;
  if (!messages[k]) {
    messages[k] = zxv_utf8(zsql_call(ZSQL_ERRSTR, zxv_null(), k, zxv_null()));
  }
  return messages[k];
}

static inline const char *sqlite3_errmsg(sqlite3 *db) {
  if (!db || db->error) {
    return sqlite3_errstr(sqlite3_errcode(db));
  }
  free(db->message);
  db->message = zxv_utf8(zsql_call(ZSQL_MESSAGE, db->handle, 0, zxv_null()));
  return db->message;
}

static inline int sqlite3_prepare_v2(sqlite3 *db, const char *sql, int n,
                                     sqlite3_stmt **out, const char **tail) {
  if (!out) {
    return SQLITE_MISUSE;
  }
  *out = NULL;
  if (!db || !sql || db->error) {
    return SQLITE_MISUSE;
  }
  zx_value reply = zsql_send(ZSQL_PREPARE, db->handle, 0, sql, n);
  if (zxv_is_number(reply)) {
    return (int)zxv_as_number(reply);
  }
  if (tail) {
    *tail = sql + (int)zxv_as_number(zsql_item(reply, 2));
  }
  int rc = (int)zxv_as_number(zsql_item(reply, 0));
  zx_value handle = zsql_item(reply, 1);
  if (rc || !zxv_truth(handle)) {
    return rc;
  }
  sqlite3_stmt *s = calloc(1, sizeof(sqlite3_stmt));
  if (!s) {
    zsql_status(ZSQL_FINALIZE, handle, 0);
    return SQLITE_NOMEM;
  }
  s->handle = handle;
  *out = s;
  return SQLITE_OK;
}

static inline void zsql_clear_row(sqlite3_stmt *s) {
  for (int i = 0; i < s->count; i++) {
    free(s->columns[i]);
  }
  free(s->columns);
  s->columns = NULL;
  s->count = 0;
}

static inline int sqlite3_finalize(sqlite3_stmt *s) {
  if (!s) {
    return SQLITE_OK;
  }
  zsql_clear_row(s);
  int rc = zsql_status(ZSQL_FINALIZE, s->handle, 0);
  free(s);
  return rc;
}

static inline int sqlite3_step(sqlite3_stmt *s) {
  zsql_clear_row(s);
  return zsql_status(ZSQL_STEP, s->handle, 0);
}

static inline int sqlite3_reset(sqlite3_stmt *s) {
  zsql_clear_row(s);
  return zsql_status(ZSQL_RESET, s->handle, 0);
}

static inline int sqlite3_clear_bindings(sqlite3_stmt *s) {
  return zsql_status(ZSQL_CLEAR, s->handle, 0);
}

static inline int sqlite3_bind_parameter_index(sqlite3_stmt *s, const char *name) {
  return (int)zxv_as_number(zsql_send(ZSQL_INDEX, s->handle, 0, name, -1));
}

static inline int sqlite3_bind_null(sqlite3_stmt *s, int i) {
  return zsql_status(ZSQL_NULL, s->handle, i);
}

static inline int sqlite3_bind_int64(sqlite3_stmt *s, int i, sqlite3_int64 x) {
  unsigned char bytes[8];
  uint64_t bits = (uint64_t)x;
  for (int j = 0; j < 8; j++) {
    bytes[j] = (unsigned char)(bits & 255);
    bits >>= 8;
  }
  return (int)zxv_as_number(zsql_send(ZSQL_INT64, s->handle, i, bytes, 8));
}

static inline int sqlite3_bind_int(sqlite3_stmt *s, int i, int x) {
  return sqlite3_bind_int64(s, i, x);
}

static inline int sqlite3_bind_double(sqlite3_stmt *s, int i, double x) {
  return (int)zxv_as_number(zsql_call(ZSQL_DOUBLE, s->handle, i, zxv_number(x)));
}

static inline int zsql_bind(int op, sqlite3_stmt *s, int i, const void *p, int n,
                            sqlite3_destructor_type destroy) {
  if (!p) {
    return sqlite3_bind_null(s, i);
  }
  int rc = (int)zxv_as_number(zsql_send(op, s->handle, i, p, n));
  if (destroy && destroy != SQLITE_TRANSIENT) {
    destroy((void *)p);
  }
  return rc;
}

static inline int sqlite3_bind_text(sqlite3_stmt *s, int i, const char *p, int n,
                                    sqlite3_destructor_type destroy) {
  return zsql_bind(ZSQL_TEXT, s, i, p, n, destroy);
}

static inline int sqlite3_bind_blob(sqlite3_stmt *s, int i, const void *p, int n,
                                    sqlite3_destructor_type destroy) {
  return n < 0 ? SQLITE_MISUSE : zsql_bind(ZSQL_BLOB, s, i, p, n, destroy);
}

static inline int sqlite3_column_count(sqlite3_stmt *s) {
  return zsql_status(ZSQL_COUNT, s->handle, 0);
}

static inline int sqlite3_column_type(sqlite3_stmt *s, int i) {
  return zsql_status(ZSQL_TYPE, s->handle, i);
}

static inline int sqlite3_column_bytes(sqlite3_stmt *s, int i) {
  return zsql_status(ZSQL_BYTES, s->handle, i);
}

static inline int sqlite3_column_int(sqlite3_stmt *s, int i) {
  return zsql_status(ZSQL_GET_INT, s->handle, i);
}

static inline double sqlite3_column_double(sqlite3_stmt *s, int i) {
  return zxv_as_number(zsql_call(ZSQL_GET_DOUBLE, s->handle, i, zxv_null()));
}

static inline sqlite3_int64 sqlite3_column_int64(sqlite3_stmt *s, int i) {
  zx_value bytes = zsql_call(ZSQL_GET_INT64, s->handle, i, zxv_null());
  uint64_t bits = 0;
  for (int j = 7; j >= 0; j--) {
    bits = (bits << 8) | (unsigned int)zxv_as_number(zsql_item(bytes, j));
  }
  return (sqlite3_int64)bits;
}

static inline char *zsql_column(sqlite3_stmt *s, int i, int op) {
  if (!s->columns) {
    int n = sqlite3_column_count(s);
    if (n <= 0) {
      return NULL;
    }
    s->columns = calloc(n * 3, sizeof(char *));
    if (!s->columns) {
      return NULL;
    }
    s->count = n * 3;
  }
  if (i < 0 || i >= s->count / 3) {
    return NULL;
  }
  int slot = 3 * i + (op == ZSQL_NAME ? 2 : op == ZSQL_GET_TEXT ? 1 : 0);
  if (s->columns[slot]) {
    return s->columns[slot];
  }
  zx_value data = zsql_call(op, s->handle, i, zxv_null());
  if (!zxv_truth(data)) {
    return NULL;
  }
  if (op == ZSQL_NAME) {
    return s->columns[slot] = zxv_utf8(data);
  }
  int n = (int)zxv_length(data);
  char *p = malloc(n + 1);
  if (!p) {
    return NULL;
  }
  for (int j = 0; j < n; j++) {
    p[j] = (char)zxv_as_number(zsql_item(data, j));
  }
  p[n] = 0;
  s->columns[slot] = p;
  return p;
}

static inline const unsigned char *sqlite3_column_text(sqlite3_stmt *s, int i) {
  return (const unsigned char *)zsql_column(s, i, ZSQL_GET_TEXT);
}

static inline const void *sqlite3_column_blob(sqlite3_stmt *s, int i) {
  return zsql_column(s, i, ZSQL_GET_BLOB);
}

static inline const char *sqlite3_column_name(sqlite3_stmt *s, int i) {
  return zsql_column(s, i, ZSQL_NAME);
}

static inline int sqlite3_exec(sqlite3 *db, const char *sql,
                               int (*callback)(void *, int, char **, char **),
                               void *ctx, char **error) {
  int rc = SQLITE_OK;
  if (error) {
    *error = NULL;
  }
  while (sql && *sql) {
    sqlite3_stmt *s = NULL;
    const char *tail = NULL;
    rc = sqlite3_prepare_v2(db, sql, -1, &s, &tail);
    if (rc || !s) {
      break;
    }
    sql = tail;
    while ((rc = sqlite3_step(s)) == SQLITE_ROW) {
      if (callback) {
        int n = sqlite3_column_count(s);
        char **row = calloc(2 * n, sizeof(char *));
        if (!row) {
          rc = SQLITE_NOMEM;
          break;
        }
        for (int i = 0; i < n; i++) {
          row[i] = (char *)sqlite3_column_text(s, i);
          row[n + i] = (char *)sqlite3_column_name(s, i);
        }
        int stop = callback(ctx, n, row, row + n);
        free(row);
        if (stop) {
          rc = SQLITE_ABORT;
          break;
        }
      }
    }
    int end = sqlite3_finalize(s);
    if (rc == SQLITE_DONE) {
      rc = end;
    }
    if (rc) {
      break;
    }
  }
  if (rc && error) {
    const char *msg =
        rc == sqlite3_errcode(db) ? sqlite3_errmsg(db) : sqlite3_errstr(rc);
    *error = malloc(strlen(msg) + 1);
    if (*error) {
      strcpy(*error, msg);
    }
  }
  return rc;
}
#endif
