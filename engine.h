#ifndef ZIRAN_SQLITE_ENGINE_H
#define ZIRAN_SQLITE_ENGINE_H

/* The parts of the client whose callbacks and records cross the provider as slots.
 * Included by ziran_sqlite.h, after the statement client. */
#include <malloc.h>
#include <stdarg.h>
#include "../sql/call.h"
#include "engine_ops.h"

#define SQLITE_INTERNAL 2
#define SQLITE_PERM 3
#define SQLITE_CORRUPT 11
#define SQLITE_NOTFOUND 12
#define SQLITE_PROTOCOL 15
#define SQLITE_EMPTY 16
#define SQLITE_SCHEMA 17
#define SQLITE_NOLFS 22
#define SQLITE_FORMAT 24
#define SQLITE_NOTICE 27
#define SQLITE_WARNING 28
#define SQLITE_IOERR_READ (SQLITE_IOERR | (1 << 8))
#define SQLITE_IOERR_SHORT_READ (SQLITE_IOERR | (2 << 8))
#define SQLITE_IOERR_FSYNC (SQLITE_IOERR | (4 << 8))
#define SQLITE_IOERR_TRUNCATE (SQLITE_IOERR | (6 << 8))
#define SQLITE_IOERR_FSTAT (SQLITE_IOERR | (7 << 8))
#define SQLITE_IOERR_DELETE (SQLITE_IOERR | (10 << 8))
#define SQLITE_IOERR_NOMEM (SQLITE_IOERR | (12 << 8))
#define SQLITE_IOERR_DELETE_NOENT (SQLITE_IOERR | (23 << 8))
#define SQLITE_LOCKED_SHAREDCACHE (SQLITE_LOCKED | (1 << 8))
#define SQLITE_BUSY_SNAPSHOT (SQLITE_BUSY | (2 << 8))
#define SQLITE_CONSTRAINT_VTAB (SQLITE_CONSTRAINT | (9 << 8))
#define SQLITE_ERROR_SNAPSHOT (SQLITE_ERROR | (3 << 8))
#define SQLITE_OK_LOAD_PERMANENTLY (SQLITE_OK | (1 << 8))

#define SQLITE_OPEN_DELETEONCLOSE 0x00000008
#define SQLITE_OPEN_EXCLUSIVE 0x00000010
#define SQLITE_OPEN_URI 0x00000040
#define SQLITE_OPEN_MEMORY 0x00000080
#define SQLITE_OPEN_MAIN_DB 0x00000100
#define SQLITE_OPEN_TEMP_DB 0x00000200
#define SQLITE_OPEN_TRANSIENT_DB 0x00000400
#define SQLITE_OPEN_MAIN_JOURNAL 0x00000800
#define SQLITE_OPEN_TEMP_JOURNAL 0x00001000
#define SQLITE_OPEN_SUBJOURNAL 0x00002000
#define SQLITE_OPEN_SUPER_JOURNAL 0x00004000
#define SQLITE_OPEN_NOMUTEX 0x00008000
#define SQLITE_OPEN_FULLMUTEX 0x00010000
#define SQLITE_OPEN_SHAREDCACHE 0x00020000
#define SQLITE_OPEN_PRIVATECACHE 0x00040000
#define SQLITE_OPEN_WAL 0x00080000
#define SQLITE_OPEN_NOFOLLOW 0x01000000
#define SQLITE_OPEN_EXRESCODE 0x02000000

#define SQLITE_CONFIG_SINGLETHREAD 1
#define SQLITE_CONFIG_MULTITHREAD 2
#define SQLITE_CONFIG_SERIALIZED 3
#define SQLITE_CONFIG_MALLOC 4
#define SQLITE_CONFIG_GETMALLOC 5
#define SQLITE_CONFIG_PAGECACHE 7
#define SQLITE_CONFIG_HEAP 8
#define SQLITE_CONFIG_MEMSTATUS 9
#define SQLITE_CONFIG_MUTEX 10
#define SQLITE_CONFIG_GETMUTEX 11
#define SQLITE_CONFIG_LOOKASIDE 13
#define SQLITE_CONFIG_LOG 16
#define SQLITE_CONFIG_URI 17
#define SQLITE_CONFIG_PCACHE2 18
#define SQLITE_CONFIG_GETPCACHE2 19
#define SQLITE_CONFIG_COVERING_INDEX_SCAN 20
#define SQLITE_CONFIG_SQLLOG 21
#define SQLITE_CONFIG_MMAP_SIZE 22
#define SQLITE_CONFIG_PCACHE_HDRSZ 24
#define SQLITE_CONFIG_PMASZ 25
#define SQLITE_CONFIG_STMTJRNL_SPILL 26
#define SQLITE_CONFIG_SMALL_MALLOC 27
#define SQLITE_CONFIG_SORTERREF_SIZE 28
#define SQLITE_CONFIG_MEMDB_MAXSIZE 29

