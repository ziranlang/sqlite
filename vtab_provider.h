/* Virtual tables and R*Tree callbacks written in ZX. */
typedef struct {
  sqlite3_module base;
  EngineCall *call;
  EngineCall *functions; /* From xFindFunction, valid as long as the module. */
} EngineModule;

typedef struct {
  sqlite3_vtab base;
  EngineModule *module;
  uint32_t guest;
} EngineVtab;

typedef struct {
  sqlite3_vtab_cursor base;
  uint32_t guest;
} EngineCursor;

/* The xBestIndex call that a program can ask about, by number like a context. */
typedef struct EngineIndex {
  struct EngineIndex *outer;
  sqlite3_index_info *info;
  StatementValue *values;
  uint32_t id;
} EngineIndex;

static _Thread_local EngineIndex *engine_index;
static _Thread_local StatementValue *engine_filter;

static void vtab_text(char **out, int64_t address) {
  const char *text = engine_peek(address);
  if (text) {
    sqlite3_free(*out);
    *out = sqlite3_mprintf("%s", text);
    engine_release((uint32_t)address);
  }
}

/* Run a method. The first slot returns its status and the last one its message. */
static int vtab_run(EngineModule *m, sqlite3_vtab *table, int event, int64_t *at,
                    size_t count) {
  if (!call_run(m->call, event, at, count)) {
    return SQLITE_ERROR;
  }
  if (table) {
    vtab_text(&table->zErrMsg, at[count - 1]);
  }
  return (int)at[0];
}

static int vtab_table(sqlite3_vtab *table, int event, int64_t *at, size_t count) {
  EngineVtab *t = (EngineVtab *)table;
  at[0] = t->guest;
  return vtab_run(t->module, table, event, at, count);
}

static int vtab_cursor(sqlite3_vtab_cursor *cursor, int event, int64_t *at,
                       size_t count) {
  at[0] = ((EngineCursor *)cursor)->guest;
  return vtab_run(((EngineVtab *)cursor->pVtab)->module, cursor->pVtab, event, at,
                  count);
}

static int vtab_make(int event, void *data, int count, const char *const *arguments,
                     sqlite3_vtab **out, char **error) {
  EngineModule *m = data;
  EngineVtab *t = engine_frame ? calloc(1, sizeof *t) : NULL;
  uint32_t list = t ? engine_alloc(((size_t)count + 1) * ENGINE_POINTER) : 0;
  if (!list) {
    free(t);
    return SQLITE_NOMEM;
  }
  for (int i = 0; i < count; ++i) {
    engine_store_pointer(list + (int64_t)i * ENGINE_POINTER,
                         engine_copy_text(arguments[i]));
  }
  int64_t at[] = {count, list, 0};
  int rc = vtab_run(m, NULL, event, at, 3);
  for (int i = 0; i < count; ++i) {
    engine_release(engine_pointer_at(list + (int64_t)i * ENGINE_POINTER));
  }
  engine_release(list);
  vtab_text(error, at[2]);
  t->module = m;
  t->guest = (uint32_t)at[1];
  if (rc) {
    free(t);
    return rc;
  }
  *out = &t->base;
  return SQLITE_OK;
}

static int vtab_create(sqlite3 *db, void *data, int count, const char *const *arguments,
                       sqlite3_vtab **out, char **error) {
  (void)db;
  return vtab_make(ZSQL_VTAB_CREATE, data, count, arguments, out, error);
}

static int vtab_connect(sqlite3 *db, void *data, int count,
                        const char *const *arguments, sqlite3_vtab **out,
                        char **error) {
  (void)db;
  return vtab_make(ZSQL_VTAB_CONNECT, data, count, arguments, out, error);
}

/* The index description as slots: a header, the constraints, the order and then
 * the outputs, which the program fills. */
enum {
  INDEX_CONSTRAINTS,
  INDEX_ORDERS,
  INDEX_COLUMNS_USED,
  INDEX_NUMBER,
  INDEX_TEXT,
  INDEX_TEXT_OWNED,
  INDEX_ORDERED,
  INDEX_COST,
  INDEX_ROWS,
  INDEX_FLAGS,
  INDEX_HEADER
};

