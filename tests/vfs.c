/* File systems written in C. The same program runs with the native library and on ZX,
 * and both must print the same. */
#include <assert.h>
#include <sqlite3.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A file system that keeps named files in memory. */
typedef struct Store {
  char name[128];
  unsigned char *data;
  sqlite3_int64 size, room;
  int exists;
} Store;

typedef struct {
  sqlite3_file base;
  Store *store;
  int lock;
} MemoryFile;

enum { STORES = 6 };

static Store stores[STORES];
static int opened, closed, reads, writes, syncs, controls, locks, asked;
static const char *journal_name;
static sqlite3_file *main_file;

static Store *store_find(const char *name, int create) {
  for (int i = 0; i < STORES; i++) {
    if (stores[i].exists && !strcmp(stores[i].name, name)) {
      return &stores[i];
    }
  }
  for (int i = 0; create && i < STORES; i++) {
    if (!stores[i].exists) {
      stores[i].exists = 1;
      stores[i].size = 0;
      snprintf(stores[i].name, sizeof stores[i].name, "%s", name);
      return &stores[i];
    }
  }
  return NULL;
}

static int file_close(sqlite3_file *file) {
  (void)file;
  closed++;
  return SQLITE_OK;
}

static int file_read(sqlite3_file *file, void *out, int size, sqlite3_int64 at) {
  Store *s = ((MemoryFile *)file)->store;
  reads++;
  int have = at >= s->size ? 0 : s->size - at < size ? (int)(s->size - at) : size;
  if (have) {
    memcpy(out, s->data + at, (size_t)have);
  }
  memset((char *)out + have, 0, (size_t)(size - have));
  return have < size ? SQLITE_IOERR_SHORT_READ : SQLITE_OK;
}

static int file_write(sqlite3_file *file, const void *data, int size,
                      sqlite3_int64 at) {
  Store *s = ((MemoryFile *)file)->store;
  sqlite3_int64 end = at + size;
  writes++;
  if (end > s->room) {
    sqlite3_int64 room = end * 2;
    unsigned char *next = realloc(s->data, (size_t)room);
    if (!next) {
      return SQLITE_FULL;
    }
    memset(next + s->room, 0, (size_t)(room - s->room));
    s->data = next;
    s->room = room;
  }
  memcpy(s->data + at, data, (size_t)size);
  s->size = end > s->size ? end : s->size;
  return SQLITE_OK;
}

static int file_truncate(sqlite3_file *file, sqlite3_int64 size) {
  Store *s = ((MemoryFile *)file)->store;
  s->size = size < s->size ? size : s->size;
  return SQLITE_OK;
}

static int file_sync(sqlite3_file *file, int flags) {
  (void)file;
  (void)flags;
  syncs++;
  return SQLITE_OK;
}

static int file_size(sqlite3_file *file, sqlite3_int64 *out) {
  *out = ((MemoryFile *)file)->store->size;
  return SQLITE_OK;
}

static int file_lock(sqlite3_file *file, int level) {
  ((MemoryFile *)file)->lock = level;
  locks++;
  return SQLITE_OK;
}

static int file_unlock(sqlite3_file *file, int level) {
  ((MemoryFile *)file)->lock = level;
  return SQLITE_OK;
}

static int file_reserved(sqlite3_file *file, int *out) {
  *out = ((MemoryFile *)file)->lock >= SQLITE_LOCK_RESERVED;
  return SQLITE_OK;
}

static int file_control(sqlite3_file *file, int op, void *value) {
  (void)file;
  if (op == 5000) {
    controls++;
    *(int *)value *= 2;
    return SQLITE_OK;
  }
  return SQLITE_NOTFOUND;
}

static int file_sector(sqlite3_file *file) {
  (void)file;
  return 512;
}

static int file_traits(sqlite3_file *file) {
  (void)file;
  return SQLITE_IOCAP_SAFE_APPEND;
}

