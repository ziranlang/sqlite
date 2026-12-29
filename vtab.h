#ifndef ZIRAN_SQLITE_VTAB_H
#define ZIRAN_SQLITE_VTAB_H

/* Virtual tables and R*Tree queries. Included by ziran_sqlite.h, after functions.h. */
#define SQLITE_INDEX_CONSTRAINT_EQ 2
#define SQLITE_INDEX_CONSTRAINT_GT 4
#define SQLITE_INDEX_CONSTRAINT_LE 8
#define SQLITE_INDEX_CONSTRAINT_LT 16
#define SQLITE_INDEX_CONSTRAINT_GE 32
#define SQLITE_INDEX_CONSTRAINT_MATCH 64
#define SQLITE_INDEX_CONSTRAINT_LIKE 65
#define SQLITE_INDEX_CONSTRAINT_GLOB 66
#define SQLITE_INDEX_CONSTRAINT_REGEXP 67
#define SQLITE_INDEX_CONSTRAINT_NE 68
#define SQLITE_INDEX_CONSTRAINT_ISNOT 69
#define SQLITE_INDEX_CONSTRAINT_ISNOTNULL 70
#define SQLITE_INDEX_CONSTRAINT_ISNULL 71
#define SQLITE_INDEX_CONSTRAINT_IS 72
#define SQLITE_INDEX_CONSTRAINT_LIMIT 73
#define SQLITE_INDEX_CONSTRAINT_OFFSET 74
#define SQLITE_INDEX_CONSTRAINT_FUNCTION 150
#define SQLITE_INDEX_SCAN_UNIQUE 1
#define SQLITE_INDEX_SCAN_HEX 2
#define SQLITE_VTAB_CONSTRAINT_SUPPORT 1
#define SQLITE_VTAB_INNOCUOUS 2
#define SQLITE_VTAB_DIRECTONLY 3
#define SQLITE_VTAB_USES_ALL_SCHEMAS 4
#define SQLITE_ROLLBACK 1
#define SQLITE_FAIL 3
#define SQLITE_REPLACE 5
#define NOT_WITHIN 0
#define PARTLY_WITHIN 1
#define FULLY_WITHIN 2

typedef struct sqlite3_module sqlite3_module;

typedef struct sqlite3_vtab {
  const sqlite3_module *pModule;
  int nRef;
  char *zErrMsg;
} sqlite3_vtab;

typedef struct sqlite3_vtab_cursor {
  sqlite3_vtab *pVtab;
} sqlite3_vtab_cursor;

struct sqlite3_index_constraint {
  int iColumn;
  unsigned char op;
  unsigned char usable;
  int iTermOffset;
};

struct sqlite3_index_orderby {
  int iColumn;
  unsigned char desc;
};

struct sqlite3_index_constraint_usage {
  int argvIndex;
  unsigned char omit;
};

typedef struct sqlite3_index_info {
  int nConstraint;
  struct sqlite3_index_constraint *aConstraint;
  int nOrderBy;
  struct sqlite3_index_orderby *aOrderBy;
  struct sqlite3_index_constraint_usage *aConstraintUsage;
  int idxNum;
  char *idxStr;
  int needToFreeIdxStr;
  int orderByConsumed;
  double estimatedCost;
  sqlite3_int64 estimatedRows;
  int idxFlags;
  sqlite3_uint64 colUsed;
} sqlite3_index_info;

