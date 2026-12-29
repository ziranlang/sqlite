#ifndef ZIRAN_SQLITE_VFS_H
#define ZIRAN_SQLITE_VFS_H

/* File systems written in C. Included by ziran_sqlite.h, after engine.h. */
#define SQLITE_ACCESS_EXISTS 0
#define SQLITE_ACCESS_READWRITE 1
#define SQLITE_ACCESS_READ 2
#define SQLITE_LOCK_NONE 0
#define SQLITE_LOCK_SHARED 1
#define SQLITE_LOCK_RESERVED 2
#define SQLITE_LOCK_PENDING 3
#define SQLITE_LOCK_EXCLUSIVE 4
#define SQLITE_SYNC_NORMAL 0x00002
#define SQLITE_SYNC_FULL 0x00003
#define SQLITE_SYNC_DATAONLY 0x00010
#define SQLITE_SHM_UNLOCK 1
#define SQLITE_SHM_LOCK 2
#define SQLITE_SHM_SHARED 4
#define SQLITE_SHM_EXCLUSIVE 8
#define SQLITE_SHM_NLOCK 8
#define SQLITE_IOCAP_ATOMIC 0x00000001
#define SQLITE_IOCAP_ATOMIC512 0x00000002
#define SQLITE_IOCAP_ATOMIC1K 0x00000004
#define SQLITE_IOCAP_ATOMIC2K 0x00000008
#define SQLITE_IOCAP_ATOMIC4K 0x00000010
#define SQLITE_IOCAP_ATOMIC8K 0x00000020
#define SQLITE_IOCAP_ATOMIC16K 0x00000040
#define SQLITE_IOCAP_ATOMIC32K 0x00000080
#define SQLITE_IOCAP_ATOMIC64K 0x00000100
#define SQLITE_IOCAP_SAFE_APPEND 0x00000200
#define SQLITE_IOCAP_SEQUENTIAL 0x00000400
#define SQLITE_IOCAP_UNDELETABLE_WHEN_OPEN 0x00000800
#define SQLITE_IOCAP_POWERSAFE_OVERWRITE 0x00001000
#define SQLITE_IOCAP_IMMUTABLE 0x00002000
#define SQLITE_IOCAP_BATCH_ATOMIC 0x00004000
#define SQLITE_IOCAP_SUBPAGE_READ 0x00008000

typedef struct sqlite3_io_methods sqlite3_io_methods;
typedef struct sqlite3_vfs sqlite3_vfs;
typedef void (*sqlite3_syscall_ptr)(void);

typedef struct sqlite3_file {
  const sqlite3_io_methods *pMethods;
} sqlite3_file;

/* SQLite uses the methods of version 1 only. Shared memory and mapped pages would
 * need host pointers, so a database here runs without WAL or in exclusive mode. */
struct sqlite3_io_methods {
  int iVersion;
  int (*xClose)(sqlite3_file *);
  int (*xRead)(sqlite3_file *, void *, int, sqlite3_int64);
  int (*xWrite)(sqlite3_file *, const void *, int, sqlite3_int64);
  int (*xTruncate)(sqlite3_file *, sqlite3_int64);
  int (*xSync)(sqlite3_file *, int);
  int (*xFileSize)(sqlite3_file *, sqlite3_int64 *);
  int (*xLock)(sqlite3_file *, int);
  int (*xUnlock)(sqlite3_file *, int);
  int (*xCheckReservedLock)(sqlite3_file *, int *);
  int (*xFileControl)(sqlite3_file *, int, void *);
  int (*xSectorSize)(sqlite3_file *);
  int (*xDeviceCharacteristics)(sqlite3_file *);
  int (*xShmMap)(sqlite3_file *, int, int, int, void volatile **);
  int (*xShmLock)(sqlite3_file *, int, int, int);
  void (*xShmBarrier)(sqlite3_file *);
  int (*xShmUnmap)(sqlite3_file *, int);
  int (*xFetch)(sqlite3_file *, sqlite3_int64, int, void **);
  int (*xUnfetch)(sqlite3_file *, sqlite3_int64, void *);
};

