/* File systems written in ZX. SQLite reads and writes through these records, which
 * pass buffers by copy. A program sees built-in file systems only by their name,
 * limits, clock and random source. */
typedef struct {
  sqlite3_vfs base;
  ZxRuntime *runtime;
  uint32_t call, guest;
  int files, ended;
  char name[];
} EngineVfs;

typedef struct EngineFile {
  sqlite3_file base;
  EngineVfs *vfs;
  struct EngineFile *next;
  const char *name;
  uint32_t guest, copy, guest_name;
} EngineFile;

static _Thread_local EngineFile *engine_files;

static char *filename_part(char *to, const char *text) {
  size_t size = strlen(text) + 1;
  memcpy(to, text, size);
  return to + size;
}

/* The layout of sqlite3_create_filename: a path, its parameters, an empty name,
 * the journal and the log. Returns the address of the path. */
static uint32_t filename_copy(const char *name) {
  if (!name) {
    return 0;
  }
  const char *journal = sqlite3_filename_journal(name);
  const char *log = sqlite3_filename_wal(name);
  size_t size = 10 + strlen(name) + strlen(journal) + strlen(log);
  for (int i = 0; sqlite3_uri_key(name, i); ++i) {
    const char *key = sqlite3_uri_key(name, i);
    size += strlen(key) + strlen(sqlite3_uri_parameter(name, key)) + 2;
  }
  uint32_t address = engine_alloc(size);
  if (!address) {
    return 0;
  }
  char *to = engine_bytes(address, size);
  memset(to, 0, size);
  to += 4;
  to = filename_part(to, name);
  for (int i = 0; sqlite3_uri_key(name, i); ++i) {
    const char *key = sqlite3_uri_key(name, i);
    to = filename_part(to, key);
    to = filename_part(to, sqlite3_uri_parameter(name, key));
  }
  to = filename_part(to + 1, journal);
  filename_part(to, log);
  return address + 4;
}

static int vfs_run(EngineVfs *v, int event, int64_t *at, size_t count) {
  return !v->ended && engine_frame && engine_frame->runtime == v->runtime &&
         engine_run(v->call, event, at, count);
}

static void vfs_free(EngineVfs *v) {
  if (v->ended && !v->files) {
    free(v);
  }
}

static int file_run(sqlite3_file *file, int event, int64_t *at, size_t count) {
  EngineFile *f = (EngineFile *)file;
  at[0] = f->guest;
  return vfs_run(f->vfs, event, at, count);
}

static int file_simple(sqlite3_file *file, int event, int64_t value) {
  int64_t at[] = {0, value};
  return file_run(file, event, at, 2) ? (int)at[0] : SQLITE_IOERR;
}

static int file_close(sqlite3_file *file) {
  EngineFile *f = (EngineFile *)file;
  int rc = file_simple(file, ZSQL_FILE_CLOSE, 0);
  EngineFile **link = &engine_files;
  while (*link && *link != f) {
    link = &(*link)->next;
  }
  if (*link) {
    *link = f->next;
  }
  if (engine_frame && engine_frame->runtime == f->vfs->runtime) {
    engine_release(f->guest);
    engine_release(f->copy);
  }
  f->vfs->files--;
  vfs_free(f->vfs);
  file->pMethods = NULL;
  return rc;
}

static int file_transfer(sqlite3_file *file, int event, void *data, int size,
                         sqlite3_int64 offset) {
  EngineFile *f = (EngineFile *)file;
  if (!engine_frame || engine_frame->runtime != f->vfs->runtime) {
    return SQLITE_IOERR;
  }
  int write = event == ZSQL_FILE_WRITE;
  uint32_t copy = engine_alloc((size_t)size);
  if (!copy) {
    return SQLITE_IOERR_NOMEM;
  }
  if (write) {
    engine_store(copy, data, (size_t)size);
  }
  int64_t at[] = {0, copy, size, offset};
  int rc = file_run(file, event, at, 4) ? (int)at[0] : SQLITE_IOERR;
  if (!write) {
    memcpy(data, engine_bytes(copy, (uint64_t)size), (size_t)size);
  }
  engine_release(copy);
  return rc;
}

static int file_read(sqlite3_file *file, void *data, int size, sqlite3_int64 offset) {
  return file_transfer(file, ZSQL_FILE_READ, data, size, offset);
}

static int file_write(sqlite3_file *file, const void *data, int size,
                      sqlite3_int64 offset) {
  return file_transfer(file, ZSQL_FILE_WRITE, (void *)data, size, offset);
}

static int file_truncate(sqlite3_file *file, sqlite3_int64 size) {
  return file_simple(file, ZSQL_FILE_TRUNCATE, size);
}