#define SQLITE_FCNTL_LOCKSTATE 1
#define SQLITE_FCNTL_LAST_ERRNO 4
#define SQLITE_FCNTL_SIZE_HINT 5
#define SQLITE_FCNTL_CHUNK_SIZE 6
#define SQLITE_FCNTL_FILE_POINTER 7
#define SQLITE_FCNTL_SYNC_OMITTED 8
#define SQLITE_FCNTL_PERSIST_WAL 10
#define SQLITE_FCNTL_OVERWRITE 11
#define SQLITE_FCNTL_VFSNAME 12
#define SQLITE_FCNTL_POWERSAFE_OVERWRITE 13
#define SQLITE_FCNTL_PRAGMA 14
#define SQLITE_FCNTL_BUSYHANDLER 15
#define SQLITE_FCNTL_TEMPFILENAME 16
#define SQLITE_FCNTL_MMAP_SIZE 18
#define SQLITE_FCNTL_TRACE 19
#define SQLITE_FCNTL_HAS_MOVED 20
#define SQLITE_FCNTL_SYNC 21
#define SQLITE_FCNTL_COMMIT_PHASETWO 22
#define SQLITE_FCNTL_VFS_POINTER 27
#define SQLITE_FCNTL_JOURNAL_POINTER 28
#define SQLITE_FCNTL_PDB 30
#define SQLITE_FCNTL_LOCK_TIMEOUT 34
#define SQLITE_FCNTL_DATA_VERSION 35
#define SQLITE_FCNTL_SIZE_LIMIT 36
#define SQLITE_FCNTL_CKPT_DONE 37
#define SQLITE_FCNTL_RESERVE_BYTES 38
#define SQLITE_FCNTL_CKPT_START 39
#define SQLITE_FCNTL_EXTERNAL_READER 40
#define SQLITE_FCNTL_RESET_CACHE 42

#define SQLITE_MUTEX_FAST 0
#define SQLITE_MUTEX_RECURSIVE 1
#define SQLITE_MUTEX_STATIC_MAIN 2
#define SQLITE_MUTEX_STATIC_APP1 8
#define SQLITE_MUTEX_STATIC_APP2 9
#define SQLITE_MUTEX_STATIC_APP3 10

#define SQLITE_SETLK_BLOCK_ON_CONNECT 1

#define SQLITE_TESTCTRL_PRNG_SAVE 5
#define SQLITE_TESTCTRL_PRNG_RESTORE 6
#define SQLITE_TESTCTRL_ASSERT 12
#define SQLITE_TESTCTRL_ALWAYS 13
#define SQLITE_TESTCTRL_OPTIMIZATIONS 15
#define SQLITE_TESTCTRL_INTERNAL_FUNCTIONS 17
#define SQLITE_TESTCTRL_BYTEORDER 22
#define SQLITE_TESTCTRL_ISINIT 23
#define SQLITE_TESTCTRL_PRNG_SEED 28

/* AT has ZSQL_SLOTS slots. The first one returns the result. */
static inline int64_t zsql_engine(int op, int64_t *at) {
  return zsql_native(zxv_native("sqlite.engine"), op, at);
}

/* A registration: the ZX function that the provider calls and the C functions that
 * it serves. The provider keeps the address and releases it once. */
typedef struct ZsqlCall {
  zx_value run;
  sqlite3 *db;
  void *app;
  void (*destroy)(void *);
  void (*f[5])(void);
  struct ZsqlCall *next;
  struct ZsqlFunctionSpace *space;
} ZsqlCall;

/* Valid during one callback. The provider refuses its number afterwards. */
typedef struct sqlite3_context {
  int64_t id;
  sqlite3 *db;
  ZsqlCall *call; /* Set while its block takes the result. */
} sqlite3_context;