/* xShadowName receives no table or connection, so the provider cannot route it. */
struct sqlite3_module {
  int iVersion;
  int (*xCreate)(sqlite3 *, void *, int, const char *const *, sqlite3_vtab **, char **);
  int (*xConnect)(sqlite3 *, void *, int, const char *const *, sqlite3_vtab **,
                  char **);
  int (*xBestIndex)(sqlite3_vtab *, sqlite3_index_info *);
  int (*xDisconnect)(sqlite3_vtab *);
  int (*xDestroy)(sqlite3_vtab *);
  int (*xOpen)(sqlite3_vtab *, sqlite3_vtab_cursor **);
  int (*xClose)(sqlite3_vtab_cursor *);
  int (*xFilter)(sqlite3_vtab_cursor *, int, const char *, int, sqlite3_value **);
  int (*xNext)(sqlite3_vtab_cursor *);
  int (*xEof)(sqlite3_vtab_cursor *);
  int (*xColumn)(sqlite3_vtab_cursor *, sqlite3_context *, int);
  int (*xRowid)(sqlite3_vtab_cursor *, sqlite3_int64 *);
  int (*xUpdate)(sqlite3_vtab *, int, sqlite3_value **, sqlite3_int64 *);
  int (*xBegin)(sqlite3_vtab *);
  int (*xSync)(sqlite3_vtab *);
  int (*xCommit)(sqlite3_vtab *);
  int (*xRollback)(sqlite3_vtab *);
  int (*xFindFunction)(sqlite3_vtab *, int, const char *,
                       void (**)(sqlite3_context *, int, sqlite3_value **), void **);
  int (*xRename)(sqlite3_vtab *, const char *);
  int (*xSavepoint)(sqlite3_vtab *, int);
  int (*xRelease)(sqlite3_vtab *, int);
  int (*xRollbackTo)(sqlite3_vtab *, int);
  int (*xShadowName)(const char *);
  int (*xIntegrity)(sqlite3_vtab *, const char *, const char *, int, char **);
};

typedef struct ZsqlModule {
  ZsqlCall call;
  const sqlite3_module *module;
} ZsqlModule;

/* The description that a program passes back while xBestIndex runs. */
typedef struct ZsqlIndex {
  sqlite3_index_info info;
  int64_t id;
  ZsqlName *names;
  sqlite3_value *values;
} ZsqlIndex;

/* The slots of a description, as in vtab_provider.h. */
enum {
  ZSQL_CELL_CONSTRAINTS,
  ZSQL_CELL_ORDERS,
  ZSQL_CELL_COLUMNS,
  ZSQL_CELL_NUMBER,
  ZSQL_CELL_TEXT,
  ZSQL_CELL_TEXT_OWNED,
  ZSQL_CELL_ORDERED,
  ZSQL_CELL_COST,
  ZSQL_CELL_ROWS,
  ZSQL_CELL_FLAGS,
  ZSQL_CELL_HEADER
};

static inline int zsql_best_index(const sqlite3_module *m, sqlite3_vtab *table,
                                  int64_t id, int64_t *cells) {
  int terms = (int)cells[ZSQL_CELL_CONSTRAINTS], orders = (int)cells[ZSQL_CELL_ORDERS];
  ZsqlIndex *index = calloc(1, sizeof(ZsqlIndex));
  if (!index) {
    return SQLITE_NOMEM;
  }
  sqlite3_index_info *info = &index->info;
  index->id = id;
  info->nConstraint = terms;
  info->nOrderBy = orders;
  info->aConstraint =
      calloc((size_t)terms + 1, sizeof(struct sqlite3_index_constraint));
  info->aConstraintUsage =
      calloc((size_t)terms + 1, sizeof(struct sqlite3_index_constraint_usage));
  info->aOrderBy = calloc((size_t)orders + 1, sizeof(struct sqlite3_index_orderby));
  info->colUsed = (sqlite3_uint64)cells[ZSQL_CELL_COLUMNS];
  info->estimatedCost = zsql_double(cells[ZSQL_CELL_COST]);
  info->estimatedRows = cells[ZSQL_CELL_ROWS];
  int rc = SQLITE_NOMEM;
  if (info->aConstraint && info->aConstraintUsage && info->aOrderBy) {
    int64_t *cell = cells + ZSQL_CELL_HEADER;
    for (int i = 0; i < terms; i++, cell += 5) {
      info->aConstraint[i].iColumn = (int)cell[0];
      info->aConstraint[i].op = (unsigned char)cell[1];
      info->aConstraint[i].usable = (unsigned char)cell[2];
    }
    for (int i = 0; i < orders; i++, cell += 2) {
      info->aOrderBy[i].iColumn = (int)cell[0];
      info->aOrderBy[i].desc = (unsigned char)cell[1];
    }
    rc = m->xBestIndex(table, info);
    cell = cells + ZSQL_CELL_HEADER;
    for (int i = 0; i < terms; i++, cell += 5) {
      cell[3] = info->aConstraintUsage[i].argvIndex;
      cell[4] = info->aConstraintUsage[i].omit;
    }
    cells[ZSQL_CELL_NUMBER] = info->idxNum;
    cells[ZSQL_CELL_TEXT] = ZSQL_ADDRESS(info->idxStr);
    cells[ZSQL_CELL_TEXT_OWNED] = info->needToFreeIdxStr;
    cells[ZSQL_CELL_ORDERED] = info->orderByConsumed;
    cells[ZSQL_CELL_COST] = zsql_bits(info->estimatedCost);
    cells[ZSQL_CELL_ROWS] = info->estimatedRows;
    cells[ZSQL_CELL_FLAGS] = info->idxFlags;
  }
  free(info->aConstraint);
  free(info->aConstraintUsage);
  free(info->aOrderBy);
  zsql_free_names(index->names);
  zsql_free_values(index->values);
  free(index);
  return rc;
}