static int vtab_best_index(sqlite3_vtab *table, sqlite3_index_info *info) {
  int terms = info->nConstraint, orders = info->nOrderBy;
  size_t count = INDEX_HEADER + (size_t)terms * 5 + (size_t)orders * 2;
  uint32_t list = engine_frame ? engine_alloc(count * 8) : 0;
  int64_t *cells = list ? calloc(count, sizeof *cells) : NULL;
  if (!cells) {
    if (list) {
      engine_release(list);
    }
    return SQLITE_NOMEM;
  }
  cells[INDEX_CONSTRAINTS] = terms;
  cells[INDEX_ORDERS] = orders;
  cells[INDEX_COLUMNS_USED] = (int64_t)info->colUsed;
  cells[INDEX_COST] = engine_bits(info->estimatedCost);
  cells[INDEX_ROWS] = info->estimatedRows;
  int64_t *cell = cells + INDEX_HEADER;
  for (int i = 0; i < terms; ++i, cell += 5) {
    cell[0] = info->aConstraint[i].iColumn;
    cell[1] = info->aConstraint[i].op;
    cell[2] = info->aConstraint[i].usable;
  }
  for (int i = 0; i < orders; ++i, cell += 2) {
    cell[0] = info->aOrderBy[i].iColumn;
    cell[1] = info->aOrderBy[i].desc;
  }
  engine_store(list, cells, count * sizeof *cells);
  EngineIndex index = {engine_index, info, NULL, ++engine_context_id};
  engine_index = &index;
  int64_t at[] = {0, index.id, list, 0};
  int rc = vtab_table(table, ZSQL_VTAB_BEST_INDEX, at, 4);
  engine_index = index.outer;
  engine_reclaim(&index.values);
  memcpy(cells, engine_bytes(list, count * sizeof *cells), count * sizeof *cells);
  engine_release(list);
  const char *text = engine_peek(cells[INDEX_TEXT]);
  if (!rc) {
    cell = cells + INDEX_HEADER;
    for (int i = 0; i < terms; ++i, cell += 5) {
      info->aConstraintUsage[i].argvIndex = (int)cell[3];
      info->aConstraintUsage[i].omit = (unsigned char)cell[4];
    }
    info->idxNum = (int)cells[INDEX_NUMBER];
    info->orderByConsumed = (int)cells[INDEX_ORDERED];
    info->estimatedCost = engine_double(cells[INDEX_COST]);
    info->estimatedRows = cells[INDEX_ROWS];
    info->idxFlags = (int)cells[INDEX_FLAGS];
    if (text) {
      info->idxStr = sqlite3_mprintf("%s", text);
      info->needToFreeIdxStr = 1;
    }
  }
  if (text && cells[INDEX_TEXT_OWNED]) {
    engine_release((uint32_t)cells[INDEX_TEXT]);
  }
  free(cells);
  return rc;
}

static int vtab_leave(sqlite3_vtab *table, int event) {
  int64_t at[] = {0, 0};
  int rc = vtab_table(table, event, at, 2);
  /* The record must go when no program is left to ask. */
  if (!rc || !engine_frame) {
    sqlite3_free(table->zErrMsg);
    free(table);
    return SQLITE_OK;
  }
  return rc;
}

static int vtab_disconnect(sqlite3_vtab *table) {
  return vtab_leave(table, ZSQL_VTAB_DISCONNECT);
}

static int vtab_destroy(sqlite3_vtab *table) {
  return vtab_leave(table, ZSQL_VTAB_DESTROY);
}

static int vtab_open(sqlite3_vtab *table, sqlite3_vtab_cursor **out) {
  EngineCursor *c = calloc(1, sizeof *c);
  int64_t at[] = {0, 0, 0};
  int rc = c ? vtab_table(table, ZSQL_VTAB_OPEN, at, 3) : SQLITE_NOMEM;
  if (rc) {
    free(c);
    return rc;
  }
  c->guest = (uint32_t)at[1];
  *out = &c->base;
  return SQLITE_OK;
}

static int vtab_close(sqlite3_vtab_cursor *cursor) {
  int64_t at[] = {0, 0};
  int rc = vtab_cursor(cursor, ZSQL_VTAB_CLOSE, at, 2);
  free(cursor);
  return rc;
}

