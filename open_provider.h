/* A UTF-16 open accepts only the exact memory name. SQLite takes a BOM in either byte
 * order, independent of the database encoding. */
static int memory_name16(const char *path, size_t n) {
  unsigned short name[9];
  if (n != 16 && n != 18) {
    return 0;
  }
  memcpy(name, path, n);
  int bom = n == 18;
  if (bom && name[0] != 0xfeff && name[0] != 0xfffe) {
    return 0;
  }
  for (int j = 0; j < 8; ++j) {
    int unit = ":memory:"[j];
    if (name[j + bom] != (bom && name[0] == 0xfffe ? unit << 8 : unit)) {
      return 0;
    }
  }
  return 1;
}

/* The connection being opened, for automatic extensions. */
typedef struct {
  StatementConnection *connection;
  ZxRuntime *runtime;
} EngineOpening;

static _Thread_local EngineOpening engine_opening;

/* Accept only names that stay in memory: ":memory:" and "file:" URIs that ask for
 * mode=memory or name ":memory:", with an optional cache parameter. */
static int memory_uri(const char *name) {
  if (strncmp(name, "file:", 5)) {
    return 0;
  }
  const char *query = strchr(name, '?');
  size_t base = query ? (size_t)(query - name) : strlen(name);
  int memory = base == 13 && !strncmp(name + 5, ":memory:", 8);
  for (size_t i = 5; i < base; ++i) {
    if (!strchr("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.:",
                name[i])) {
      return 0;
    }
  }
  while (query) {
    const char *item = query + 1;
    query = strchr(item, '&');
    size_t size = query ? (size_t)(query - item) : strlen(item);
    if (size == 11 && !strncmp(item, "mode=memory", size)) {
      memory = 1;
    } else if (!(size == 12 && !strncmp(item, "cache=shared", size)) &&
               !(size == 13 && !strncmp(item, "cache=private", size))) {
      return 0;
    }
  }
  return memory;
}

/* Whether NAME is a file system of an extension that the app loaded. It is native code
 * itself, so the provider leaves the file name to it. */
static int extension_vfs(const ZxRuntime *r, const char *name) {
  return name && strncmp(name, "unix", 4) && strncmp(name, "win32", 5) &&
         strcmp(name, "memdb") && !extension_refusal(r);
}

static int open_file(SqliteDatabase *db, char *path, int flags) {
  char *base = strrchr(path, '/');
  int read_only = (flags & 7) == SQLITE_OPEN_READONLY;
  if (!base || !valid_name(base + 1, strlen(base + 1))) {
    return SQLITE_CANTOPEN;
  }
  char *root = malloc(strlen(path) + 2);
  db->name = malloc(strlen(base + 1) + 1);
  if (!root || !db->name) {
    free(root);
    return SQLITE_NOMEM;
  }
  strcpy(db->name, base + 1);
  size_t size = (size_t)(base - path);
  memcpy(root, path, size);
  /* Keep the root slash for files directly under / or C:/. */
  if (!size || (size == 2 && path[1] == ':')) {
    root[size++] = '/';
  }
  root[size] = 0;
  if (valid_root(root, size)) {
    sqlite_host_open_at(db, root, db->name, read_only,
                        (flags & SQLITE_OPEN_CREATE) != 0, 0);
  }
  free(root);
  return db->state == SQLITE_DATABASE_READY ? SQLITE_OK
         : db->connection && sqlite3_errcode(db->connection)
             ? sqlite3_errcode(db->connection)
             : SQLITE_CANTOPEN;
}

/* Open NAME and keep the connection at HANDLE when it is not zero. The name must
 * stay in memory, use a file system written in ZX or be a checked absolute path. */