/* A registration for each function and pointer that xFindFunction returns. */
static inline ZsqlCall *zsql_found_function(ZsqlCall *c, void (*function)(void),
                                            void *app) {
  for (ZsqlCall *known = c->next; known; known = known->next) {
    if (known->f[0] == function && known->app == app) {
      return known;
    }
  }
  ZsqlCall *found =
      zsql_registration(zxv_callback(zsql_function_run), c->db, app, NULL);
  if (found) {
    found->f[0] = function;
    found->next = c->next;
    c->next = found;
  }
  return found;
}

static inline void zsql_vtab_message(sqlite3_vtab *table, int64_t *slot) {
  *slot = ZSQL_ADDRESS(table->zErrMsg);
  table->zErrMsg = NULL;
}

static inline void zsql_table_event(ZsqlCall *c, const sqlite3_module *m, int event,
                                    int64_t *at) {
  sqlite3_vtab *table = ZSQL_POINTER(sqlite3_vtab *, at[0]);
  int number = (int)at[1];
  int64_t *message = at + 2;
  switch (event) {
  case ZSQL_VTAB_BEST_INDEX:
    message = at + 3;
    at[0] = zsql_best_index(m, table, at[1], ZSQL_POINTER(int64_t *, at[2]));
    break;
  case ZSQL_VTAB_OPEN: {
    sqlite3_vtab_cursor *cursor = NULL;
    at[0] = m->xOpen(table, &cursor);
    if (cursor) {
      cursor->pVtab = table;
    }
    at[1] = ZSQL_ADDRESS(cursor);
    break;
  }
  case ZSQL_VTAB_UPDATE: {
    sqlite3_int64 row = at[3];
    sqlite3_value **values = zsql_borrow(number, at[2]);
    message = at + 4;
    at[0] = values ? m->xUpdate(table, number, values, &row) : SQLITE_NOMEM;
    at[3] = row;
    zsql_return(number, values);
    break;
  }
  case ZSQL_VTAB_BEGIN:
    at[0] = m->xBegin(table);
    break;
  case ZSQL_VTAB_SYNC:
    at[0] = m->xSync(table);
    break;
  case ZSQL_VTAB_COMMIT:
    at[0] = m->xCommit(table);
    break;
  case ZSQL_VTAB_ROLLBACK:
    at[0] = m->xRollback(table);
    break;
  case ZSQL_VTAB_SAVEPOINT:
    at[0] = m->xSavepoint(table, number);
    break;
  case ZSQL_VTAB_RELEASE_SAVEPOINT:
    at[0] = m->xRelease(table, number);
    break;
  case ZSQL_VTAB_ROLLBACK_TO:
    at[0] = m->xRollbackTo(table, number);
    break;
  case ZSQL_VTAB_FIND_FUNCTION: {
    ZsqlFunction function = NULL;
    void *app = NULL;
    message = at + 4;
    at[0] =
        m->xFindFunction(table, number, ZSQL_POINTER(char *, at[2]), &function, &app);
    if (at[0]) {
      at[3] = ZSQL_ADDRESS(zsql_found_function(c, (void (*)(void))function, app));
    }
    break;
  }
  case ZSQL_VTAB_RENAME:
    at[0] = m->xRename(table, ZSQL_POINTER(char *, at[1]));
    break;
  case ZSQL_VTAB_INTEGRITY: {
    char *error = NULL;
    message = at + 5;
    at[0] = m->xIntegrity(table, ZSQL_POINTER(char *, at[1]),
                          ZSQL_POINTER(char *, at[2]), (int)at[3], &error);
    at[4] = ZSQL_ADDRESS(error);
    break;
  }
  }
  zsql_vtab_message(table, message);
}