static int file_sync(sqlite3_file *file, int flags) {
  return file_simple(file, ZSQL_FILE_SYNC, flags);
}

static int file_size(sqlite3_file *file, sqlite3_int64 *size) {
  int64_t at[] = {0, 0};
  int ok = file_run(file, ZSQL_FILE_SIZE, at, 2);
  *size = at[1];
  return ok ? (int)at[0] : SQLITE_IOERR;
}

static int file_lock(sqlite3_file *file, int level) {
  return file_simple(file, ZSQL_FILE_LOCK, level);
}

static int file_unlock(sqlite3_file *file, int level) {
  return file_simple(file, ZSQL_FILE_UNLOCK, level);
}

static int file_reserved(sqlite3_file *file, int *reserved) {
  int64_t at[] = {0, 0};
  int ok = file_run(file, ZSQL_FILE_RESERVED, at, 2);
  *reserved = (int)at[1];
  return ok ? (int)at[0] : SQLITE_IOERR;
}

/* Operation numbers above 100 belong to applications and carry a ZX address. The
 * engine's own operations have host layouts and stay on this side. */
static int file_control(sqlite3_file *file, int op, void *argument) {
  if (op == SQLITE_FCNTL_VFSNAME) {
    *(char **)argument = sqlite3_mprintf("%s", ((EngineFile *)file)->vfs->base.zName);
    return SQLITE_OK;
  }
  if (op <= 100) {
    return SQLITE_NOTFOUND;
  }
  int64_t at[] = {0, op, *(int64_t *)argument};
  return file_run(file, ZSQL_FILE_CONTROL, at, 3) ? (int)at[0] : SQLITE_IOERR;
}

static int file_sector_size(sqlite3_file *file) {
  int64_t at[] = {0};
  return file_run(file, ZSQL_FILE_SECTOR_SIZE, at, 1) ? (int)at[0] : 0;
}

static int file_characteristics(sqlite3_file *file) {
  int64_t at[] = {0};
  return file_run(file, ZSQL_FILE_CHARACTERISTICS, at, 1) ? (int)at[0] : 0;
}

static const sqlite3_io_methods engine_io = {
    .iVersion = 1,
    .xClose = file_close,
    .xRead = file_read,
    .xWrite = file_write,
    .xTruncate = file_truncate,
    .xSync = file_sync,
    .xFileSize = file_size,
    .xLock = file_lock,
    .xUnlock = file_unlock,
    .xCheckReservedLock = file_reserved,
    .xFileControl = file_control,
    .xSectorSize = file_sector_size,
    .xDeviceCharacteristics = file_characteristics,
};

static uint32_t file_guest(sqlite3_file *file) {
  return file && file->pMethods == &engine_io ? ((EngineFile *)file)->guest : 0;
}

static int vfs_open(sqlite3_vfs *vfs, const char *name, sqlite3_file *file, int flags,
                    int *out) {
  EngineVfs *v = (EngineVfs *)vfs;
  EngineFile *f = (EngineFile *)file;
  memset(f, 0, sizeof *f);
  if (!engine_frame || engine_frame->runtime != v->runtime) {
    return SQLITE_CANTOPEN;
  }
  const int named = SQLITE_OPEN_MAIN_DB | SQLITE_OPEN_MAIN_JOURNAL | SQLITE_OPEN_WAL;
  if (name && (flags & named)) {
    /* Keep the parameters and the other names reachable from this one. */
    const char *start = sqlite3_filename_database(name);
    f->guest_name = filename_copy(start);
    f->copy = f->guest_name ? f->guest_name - 4 : 0;
    f->guest_name += (uint32_t)(name - start);
  } else {
    f->guest_name = f->copy = engine_copy_text(name);
  }
  f->vfs = v;
  f->name = name;
  f->next = engine_files;
  engine_files = f;
  int64_t at[] = {f->guest_name, flags, 0, 0};
  int ok = vfs_run(v, ZSQL_VFS_OPEN, at, 4);
  int rc = ok ? (int)at[0] : SQLITE_CANTOPEN;
  f->guest = (uint32_t)at[2];
  if (rc || !f->guest) {
    engine_files = f->next;
    engine_release(f->guest);
    engine_release(f->copy);
    return rc ? rc : SQLITE_CANTOPEN;
  }
  v->files++;
  file->pMethods = &engine_io;
  if (out) {
    *out = (int)at[3];
  }
  return SQLITE_OK;
}

