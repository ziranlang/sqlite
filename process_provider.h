/* Engine-wide settings, mutexes, automatic extensions, snapshots and opening. */

/* ---- connections and statements ---- */

/* at: connection, kind, value, flags */
static void op_connection(int64_t *at) {
  sqlite3 *db = engine_database(at[0]);
  if (!db) {
    at[0] = SQLITE_MISUSE;
  } else if (at[1] == ZSQL_CONNECTION_MUTEX) {
    at[0] = sqlite3_db_mutex(db) != NULL;
  } else if (at[1] == ZSQL_CONNECTION_LOAD_EXTENSION) {
    int refused = at[2] ? connection_refuse(engine_connection(at[0])) : SQLITE_OK;
    at[0] = refused ? refused : extension_enable(db, at[2] != 0);
  } else {
#if SQLITE_VERSION_NUMBER >= 3050000
    ENGINE_NEED(sqlite3_setlk_timeout, "sqlite3_setlk_timeout");
    at[0] = sqlite3_setlk_timeout(db, (int)at[2], (int)at[3]);
#else
    engine_missing("sqlite3_setlk_timeout");
#endif
  }
}

/* at: statement, kind, other statement */
static void op_statement(int64_t *at) {
  Statement *s = engine_statement(at[0]);
  int kind = (int)at[1];
  if (!s) {
    /* A missing statement is expired and has no text. */
    at[0] = kind == ZSQL_STATEMENT_EXPIRED    ? 1
            : kind == ZSQL_STATEMENT_TRANSFER ? SQLITE_MISUSE
                                              : 0;
    return;
  }
  if (kind == ZSQL_STATEMENT_NORMALIZED_SQL) {
#if defined(SQLITE_ENABLE_NORMALIZE)
    ENGINE_NEED(sqlite3_normalized_sql, "SQLITE_ENABLE_NORMALIZE");
    at[0] = engine_copy_text(sqlite3_normalized_sql(s->stmt));
    return;
#else
    engine_missing("SQLITE_ENABLE_NORMALIZE");
#endif
  }
#ifndef SQLITE_OMIT_DEPRECATED
  ENGINE_NEED(sqlite3_expired, "deprecated interfaces");
  if (kind == ZSQL_STATEMENT_EXPIRED) {
    at[0] = sqlite3_expired(s->stmt);
    return;
  }
  Statement *to = engine_statement(at[2]);
  at[0] = to ? sqlite3_transfer_bindings(s->stmt, to->stmt) : SQLITE_MISUSE;
#else
  engine_missing("deprecated interfaces");
#endif
}

/* ---- settings of the whole engine ---- */

/* Restarting SQLite under an open connection is undefined, also for connections
 * of the host and other images. They all hold engine memory. */
static int engine_idle(void) {
  return sqlite3_memory_used() == 0;
}

/* at: kind, type of the directory, path */
static void op_global(int64_t *at) {
  int64_t value = at[1];
  switch (at[0]) {
  case ZSQL_GLOBAL_INITIALIZE:
    at[0] = sqlite3_initialize();
    break;
  case ZSQL_GLOBAL_SHUTDOWN:
    at[0] = engine_idle() ? sqlite3_shutdown() : SQLITE_BUSY;
    break;
  case ZSQL_GLOBAL_OS_INIT:
#ifdef ENGINE_WEAK
    ENGINE_NEED(sqlite3_os_init, "sqlite3_os_init");
    at[0] = engine_idle() ? sqlite3_os_init() : SQLITE_BUSY;
    break;
#else
    engine_missing("sqlite3_os_init");
#endif
  case ZSQL_GLOBAL_OS_END:
#ifdef ENGINE_WEAK
    ENGINE_NEED(sqlite3_os_end, "sqlite3_os_end");
    at[0] = engine_idle() ? sqlite3_os_end() : SQLITE_BUSY;
    break;
#else
    engine_missing("sqlite3_os_end");
#endif
#ifndef SQLITE_OMIT_SHARED_CACHE
  case ZSQL_GLOBAL_SHARED_CACHE:
    ENGINE_NEED(sqlite3_enable_shared_cache, "shared cache");
    at[0] = sqlite3_enable_shared_cache((int)value);
    break;
#endif
#ifndef SQLITE_OMIT_DEPRECATED
  case ZSQL_GLOBAL_SOFT_HEAP_LIMIT:
    ENGINE_NEED(sqlite3_soft_heap_limit, "deprecated interfaces");
    sqlite3_soft_heap_limit((int)value);
    break;
#endif
  case ZSQL_GLOBAL_SOFT_HEAP_LIMIT64:
    at[0] = sqlite3_soft_heap_limit64(value);
    break;
  case ZSQL_GLOBAL_HARD_HEAP_LIMIT64:
    at[0] = sqlite3_hard_heap_limit64(value);
    break;
  case ZSQL_GLOBAL_DIRECTORY8:
  case ZSQL_GLOBAL_DIRECTORY16:
#ifdef _WIN32
    at[0] =
        at[0] == ZSQL_GLOBAL_DIRECTORY8
            ? sqlite3_win32_set_directory8((unsigned long)value, engine_text(at[2]))
            : sqlite3_win32_set_directory16((unsigned long)value, engine_text16(at[2]));
    break;
#else
    engine_missing("the directory calls of Windows");
#endif
  default:
    at[0] = SQLITE_MISUSE;
  }
}