static inline void zsql_cursor_event(ZsqlCall *c, const sqlite3_module *m, int event,
                                     int64_t *at) {
  sqlite3_vtab_cursor *cursor = ZSQL_POINTER(sqlite3_vtab_cursor *, at[0]);
  sqlite3_vtab *table = cursor->pVtab;
  int64_t *message = at + 1;
  switch (event) {
  case ZSQL_VTAB_CLOSE:
    at[0] = m->xClose(cursor);
    break;
  case ZSQL_VTAB_FILTER: {
    sqlite3_value **values = zsql_borrow((int)at[3], at[4]);
    int count = (int)at[3];
    message = at + 5;
    at[0] = values ? m->xFilter(cursor, (int)at[1], ZSQL_POINTER(char *, at[2]), count,
                                values)
                   : SQLITE_NOMEM;
    zsql_return(count, values);
    break;
  }
  case ZSQL_VTAB_NEXT:
    at[0] = m->xNext(cursor);
    break;
  case ZSQL_VTAB_EOF:
    at[0] = m->xEof(cursor);
    break;
  case ZSQL_VTAB_COLUMN: {
    sqlite3_context context = {at[1], c->db};
    message = at + 3;
    at[0] = m->xColumn(cursor, &context, (int)at[2]);
    break;
  }
  default: {
    sqlite3_int64 row = 0;
    message = at + 2;
    at[0] = m->xRowid(cursor, &row);
    at[1] = row;
  }
  }
  zsql_vtab_message(table, message);
}

static void zsql_module_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, at[0]);
  const sqlite3_module *m = ((ZsqlModule *)c)->module;
  int event = (int)at[1];
  at += 2;
  if (event == ZSQL_RELEASE) {
    while (c->next) {
      ZsqlCall *found = c->next;
      c->next = found->next;
      free(found);
    }
    zsql_release(c);
  } else if (event == ZSQL_VTAB_CREATE || event == ZSQL_VTAB_CONNECT) {
    sqlite3_vtab *table = NULL;
    char *error = NULL;
    const char *const *arguments = ZSQL_POINTER(const char *const *, at[1]);
    at[0] = (event == ZSQL_VTAB_CREATE ? m->xCreate : m->xConnect)(
        c->db, c->app, (int)at[0], arguments, &table, &error);
    if (!at[0] && table) {
      table->pModule = m;
      table->nRef = 1;
      table->zErrMsg = NULL;
    }
    at[1] = ZSQL_ADDRESS(table);
    at[2] = ZSQL_ADDRESS(error);
  } else if (event == ZSQL_VTAB_DISCONNECT || event == ZSQL_VTAB_DESTROY) {
    sqlite3_vtab *table = ZSQL_POINTER(sqlite3_vtab *, at[0]);
    at[0] = event == ZSQL_VTAB_DESTROY ? m->xDestroy(table) : m->xDisconnect(table);
    if (at[0]) {
      zsql_vtab_message(table, at + 1);
    }
  } else if (event >= ZSQL_VTAB_CLOSE && event <= ZSQL_VTAB_ROWID) {
    zsql_cursor_event(c, m, event, at);
  } else {
    zsql_table_event(c, m, event, at);
  }
}