struct sqlite3_vfs {
  int iVersion;
  int szOsFile;
  int mxPathname;
  sqlite3_vfs *pNext;
  const char *zName;
  void *pAppData;
  int (*xOpen)(sqlite3_vfs *, sqlite3_filename, sqlite3_file *, int, int *);
  int (*xDelete)(sqlite3_vfs *, const char *, int);
  int (*xAccess)(sqlite3_vfs *, const char *, int, int *);
  int (*xFullPathname)(sqlite3_vfs *, const char *, int, char *);
  void *(*xDlOpen)(sqlite3_vfs *, const char *);
  void (*xDlError)(sqlite3_vfs *, int, char *);
  void (*(*xDlSym)(sqlite3_vfs *, void *, const char *))(void);
  void (*xDlClose)(sqlite3_vfs *, void *);
  int (*xRandomness)(sqlite3_vfs *, int, char *);
  int (*xSleep)(sqlite3_vfs *, int);
  int (*xCurrentTime)(sqlite3_vfs *, double *);
  int (*xGetLastError)(sqlite3_vfs *, int, char *);
  int (*xCurrentTimeInt64)(sqlite3_vfs *, sqlite3_int64 *);
  int (*xSetSystemCall)(sqlite3_vfs *, const char *, sqlite3_syscall_ptr);
  sqlite3_syscall_ptr (*xGetSystemCall)(sqlite3_vfs *, const char *);
  const char *(*xNextSystemCall)(sqlite3_vfs *, const char *);
};

/* ---- file systems of the engine ---- */

/* A program sees their name, limits, clock and random source. The provider opens
 * their files itself, after checking the path. */
static inline int64_t zsql_vfs_method(sqlite3_vfs *vfs, int method, int64_t size,
                                      void *out, int64_t *value) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(vfs->zName), method, size, ZSQL_ADDRESS(out)};
  zsql_engine(ZSQL_ENGINE_VFS_METHOD, at);
  if (value) {
    *value = at[1];
  }
  return at[0];
}

static int zsql_vfs_open(sqlite3_vfs *vfs, sqlite3_filename name, sqlite3_file *file,
                         int flags, int *out) {
  (void)vfs;
  (void)name;
  (void)flags;
  (void)out;
  file->pMethods = NULL;
  return SQLITE_CANTOPEN;
}

static int zsql_vfs_delete(sqlite3_vfs *vfs, const char *name, int sync) {
  (void)vfs;
  (void)name;
  (void)sync;
  return SQLITE_IOERR_DELETE;
}

static int zsql_vfs_access(sqlite3_vfs *vfs, const char *name, int flags, int *out) {
  (void)vfs;
  (void)name;
  (void)flags;
  *out = 0;
  return SQLITE_AUTH;
}

static int zsql_vfs_pathname(sqlite3_vfs *vfs, const char *name, int size, char *out) {
  (void)vfs;
  (void)name;
  if (size > 0) {
    *out = 0;
  }
  return SQLITE_CANTOPEN;
}

static int zsql_vfs_randomness(sqlite3_vfs *vfs, int size, char *out) {
  return (int)zsql_vfs_method(vfs, ZSQL_VFS_RANDOMNESS, size, out, NULL);
}

static int zsql_vfs_sleep(sqlite3_vfs *vfs, int micros) {
  return (int)zsql_vfs_method(vfs, ZSQL_VFS_SLEEP, micros, NULL, NULL);
}

static int zsql_vfs_current_time(sqlite3_vfs *vfs, double *out) {
  int64_t bits = 0;
  int rc = (int)zsql_vfs_method(vfs, ZSQL_VFS_CURRENT_TIME, 0, NULL, &bits);
  *out = zsql_double(bits);
  return rc;
}

static int zsql_vfs_current_time64(sqlite3_vfs *vfs, sqlite3_int64 *out) {
  int64_t time = 0;
  int rc = (int)zsql_vfs_method(vfs, ZSQL_VFS_CURRENT_TIME64, 0, NULL, &time);
  *out = time;
  return rc;
}

static int zsql_vfs_last_error(sqlite3_vfs *vfs, int size, char *out) {
  (void)size;
  (void)out;
  return (int)zsql_vfs_method(vfs, ZSQL_VFS_LAST_ERROR, 0, NULL, NULL);
}