/* The program that asked for the log on this thread. */
static _Thread_local struct {
  ZxRuntime *runtime;
  uint32_t guest;
} engine_log;

static void log_message(void *data, int code, const char *text) {
  (void)data;
  if (engine_frame && engine_frame->runtime == engine_log.runtime) {
    int64_t at[] = {code, engine_copy_text(text)};
    uint32_t copy = (uint32_t)at[1];
    engine_run(engine_log.guest, ZSQL_EVENT, at, 2);
    engine_release(copy);
  }
}

/* at: operation, two integers or addresses. Pointer-bearing operations that would
 * replace the host's allocator, mutexes or page cache are refused. */
static void op_config(int64_t *at) {
  int op = (int)at[0], a = (int)at[1], b = (int)at[2];
  int rc = SQLITE_ERROR;
  switch (op) {
  case SQLITE_CONFIG_MULTITHREAD:
  case SQLITE_CONFIG_SERIALIZED:
    rc = sqlite3_config(op);
    break;
  case SQLITE_CONFIG_MEMSTATUS:
  case SQLITE_CONFIG_URI:
  case SQLITE_CONFIG_COVERING_INDEX_SCAN:
  case SQLITE_CONFIG_STMTJRNL_SPILL:
  case SQLITE_CONFIG_SMALL_MALLOC:
  case SQLITE_CONFIG_SORTERREF_SIZE:
    rc = sqlite3_config(op, a);
    break;
  case SQLITE_CONFIG_PMASZ:
    rc = sqlite3_config(op, (unsigned)a);
    break;
  case SQLITE_CONFIG_LOOKASIDE:
    rc = sqlite3_config(op, a, b);
    break;
  case SQLITE_CONFIG_MMAP_SIZE:
    rc = sqlite3_config(op, (sqlite3_int64)at[1], (sqlite3_int64)at[2]);
    break;
  case SQLITE_CONFIG_MEMDB_MAXSIZE:
    rc = sqlite3_config(op, (sqlite3_int64)at[1]);
    break;
  case SQLITE_CONFIG_PCACHE_HDRSZ: {
    int size = 0;
    rc = sqlite3_config(op, &size);
    if (!rc) {
      engine_store(at[1], &size, sizeof size);
    }
    break;
  }
  case SQLITE_CONFIG_LOG:
    engine_bytes(at[1], 4);
    rc = sqlite3_config(op, at[1] ? log_message : NULL, NULL);
    if (!rc) {
      engine_log.runtime = at[1] ? engine_frame->runtime : NULL;
      engine_log.guest = (uint32_t)at[1];
    }
    break;
  }
  at[0] = rc;
}

/* The program has formatted the message. */
static void op_log(int64_t *at) {
  const char *text = engine_text(at[1]);
  sqlite3_log((int)at[0], "%s", text ? text : "");
}

static void op_randomness(int64_t *at) {
  int size = (int)at[0];
  if (size <= 0 || !at[1]) {
    sqlite3_randomness(0, NULL);
  } else {
    sqlite3_randomness(size, engine_bytes(at[1], (uint64_t)size));
  }
}