static inline int zsql_create_module(sqlite3 *db, const char *name,
                                     const sqlite3_module *m, void *app,
                                     void (*destroy)(void *)) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&db->handle), ZSQL_ADDRESS(name)};
  if (!m) {
    int rc = (int)zsql_engine(ZSQL_ENGINE_CREATE_MODULE, at);
    if (destroy) {
      destroy(app);
    }
    return rc;
  }
  ZsqlModule *c = calloc(1, sizeof(ZsqlModule));
  if (!c) {
    if (destroy) {
      destroy(app);
    }
    return SQLITE_NOMEM;
  }
  c->call.run = zxv_callback(zsql_module_run);
  c->call.db = db;
  c->call.app = app;
  c->call.destroy = destroy;
  c->module = m;
  int64_t has = 0;
#define ZSQL_HAS(event, method) has |= (int64_t)(m->method != NULL) << (event)
  ZSQL_HAS(ZSQL_VTAB_CREATE, xCreate);
  ZSQL_HAS(ZSQL_VTAB_CONNECT, xConnect);
  ZSQL_HAS(ZSQL_VTAB_BEST_INDEX, xBestIndex);
  ZSQL_HAS(ZSQL_VTAB_DISCONNECT, xDisconnect);
  ZSQL_HAS(ZSQL_VTAB_DESTROY, xDestroy);
  ZSQL_HAS(ZSQL_VTAB_OPEN, xOpen);
  ZSQL_HAS(ZSQL_VTAB_CLOSE, xClose);
  ZSQL_HAS(ZSQL_VTAB_FILTER, xFilter);
  ZSQL_HAS(ZSQL_VTAB_NEXT, xNext);
  ZSQL_HAS(ZSQL_VTAB_EOF, xEof);
  ZSQL_HAS(ZSQL_VTAB_COLUMN, xColumn);
  ZSQL_HAS(ZSQL_VTAB_ROWID, xRowid);
  ZSQL_HAS(ZSQL_VTAB_UPDATE, xUpdate);
  ZSQL_HAS(ZSQL_VTAB_BEGIN, xBegin);
  ZSQL_HAS(ZSQL_VTAB_SYNC, xSync);
  ZSQL_HAS(ZSQL_VTAB_COMMIT, xCommit);
  ZSQL_HAS(ZSQL_VTAB_ROLLBACK, xRollback);
  ZSQL_HAS(ZSQL_VTAB_FIND_FUNCTION, xFindFunction);
  ZSQL_HAS(ZSQL_VTAB_RENAME, xRename);
  if (m->iVersion >= 2) {
    ZSQL_HAS(ZSQL_VTAB_SAVEPOINT, xSavepoint);
    ZSQL_HAS(ZSQL_VTAB_RELEASE_SAVEPOINT, xRelease);
    ZSQL_HAS(ZSQL_VTAB_ROLLBACK_TO, xRollbackTo);
  }
  if (m->iVersion >= 4) {
    ZSQL_HAS(ZSQL_VTAB_INTEGRITY, xIntegrity);
  }
#undef ZSQL_HAS
  if (m->xCreate && m->xCreate == m->xConnect) {
    has |= (int64_t)1 << ZSQL_VTAB_EPONYMOUS;
  }
  at[2] = ZSQL_ADDRESS(&c->call);
  at[3] = has;
  at[4] = m->iVersion;
  return (int)zsql_engine(ZSQL_ENGINE_CREATE_MODULE, at);
}

static inline int sqlite3_create_module(sqlite3 *db, const char *name,
                                        const sqlite3_module *m, void *app) {
  return zsql_create_module(db, name, m, app, NULL);
}

static inline int sqlite3_create_module_v2(sqlite3 *db, const char *name,
                                           const sqlite3_module *m, void *app,
                                           void (*destroy)(void *)) {
  return zsql_create_module(db, name, m, app, destroy);
}

static inline int sqlite3_drop_modules(sqlite3 *db, const char **keep) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&db->handle), ZSQL_ADDRESS(keep)};
  return (int)zsql_engine(ZSQL_ENGINE_DROP_MODULES, at);
}

static inline int sqlite3_declare_vtab(sqlite3 *db, const char *sql) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&db->handle), ZSQL_ADDRESS(sql)};
  return (int)zsql_engine(ZSQL_ENGINE_DECLARE_VTAB, at);
}