/* What a SQL function uses again for each of its calls. */
typedef struct ZsqlFunctionSpace {
  ZsqlArguments block;
  sqlite3_context context;
  ZsqlRow result;
  sqlite3_value **values;
  sqlite3_value *cleanup; /* Only arguments that acquired a native handle. */
  int room;
} ZsqlFunctionSpace;

static inline ZsqlCall *zsql_registration(zx_value run, sqlite3 *db, void *app,
                                          void (*destroy)(void *)) {
  ZsqlCall *c = calloc(1, sizeof(ZsqlCall));
  if (c) {
    c->run = run;
    c->db = db;
    c->app = app;
    c->destroy = destroy;
  }
  return c;
}

static inline void zsql_release(ZsqlCall *c) {
  if (c->destroy) {
    c->destroy(c->app);
  }
  if (c->space) {
    zsql_row_free(&c->space->block.row);
    zsql_row_free(&c->space->result);
    free(c->space->values);
    free(c->space);
  }
  free(c);
}

/* A registration that only releases a pointer. */
static void zsql_release_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  zsql_release(ZSQL_POINTER(ZsqlCall *, at[0]));
}

static inline ZsqlCall *zsql_owner(void *app, void (*destroy)(void *)) {
  return destroy && destroy != SQLITE_TRANSIENT
             ? zsql_registration(zxv_callback(zsql_release_run), NULL, app, destroy)
             : NULL;
}

/* ---- opening ---- */

/* The connection that an automatic extension receives. */
static inline sqlite3 **zsql_opening(void) {
  static sqlite3 *db;
  return &db;
}

static inline int zsql_open(const void *path, sqlite3 **out, int flags, const char *vfs,
                            int wide) {
  if (!out) {
    return SQLITE_MISUSE;
  }
  *out = NULL;
  if (!path) {
    return SQLITE_CANTOPEN;
  }
  sqlite3 *db = calloc(1, sizeof(sqlite3));
  if (!db) {
    return SQLITE_NOMEM;
  }
  *out = db;
  sqlite3 *outer = *zsql_opening();
  *zsql_opening() = db;
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(path), flags, ZSQL_ADDRESS(vfs),
                            zsql_db_at(db), wide};
  db->error = (int)zsql_engine(ZSQL_ENGINE_OPEN, at);
  db->system_error = (int)at[4];
  *zsql_opening() = outer;
  return db->error;
}

static inline int sqlite3_open_v2(const char *path, sqlite3 **out, int flags,
                                  const char *vfs) {
  return zsql_open(path, out, flags, vfs, 0);
}

static inline int sqlite3_open16(const void *path, sqlite3 **out) {
  return zsql_open(path, out, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL, 1);
}

static inline int sqlite3_open(const char *path, sqlite3 **out) {
  return sqlite3_open_v2(path, out, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL);
}

/* ---- the whole engine ---- */

static inline int64_t zsql_global(int kind, int64_t value) {
  int64_t at[ZSQL_SLOTS] = {kind, value};
  return zsql_engine(ZSQL_ENGINE_GLOBAL, at);
}

static inline int sqlite3_initialize(void) {
  return (int)zsql_global(ZSQL_GLOBAL_INITIALIZE, 0);
}

/* SQLITE_BUSY while any connection of this process holds engine memory. */
static inline int sqlite3_shutdown(void) {
  return (int)zsql_global(ZSQL_GLOBAL_SHUTDOWN, 0);
}

static inline int sqlite3_os_init(void) {
  return (int)zsql_global(ZSQL_GLOBAL_OS_INIT, 0);
}

static inline int sqlite3_os_end(void) {
  return (int)zsql_global(ZSQL_GLOBAL_OS_END, 0);
}

static inline int sqlite3_enable_shared_cache(int enable) {
  return (int)zsql_global(ZSQL_GLOBAL_SHARED_CACHE, enable);
}

/* These three are deprecated and do nothing in SQLite either. */
static inline int sqlite3_global_recover(void) {
  return SQLITE_OK;
}

static inline void sqlite3_thread_cleanup(void) {
}

static inline int sqlite3_memory_alarm(void (*call)(void *, sqlite3_int64, int),
                                       void *user, sqlite3_int64 limit) {
  (void)call, (void)user, (void)limit;
  return SQLITE_OK;
}

/* SQLite has these only on Windows. NULL removes the directory. */
#define SQLITE_WIN32_DATA_DIRECTORY_TYPE 1
#define SQLITE_WIN32_TEMP_DIRECTORY_TYPE 2