static const sqlite3_io_methods methods = {
    1,           file_close, file_read,   file_write,    file_truncate, file_sync,
    file_size,   file_lock,  file_unlock, file_reserved, file_control,  file_sector,
    file_traits, NULL,       NULL,        NULL,          NULL,          NULL,
    NULL};

static int vfs_open(sqlite3_vfs *vfs, sqlite3_filename name, sqlite3_file *file,
                    int flags, int *out) {
  assert(!strcmp((const char *)vfs->pAppData, "memory files"));
  MemoryFile *f = (MemoryFile *)file;
  f->base.pMethods = NULL;
  f->store = store_find(name ? name : "temporary", flags & SQLITE_OPEN_CREATE);
  if (!f->store) {
    return SQLITE_CANTOPEN;
  }
  if (flags & SQLITE_OPEN_MAIN_DB) {
    main_file = file;
    printf("option %s size %lld safe %d\n", sqlite3_uri_parameter(name, "option"),
           (long long)sqlite3_uri_int64(name, "size", -1),
           sqlite3_uri_boolean(name, "safe", 0));
    assert(!strcmp(sqlite3_filename_database(name), name));
  }
  if (flags & SQLITE_OPEN_MAIN_JOURNAL) {
    journal_name = name;
    printf("journal %s of %s\n", name, sqlite3_filename_database(name));
    printf("belongs %d\n", sqlite3_database_file_object(name) == main_file);
  }
  f->base.pMethods = &methods;
  opened++;
  if (out) {
    *out = flags;
  }
  return SQLITE_OK;
}

static int vfs_delete(sqlite3_vfs *vfs, const char *name, int sync) {
  (void)vfs;
  (void)sync;
  Store *s = store_find(name, 0);
  if (!s) {
    return SQLITE_IOERR_DELETE_NOENT;
  }
  s->exists = 0;
  return SQLITE_OK;
}

static int vfs_access(sqlite3_vfs *vfs, const char *name, int flags, int *out) {
  (void)vfs;
  (void)flags;
  asked++;
  *out = store_find(name, 0) != NULL;
  return SQLITE_OK;
}

static int vfs_pathname(sqlite3_vfs *vfs, const char *name, int size, char *out) {
  (void)vfs;
  snprintf(out, (size_t)size, "/memory/%s", name);
  return SQLITE_OK;
}

static int vfs_randomness(sqlite3_vfs *vfs, int size, char *out) {
  (void)vfs;
  for (int i = 0; i < size; i++) {
    out[i] = (char)(i * 7 + 3);
  }
  return size;
}

static int vfs_sleep(sqlite3_vfs *vfs, int micros) {
  (void)vfs;
  printf("sleep %d\n", micros);
  return micros;
}

static int vfs_time(sqlite3_vfs *vfs, double *out) {
  (void)vfs;
  *out = 2460000.5;
  return SQLITE_OK;
}

static int vfs_time64(sqlite3_vfs *vfs, sqlite3_int64 *out) {
  (void)vfs;
  *out = (sqlite3_int64)(2460000.5 * 86400000.0);
  return SQLITE_OK;
}

static int vfs_last_error(sqlite3_vfs *vfs, int size, char *out) {
  (void)vfs;
  (void)size;
  (void)out;
  return 77;
}

static void run(sqlite3 *db, const char *sql) {
  char *error = NULL;
  int rc = sqlite3_exec(db, sql, NULL, NULL, &error);
  if (rc) {
    printf("%s: %d %s\n", sql, rc, error ? error : "");
  }
  sqlite3_free(error);
}

static void show(sqlite3 *db, const char *sql) {
  sqlite3_stmt *s = NULL;
  assert(!sqlite3_prepare_v2(db, sql, -1, &s, NULL));
  while (sqlite3_step(s) == SQLITE_ROW) {
    printf("%s\n", sqlite3_column_text(s, 0));
  }
  sqlite3_finalize(s);
}