static inline int sqlite3_vtab_config(sqlite3 *db, int op, ...) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&db->handle), op};
  if (op == SQLITE_VTAB_CONSTRAINT_SUPPORT) {
    va_list args;
    va_start(args, op);
    at[2] = va_arg(args, int);
    va_end(args);
  }
  return (int)zsql_engine(ZSQL_ENGINE_VTAB_CONFIG, at);
}

static inline int sqlite3_vtab_on_conflict(sqlite3 *db) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&db->handle)};
  return (int)zsql_engine(ZSQL_ENGINE_VTAB_ON_CONFLICT, at);
}

static inline int sqlite3_vtab_nochange(sqlite3_context *context) {
  int64_t at[ZSQL_SLOTS] = {context->id};
  return (int)zsql_engine(ZSQL_ENGINE_VTAB_NOCHANGE, at);
}

static inline int64_t zsql_index(sqlite3_index_info *info, int kind, int term,
                                 int64_t extra) {
  int64_t at[ZSQL_SLOTS] = {((ZsqlIndex *)info)->id, kind, term, extra};
  return zsql_engine(ZSQL_ENGINE_VTAB_INDEX, at);
}

static inline const char *sqlite3_vtab_collation(sqlite3_index_info *info, int term) {
  ZsqlName *entry = calloc(1, sizeof(ZsqlName));
  if (!entry) {
    return NULL;
  }
  entry->text = ZSQL_POINTER(char *, zsql_index(info, ZSQL_INDEX_COLLATION, term, 0));
  entry->next = ((ZsqlIndex *)info)->names;
  ((ZsqlIndex *)info)->names = entry;
  return entry->text;
}

static inline int sqlite3_vtab_distinct(sqlite3_index_info *info) {
  return (int)zsql_index(info, ZSQL_INDEX_DISTINCT, 0, 0);
}

static inline int sqlite3_vtab_in(sqlite3_index_info *info, int term, int handle) {
  return (int)zsql_index(info, ZSQL_INDEX_IN, term, handle);
}

static inline int sqlite3_vtab_rhs_value(sqlite3_index_info *info, int term,
                                         sqlite3_value **out) {
  sqlite3_value *v = calloc(1, sizeof(sqlite3_value));
  *out = NULL;
  if (!v) {
    return SQLITE_NOMEM;
  }
  int rc = (int)zsql_index(info, ZSQL_INDEX_RHS_VALUE, term, ZSQL_ADDRESS(&v->handle));
  if (rc) {
    free(v);
    return rc;
  }
  v->next = ((ZsqlIndex *)info)->values;
  ((ZsqlIndex *)info)->values = v;
  *out = v;
  return SQLITE_OK;
}

/* The element belongs to the list and changes with the next call. */
static inline int zsql_in_value(sqlite3_value *list, int next, sqlite3_value **out) {
  *out = NULL;
  if (!list->in && !(list->in = calloc(1, sizeof(sqlite3_value)))) {
    return SQLITE_NOMEM;
  }
  sqlite3_value *v = list->in;
  free(v->buffer);
  v->buffer = NULL;
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&list->handle), next,
                            ZSQL_ADDRESS(&v->handle)};
  int rc = (int)zsql_engine(ZSQL_ENGINE_VTAB_IN_VALUE, at);
  if (!rc) {
    *out = v;
  }
  return rc;
}

static inline int sqlite3_vtab_in_first(sqlite3_value *list, sqlite3_value **out) {
  return zsql_in_value(list, 0, out);
}

static inline int sqlite3_vtab_in_next(sqlite3_value *list, sqlite3_value **out) {
  return zsql_in_value(list, 1, out);
}

/* ---- R*Tree queries ---- */

typedef double sqlite3_rtree_dbl;

typedef struct sqlite3_rtree_geometry {
  void *pContext;
  int nParam;
  sqlite3_rtree_dbl *aParam;
  void *pUser;
  void (*xDelUser)(void *);
} sqlite3_rtree_geometry;