/* at: operation, connection, two integers */
static void op_test_control(int64_t *at) {
  int op = (int)at[0], x = (int)at[2];
  sqlite3 *db = engine_database(at[1]);
  switch (op) {
  case SQLITE_TESTCTRL_PRNG_SAVE:
  case SQLITE_TESTCTRL_PRNG_RESTORE:
  case SQLITE_TESTCTRL_BYTEORDER:
#ifdef SQLITE_TESTCTRL_ISINIT
  case SQLITE_TESTCTRL_ISINIT:
#endif
    at[0] = sqlite3_test_control(op);
    return;
  case SQLITE_TESTCTRL_ASSERT:
  case SQLITE_TESTCTRL_ALWAYS:
    at[0] = sqlite3_test_control(op, x);
    return;
#ifdef SQLITE_TESTCTRL_PRNG_SEED
  case SQLITE_TESTCTRL_PRNG_SEED:
    at[0] = sqlite3_test_control(op, x, db);
    return;
#endif
  case SQLITE_TESTCTRL_OPTIMIZATIONS:
    at[0] = db ? sqlite3_test_control(op, db, x) : SQLITE_MISUSE;
    return;
#ifdef SQLITE_TESTCTRL_INTERNAL_FUNCTIONS
  case SQLITE_TESTCTRL_INTERNAL_FUNCTIONS:
    at[0] = db ? sqlite3_test_control(op, db) : SQLITE_MISUSE;
    return;
#endif
  }
  at[0] = SQLITE_ERROR;
}

static void mutex_release(EngineObject *o) {
  sqlite3_mutex_free(o->pointer);
}

/* Static mutexes have no destructor. */
static void mutex_forget(EngineObject *o) {
  (void)o;
}

/* at: operation, mutex or connection handle or a type, handle of a new mutex. The
 * static mutexes of the engine stay out of reach. Those for applications do not. */
static void op_mutex(int64_t *at) {
  int op = (int)at[0], type = (int)at[1];
  ENGINE_NEED(sqlite3_mutex_alloc, "mutexes");
  if (op == ZSQL_MUTEX_ALLOC) {
    int dynamic = type == SQLITE_MUTEX_FAST || type == SQLITE_MUTEX_RECURSIVE;
    sqlite3_mutex *mutex = dynamic || (type >= SQLITE_MUTEX_STATIC_APP1 &&
                                       type <= SQLITE_MUTEX_STATIC_APP3)
                               ? sqlite3_mutex_alloc(type)
                               : NULL;
    at[0] = mutex && engine_object_new(at[2], mutex, NULL,
                                       dynamic ? mutex_release : mutex_forget);
    return;
  }
  sqlite3 *db = engine_database(at[1]);
  EngineObject *o = engine_object(at[1], mutex_release);
  if (op == ZSQL_MUTEX_FREE) {
    at[0] = o ? SQLITE_OK : SQLITE_MISUSE;
    if (o) {
      object_end(o);
    }
    return;
  }
  o = o ? o : engine_object(at[1], mutex_forget);
  sqlite3_mutex *mutex = db ? sqlite3_db_mutex(db) : o ? o->pointer : NULL;
  at[0] = SQLITE_OK;
  if (op == ZSQL_MUTEX_ENTER) {
    sqlite3_mutex_enter(mutex);
  } else if (op == ZSQL_MUTEX_TRY) {
    at[0] = sqlite3_mutex_try(mutex);
  } else if (op == ZSQL_MUTEX_HELD || op == ZSQL_MUTEX_NOT_HELD) {
#ifdef ENGINE_WEAK
    ENGINE_NEED(sqlite3_mutex_held, "SQLITE_DEBUG");
    at[0] = op == ZSQL_MUTEX_HELD ? sqlite3_mutex_held(mutex)
                                  : sqlite3_mutex_notheld(mutex);
#else
    engine_missing("SQLITE_DEBUG");
#endif
  } else {
    sqlite3_mutex_leave(mutex);
  }
}

/* ---- automatic extensions ---- */

/* SQLite tells automatic extensions apart by their function pointer. Each ZX
 * extension takes one of these and only sees connections that its own image opens. */
enum { ENGINE_AUTO = 8 };

static _Thread_local struct {
  ZxRuntime *runtime;
  uint32_t guest;
} engine_auto[ENGINE_AUTO];

static int auto_run(int index, sqlite3 *db, char **error) {
  StatementConnection *c = engine_opening.connection;
  uint32_t guest = engine_auto[index].guest;
  if (!c || !guest || !engine_frame ||
      engine_frame->runtime != engine_opening.runtime ||
      engine_auto[index].runtime != engine_opening.runtime) {
    return SQLITE_OK;
  }
  c->db.connection = db;
  int rc = connection_rules(c);
  int64_t at[] = {0, 0};
  if (!rc) {
    rc = engine_run(guest, ZSQL_EVENT, at, 2) ? (int)at[0] : SQLITE_ERROR;
  }
  const char *text = engine_peek(at[1]);
  if (text) {
    *error = sqlite3_mprintf("%s", text);
    engine_release((uint32_t)at[1]);
  }
  return rc;
}