static void test_memory(void) {
  static sqlite3_vfs vfs = {0};
  const int create = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_URI;
  sqlite3 *db = NULL;
  vfs.iVersion = 2;
  vfs.szOsFile = sizeof(MemoryFile);
  vfs.mxPathname = 200;
  vfs.zName = "memory-files";
  vfs.pAppData = "memory files";
  vfs.xOpen = vfs_open;
  vfs.xDelete = vfs_delete;
  vfs.xAccess = vfs_access;
  vfs.xFullPathname = vfs_pathname;
  vfs.xRandomness = vfs_randomness;
  vfs.xSleep = vfs_sleep;
  vfs.xCurrentTime = vfs_time;
  vfs.xGetLastError = vfs_last_error;
  vfs.xCurrentTimeInt64 = vfs_time64;
  assert(!sqlite3_vfs_find("memory-files"));
  assert(!sqlite3_vfs_register(&vfs, 0));
  assert(sqlite3_vfs_find("memory-files") == &vfs);
  printf("missing %d\n",
         sqlite3_open_v2("absent", &db, SQLITE_OPEN_READWRITE, "memory-files"));
  printf("system error %d\n", sqlite3_system_errno(db));
  sqlite3_close(db);
  assert(!sqlite3_open_v2("file:data?option=quick&size=12&safe=yes", &db, create,
                          "memory-files"));
  printf("file %s\n", sqlite3_db_filename(db, "main"));
  run(db,
      "CREATE TABLE t(x); INSERT INTO t VALUES('kept'); INSERT INTO t VALUES('too')");
  run(db, "BEGIN; INSERT INTO t VALUES('undone'); ROLLBACK");
  show(db, "SELECT x FROM t");
  show(db, "SELECT datetime('now')");
  int value = 21;
  assert(!sqlite3_file_control(db, "main", 5000, &value));
  printf("control %d %d\n", value, sqlite3_file_control(db, "main", 5001, &value));
  sqlite3_vfs *used = NULL;
  sqlite3_file *file = NULL;
  assert(!sqlite3_file_control(db, "main", SQLITE_FCNTL_VFS_POINTER, &used));
  assert(!sqlite3_file_control(db, "main", SQLITE_FCNTL_FILE_POINTER, &file));
  printf("own %d %d\n", used == &vfs, file == main_file);
  assert(!sqlite3_close(db));
  assert(opened == closed && reads && writes && syncs && controls == 1 && locks &&
         asked);
  assert(!sqlite3_open_v2("file:data?option=again", &db,
                          SQLITE_OPEN_READWRITE | SQLITE_OPEN_URI, "memory-files"));
  show(db, "SELECT group_concat(x) FROM t");
  show(db, "PRAGMA integrity_check");
  assert(!sqlite3_close(db));

  /* The default file system also serves names without one. */
  assert(!sqlite3_vfs_register(&vfs, 1) && sqlite3_vfs_find(NULL) == &vfs);
  printf("sleep returns %d\n", sqlite3_sleep(2));
  assert(!sqlite3_vfs_unregister(&vfs) && !sqlite3_vfs_find("memory-files"));
  assert(sqlite3_vfs_find(NULL) != &vfs);
  for (int i = 0; i < STORES; i++) {
    free(stores[i].data);
  }
}

static void test_system(void) {
  sqlite3_vfs *vfs = sqlite3_vfs_find(NULL);
  assert(vfs && vfs == sqlite3_vfs_find(vfs->zName));
  assert(!sqlite3_vfs_find("absent"));
  double days = 0;
  sqlite3_int64 ms = 0;
  assert(!vfs->xCurrentTime(vfs, &days) && !vfs->xCurrentTimeInt64(vfs, &ms));
  char noise[8] = {0};
  printf("system %s path %d now %d random %d sleep %d\n", vfs->zName, vfs->mxPathname,
         days > 2460000 && ms > (sqlite3_int64)2460000 * 86400000,
         vfs->xRandomness(vfs, sizeof noise, noise) > 0, vfs->xSleep(vfs, 5) >= 5);
  assert(sqlite3_vfs_find("memdb"));
}

int main(void) {
  test_memory();
  test_system();
  return 0;
}