typedef struct sqlite3_rtree_query_info {
  void *pContext;
  int nParam;
  sqlite3_rtree_dbl *aParam;
  void *pUser;
  void (*xDelUser)(void *);
  sqlite3_rtree_dbl *aCoord;
  unsigned int *anQueue;
  int nCoord;
  int iLevel;
  int mxLevel;
  sqlite3_int64 iRowid;
  sqlite3_rtree_dbl rParentScore;
  int eParentWithin;
  int eWithin;
  sqlite3_rtree_dbl rScore;
  sqlite3_value **apSqlParam;
} sqlite3_rtree_query_info;

typedef int (*ZsqlGeometry)(sqlite3_rtree_geometry *, int, sqlite3_rtree_dbl *, int *);
typedef int (*ZsqlQuery)(sqlite3_rtree_query_info *);

static void zsql_rtree_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, at[0]);
  int event = (int)at[1];
  at += 2;
  if (event == ZSQL_RELEASE) {
    zsql_release(c);
  } else if (event == ZSQL_RTREE_GEOMETRY) {
    sqlite3_rtree_geometry g = {0};
    int result = (int)at[6];
    g.pContext = c->app;
    g.nParam = (int)at[0];
    g.aParam = ZSQL_POINTER(double *, at[1]);
    g.pUser = ZSQL_POINTER(void *, at[2]);
    at[0] =
        ((ZsqlGeometry)c->f[0])(&g, (int)at[4], ZSQL_POINTER(double *, at[5]), &result);
    at[2] = ZSQL_ADDRESS(g.pUser);
    at[3] = ZSQL_ADDRESS(zsql_owner(g.pUser, g.xDelUser));
    at[6] = result;
  } else {
    sqlite3_rtree_query_info q = {0};
    q.pContext = c->app;
    q.nParam = (int)at[0];
    q.aParam = ZSQL_POINTER(double *, at[1]);
    q.pUser = ZSQL_POINTER(void *, at[2]);
    q.nCoord = (int)at[4];
    q.aCoord = ZSQL_POINTER(double *, at[5]);
    q.anQueue = ZSQL_POINTER(unsigned *, at[6]);
    q.iLevel = (int)at[7];
    q.mxLevel = (int)at[8];
    q.iRowid = at[9];
    q.rParentScore = zsql_double(at[10]);
    q.eParentWithin = (int)at[11];
    q.eWithin = (int)at[12];
    q.rScore = zsql_double(at[13]);
    q.apSqlParam = zsql_borrow(q.nParam, at[14]);
    at[0] = q.apSqlParam ? ((ZsqlQuery)c->f[0])(&q) : SQLITE_NOMEM;
    at[2] = ZSQL_ADDRESS(q.pUser);
    at[3] = ZSQL_ADDRESS(zsql_owner(q.pUser, q.xDelUser));
    at[12] = q.eWithin;
    at[13] = zsql_bits(q.rScore);
    zsql_return(q.nParam, q.apSqlParam);
  }
}

static inline int zsql_rtree_callback(sqlite3 *db, const char *name,
                                      void (*function)(void), void *app,
                                      void (*destroy)(void *), int query) {
  ZsqlCall *c = zsql_registration(zxv_callback(zsql_rtree_run), db, app, destroy);
  if (!c) {
    return SQLITE_NOMEM;
  }
  c->f[0] = function;
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&db->handle), ZSQL_ADDRESS(name),
                            ZSQL_ADDRESS(c), query};
  return (int)zsql_engine(ZSQL_ENGINE_RTREE_CALLBACK, at);
}

static inline int sqlite3_rtree_geometry_callback(sqlite3 *db, const char *name,
                                                  ZsqlGeometry function, void *app) {
  return zsql_rtree_callback(db, name, (void (*)(void))function, app, NULL, 0);
}

static inline int sqlite3_rtree_query_callback(sqlite3 *db, const char *name,
                                               ZsqlQuery function, void *app,
                                               void (*destroy)(void *)) {
  return zsql_rtree_callback(db, name, (void (*)(void))function, app, destroy, 1);
}
#endif