static int vfs_name_event(EngineVfs *v, int event, const char *name, int64_t *at) {
  if (!engine_frame || engine_frame->runtime != v->runtime) {
    return 0;
  }
  uint32_t copy = engine_copy_text(name);
  at[0] = copy;
  int ok = vfs_run(v, event, at, 3);
  engine_release(copy);
  return ok;
}

static int vfs_delete(sqlite3_vfs *vfs, const char *name, int sync) {
  int64_t at[] = {0, sync, 0};
  return vfs_name_event((EngineVfs *)vfs, ZSQL_VFS_DELETE, name, at) ? (int)at[0]
                                                                     : SQLITE_IOERR;
}

static int vfs_access(sqlite3_vfs *vfs, const char *name, int flags, int *out) {
  int64_t at[] = {0, flags, 0};
  int ok = vfs_name_event((EngineVfs *)vfs, ZSQL_VFS_ACCESS, name, at);
  *out = (int)at[2];
  return ok ? (int)at[0] : SQLITE_IOERR;
}

static int vfs_full_pathname(sqlite3_vfs *vfs, const char *name, int size, char *out) {
  int64_t at[] = {0, size, 0};
  int ok = vfs_name_event((EngineVfs *)vfs, ZSQL_VFS_FULL_PATHNAME, name, at);
  const char *text = ok ? engine_text(at[2]) : NULL;
  if (!text || strlen(text) >= (size_t)size) {
    return ok && at[0] ? (int)at[0] : SQLITE_CANTOPEN;
  }
  strcpy(out, text);
  engine_release((uint32_t)at[2]);
  return (int)at[0];
}

static void *vfs_dl_open(sqlite3_vfs *vfs, const char *name) {
  (void)vfs;
  (void)name;
  return NULL;
}

static void vfs_dl_error(sqlite3_vfs *vfs, int size, char *out) {
  (void)vfs;
  snprintf(out, (size_t)size, "extensions cannot be loaded");
}

static void (*vfs_dl_symbol(sqlite3_vfs *vfs, void *handle, const char *name))(void) {
  (void)vfs;
  (void)handle;
  (void)name;
  return NULL;
}

static void vfs_dl_close(sqlite3_vfs *vfs, void *handle) {
  (void)vfs;
  (void)handle;
}

static int vfs_randomness(sqlite3_vfs *vfs, int size, char *out) {
  EngineVfs *v = (EngineVfs *)vfs;
  uint32_t copy = engine_frame && engine_frame->runtime == v->runtime
                      ? engine_alloc((size_t)size)
                      : 0;
  int64_t at[] = {size, copy};
  int ok = copy && vfs_run(v, ZSQL_VFS_RANDOMNESS, at, 2);
  if (ok) {
    memcpy(out, engine_bytes(copy, (uint64_t)size), (size_t)size);
  }
  if (copy) {
    engine_release(copy);
  }
  return ok ? (int)at[0] : 0;
}

static int vfs_sleep(sqlite3_vfs *vfs, int micros) {
  int64_t at[] = {micros};
  return vfs_run((EngineVfs *)vfs, ZSQL_VFS_SLEEP, at, 1) ? (int)at[0] : 0;
}

static int vfs_current_time(sqlite3_vfs *vfs, double *out) {
  int64_t at[] = {0, 0};
  int ok = vfs_run((EngineVfs *)vfs, ZSQL_VFS_CURRENT_TIME, at, 2);
  *out = engine_double(at[1]);
  return ok ? (int)at[0] : SQLITE_ERROR;
}

static int vfs_current_time64(sqlite3_vfs *vfs, sqlite3_int64 *out) {
  int64_t at[] = {0, 0};
  int ok = vfs_run((EngineVfs *)vfs, ZSQL_VFS_CURRENT_TIME64, at, 2);
  *out = at[1];
  return ok ? (int)at[0] : SQLITE_ERROR;
}

static int vfs_last_error(sqlite3_vfs *vfs, int size, char *out) {
  int64_t at[] = {0};
  if (out && size > 0) {
    *out = 0;
  }
  return vfs_run((EngineVfs *)vfs, ZSQL_VFS_LAST_ERROR, at, 1) ? (int)at[0] : 0;
}

static int vfs_is_guest(const sqlite3_vfs *vfs) {
  return vfs->xOpen == vfs_open;
}

static uint32_t vfs_guest(const sqlite3_vfs *vfs) {
  const EngineVfs *v = (const EngineVfs *)vfs;
  return vfs && vfs_is_guest(vfs) && v->runtime == engine_frame->runtime ? v->guest : 0;
}

static void vfs_end(EngineObject *o) {
  EngineVfs *v = o->pointer;
  sqlite3_vfs_unregister(&v->base);
  v->ended = 1;
  vfs_free(v);
}