static inline int zsql_directory(int kind, unsigned long type, const void *path) {
  int64_t at[ZSQL_SLOTS] = {kind, (int64_t)type, ZSQL_ADDRESS(path)};
  return (int)zsql_engine(ZSQL_ENGINE_GLOBAL, at);
}

static inline int sqlite3_win32_set_directory8(unsigned long type, const char *path) {
  return zsql_directory(ZSQL_GLOBAL_DIRECTORY8, type, path);
}

static inline int sqlite3_win32_set_directory16(unsigned long type, const void *path) {
  return zsql_directory(ZSQL_GLOBAL_DIRECTORY16, type, path);
}

static inline int sqlite3_win32_set_directory(unsigned long type, void *path) {
  return sqlite3_win32_set_directory16(type, path);
}

static inline void sqlite3_soft_heap_limit(int bytes) {
  zsql_global(ZSQL_GLOBAL_SOFT_HEAP_LIMIT, bytes);
}

static inline sqlite3_int64 sqlite3_soft_heap_limit64(sqlite3_int64 bytes) {
  return zsql_global(ZSQL_GLOBAL_SOFT_HEAP_LIMIT64, bytes);
}

static inline sqlite3_int64 sqlite3_hard_heap_limit64(sqlite3_int64 bytes) {
  return zsql_global(ZSQL_GLOBAL_HARD_HEAP_LIMIT64, bytes);
}

/* sqlite3_malloc is the C allocator of this program. */
static inline sqlite3_uint64 sqlite3_msize(void *p) {
  return p ? malloc_usable_size(p) : 0;
}

static inline void sqlite3_randomness(int n, void *out) {
  int64_t at[ZSQL_SLOTS] = {n, ZSQL_ADDRESS(out)};
  zsql_engine(ZSQL_ENGINE_RANDOMNESS, at);
}

static inline void sqlite3_log(int code, const char *format, ...) {
  va_list args;
  va_start(args, format);
  char *text = sqlite3_vmprintf(format, args);
  va_end(args);
  int64_t at[ZSQL_SLOTS] = {code, ZSQL_ADDRESS(text)};
  zsql_engine(ZSQL_ENGINE_LOG, at);
  sqlite3_free(text);
}

typedef void (*ZsqlLog)(void *, int, const char *);

static void zsql_log_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, at[0]);
  if (at[1] != ZSQL_RELEASE) {
    ((ZsqlLog)c->f[0])(c->app, (int)at[2], ZSQL_POINTER(char *, at[3]));
  }
}

/* The settings that replace the host's allocator, mutexes or page cache return
 * SQLITE_ERROR. */
static inline int sqlite3_config(int op, ...) {
  static ZsqlCall *log;
  ZsqlCall *next = NULL;
  int64_t at[ZSQL_SLOTS] = {op};
  va_list args;
  va_start(args, op);
  switch (op) {
  case SQLITE_CONFIG_MEMSTATUS:
  case SQLITE_CONFIG_URI:
  case SQLITE_CONFIG_COVERING_INDEX_SCAN:
  case SQLITE_CONFIG_STMTJRNL_SPILL:
  case SQLITE_CONFIG_SMALL_MALLOC:
  case SQLITE_CONFIG_SORTERREF_SIZE:
  case SQLITE_CONFIG_PMASZ:
    at[1] = va_arg(args, int);
    break;
  case SQLITE_CONFIG_LOOKASIDE:
    at[1] = va_arg(args, int);
    at[2] = va_arg(args, int);
    break;
  case SQLITE_CONFIG_MMAP_SIZE:
    at[1] = va_arg(args, sqlite3_int64);
    at[2] = va_arg(args, sqlite3_int64);
    break;
  case SQLITE_CONFIG_MEMDB_MAXSIZE:
    at[1] = va_arg(args, sqlite3_int64);
    break;
  case SQLITE_CONFIG_PCACHE_HDRSZ:
    at[1] = ZSQL_ADDRESS(va_arg(args, int *));
    break;
  case SQLITE_CONFIG_LOG: {
    ZsqlLog function = va_arg(args, ZsqlLog);
    void *app = va_arg(args, void *);
    if (function) {
      next = zsql_registration(zxv_callback(zsql_log_run), NULL, app, NULL);
      if (!next) {
        va_end(args);
        return SQLITE_NOMEM;
      }
      next->f[0] = (void (*)(void))function;
    }
    at[1] = ZSQL_ADDRESS(next);
    break;
  }
  default:
    break;
  }
  va_end(args);
  int rc = (int)zsql_engine(ZSQL_ENGINE_CONFIG, at);
  if (op == SQLITE_CONFIG_LOG) {
    free(rc ? next : log);
    log = rc ? log : next;
  }
  return rc;
}