static int vtab_filter(sqlite3_vtab_cursor *cursor, int number, const char *text,
                       int count, sqlite3_value **values) {
  StatementValue *lent = NULL, *outer = engine_filter;
  if (!engine_frame) {
    return SQLITE_ERROR;
  }
  int64_t at[] = {
      0, number, engine_copy_text(text), count, engine_values(count, values, &lent), 0};
  uint32_t copies[] = {(uint32_t)at[2], (uint32_t)at[4]};
  engine_filter = NULL;
  int rc = vtab_cursor(cursor, ZSQL_VTAB_FILTER, at, 6);
  engine_reclaim(&engine_filter);
  engine_filter = outer;
  engine_reclaim(&lent);
  engine_release(copies[0]);
  engine_release(copies[1]);
  return rc;
}

static int vtab_next(sqlite3_vtab_cursor *cursor) {
  int64_t at[] = {0, 0};
  return vtab_cursor(cursor, ZSQL_VTAB_NEXT, at, 2);
}

/* A cursor whose program has failed is at its end. */
static int vtab_eof(sqlite3_vtab_cursor *cursor) {
  int64_t at[] = {0, 0};
  return vtab_cursor(cursor, ZSQL_VTAB_EOF, at, 2);
}

static int vtab_column(sqlite3_vtab_cursor *cursor, sqlite3_context *context, int i) {
  EngineContext c;
  context_enter(&c, context);
  int64_t at[] = {0, c.id, i, 0};
  int rc = vtab_cursor(cursor, ZSQL_VTAB_COLUMN, at, 4);
  engine_context = c.outer;
  return rc;
}

static int vtab_rowid(sqlite3_vtab_cursor *cursor, sqlite3_int64 *row) {
  int64_t at[] = {0, 0, 0};
  int rc = vtab_cursor(cursor, ZSQL_VTAB_ROWID, at, 3);
  *row = at[1];
  return rc;
}

static int vtab_update(sqlite3_vtab *table, int count, sqlite3_value **values,
                       sqlite3_int64 *row) {
  StatementValue *lent = NULL;
  if (!engine_frame) {
    return SQLITE_ERROR;
  }
  int64_t at[] = {0, count, engine_values(count, values, &lent), 0, 0};
  uint32_t list = (uint32_t)at[2];
  int rc = vtab_table(table, ZSQL_VTAB_UPDATE, at, 5);
  engine_reclaim(&lent);
  engine_release(list);
  *row = at[3];
  return rc;
}

static int vtab_number(sqlite3_vtab *table, int event, int number) {
  int64_t at[] = {0, number, 0};
  return vtab_table(table, event, at, 3);
}

static int vtab_begin(sqlite3_vtab *table) {
  return vtab_number(table, ZSQL_VTAB_BEGIN, 0);
}

static int vtab_sync(sqlite3_vtab *table) {
  return vtab_number(table, ZSQL_VTAB_SYNC, 0);
}

static int vtab_commit(sqlite3_vtab *table) {
  return vtab_number(table, ZSQL_VTAB_COMMIT, 0);
}

static int vtab_rollback(sqlite3_vtab *table) {
  return vtab_number(table, ZSQL_VTAB_ROLLBACK, 0);
}

static int vtab_savepoint(sqlite3_vtab *table, int number) {
  return vtab_number(table, ZSQL_VTAB_SAVEPOINT, number);
}

static int vtab_release(sqlite3_vtab *table, int number) {
  return vtab_number(table, ZSQL_VTAB_RELEASE_SAVEPOINT, number);
}

static int vtab_rollback_to(sqlite3_vtab *table, int number) {
  return vtab_number(table, ZSQL_VTAB_ROLLBACK_TO, number);
}

/* The program returns a registration, which it reuses for the same function. */
static int vtab_find_function(sqlite3_vtab *table, int count, const char *name,
                              void (**function)(sqlite3_context *, int,
                                                sqlite3_value **),
                              void **data) {
  EngineModule *m = ((EngineVtab *)table)->module;
  if (!engine_frame) {
    return 0;
  }
  int64_t at[] = {0, count, engine_copy_text(name), 0, 0};
  uint32_t text = (uint32_t)at[2], guest;
  int found = call_run(m->call, ZSQL_VTAB_FIND_FUNCTION,
                       (at[0] = ((EngineVtab *)table)->guest, at), 5);
  engine_release(text);
  guest = (uint32_t)at[3];
  if (found) {
    vtab_text(&table->zErrMsg, at[4]);
  }
  if (!found || !at[0] || !engine_inside(guest, 4)) {
    return 0;
  }
  EngineCall *call = m->functions;
  while (call && call->guest != guest) {
    call = call->next;
  }
  if (!call) {
    call = calloc(1, sizeof *call);
    if (!call) {
      return 0;
    }
    call->guest = guest;
    call->owner = m->call->owner;
    call->next = m->functions;
    m->functions = call;
  }
  *function = function_scalar;
  *data = call;
  return (int)at[0];
}