static ZxValue connection_start(ZxRuntime *r, char *name, int wide, int flags,
                                const char *vfs, uint32_t handle, int *system_error) {
  const int allowed = SQLITE_OPEN_READONLY | SQLITE_OPEN_READWRITE |
                      SQLITE_OPEN_CREATE | SQLITE_OPEN_URI | SQLITE_OPEN_MEMORY |
                      SQLITE_OPEN_NOMUTEX | SQLITE_OPEN_FULLMUTEX |
                      SQLITE_OPEN_SHAREDCACHE | SQLITE_OPEN_PRIVATECACHE |
                      SQLITE_OPEN_NOFOLLOW
#ifdef SQLITE_OPEN_EXRESCODE
                      | SQLITE_OPEN_EXRESCODE
#endif
      ;
  int access = flags & 7;
  if ((flags & ~allowed) ||
      (access != SQLITE_OPEN_READONLY && access != SQLITE_OPEN_READWRITE &&
       access != (SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE))) {
    return zx_number(SQLITE_MISUSE);
  }
  StatementConnection *c = connection_new(r);
  if (!c) {
    return zx_number(SQLITE_NOMEM);
  }
  ZxValue result = zx_userdata(r, &c_connection, c, zx_void());
  ZxRoots roots = {r->roots, &result, 1};
  r->roots = &roots;
  EngineOpening outer = engine_opening;
  if (handle) {
    engine_handle(handle, result);
    engine_opening = (EngineOpening){c, r};
  }
  SqliteDatabase *db = &c->db;
  sqlite3_vfs *files = sqlite3_vfs_find(vfs);
  int rc = SQLITE_CANTOPEN;
  int plain = !(flags & SQLITE_OPEN_URI) || strncmp(name, "file:", 5);
  int memdb = vfs && !strcmp(vfs, "memdb");
  int memory = plain
                   ? !strcmp(name, ":memory:") || memdb || (flags & SQLITE_OPEN_MEMORY)
                   : memory_uri(name);
  if (wide) {
    if (memory_name16(name, (size_t)wide)) {
      c->memory = 1;
      rc = sqlite3_open16(name, &db->connection);
    }
  } else if (files && vfs_is_guest(files)
                 ? !strchr(name, '%') && !strstr(name, "vfs=") && !strstr(name, "mode=")
                 : memory && (!vfs || memdb)) {
    c->memory = !vfs_is_guest(files);
    c->readonly = access == SQLITE_OPEN_READONLY;
    rc = sqlite3_open_v2(name, &db->connection, flags, vfs);
  } else if (files && extension_vfs(r, vfs)) {
    c->readonly = access == SQLITE_OPEN_READONLY;
    rc = sqlite3_open_v2(name, &db->connection, flags, vfs);
  } else if (!vfs && plain) {
    rc = open_file(db, name, flags);
#ifdef SQLITE_OPEN_EXRESCODE
    if (!rc && (flags & SQLITE_OPEN_EXRESCODE)) {
      sqlite3_extended_result_codes(db->connection, 1);
    }
#endif
  }
  engine_opening = outer;
  *system_error =
      db->connection ? sqlite3_system_errno(db->connection) : db->open_errno;
  rc = connection_prepare(c, rc);
  r->roots = roots.parent;
  return rc ? zx_number(rc) : result;
}

/* at: name, flags, file system, handle, whether the name is UTF-16, returns the result
 * code and in the last slot the system's error number */
static void op_open(int64_t *at) {
  int wide = at[0] && at[4] ? (int)engine_units(at[0]) : 0;
  char *name = at[4] ? engine_text16(at[0]) : engine_text(at[0]);
  uint32_t handle = (uint32_t)at[3];
  int error = 0;
  if (!name || (at[4] && !wide)) {
    at[0] = SQLITE_CANTOPEN;
    at[4] = 0;
    return;
  }
  ZxValue result = connection_start(engine_frame->runtime, name, wide, (int)at[1],
                                    engine_text(at[2]), handle, &error);
  at[4] = error;
  at[0] = result.type == ZX_NUMBER ? (int64_t)result.number : SQLITE_OK;
}