/* Only the verbs that take integers and a connection. Others return SQLITE_ERROR. */
static inline int sqlite3_test_control(int op, ...) {
  sqlite3 *db = NULL;
  int64_t at[ZSQL_SLOTS] = {op};
  va_list args;
  va_start(args, op);
  switch (op) {
  case SQLITE_TESTCTRL_ASSERT:
  case SQLITE_TESTCTRL_ALWAYS:
    at[2] = va_arg(args, int);
    break;
  case SQLITE_TESTCTRL_PRNG_SEED:
    at[2] = va_arg(args, int);
    db = va_arg(args, sqlite3 *);
    break;
  case SQLITE_TESTCTRL_OPTIMIZATIONS:
    db = va_arg(args, sqlite3 *);
    at[2] = va_arg(args, int);
    break;
  case SQLITE_TESTCTRL_INTERNAL_FUNCTIONS:
    db = va_arg(args, sqlite3 *);
    break;
  default:
    break;
  }
  va_end(args);
  at[1] = db ? zsql_db_at(db) : 0;
  return (int)zsql_engine(ZSQL_ENGINE_TEST_CONTROL, at);
}

/* ---- mutexes ---- */

/* The mutex of a connection borrows the connection's handle. */
typedef struct sqlite3_mutex {
  zx_value handle;
  sqlite3 *db;
  int fixed;
} sqlite3_mutex;

static inline int zsql_mutex(int op, sqlite3_mutex *m) {
  int64_t at[ZSQL_SLOTS] = {op, ZSQL_ADDRESS(m->db ? &m->db->handle : &m->handle)};
  return (int)zsql_engine(ZSQL_ENGINE_MUTEX, at);
}

static inline sqlite3_mutex *sqlite3_mutex_alloc(int type) {
  static sqlite3_mutex *fixed[3];
  int app = type - SQLITE_MUTEX_STATIC_APP1;
  int shared = app >= 0 && app < 3;
  if (shared && fixed[app]) {
    return fixed[app];
  }
  sqlite3_mutex *m = calloc(1, sizeof(sqlite3_mutex));
  if (m) {
    int64_t at[ZSQL_SLOTS] = {ZSQL_MUTEX_ALLOC, type, ZSQL_ADDRESS(&m->handle)};
    if (!zsql_engine(ZSQL_ENGINE_MUTEX, at)) {
      free(m);
      return NULL;
    }
    m->fixed = shared;
    if (shared) {
      fixed[app] = m;
    }
  }
  return m;
}

static inline void sqlite3_mutex_free(sqlite3_mutex *m) {
  if (m && !m->fixed && !m->db) {
    zsql_mutex(ZSQL_MUTEX_FREE, m);
    free(m);
  }
}

static inline void sqlite3_mutex_enter(sqlite3_mutex *m) {
  if (m) {
    zsql_mutex(ZSQL_MUTEX_ENTER, m);
  }
}

static inline int sqlite3_mutex_try(sqlite3_mutex *m) {
  return m ? zsql_mutex(ZSQL_MUTEX_TRY, m) : SQLITE_OK;
}

static inline void sqlite3_mutex_leave(sqlite3_mutex *m) {
  if (m) {
    zsql_mutex(ZSQL_MUTEX_LEAVE, m);
  }
}

/* For assertions. Only a SQLite library for debugging knows the answers. */
static inline int sqlite3_mutex_held(sqlite3_mutex *m) {
  return m ? zsql_mutex(ZSQL_MUTEX_HELD, m) : 1;
}

static inline int sqlite3_mutex_notheld(sqlite3_mutex *m) {
  return m ? zsql_mutex(ZSQL_MUTEX_NOT_HELD, m) : 1;
}

static inline int64_t zsql_connection(sqlite3 *db, int kind, int value, int flags) {
  int64_t at[ZSQL_SLOTS] = {zsql_db_at(db), kind, value, flags};
  return zsql_engine(ZSQL_ENGINE_CONNECTION, at);
}