/* at: name. Returns the program's own record, or a version, file size, path limit
 * and name to describe a built-in one. */
static void op_vfs_find(int64_t *at) {
  sqlite3_vfs *v = sqlite3_vfs_find(engine_text(at[0]));
  at[0] = v ? vfs_guest(v) : 0;
  at[1] = v ? v->iVersion : 0;
  if (v && !at[0]) {
    at[2] = v->szOsFile;
    at[3] = v->mxPathname;
    at[4] = engine_copy_text(v->zName);
  }
}

/* at: handle, registration, record, name, path limit, whether default, whether it
 * has a 64-bit clock */
static void op_vfs_register(int64_t *at) {
  EngineObject *known = engine_object(at[0], vfs_end);
  if (known) {
    at[0] = sqlite3_vfs_register(&((EngineVfs *)known->pointer)->base, (int)at[5]);
    return;
  }
  const char *name = engine_text(at[3]);
  if (!name || at[4] < 1 || at[4] > 4096) {
    at[0] = SQLITE_MISUSE;
    return;
  }
  EngineVfs *v = calloc(1, sizeof *v + strlen(name) + 1);
  if (!v) {
    at[0] = SQLITE_NOMEM;
    return;
  }
  strcpy(v->name, name);
  v->runtime = engine_frame->runtime;
  v->call = (uint32_t)at[1];
  v->guest = (uint32_t)at[2];
  v->base = (sqlite3_vfs){.iVersion = at[6] ? 2 : 1,
                          .szOsFile = sizeof(EngineFile),
                          .mxPathname = (int)at[4],
                          .zName = v->name,
                          .xOpen = vfs_open,
                          .xDelete = vfs_delete,
                          .xAccess = vfs_access,
                          .xFullPathname = vfs_full_pathname,
                          .xDlOpen = vfs_dl_open,
                          .xDlError = vfs_dl_error,
                          .xDlSym = vfs_dl_symbol,
                          .xDlClose = vfs_dl_close,
                          .xRandomness = vfs_randomness,
                          .xSleep = vfs_sleep,
                          .xCurrentTime = vfs_current_time,
                          .xGetLastError = vfs_last_error,
                          .xCurrentTimeInt64 = vfs_current_time64};
  int rc = sqlite3_vfs_register(&v->base, (int)at[5]);
  if (rc || !engine_object_new(at[0], v, NULL, vfs_end)) {
    sqlite3_vfs_unregister(&v->base);
    free(v);
    rc = rc ? rc : SQLITE_NOMEM;
  }
  at[0] = rc;
}

static void op_vfs_unregister(int64_t *at) {
  EngineObject *o = engine_object(at[0], vfs_end);
  at[0] = o ? sqlite3_vfs_unregister(&((EngineVfs *)o->pointer)->base) : SQLITE_MISUSE;
}

/* at: name, method, size or duration, buffer. The methods of built-in file systems
 * that need no access to files. */
static void op_vfs_method(int64_t *at) {
  sqlite3_vfs *v = sqlite3_vfs_find(engine_text(at[0]));
  int method = (int)at[1], size = (int)at[2];
  if (!v) {
    at[0] = SQLITE_ERROR;
    return;
  }
  switch (method) {
  case ZSQL_VFS_RANDOMNESS:
    at[0] = size > 0 && at[3]
                ? v->xRandomness(v, size, engine_bytes(at[3], (uint64_t)size))
                : 0;
    return;
  case ZSQL_VFS_SLEEP:
    at[0] = v->xSleep(v, size);
    return;
  case ZSQL_VFS_CURRENT_TIME: {
    double time = 0;
    at[0] = v->xCurrentTime(v, &time);
    at[1] = engine_bits(time);
    return;
  }
  case ZSQL_VFS_CURRENT_TIME64: {
    sqlite3_int64 time = 0;
    at[0] = v->iVersion >= 2 && v->xCurrentTimeInt64 ? v->xCurrentTimeInt64(v, &time)
                                                     : SQLITE_ERROR;
    at[1] = time;
    return;
  }
  case ZSQL_VFS_LAST_ERROR:
    at[0] = v->xGetLastError ? v->xGetLastError(v, 0, NULL) : 0;
    return;
  }
  at[0] = SQLITE_MISUSE;
}

/* The main database file for a name that SQLite passed to the program's xOpen. */
static void op_file_object(int64_t *at) {
  EngineFile *f = engine_files;
  while (f && (!at[0] || f->guest_name != at[0])) {
    f = f->next;
  }
  at[0] = f && f->name ? file_guest(sqlite3_database_file_object(f->name)) : 0;
}