static int vtab_rename(sqlite3_vtab *table, const char *name) {
  if (!engine_frame) {
    return SQLITE_ERROR;
  }
  int64_t at[] = {0, engine_copy_text(name), 0};
  uint32_t text = (uint32_t)at[1];
  int rc = vtab_table(table, ZSQL_VTAB_RENAME, at, 3);
  engine_release(text);
  return rc;
}

#if SQLITE_VERSION_NUMBER >= 3044000
static int vtab_integrity(sqlite3_vtab *table, const char *schema, const char *name,
                          int flags, char **error) {
  if (!engine_frame) {
    return SQLITE_ERROR;
  }
  int64_t at[] = {0, engine_copy_text(schema), engine_copy_text(name), flags, 0, 0};
  uint32_t texts[] = {(uint32_t)at[1], (uint32_t)at[2]};
  int rc = vtab_table(table, ZSQL_VTAB_INTEGRITY, at, 6);
  engine_release(texts[0]);
  engine_release(texts[1]);
  vtab_text(error, at[4]);
  return rc;
}
#endif

static void module_free(void *data) {
  EngineModule *m = data;
  /* The program frees the function registrations together with the module's. */
  while (m->functions) {
    EngineCall *call = m->functions;
    m->functions = call->next;
    free(call);
  }
  engine_call_free(m->call);
  free(m);
}

/* at: connection, name, registration or null, methods, version, whether v2 */
static void op_create_module(int64_t *at) {
  StatementConnection *c = engine_connection(at[0]);
  const char *name = engine_text(at[1]);
  if (!at[2]) {
    at[0] = c && name
                ? sqlite3_create_module_v2(c->db.connection, name, NULL, NULL, NULL)
                : SQLITE_MISUSE;
    return;
  }
  EngineCall *call = engine_call_take(name ? c : NULL, at[2], at);
  EngineModule *m = call ? calloc(1, sizeof *m) : NULL;
  if (!m) {
    if (call) {
      engine_call_free(call);
      at[0] = SQLITE_NOMEM;
    }
    return;
  }
  m->call = call;
  int64_t has = at[3];
#define VTAB_METHOD(event, function) ((has >> (event)) & 1 ? (function) : NULL)
  m->base = (sqlite3_module){
      .iVersion = (int)at[4],
      .xCreate = !((has >> ZSQL_VTAB_CREATE) & 1)   ? NULL
                 : (has >> ZSQL_VTAB_EPONYMOUS) & 1 ? vtab_connect
                                                    : vtab_create,
      .xConnect = VTAB_METHOD(ZSQL_VTAB_CONNECT, vtab_connect),
      .xBestIndex = VTAB_METHOD(ZSQL_VTAB_BEST_INDEX, vtab_best_index),
      .xDisconnect = VTAB_METHOD(ZSQL_VTAB_DISCONNECT, vtab_disconnect),
      .xDestroy = VTAB_METHOD(ZSQL_VTAB_DESTROY, vtab_destroy),
      .xOpen = VTAB_METHOD(ZSQL_VTAB_OPEN, vtab_open),
      .xClose = VTAB_METHOD(ZSQL_VTAB_CLOSE, vtab_close),
      .xFilter = VTAB_METHOD(ZSQL_VTAB_FILTER, vtab_filter),
      .xNext = VTAB_METHOD(ZSQL_VTAB_NEXT, vtab_next),
      .xEof = VTAB_METHOD(ZSQL_VTAB_EOF, vtab_eof),
      .xColumn = VTAB_METHOD(ZSQL_VTAB_COLUMN, vtab_column),
      .xRowid = VTAB_METHOD(ZSQL_VTAB_ROWID, vtab_rowid),
      .xUpdate = VTAB_METHOD(ZSQL_VTAB_UPDATE, vtab_update),
      .xBegin = VTAB_METHOD(ZSQL_VTAB_BEGIN, vtab_begin),
      .xSync = VTAB_METHOD(ZSQL_VTAB_SYNC, vtab_sync),
      .xCommit = VTAB_METHOD(ZSQL_VTAB_COMMIT, vtab_commit),
      .xRollback = VTAB_METHOD(ZSQL_VTAB_ROLLBACK, vtab_rollback),
      .xFindFunction = VTAB_METHOD(ZSQL_VTAB_FIND_FUNCTION, vtab_find_function),
      .xRename = VTAB_METHOD(ZSQL_VTAB_RENAME, vtab_rename),
      .xSavepoint = VTAB_METHOD(ZSQL_VTAB_SAVEPOINT, vtab_savepoint),
      .xRelease = VTAB_METHOD(ZSQL_VTAB_RELEASE_SAVEPOINT, vtab_release),
      .xRollbackTo = VTAB_METHOD(ZSQL_VTAB_ROLLBACK_TO, vtab_rollback_to),
#if SQLITE_VERSION_NUMBER >= 3044000
      .xIntegrity = VTAB_METHOD(ZSQL_VTAB_INTEGRITY, vtab_integrity),
#endif
  };
#undef VTAB_METHOD
  /* Without a destructor SQLite would keep no owner for this record. */
  at[0] = sqlite3_create_module_v2(c->db.connection, name, &m->base, m, module_free);
}