static inline sqlite3_mutex *sqlite3_db_mutex(sqlite3 *db) {
  if (!db->mutex && zsql_connection(db, ZSQL_CONNECTION_MUTEX, 0, 0) == 1) {
    db->mutex = calloc(1, sizeof(sqlite3_mutex));
    if (db->mutex) {
      db->mutex->db = db;
    }
  }
  return db->mutex;
}

/* ---- connections, statements and files ---- */

static inline int sqlite3_setlk_timeout(sqlite3 *db, int ms, int flags) {
  return (int)zsql_connection(db, ZSQL_CONNECTION_SETLK_TIMEOUT, ms, flags);
}

static inline int64_t zsql_statement(sqlite3_stmt *s, int kind, sqlite3_stmt *other) {
  int64_t at[ZSQL_SLOTS] = {s ? zsql_stmt_at(s) : 0, kind,
                            other ? ZSQL_ADDRESS(&other->handle) : 0};
  return zsql_engine(ZSQL_ENGINE_STATEMENT, at);
}

static inline const char *sqlite3_normalized_sql(sqlite3_stmt *s) {
  if (s && !s->normalized) {
    s->normalized =
        ZSQL_POINTER(char *, zsql_statement(s, ZSQL_STATEMENT_NORMALIZED_SQL, NULL));
  }
  return s ? s->normalized : NULL;
}

static inline int sqlite3_expired(sqlite3_stmt *s) {
  return (int)zsql_statement(s, ZSQL_STATEMENT_EXPIRED, NULL);
}

static inline int sqlite3_transfer_bindings(sqlite3_stmt *from, sqlite3_stmt *to) {
  return (int)zsql_statement(from, ZSQL_STATEMENT_TRANSFER, to);
}

/* The name has the layout of sqlite3_create_filename and lives with the connection. */
static inline sqlite3_filename sqlite3_db_filename(sqlite3 *db, const char *schema) {
  int64_t at[ZSQL_SLOTS] = {zsql_db_at(db), ZSQL_ADDRESS(schema)};
  char *name = ZSQL_POINTER(char *, zsql_engine(ZSQL_ENGINE_DB_FILENAME, at));
  if (!name) {
    return NULL;
  }
  for (ZsqlName *known = db->files; known; known = known->next) {
    if (!strcmp(known->text + 4, name)) {
      free(name - 4);
      return known->text + 4;
    }
  }
  ZsqlName *entry = calloc(1, sizeof(ZsqlName));
  if (!entry) {
    free(name - 4);
    return NULL;
  }
  entry->text = name - 4;
  entry->next = db->files;
  db->files = entry;
  return name;
}

static inline int sqlite3_file_control(sqlite3 *db, const char *schema, int op,
                                       void *argument) {
  int64_t at[ZSQL_SLOTS] = {zsql_db_at(db), ZSQL_ADDRESS(schema), op,
                            ZSQL_ADDRESS(argument)};
  return (int)zsql_engine(ZSQL_ENGINE_FILE_CONTROL, at);
}

/* ---- snapshots ---- */

typedef struct sqlite3_snapshot {
  zx_value handle;
} sqlite3_snapshot;

static inline int zsql_object_free(zx_value *handle) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(handle)};
  return (int)zsql_engine(ZSQL_ENGINE_OBJECT_FREE, at);
}

static inline int sqlite3_snapshot_get(sqlite3 *db, const char *schema,
                                       sqlite3_snapshot **out) {
  sqlite3_snapshot *s = calloc(1, sizeof(sqlite3_snapshot));
  *out = NULL;
  if (!s) {
    return SQLITE_NOMEM;
  }
  int64_t at[ZSQL_SLOTS] = {ZSQL_SNAPSHOT_GET, zsql_db_at(db), ZSQL_ADDRESS(schema),
                            ZSQL_ADDRESS(&s->handle)};
  int rc = (int)zsql_engine(ZSQL_ENGINE_SNAPSHOT, at);
  if (rc) {
    free(s);
  } else {
    *out = s;
  }
  return rc;
}

static inline int sqlite3_snapshot_open(sqlite3 *db, const char *schema,
                                        sqlite3_snapshot *s) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_SNAPSHOT_OPEN, zsql_db_at(db), ZSQL_ADDRESS(schema),
                            ZSQL_ADDRESS(&s->handle)};
  return (int)zsql_engine(ZSQL_ENGINE_SNAPSHOT, at);
}