#define ENGINE_AUTO_ENTRIES(X) X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7)
#define ENGINE_AUTO_ENTRY(i)                                                           \
  static int auto_entry_##i(sqlite3 *db, char **error,                                 \
                            const struct sqlite3_api_routines *api) {                  \
    (void)api;                                                                         \
    return auto_run(i, db, error);                                                     \
  }
ENGINE_AUTO_ENTRIES(ENGINE_AUTO_ENTRY)
#undef ENGINE_AUTO_ENTRY

/* at: operation, registration. A cancelled registration returns in at[1]. */
static void op_auto_extension(int64_t *at) {
#define ENGINE_AUTO_NAME(i) (void (*)(void)) auto_entry_##i,
  static void (*const entries[])(void) = {ENGINE_AUTO_ENTRIES(ENGINE_AUTO_NAME)};
#undef ENGINE_AUTO_NAME
  int op = (int)at[0], found = -1;
  uint32_t guest = (uint32_t)at[1];
  ZxRuntime *r = engine_frame->runtime;
  if (op == ZSQL_AUTO_RESET) {
    sqlite3_reset_auto_extension();
    memset(engine_auto, 0, sizeof engine_auto);
    at[0] = SQLITE_OK;
    return;
  }
  for (int i = ENGINE_AUTO; i-- > 0;) {
    int own = engine_auto[i].runtime == r;
    if (own && engine_auto[i].guest == guest) {
      found = i;
      break;
    }
    if (op == ZSQL_AUTO_ADD && (!own || !engine_auto[i].guest)) {
      found = i;
    }
  }
  if (found < 0) {
    at[0] = op == ZSQL_AUTO_ADD ? SQLITE_NOMEM : 0;
    return;
  }
  if (op == ZSQL_AUTO_ADD) {
    engine_bytes(guest, 4);
    engine_auto[found].runtime = r;
    engine_auto[found].guest = guest;
    at[0] = sqlite3_auto_extension(entries[found]);
  } else {
    at[0] = sqlite3_cancel_auto_extension(entries[found]);
    engine_auto[found].guest = 0;
  }
}

/* ---- native extensions ---- */

/* at: connection, file, entry point. Returns the message of a failure in at[1]. */
static void op_load_extension(int64_t *at) {
  StatementConnection *c = engine_connection(at[0]);
  const char *file = engine_text(at[1]);
  char *message = NULL;
  int rc = c && file ? connection_refuse(c) : SQLITE_MISUSE;
  if (rc == SQLITE_AUTH) {
    message = sqlite3_mprintf("%s", c->notice);
  }
#if EXTENSION_HOST
  if (!rc) {
    rc = sqlite3_load_extension(c->db.connection, file, engine_text(at[2]), &message);
  }
#endif
  at[0] = rc;
  at[1] = engine_copy_text(message);
  sqlite3_free(message);
}

/* ---- snapshots ---- */

#if defined(SQLITE_ENABLE_SNAPSHOT)
static void snapshot_release(EngineObject *o) {
  sqlite3_snapshot_free(o->pointer);
}
#endif

/* at: operation, connection or first snapshot, schema, snapshot handle */
static void op_snapshot(int64_t *at) {
#if defined(SQLITE_ENABLE_SNAPSHOT)
  ENGINE_NEED(sqlite3_snapshot_get, "SQLITE_ENABLE_SNAPSHOT");
  int op = (int)at[0];
  if (op == ZSQL_SNAPSHOT_CMP) {
    EngineObject *a = engine_object(at[1], snapshot_release);
    EngineObject *b = engine_object(at[3], snapshot_release);
    at[0] = a && b ? sqlite3_snapshot_cmp(a->pointer, b->pointer) : 0;
    return;
  }
  sqlite3 *db = engine_database(at[1]);
  const char *schema = engine_text(at[2]);
  if (!db) {
    at[0] = SQLITE_MISUSE;
  } else if (op == ZSQL_SNAPSHOT_GET) {
    sqlite3_snapshot *snapshot = NULL;
    at[0] = sqlite3_snapshot_get(db, schema, &snapshot);
    if (!at[0] && !engine_object_new(at[3], snapshot, NULL, snapshot_release)) {
      sqlite3_snapshot_free(snapshot);
      at[0] = SQLITE_NOMEM;
    }
  } else if (op == ZSQL_SNAPSHOT_OPEN) {
    EngineObject *o = engine_object(at[3], snapshot_release);
    at[0] = o ? sqlite3_snapshot_open(db, schema, o->pointer) : SQLITE_MISUSE;
  } else {
    at[0] = sqlite3_snapshot_recover(db, schema);
  }
#else
  (void)at;
  engine_missing("SQLITE_ENABLE_SNAPSHOT");
#endif
}