static inline sqlite3_vfs *sqlite3_vfs_find(const char *name) {
  static sqlite3_vfs *known;
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(name)};
  if (zsql_engine(ZSQL_ENGINE_VFS_FIND, at)) {
    return ZSQL_POINTER(sqlite3_vfs *, at[0]);
  }
  if (!at[1]) {
    return NULL;
  }
  char *text = ZSQL_POINTER(char *, at[4]);
  for (sqlite3_vfs *vfs = known; vfs; vfs = vfs->pNext) {
    if (!strcmp(vfs->zName, text)) {
      free(text);
      return vfs;
    }
  }
  sqlite3_vfs *vfs = calloc(1, sizeof(sqlite3_vfs));
  if (!vfs) {
    free(text);
    return NULL;
  }
  vfs->iVersion = at[1] < 2 ? 1 : 2;
  vfs->szOsFile = (int)at[2];
  vfs->mxPathname = (int)at[3];
  vfs->zName = text;
  vfs->xOpen = zsql_vfs_open;
  vfs->xDelete = zsql_vfs_delete;
  vfs->xAccess = zsql_vfs_access;
  vfs->xFullPathname = zsql_vfs_pathname;
  vfs->xRandomness = zsql_vfs_randomness;
  vfs->xSleep = zsql_vfs_sleep;
  vfs->xCurrentTime = zsql_vfs_current_time;
  vfs->xGetLastError = zsql_vfs_last_error;
  vfs->xCurrentTimeInt64 = zsql_vfs_current_time64;
  vfs->pNext = known;
  known = vfs;
  return vfs;
}

/* ---- file systems of the program ---- */

typedef struct ZsqlVfs {
  ZsqlCall call;
  zx_value handle;
  struct ZsqlVfs *next;
} ZsqlVfs;

static void zsql_vfs_event(sqlite3_vfs *vfs, int event, int64_t *at) {
  switch (event) {
  case ZSQL_VFS_OPEN: {
    sqlite3_file *file = calloc(1, (size_t)vfs->szOsFile);
    int out = (int)at[1];
    int rc = file ? vfs->xOpen(vfs, ZSQL_POINTER(char *, at[0]), file, (int)at[1], &out)
                  : SQLITE_NOMEM;
    if (rc && file) {
      if (file->pMethods) {
        file->pMethods->xClose(file);
      }
      free(file);
      file = NULL;
    }
    at[0] = rc;
    at[2] = ZSQL_ADDRESS(file);
    at[3] = out;
    break;
  }
  case ZSQL_VFS_DELETE:
    at[0] = vfs->xDelete(vfs, ZSQL_POINTER(char *, at[0]), (int)at[1]);
    break;
  case ZSQL_VFS_ACCESS: {
    int out = 0;
    at[0] = vfs->xAccess(vfs, ZSQL_POINTER(char *, at[0]), (int)at[1], &out);
    at[2] = out;
    break;
  }
  case ZSQL_VFS_FULL_PATHNAME: {
    char *out = calloc((size_t)at[1] + 1, 1);
    at[0] = out ? vfs->xFullPathname(vfs, ZSQL_POINTER(char *, at[0]), (int)at[1], out)
                : SQLITE_NOMEM;
    at[2] = ZSQL_ADDRESS(out);
    break;
  }
  case ZSQL_VFS_RANDOMNESS:
    at[0] = vfs->xRandomness(vfs, (int)at[0], ZSQL_POINTER(char *, at[1]));
    break;
  case ZSQL_VFS_SLEEP:
    at[0] = vfs->xSleep(vfs, (int)at[0]);
    break;
  case ZSQL_VFS_CURRENT_TIME: {
    double time = 0;
    at[0] = vfs->xCurrentTime(vfs, &time);
    at[1] = zsql_bits(time);
    break;
  }
  case ZSQL_VFS_CURRENT_TIME64: {
    sqlite3_int64 time = 0;
    at[0] = vfs->xCurrentTimeInt64(vfs, &time);
    at[1] = time;
    break;
  }
  default:
    at[0] = vfs->xGetLastError ? vfs->xGetLastError(vfs, 0, NULL) : 0;
  }
}