static inline int sqlite3_snapshot_recover(sqlite3 *db, const char *schema) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_SNAPSHOT_RECOVER, zsql_db_at(db),
                            ZSQL_ADDRESS(schema)};
  return (int)zsql_engine(ZSQL_ENGINE_SNAPSHOT, at);
}

static inline int sqlite3_snapshot_cmp(sqlite3_snapshot *a, sqlite3_snapshot *b) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_SNAPSHOT_CMP, ZSQL_ADDRESS(&a->handle), 0,
                            ZSQL_ADDRESS(&b->handle)};
  return (int)zsql_engine(ZSQL_ENGINE_SNAPSHOT, at);
}

static inline void sqlite3_snapshot_free(sqlite3_snapshot *s) {
  if (s) {
    zsql_object_free(&s->handle);
    free(s);
  }
}

/* ---- native extensions ---- */

/* The app allows extensions with native_extensions = "sqlite" in the [app] table of its
 * ziran.toml. Without it both calls fail and say so. The switch of the connection
 * starts off, as in SQLite. */
static inline int sqlite3_enable_load_extension(sqlite3 *db, int on) {
  return db ? (int)zsql_connection(db, ZSQL_CONNECTION_LOAD_EXTENSION, on != 0, 0)
            : SQLITE_MISUSE;
}

static inline int sqlite3_load_extension(sqlite3 *db, const char *file,
                                         const char *entry, char **error) {
  int64_t at[ZSQL_SLOTS] = {db ? zsql_db_at(db) : 0, ZSQL_ADDRESS(file),
                            ZSQL_ADDRESS(entry)};
  int rc = db ? (int)zsql_engine(ZSQL_ENGINE_LOAD_EXTENSION, at) : SQLITE_MISUSE;
  char *message = db ? ZSQL_POINTER(char *, at[1]) : NULL;
  if (error) {
    *error = message;
  } else {
    sqlite3_free(message);
  }
  return rc;
}

/* ---- automatic extensions ---- */

struct sqlite3_api_routines;
typedef int (*ZsqlEntryPoint)(sqlite3 *, char **, const struct sqlite3_api_routines *);

static void zsql_auto_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, at[0]);
  char *error = NULL;
  if (at[1] != ZSQL_RELEASE) {
    at[2] = ((ZsqlEntryPoint)c->f[0])(*zsql_opening(), &error, NULL);
    at[3] = ZSQL_ADDRESS(error);
  }
}

static inline ZsqlCall **zsql_autos(void) {
  static ZsqlCall *list;
  return &list;
}

/* The entry point runs for the connections that this program opens. It receives no
 * table of routines, since a program calls the client directly. */
static inline int sqlite3_auto_extension(void (*entry)(void)) {
  ZsqlCall **list = zsql_autos();
  for (ZsqlCall *c = *list; c; c = c->next) {
    if (c->f[0] == entry) {
      return SQLITE_OK;
    }
  }
  ZsqlCall *c = zsql_registration(zxv_callback(zsql_auto_run), NULL, NULL, NULL);
  if (!c) {
    return SQLITE_NOMEM;
  }
  c->f[0] = entry;
  int64_t at[ZSQL_SLOTS] = {ZSQL_AUTO_ADD, ZSQL_ADDRESS(c)};
  int rc = (int)zsql_engine(ZSQL_ENGINE_AUTO_EXTENSION, at);
  if (rc) {
    free(c);
  } else {
    c->next = *list;
    *list = c;
  }
  return rc;
}

static inline int sqlite3_cancel_auto_extension(void (*entry)(void)) {
  ZsqlCall **link = zsql_autos();
  while (*link && (*link)->f[0] != entry) {
    link = &(*link)->next;
  }
  ZsqlCall *c = *link;
  if (!c) {
    return 0;
  }
  int64_t at[ZSQL_SLOTS] = {ZSQL_AUTO_CANCEL, ZSQL_ADDRESS(c)};
  int found = (int)zsql_engine(ZSQL_ENGINE_AUTO_EXTENSION, at);
  *link = c->next;
  free(c);
  return found;
}

static inline void sqlite3_reset_auto_extension(void) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_AUTO_RESET};
  zsql_engine(ZSQL_ENGINE_AUTO_EXTENSION, at);
  while (*zsql_autos()) {
    ZsqlCall *c = *zsql_autos();
    *zsql_autos() = c->next;
    free(c);
  }
}
#endif