/* ---- file names and controls ---- */

static void op_db_filename(int64_t *at) {
  sqlite3 *db = engine_database(at[0]);
  const char *schema = engine_text(at[1]);
  at[0] = db ? filename_copy(sqlite3_db_filename(db, schema ? schema : "main")) : 0;
}

/* at: connection, schema, operation, argument. Only operations whose argument has a
 * known plain layout cross the provider. */
static void op_file_control(int64_t *at) {
  StatementConnection *c = engine_connection(at[0]);
  if (!c) {
    at[0] = SQLITE_MISUSE;
    return;
  }
  sqlite3 *db = c->db.connection;
  const char *schema = engine_text(at[1]);
  int op = (int)at[2];
  int64_t address = at[3];
  int bare = op == SQLITE_FCNTL_SYNC_OMITTED || op > 100;
#ifdef SQLITE_FCNTL_RESET_CACHE
  bare |= op == SQLITE_FCNTL_RESET_CACHE;
#endif
  if (!address && !bare) {
    at[0] = SQLITE_MISUSE;
    return;
  }
  switch (op) {
  case SQLITE_FCNTL_LOCKSTATE:
  case SQLITE_FCNTL_LAST_ERRNO:
  case SQLITE_FCNTL_CHUNK_SIZE:
  case SQLITE_FCNTL_PERSIST_WAL:
  case SQLITE_FCNTL_POWERSAFE_OVERWRITE:
  case SQLITE_FCNTL_HAS_MOVED:
#ifdef SQLITE_FCNTL_LOCK_TIMEOUT
  case SQLITE_FCNTL_LOCK_TIMEOUT:
#endif
#ifdef SQLITE_FCNTL_DATA_VERSION
  case SQLITE_FCNTL_DATA_VERSION:
#endif
#ifdef SQLITE_FCNTL_RESERVE_BYTES
  case SQLITE_FCNTL_RESERVE_BYTES:
#endif
#ifdef SQLITE_FCNTL_EXTERNAL_READER
  case SQLITE_FCNTL_EXTERNAL_READER:
#endif
  {
    int value = 0;
    memcpy(&value, engine_bytes(address, sizeof value), sizeof value);
    at[0] = sqlite3_file_control(db, schema, op, &value);
    engine_store(address, &value, sizeof value);
    return;
  }
  case SQLITE_FCNTL_SIZE_HINT:
  case SQLITE_FCNTL_MMAP_SIZE:
#ifdef SQLITE_FCNTL_SIZE_LIMIT
  case SQLITE_FCNTL_SIZE_LIMIT:
#endif
  {
    sqlite3_int64 value = 0;
    memcpy(&value, engine_bytes(address, sizeof value), sizeof value);
    at[0] = sqlite3_file_control(db, schema, op, &value);
    engine_store(address, &value, sizeof value);
    return;
  }
  case SQLITE_FCNTL_VFSNAME:
  case SQLITE_FCNTL_TEMPFILENAME: {
    char *text = NULL;
    at[0] = sqlite3_file_control(db, schema, op, &text);
    uint32_t copy = engine_copy_text(text);
    sqlite3_free(text);
    engine_store_pointer(address, copy);
    return;
  }
  case SQLITE_FCNTL_FILE_POINTER:
  case SQLITE_FCNTL_JOURNAL_POINTER: {
    sqlite3_file *file = NULL;
    at[0] = sqlite3_file_control(db, schema, op, &file);
    engine_store_pointer(address, file_guest(file));
    return;
  }
  case SQLITE_FCNTL_VFS_POINTER: {
    sqlite3_vfs *vfs = NULL;
    at[0] = sqlite3_file_control(db, schema, op, &vfs);
    engine_store_pointer(address, vfs_guest(vfs));
    return;
  }
#ifdef SQLITE_FCNTL_RESET_CACHE
  case SQLITE_FCNTL_RESET_CACHE:
#endif
  case SQLITE_FCNTL_SYNC_OMITTED:
    at[0] = sqlite3_file_control(db, schema, op, NULL);
    return;
  default:
    /* A file system written in ZX receives its own operations unchanged. */
    if (op > 100) {
      int64_t argument = address;
      at[0] = sqlite3_file_control(db, schema, op, &argument);
      return;
    }
    at[0] = SQLITE_NOTFOUND;
  }
}