/* at: connection, list of names to keep or null */
static void op_drop_modules(int64_t *at) {
  sqlite3 *db = engine_database(at[0]);
  const char **keep = NULL;
  size_t count = 0;
  if (at[1]) {
    while (engine_pointer_at(at[1] + (int64_t)count++ * ENGINE_POINTER)) {
    }
    keep = calloc(count, sizeof *keep);
    for (size_t i = 0; keep && i + 1 < count; ++i) {
      keep[i] = engine_text(engine_pointer_at(at[1] + (int64_t)i * ENGINE_POINTER));
    }
  }
  at[0] = !db              ? SQLITE_MISUSE
          : count && !keep ? SQLITE_NOMEM
                           : sqlite3_drop_modules(db, keep);
  free(keep);
}

static void op_declare_vtab(int64_t *at) {
  sqlite3 *db = engine_database(at[0]);
  const char *sql = engine_text(at[1]);
  at[0] = db && sql ? sqlite3_declare_vtab(db, sql) : SQLITE_MISUSE;
}

static void op_vtab_config(int64_t *at) {
  sqlite3 *db = engine_database(at[0]);
  int op = (int)at[1];
  at[0] = !db ? SQLITE_MISUSE
          : op == SQLITE_VTAB_CONSTRAINT_SUPPORT
              ? sqlite3_vtab_config(db, op, (int)at[2])
              : sqlite3_vtab_config(db, op);
}

static void op_vtab_on_conflict(int64_t *at) {
  sqlite3 *db = engine_database(at[0]);
  at[0] = db ? sqlite3_vtab_on_conflict(db) : 0;
}

static void op_vtab_nochange(int64_t *at) {
  at[0] = sqlite3_vtab_nochange(context_at(at[0]));
}

/* at: description, question, constraint, handle or flag */
static void op_vtab_index(int64_t *at) {
  EngineIndex *index = engine_index;
  int kind = (int)at[1], term = (int)at[2];
  while (index && index->id != at[0]) {
    index = index->outer;
  }
  if (!index) {
    engine_throw("the SQLite index description is no longer valid");
  }
  int valid = term >= 0 && term < index->info->nConstraint;
  switch (kind) {
  case ZSQL_INDEX_COLLATION:
    at[0] = valid ? engine_copy_text(sqlite3_vtab_collation(index->info, term)) : 0;
    break;
  case ZSQL_INDEX_DISTINCT:
    at[0] = sqlite3_vtab_distinct(index->info);
    break;
  case ZSQL_INDEX_IN:
    at[0] = valid ? sqlite3_vtab_in(index->info, term, (int)at[3]) : 0;
    break;
  default: {
    sqlite3_value *value = NULL;
    int rc = sqlite3_vtab_rhs_value(index->info, term, &value);
    if (!rc && value) {
      rc = engine_lend(value, &index->values, at[3]);
    }
    at[0] = rc;
  }
  }
}

/* at: value, whether the next one, handle */
static void op_vtab_in_value(int64_t *at) {
  sqlite3_value *list = engine_value(at[0]), *value = NULL;
  int rc = list ? (at[1] ? sqlite3_vtab_in_next : sqlite3_vtab_in_first)(list, &value)
                : SQLITE_MISUSE;
  if (!rc && value) {
    rc = engine_lend(value, &engine_filter, at[2]);
  }
  at[0] = rc;
}