static void zsql_file_event(int event, int64_t *at) {
  sqlite3_file *file = ZSQL_POINTER(sqlite3_file *, at[0]);
  const sqlite3_io_methods *io = file->pMethods;
  switch (event) {
  case ZSQL_FILE_CLOSE:
    at[0] = io->xClose(file);
    break;
  case ZSQL_FILE_READ:
    at[0] = io->xRead(file, ZSQL_POINTER(void *, at[1]), (int)at[2], at[3]);
    break;
  case ZSQL_FILE_WRITE:
    at[0] = io->xWrite(file, ZSQL_POINTER(void *, at[1]), (int)at[2], at[3]);
    break;
  case ZSQL_FILE_TRUNCATE:
    at[0] = io->xTruncate(file, at[1]);
    break;
  case ZSQL_FILE_SYNC:
    at[0] = io->xSync(file, (int)at[1]);
    break;
  case ZSQL_FILE_SIZE: {
    sqlite3_int64 size = 0;
    at[0] = io->xFileSize(file, &size);
    at[1] = size;
    break;
  }
  case ZSQL_FILE_LOCK:
    at[0] = io->xLock(file, (int)at[1]);
    break;
  case ZSQL_FILE_UNLOCK:
    at[0] = io->xUnlock(file, (int)at[1]);
    break;
  case ZSQL_FILE_RESERVED: {
    int out = 0;
    at[0] = io->xCheckReservedLock(file, &out);
    at[1] = out;
    break;
  }
  case ZSQL_FILE_CONTROL:
    at[0] = io->xFileControl(file, (int)at[1], ZSQL_POINTER(void *, at[2]));
    break;
  case ZSQL_FILE_SECTOR_SIZE:
    at[0] = io->xSectorSize ? io->xSectorSize(file) : 0;
    break;
  default:
    at[0] = io->xDeviceCharacteristics ? io->xDeviceCharacteristics(file) : 0;
  }
}

static void zsql_vfs_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, at[0]);
  int event = (int)at[1];
  if (event >= ZSQL_FILE_CLOSE) {
    zsql_file_event(event, at + 2);
  } else if (event != ZSQL_RELEASE) {
    zsql_vfs_event(c->app, event, at + 2);
  }
}

/* The record stays after sqlite3_vfs_unregister, since files may still be open. */
static inline ZsqlVfs *zsql_vfs_record(sqlite3_vfs *vfs, int create) {
  static ZsqlVfs *list;
  ZsqlVfs *v = list;
  while (v && v->call.app != vfs) {
    v = v->next;
  }
  if (!v && create && (v = calloc(1, sizeof(ZsqlVfs)))) {
    v->call.run = zxv_callback(zsql_vfs_run);
    v->call.app = vfs;
    v->next = list;
    list = v;
  }
  return v;
}

static inline int sqlite3_vfs_register(sqlite3_vfs *vfs, int make_default) {
  ZsqlVfs *v = zsql_vfs_record(vfs, 1);
  if (!v) {
    return SQLITE_NOMEM;
  }
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&v->handle),
                            ZSQL_ADDRESS(&v->call),
                            ZSQL_ADDRESS(vfs),
                            ZSQL_ADDRESS(vfs->zName),
                            vfs->mxPathname,
                            make_default,
                            vfs->iVersion >= 2 && vfs->xCurrentTimeInt64 != NULL};
  return (int)zsql_engine(ZSQL_ENGINE_VFS_REGISTER, at);
}

static inline int sqlite3_vfs_unregister(sqlite3_vfs *vfs) {
  ZsqlVfs *v = zsql_vfs_record(vfs, 0);
  if (!v) {
    return SQLITE_OK;
  }
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&v->handle)};
  return (int)zsql_engine(ZSQL_ENGINE_VFS_UNREGISTER, at);
}

/* For a journal or log name that SQLite passed to this program's xOpen. */
static inline sqlite3_file *sqlite3_database_file_object(const char *name) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(name)};
  return ZSQL_POINTER(sqlite3_file *, zsql_engine(ZSQL_ENGINE_FILE_OBJECT, at));
}
#endif