/* ---- R*Tree queries ---- */

#if defined(SQLITE_ENABLE_RTREE)
static uint32_t rtree_numbers(int count, const sqlite3_rtree_dbl *numbers) {
  uint32_t list = engine_alloc((size_t)count * 8 + 8);
  for (int i = 0; list && i < count; ++i) {
    double value = (double)numbers[i];
    engine_store(list + (int64_t)i * 8, &value, sizeof value);
  }
  return list;
}

/* Keep the program's own query data, which SQLite frees after the query. */
static void rtree_user(void **data, void (**release)(void *), int64_t user,
                       int64_t destroy) {
  EnginePointer *known = *data;
  if (known) {
    known->value = (uint32_t)user;
    known->release = destroy ? (uint32_t)destroy : known->release;
  } else if (user && (known = calloc(1, sizeof *known))) {
    *known = (EnginePointer){(uint32_t)user, (uint32_t)destroy};
    *data = known;
    *release = pointer_free;
  }
}

static int rtree_geometry(sqlite3_rtree_geometry *g, int count,
                          sqlite3_rtree_dbl *coordinates, int *result) {
  if (!engine_frame) {
    return SQLITE_ERROR;
  }
  EnginePointer *user = g->pUser;
  int64_t at[] = {g->nParam,
                  rtree_numbers(g->nParam, g->aParam),
                  user ? user->value : 0,
                  0,
                  count,
                  rtree_numbers(count, coordinates),
                  *result};
  uint32_t lists[] = {(uint32_t)at[1], (uint32_t)at[5]};
  int ok = call_run(g->pContext, ZSQL_RTREE_GEOMETRY, at, 7);
  engine_release(lists[0]);
  engine_release(lists[1]);
  if (!ok) {
    return SQLITE_ERROR;
  }
  rtree_user(&g->pUser, &g->xDelUser, at[2], at[3]);
  *result = (int)at[6];
  return (int)at[0];
}

static int rtree_query(sqlite3_rtree_query_info *q) {
  if (!engine_frame) {
    return SQLITE_ERROR;
  }
  EnginePointer *user = q->pUser;
  StatementValue *lent = NULL;
  size_t queue = ((size_t)q->mxLevel + 1) * sizeof *q->anQueue;
  int64_t at[] = {q->nParam,
                  rtree_numbers(q->nParam, q->aParam),
                  user ? user->value : 0,
                  0,
                  q->nCoord,
                  rtree_numbers(q->nCoord, q->aCoord),
                  engine_copy(q->anQueue, queue),
                  q->iLevel,
                  q->mxLevel,
                  q->iRowid,
                  engine_bits((double)q->rParentScore),
                  q->eParentWithin,
                  q->eWithin,
                  engine_bits((double)q->rScore),
                  engine_values(q->nParam, q->apSqlParam, &lent)};
  uint32_t lists[] = {(uint32_t)at[1], (uint32_t)at[5], (uint32_t)at[6],
                      (uint32_t)at[14]};
  int ok = call_run(q->pContext, ZSQL_RTREE_QUERY, at, 15);
  engine_reclaim(&lent);
  for (int i = 0; i < 4; ++i) {
    engine_release(lists[i]);
  }
  if (!ok) {
    return SQLITE_ERROR;
  }
  rtree_user(&q->pUser, &q->xDelUser, at[2], at[3]);
  q->eWithin = (int)at[12];
  q->rScore = (sqlite3_rtree_dbl)engine_double(at[13]);
  return (int)at[0];
}
#endif

/* at: connection, name, registration, whether a query function */
static void op_rtree_callback(int64_t *at) {
#if defined(SQLITE_ENABLE_RTREE)
  ENGINE_NEED(sqlite3_rtree_geometry_callback, "SQLITE_ENABLE_RTREE");
  StatementConnection *c = engine_connection(at[0]);
  const char *name = engine_text(at[1]);
  EngineCall *call = engine_call_take(name ? c : NULL, at[2], at);
  if (!call) {
    return;
  }
  if (at[3]) {
    at[0] = sqlite3_rtree_query_callback(c->db.connection, name, rtree_query, call,
                                         engine_call_free);
  } else {
    engine_call_keep(call);
    at[0] =
        sqlite3_rtree_geometry_callback(c->db.connection, name, rtree_geometry, call);
  }
#else
  (void)at;
  engine_missing("SQLITE_ENABLE_RTREE");
#endif
}
