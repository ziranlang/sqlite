#ifndef ZIRAN_SQLITE_FUNCTIONS_H
#define ZIRAN_SQLITE_FUNCTIONS_H

/* SQL functions, collations and connection hooks. Included by ziran_sqlite.h. */
#define SQLITE_ANY 5
#define SQLITE_UTF16_ALIGNED 8
#define SQLITE_DETERMINISTIC 0x000000800
#define SQLITE_DIRECTONLY 0x000080000
#define SQLITE_SUBTYPE 0x000100000
#define SQLITE_INNOCUOUS 0x000200000
#define SQLITE_RESULT_SUBTYPE 0x001000000
#define SQLITE_SELFORDER1 0x002000000

#define SQLITE_TRACE_STMT 0x01
#define SQLITE_TRACE_PROFILE 0x02
#define SQLITE_TRACE_ROW 0x04
#define SQLITE_TRACE_CLOSE 0x08

#define SQLITE_DENY 1
#define SQLITE_IGNORE 2
#define SQLITE_CREATE_INDEX 1
#define SQLITE_CREATE_TABLE 2
#define SQLITE_CREATE_TEMP_INDEX 3
#define SQLITE_CREATE_TEMP_TABLE 4
#define SQLITE_CREATE_TEMP_TRIGGER 5
#define SQLITE_CREATE_TEMP_VIEW 6
#define SQLITE_CREATE_TRIGGER 7
#define SQLITE_CREATE_VIEW 8
#define SQLITE_DELETE 9
#define SQLITE_DROP_INDEX 10
#define SQLITE_DROP_TABLE 11
#define SQLITE_DROP_TEMP_INDEX 12
#define SQLITE_DROP_TEMP_TABLE 13
#define SQLITE_DROP_TEMP_TRIGGER 14
#define SQLITE_DROP_TEMP_VIEW 15
#define SQLITE_DROP_TRIGGER 16
#define SQLITE_DROP_VIEW 17
#define SQLITE_INSERT 18
#define SQLITE_PRAGMA 19
#define SQLITE_READ 20
#define SQLITE_SELECT 21
#define SQLITE_TRANSACTION 22
#define SQLITE_UPDATE 23
#define SQLITE_ATTACH 24
#define SQLITE_DETACH 25
#define SQLITE_ALTER_TABLE 26
#define SQLITE_REINDEX 27
#define SQLITE_ANALYZE 28
#define SQLITE_CREATE_VTABLE 29
#define SQLITE_DROP_VTABLE 30
#define SQLITE_FUNCTION 31
#define SQLITE_SAVEPOINT 32
#define SQLITE_COPY 0
#define SQLITE_RECURSIVE 33

typedef void (*ZsqlFunction)(sqlite3_context *, int, sqlite3_value **);
typedef void (*ZsqlFinal)(sqlite3_context *);

static inline void zsql_value_clear(sqlite3_value *v) {
  free(v->buffer);
  if (v->in) {
    free(v->in->buffer);
    free(v->in);
  }
}

/* Values for COUNT handles, in one block after their pointers. */
static inline sqlite3_value **zsql_borrow(int count, int64_t handles) {
  zx_value *from = ZSQL_POINTER(zx_value *, handles);
  size_t size = (size_t)count;
  sqlite3_value **list =
      calloc(size + 1, sizeof(sqlite3_value *) + sizeof(sqlite3_value));
  if (list) {
    sqlite3_value *v = (sqlite3_value *)(list + size + (size & 1));
    for (int i = 0; i < count; i++) {
      v[i].handle = from[i];
      list[i] = v + i;
    }
  }
  return list;
}

static inline void zsql_return(int count, sqlite3_value **list) {
  for (int i = 0; list && i < count; i++) {
    zsql_value_clear(list[i]);
  }
  free(list);
}

/* Values for the cells of a call, which the next call uses again. */
static inline sqlite3_value **zsql_arguments(ZsqlFunctionSpace *space, int count) {
  if (!space->values || count > space->room) {
    size_t size = (size_t)count;
    free(space->values);
    space->room = count;
    space->values = calloc(size + 1, sizeof(sqlite3_value *) + sizeof(sqlite3_value));
    if (!space->values) {
      return NULL;
    }
    sqlite3_value *v = (sqlite3_value *)(space->values + size + (size & 1));
    for (int i = 0; i < count; i++) {
      v[i].column = i;
      v[i].row = &space->block.row;
      v[i].context = &space->block.context;
      v[i].cleanup = &space->cleanup;
      space->values[i] = v + i;
    }
  }
  return space->values;
}

/* Run one of the functions of C. The callers know the types of all their values. */
static inline void zsql_run_function(ZsqlCall *c, int event, sqlite3_context *context,
                                     int count, sqlite3_value **values) {
  ((ZsqlFunction)c->f[event - ZSQL_EVENT])(context, count, values);
}

static inline void zsql_run_final(ZsqlCall *c, int event, sqlite3_context *context) {
  ((ZsqlFinal)c->f[event - ZSQL_EVENT])(context);
}

static void zsql_function_quick(ZsqlCall *c) {
  ZsqlArguments *block = &c->space->block;
  int event = (int)block->event, count = (int)block->count;
  sqlite3_context *context = &c->space->context;
  context->id = block->context;
  context->call = c;
  if (event == ZSQL_FINAL || event == ZSQL_VALUE) {
    zsql_run_final(c, event, context);
  } else {
    sqlite3_value **values = zsql_arguments(c->space, count);
    if (!values) {
      context->call = NULL;
      block->kind = ZSQL_RESULT_ERROR_NOMEM + 1;
      return;
    }
    zsql_run_function(c, event, context, count, values);
    /* Reading an argument from its cell creates nothing to release. */
    while (c->space->cleanup) {
      sqlite3_value *v = c->space->cleanup;
      c->space->cleanup = v->next;
      zsql_value_clear(v);
      v->next = v->in = NULL;
      v->buffer = NULL;
      v->lent = v->format = 0;
    }
  }
  context->call = NULL;
}

/* Recursive calls need their own context and argument handles. Keep their
 * stack storage out of the common callback entry. */
static void zsql_function_handles(ZsqlCall *c, int event, int64_t *at) {
  int count = (int)at[3];
  sqlite3_context context = {at[2], c->db, NULL};
  if (event == ZSQL_FINAL || event == ZSQL_VALUE) {
    zsql_run_final(c, event, &context);
    return;
  }
  sqlite3_value **values = zsql_borrow(count, at[4]);
  if (values) {
    zsql_run_function(c, event, &context, count, values);
  }
  zsql_return(count, values);
}

static void zsql_function_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, at[0]);
  int event = (int)at[1];
  if (event == ZSQL_RELEASE) {
    zsql_release(c);
    return;
  }
  if (c->space && at == &c->space->block.call) {
    zsql_function_quick(c);
    return;
  }
  zsql_function_handles(c, event, at);
}

/* at: connection, name, argument count, encoding, registration, functions by
 * their event bits, whether the name is UTF-16, whether it is a window function. */
static inline int zsql_create_function(sqlite3 *db, const void *name, int count,
                                       int encoding, void *app, ZsqlFunction scalar,
                                       ZsqlFunction step, ZsqlFinal final,
                                       ZsqlFinal value, ZsqlFunction inverse,
                                       void (*destroy)(void *), int wide, int window) {
  ZsqlCall *c = zsql_registration(zxv_callback(zsql_function_run), db, app, destroy);
  if (!c) {
    if (destroy) {
      destroy(app);
    }
    return SQLITE_NOMEM;
  }
  c->f[ZSQL_SCALAR - ZSQL_EVENT] = (void (*)(void))scalar;
  c->f[ZSQL_AGGREGATE_STEP - ZSQL_EVENT] = (void (*)(void))step;
  c->f[ZSQL_FINAL - ZSQL_EVENT] = (void (*)(void)) final;
  c->f[ZSQL_VALUE - ZSQL_EVENT] = (void (*)(void))value;
  c->f[ZSQL_INVERSE - ZSQL_EVENT] = (void (*)(void))inverse;
  int64_t has = 0;
  for (int i = 0; i < 5; i++) {
    has |= (int64_t)(c->f[i] != NULL) << (i + ZSQL_EVENT);
  }
  c->space = calloc(1, sizeof(ZsqlFunctionSpace));
  if (c->space) {
    c->space->context.db = db;
  }
  int64_t at[ZSQL_SLOTS] = {zsql_db_at(db),
                            ZSQL_ADDRESS(name),
                            count,
                            encoding,
                            ZSQL_ADDRESS(c),
                            has,
                            wide,
                            window,
                            ZSQL_ADDRESS(c->space)};
  return (int)zsql_engine(ZSQL_ENGINE_CREATE_FUNCTION, at);
}

static inline int sqlite3_create_function(sqlite3 *db, const char *name, int count,
                                          int encoding, void *app, ZsqlFunction scalar,
                                          ZsqlFunction step, ZsqlFinal final) {
  return zsql_create_function(db, name, count, encoding, app, scalar, step, final, NULL,
                              NULL, NULL, 0, 0);
}

static inline int sqlite3_create_function16(sqlite3 *db, const void *name, int count,
                                            int encoding, void *app,
                                            ZsqlFunction scalar, ZsqlFunction step,
                                            ZsqlFinal final) {
  return zsql_create_function(db, name, count, encoding, app, scalar, step, final, NULL,
                              NULL, NULL, 1, 0);
}

static inline int sqlite3_create_function_v2(sqlite3 *db, const char *name, int count,
                                             int encoding, void *app,
                                             ZsqlFunction scalar, ZsqlFunction step,
                                             ZsqlFinal final, void (*destroy)(void *)) {
  return zsql_create_function(db, name, count, encoding, app, scalar, step, final, NULL,
                              NULL, destroy, 0, 0);
}

static inline int sqlite3_create_window_function(sqlite3 *db, const char *name,
                                                 int count, int encoding, void *app,
                                                 ZsqlFunction step, ZsqlFinal final,
                                                 ZsqlFinal value, ZsqlFunction inverse,
                                                 void (*destroy)(void *)) {
  return zsql_create_function(db, name, count, encoding, app, NULL, step, final, value,
                              inverse, destroy, 0, 1);
}

static inline int sqlite3_overload_function(sqlite3 *db, const char *name, int count) {
  int64_t at[ZSQL_SLOTS] = {zsql_db_at(db), ZSQL_ADDRESS(name), count};
  return (int)zsql_engine(ZSQL_ENGINE_OVERLOAD_FUNCTION, at);
}

static inline void *sqlite3_user_data(sqlite3_context *context) {
  if (context->call) {
    return context->call->app;
  }
  int64_t at[ZSQL_SLOTS] = {context->id};
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, zsql_engine(ZSQL_ENGINE_USER_DATA, at));
  return c ? c->app : NULL;
}

static inline sqlite3 *sqlite3_context_db_handle(sqlite3_context *context) {
  int64_t at[ZSQL_SLOTS] = {context->id, ZSQL_ADDRESS(&context->db->handle)};
  zsql_engine(ZSQL_ENGINE_USER_DATA, at);
  return at[1] ? context->db : NULL;
}

static inline void *sqlite3_aggregate_context(sqlite3_context *context, int size) {
  ZsqlArguments *block = context->call ? &context->call->space->block : NULL;
  if (block && block->state) {
    return ZSQL_POINTER(void *, block->state);
  }
  int64_t at[ZSQL_SLOTS] = {context->id, size};
  int64_t state = zsql_engine(ZSQL_ENGINE_AGGREGATE_CONTEXT, at);
  if (block) {
    block->state = state;
  }
  return ZSQL_POINTER(void *, state);
}

static inline int sqlite3_aggregate_count(sqlite3_context *context) {
  int64_t at[ZSQL_SLOTS] = {context->id};
  return (int)zsql_engine(ZSQL_ENGINE_AGGREGATE_COUNT, at);
}

static inline void *sqlite3_get_auxdata(sqlite3_context *context, int i) {
  int64_t at[ZSQL_SLOTS] = {context->id, i};
  return ZSQL_POINTER(void *, zsql_engine(ZSQL_ENGINE_GET_AUXDATA, at));
}

static inline void sqlite3_set_auxdata(sqlite3_context *context, int i, void *data,
                                       void (*destroy)(void *)) {
  int64_t at[ZSQL_SLOTS] = {context->id, i, ZSQL_ADDRESS(data),
                            ZSQL_ADDRESS(zsql_owner(data, destroy))};
  zsql_engine(ZSQL_ENGINE_SET_AUXDATA, at);
}

/* ---- results ---- */

/* Let the end of the call bring a simple result. Returns 0 if SQLite must get it now,
 * after a result that waits. */
static inline int zsql_result_waits(sqlite3_context *context, int kind, int64_t value,
                                    int64_t size) {
  if (!context->call) {
    return 0;
  }
  ZsqlFunctionSpace *space = context->call->space;
  ZsqlArguments *block = &space->block;
  if (kind == ZSQL_RESULT_TEXT || kind == ZSQL_RESULT_BLOB) {
    const char *data = ZSQL_POINTER(const char *, value);
    if (data && size < 0 && kind == ZSQL_RESULT_TEXT) {
      size = (int64_t)strlen(data);
    }
    ZsqlCell cell;
    space->result.used = 0;
    if (data && size >= 0 && size <= ZSQL_SHORT_TEXT &&
        zsql_cell_put(&space->result, &cell, data, (size_t)size)) {
      block->kind = kind + 1;
      block->value = space->result.texts;
      block->size = size;
      return 1;
    }
  } else if (kind <= ZSQL_RESULT_DOUBLE) {
    block->kind = kind + 1;
    block->value = value;
    return 1;
  }
  if (block->kind) {
    int64_t at[ZSQL_SLOTS] = {context->id, block->kind - 1, block->value, block->size};
    block->kind = 0;
    zsql_engine(ZSQL_ENGINE_RESULT, at);
  }
  return 0;
}

static inline int zsql_result(sqlite3_context *context, int kind, int64_t value,
                              int64_t size) {
  if (zsql_result_waits(context, kind, value, size)) {
    return SQLITE_OK;
  }
  int64_t at[ZSQL_SLOTS] = {context->id, kind, value, size};
  return (int)zsql_engine(ZSQL_ENGINE_RESULT, at);
}

/* SQLite copies the data at once, so the program's own copy can go. */
static inline void zsql_result_data(sqlite3_context *context, int kind,
                                    const void *data, int64_t size, int encoding,
                                    sqlite3_destructor_type destroy) {
  kind = data ? kind : ZSQL_RESULT_NULL;
  if (!zsql_result_waits(context, kind, ZSQL_ADDRESS(data), size)) {
    int64_t at[ZSQL_SLOTS] = {context->id, kind, ZSQL_ADDRESS(data), size, encoding};
    zsql_engine(ZSQL_ENGINE_RESULT, at);
  }
  if (data && destroy && destroy != SQLITE_TRANSIENT) {
    destroy((void *)data);
  }
}

/* Scalar results need no text buffer or operation slots in the usual call. */
static inline void zsql_result_number(sqlite3_context *context, int kind,
                                      int64_t value) {
  if (context->call) {
    ZsqlArguments *block = &context->call->space->block;
    block->kind = kind + 1;
    block->value = value;
    return;
  }
  zsql_result(context, kind, value, 0);
}

static inline void sqlite3_result_null(sqlite3_context *context) {
  zsql_result_number(context, ZSQL_RESULT_NULL, 0);
}

static inline void sqlite3_result_int(sqlite3_context *context, int value) {
  zsql_result_number(context, ZSQL_RESULT_INT, value);
}

static inline void sqlite3_result_int64(sqlite3_context *context, sqlite3_int64 value) {
  zsql_result_number(context, ZSQL_RESULT_INT64, value);
}

static inline void sqlite3_result_double(sqlite3_context *context, double value) {
  zsql_result_number(context, ZSQL_RESULT_DOUBLE, zsql_bits(value));
}

static inline void sqlite3_result_blob(sqlite3_context *context, const void *data,
                                       int n, sqlite3_destructor_type destroy) {
  zsql_result_data(context, ZSQL_RESULT_BLOB, data, n, 0, destroy);
}

static inline void sqlite3_result_blob64(sqlite3_context *context, const void *data,
                                         sqlite3_uint64 n,
                                         sqlite3_destructor_type destroy) {
  zsql_result_data(context, ZSQL_RESULT_BLOB64, data, (int64_t)n, 0, destroy);
}

static inline void sqlite3_result_text(sqlite3_context *context, const char *text,
                                       int n, sqlite3_destructor_type destroy) {
  zsql_result_data(context, ZSQL_RESULT_TEXT, text, n, 0, destroy);
}

static inline void sqlite3_result_text16(sqlite3_context *context, const void *text,
                                         int n, sqlite3_destructor_type destroy) {
  zsql_result_data(context, ZSQL_RESULT_TEXT16, text, n, 0, destroy);
}

static inline void sqlite3_result_text16le(sqlite3_context *context, const void *text,
                                           int n, sqlite3_destructor_type destroy) {
  zsql_result_data(context, ZSQL_RESULT_TEXT16LE, text, n, 0, destroy);
}

static inline void sqlite3_result_text16be(sqlite3_context *context, const void *text,
                                           int n, sqlite3_destructor_type destroy) {
  zsql_result_data(context, ZSQL_RESULT_TEXT16BE, text, n, 0, destroy);
}

static inline void sqlite3_result_text64(sqlite3_context *context, const char *text,
                                         sqlite3_uint64 n,
                                         sqlite3_destructor_type destroy,
                                         unsigned char encoding) {
  zsql_result_data(context, ZSQL_RESULT_TEXT64, text, (int64_t)n, encoding, destroy);
}

static inline void sqlite3_result_error(sqlite3_context *context, const char *text,
                                        int n) {
  zsql_result(context, ZSQL_RESULT_ERROR, ZSQL_ADDRESS(text), n);
}

static inline void sqlite3_result_error16(sqlite3_context *context, const void *text,
                                          int n) {
  zsql_result(context, ZSQL_RESULT_ERROR16, ZSQL_ADDRESS(text), n);
}

static inline void sqlite3_result_error_toobig(sqlite3_context *context) {
  zsql_result(context, ZSQL_RESULT_ERROR_TOOBIG, 0, 0);
}

static inline void sqlite3_result_error_nomem(sqlite3_context *context) {
  zsql_result(context, ZSQL_RESULT_ERROR_NOMEM, 0, 0);
}

static inline void sqlite3_result_error_code(sqlite3_context *context, int code) {
  zsql_result(context, ZSQL_RESULT_ERROR_CODE, code, 0);
}

static inline void sqlite3_result_value(sqlite3_context *context,
                                        sqlite3_value *value) {
  zsql_result(context, ZSQL_RESULT_VALUE, zsql_value_at(value), 0);
}

static inline void sqlite3_result_zeroblob(sqlite3_context *context, int n) {
  zsql_result(context, ZSQL_RESULT_ZEROBLOB, n, 0);
}

static inline int sqlite3_result_zeroblob64(sqlite3_context *context,
                                            sqlite3_uint64 n) {
  return zsql_result(context, ZSQL_RESULT_ZEROBLOB64, (int64_t)n, 0);
}

static inline void sqlite3_result_subtype(sqlite3_context *context, unsigned subtype) {
  zsql_result(context, ZSQL_RESULT_SUBTYPE, subtype, 0);
}

static inline void sqlite3_result_pointer(sqlite3_context *context, void *pointer,
                                          const char *type, void (*destroy)(void *)) {
  zsql_result_waits(context, ZSQL_RESULT_POINTER, 0, 0);
  int64_t at[ZSQL_SLOTS] = {context->id,
                            ZSQL_RESULT_POINTER,
                            ZSQL_ADDRESS(pointer),
                            0,
                            0,
                            ZSQL_ADDRESS(type),
                            ZSQL_ADDRESS(zsql_owner(pointer, destroy))};
  zsql_engine(ZSQL_ENGINE_RESULT, at);
}

static inline int sqlite3_bind_pointer(sqlite3_stmt *s, int i, void *pointer,
                                       const char *type, void (*destroy)(void *)) {
  int64_t at[ZSQL_SLOTS] = {s ? zsql_stmt_at(s) : 0, i, ZSQL_ADDRESS(pointer),
                            ZSQL_ADDRESS(type),
                            ZSQL_ADDRESS(zsql_owner(pointer, destroy))};
  return (int)zsql_engine(ZSQL_ENGINE_BIND_POINTER, at);
}

static inline void *sqlite3_value_pointer(sqlite3_value *value, const char *type) {
  int64_t at[ZSQL_SLOTS] = {zsql_value_at(value), ZSQL_ADDRESS(type)};
  return ZSQL_POINTER(void *, zsql_engine(ZSQL_ENGINE_VALUE_POINTER, at));
}

/* ---- collations ---- */

typedef int (*ZsqlCompare)(void *, int, const void *, int, const void *);

static void zsql_collation_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, at[0]);
  if (at[1] == ZSQL_RELEASE) {
    zsql_release(c);
  } else {
    at[2] = ((ZsqlCompare)c->f[0])(c->app, (int)at[2], ZSQL_POINTER(void *, at[3]),
                                   (int)at[4], ZSQL_POINTER(void *, at[5]));
  }
}

static inline int zsql_create_collation(sqlite3 *db, const void *name, int encoding,
                                        void *app, ZsqlCompare compare,
                                        void (*destroy)(void *), int wide) {
  ZsqlCall *c = zsql_registration(zxv_callback(zsql_collation_run), db, app, destroy);
  if (!c) {
    return SQLITE_NOMEM;
  }
  c->f[0] = (void (*)(void))compare;
  int64_t at[ZSQL_SLOTS] = {zsql_db_at(db),  ZSQL_ADDRESS(name), encoding,
                            ZSQL_ADDRESS(c), compare != NULL,    wide};
  int rc = (int)zsql_engine(ZSQL_ENGINE_CREATE_COLLATION, at);
  if (rc) {
    /* This interface does not run the destructor when it fails. */
    free(c);
  }
  return rc;
}

static inline int sqlite3_create_collation(sqlite3 *db, const char *name, int encoding,
                                           void *app, ZsqlCompare compare) {
  return zsql_create_collation(db, name, encoding, app, compare, NULL, 0);
}

static inline int sqlite3_create_collation_v2(sqlite3 *db, const char *name,
                                              int encoding, void *app,
                                              ZsqlCompare compare,
                                              void (*destroy)(void *)) {
  return zsql_create_collation(db, name, encoding, app, compare, destroy, 0);
}

static inline int sqlite3_create_collation16(sqlite3 *db, const void *name,
                                             int encoding, void *app,
                                             ZsqlCompare compare) {
  return zsql_create_collation(db, name, encoding, app, compare, NULL, 1);
}

/* ---- hooks ---- */

/* Returns the previous application pointer, as the hook functions do. */
static inline void *zsql_hook(sqlite3 *db, int kind, zx_value run,
                              void (*function)(void), void *app, int extra,
                              int *status) {
  ZsqlCall *c = function ? zsql_registration(run, db, app, NULL) : NULL;
  if (function && !c) {
    *status = SQLITE_NOMEM;
    return NULL;
  }
  if (c) {
    c->f[0] = function;
  }
  int64_t at[ZSQL_SLOTS] = {zsql_db_at(db), kind, ZSQL_ADDRESS(c), extra};
  int rc = (int)zsql_engine(ZSQL_ENGINE_HOOK, at);
  ZsqlCall *known = ZSQL_POINTER(ZsqlCall *, at[1]);
  void *previous = at[2] ? ZSQL_POINTER(void *, at[2]) : known ? known->app : NULL;
  free(known);
  *status = rc;
  return previous;
}

static void zsql_commit_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, at[0]);
  if (at[1] == ZSQL_RELEASE) {
    zsql_release(c);
  } else {
    at[2] = ((int (*)(void *))c->f[0])(c->app);
  }
}

static inline void *sqlite3_commit_hook(sqlite3 *db, int (*function)(void *),
                                        void *app) {
  int rc;
  return zsql_hook(db, ZSQL_HOOK_COMMIT, zxv_callback(zsql_commit_run),
                   (void (*)(void))function, app, 0, &rc);
}

static inline void sqlite3_progress_handler(sqlite3 *db, int steps,
                                            int (*function)(void *), void *app) {
  int rc;
  zsql_hook(db, ZSQL_HOOK_PROGRESS, zxv_callback(zsql_commit_run),
            (void (*)(void))function, app, steps, &rc);
}

static void zsql_rollback_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, at[0]);
  if (at[1] == ZSQL_RELEASE) {
    zsql_release(c);
  } else {
    ((void (*)(void *))c->f[0])(c->app);
  }
}

static inline void *sqlite3_rollback_hook(sqlite3 *db, void (*function)(void *),
                                          void *app) {
  int rc;
  return zsql_hook(db, ZSQL_HOOK_ROLLBACK, zxv_callback(zsql_rollback_run),
                   (void (*)(void))function, app, 0, &rc);
}

typedef void (*ZsqlUpdate)(void *, int, const char *, const char *, sqlite3_int64);

static void zsql_update_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, at[0]);
  if (at[1] == ZSQL_RELEASE) {
    zsql_release(c);
  } else {
    ((ZsqlUpdate)c->f[0])(c->app, (int)at[2], ZSQL_POINTER(char *, at[3]),
                          ZSQL_POINTER(char *, at[4]), at[5]);
  }
}

static inline void *sqlite3_update_hook(sqlite3 *db, ZsqlUpdate function, void *app) {
  int rc;
  return zsql_hook(db, ZSQL_HOOK_UPDATE, zxv_callback(zsql_update_run),
                   (void (*)(void))function, app, 0, &rc);
}

typedef int (*ZsqlWal)(void *, sqlite3 *, const char *, int);

static void zsql_wal_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, at[0]);
  if (at[1] == ZSQL_RELEASE) {
    zsql_release(c);
  } else {
    at[2] = ((ZsqlWal)c->f[0])(c->app, c->db, ZSQL_POINTER(char *, at[2]), (int)at[3]);
  }
}

static inline void *sqlite3_wal_hook(sqlite3 *db, ZsqlWal function, void *app) {
  int rc;
  return zsql_hook(db, ZSQL_HOOK_WAL, zxv_callback(zsql_wal_run),
                   (void (*)(void))function, app, 0, &rc);
}

typedef void (*ZsqlPreupdate)(void *, sqlite3 *, int, const char *, const char *,
                              sqlite3_int64, sqlite3_int64);

static void zsql_preupdate_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, at[0]);
  if (at[1] == ZSQL_RELEASE) {
    zsql_release(c);
    return;
  }
  sqlite3_value *outer = c->db->lent;
  c->db->lent = NULL;
  ((ZsqlPreupdate)c->f[0])(c->app, c->db, (int)at[2], ZSQL_POINTER(char *, at[3]),
                           ZSQL_POINTER(char *, at[4]), at[5], at[6]);
  zsql_free_values(c->db->lent);
  c->db->lent = outer;
}

static inline void *sqlite3_preupdate_hook(sqlite3 *db, ZsqlPreupdate function,
                                           void *app) {
  int rc;
  return zsql_hook(db, ZSQL_HOOK_PREUPDATE, zxv_callback(zsql_preupdate_run),
                   (void (*)(void))function, app, 0, &rc);
}

static inline int zsql_preupdate_value(sqlite3 *db, int column, int newer,
                                       sqlite3_value **out) {
  sqlite3_value *v = calloc(1, sizeof(sqlite3_value));
  *out = NULL;
  if (!v) {
    return SQLITE_NOMEM;
  }
  int64_t at[ZSQL_SLOTS] = {zsql_db_at(db), column, newer, ZSQL_ADDRESS(&v->handle)};
  int rc = (int)zsql_engine(ZSQL_ENGINE_PREUPDATE_VALUE, at);
  if (rc) {
    free(v);
    return rc;
  }
  v->next = db->lent;
  db->lent = v;
  *out = v;
  return SQLITE_OK;
}

static inline int sqlite3_preupdate_old(sqlite3 *db, int column, sqlite3_value **out) {
  return zsql_preupdate_value(db, column, 0, out);
}

static inline int sqlite3_preupdate_new(sqlite3 *db, int column, sqlite3_value **out) {
  return zsql_preupdate_value(db, column, 1, out);
}

static inline int zsql_preupdate_info(sqlite3 *db, int kind) {
  int64_t at[ZSQL_SLOTS] = {zsql_db_at(db), kind};
  return (int)zsql_engine(ZSQL_ENGINE_PREUPDATE_INFO, at);
}

static inline int sqlite3_preupdate_count(sqlite3 *db) {
  return zsql_preupdate_info(db, ZSQL_PREUPDATE_COUNT);
}

static inline int sqlite3_preupdate_depth(sqlite3 *db) {
  return zsql_preupdate_info(db, ZSQL_PREUPDATE_DEPTH);
}

static inline int sqlite3_preupdate_blobwrite(sqlite3 *db) {
  return zsql_preupdate_info(db, ZSQL_PREUPDATE_BLOBWRITE);
}

static void zsql_busy_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, at[0]);
  if (at[1] == ZSQL_RELEASE) {
    zsql_release(c);
  } else {
    at[2] = ((int (*)(void *, int))c->f[0])(c->app, (int)at[2]);
  }
}

static inline int sqlite3_busy_handler(sqlite3 *db, int (*function)(void *, int),
                                       void *app) {
  int rc;
  zsql_hook(db, ZSQL_HOOK_BUSY, zxv_callback(zsql_busy_run), (void (*)(void))function,
            app, 0, &rc);
  return rc;
}

typedef int (*ZsqlAuthorizer)(void *, int, const char *, const char *, const char *,
                              const char *);

static void zsql_authorizer_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, at[0]);
  if (at[1] == ZSQL_RELEASE) {
    zsql_release(c);
  } else {
    at[2] = ((ZsqlAuthorizer)c->f[0])(
        c->app, (int)at[2], ZSQL_POINTER(char *, at[3]), ZSQL_POINTER(char *, at[4]),
        ZSQL_POINTER(char *, at[5]), ZSQL_POINTER(char *, at[6]));
  }
}

/* The provider still refuses ATTACH and the temporary storage pragmas itself. */
static inline int sqlite3_set_authorizer(sqlite3 *db, ZsqlAuthorizer function,
                                         void *app) {
  int rc;
  zsql_hook(db, ZSQL_HOOK_AUTHORIZER, zxv_callback(zsql_authorizer_run),
            (void (*)(void))function, app, 0, &rc);
  return rc;
}

static void zsql_trace_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, at[0]);
  if (at[1] == ZSQL_RELEASE) {
    zsql_release(c);
  } else {
    ((void (*)(void *, const char *))c->f[0])(c->app, ZSQL_POINTER(char *, at[2]));
  }
}

static inline void *sqlite3_trace(sqlite3 *db, void (*function)(void *, const char *),
                                  void *app) {
  int rc;
  return zsql_hook(db, ZSQL_HOOK_TRACE, zxv_callback(zsql_trace_run),
                   (void (*)(void))function, app, 0, &rc);
}

typedef void (*ZsqlProfile)(void *, const char *, sqlite3_uint64);

static void zsql_profile_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, at[0]);
  if (at[1] == ZSQL_RELEASE) {
    zsql_release(c);
  } else {
    ((ZsqlProfile)c->f[0])(c->app, ZSQL_POINTER(char *, at[2]), (sqlite3_uint64)at[3]);
  }
}

static inline void *sqlite3_profile(sqlite3 *db, ZsqlProfile function, void *app) {
  int rc;
  return zsql_hook(db, ZSQL_HOOK_PROFILE, zxv_callback(zsql_profile_run),
                   (void (*)(void))function, app, 0, &rc);
}

typedef int (*ZsqlTrace)(unsigned, void *, void *, void *);

static void zsql_trace_v2_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, at[0]);
  if (at[1] == ZSQL_RELEASE) {
    zsql_release(c);
    return;
  }
  unsigned event = (unsigned)at[2];
  sqlite3_int64 time = at[3];
  void *subject = event == SQLITE_TRACE_CLOSE ? c->db : NULL;
  for (sqlite3_stmt *s = c->db->first; s && !subject; s = s->next) {
    int64_t is[ZSQL_SLOTS] = {ZSQL_ADDRESS(&c->db->handle), ZSQL_ADDRESS(&s->handle)};
    if (zsql_engine(ZSQL_ENGINE_TRACED_STATEMENT, is)) {
      subject = s;
    }
  }
  /* SQLite also reports statements of its own, which only exist during the call. */
  sqlite3_stmt *own = subject ? NULL : calloc(1, sizeof(sqlite3_stmt));
  if (own) {
    int64_t is[ZSQL_SLOTS] = {ZSQL_ADDRESS(&c->db->handle), 0,
                              ZSQL_ADDRESS(&own->handle)};
    own->db = c->db;
    zsql_engine(ZSQL_ENGINE_TRACED_STATEMENT, is);
    subject = own;
  }
  void *detail = event == SQLITE_TRACE_STMT      ? ZSQL_POINTER(void *, at[3])
                 : event == SQLITE_TRACE_PROFILE ? &time
                                                 : NULL;
  at[2] = ((ZsqlTrace)c->f[0])(event, c->app, subject, detail);
  if (own) {
    zsql_statement_free(own);
  }
}

static inline int sqlite3_trace_v2(sqlite3 *db, unsigned mask, ZsqlTrace function,
                                   void *app) {
  int rc;
  zsql_hook(db, ZSQL_HOOK_TRACE_V2, zxv_callback(zsql_trace_v2_run),
            (void (*)(void))function, app, (int)mask, &rc);
  return rc;
}

typedef void (*ZsqlNotify)(void **, int);

static void zsql_unlock_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, at[0]);
  if (at[1] == ZSQL_RELEASE) {
    zsql_release(c);
    return;
  }
  ZsqlCall **calls = ZSQL_POINTER(ZsqlCall **, at[2]);
  int count = (int)at[3];
  void **apps = calloc((size_t)count, sizeof(void *));
  /* One call for all connections that wait with the same function. */
  for (int i = 0; apps && i < count; i++) {
    void (*function)(void) = calls[i]->f[0];
    int first = 1, n = 0;
    for (int j = 0; j < i; j++) {
      first = first && calls[j]->f[0] != function;
    }
    for (int j = i; first && j < count; j++) {
      if (calls[j]->f[0] == function) {
        apps[n++] = calls[j]->app;
      }
    }
    if (first) {
      ((ZsqlNotify)function)(apps, n);
    }
  }
  free(apps);
}

static inline int sqlite3_unlock_notify(sqlite3 *db, ZsqlNotify function, void *app) {
  int rc;
  zsql_hook(db, ZSQL_HOOK_UNLOCK, zxv_callback(zsql_unlock_run),
            (void (*)(void))function, app, 0, &rc);
  return rc;
}

typedef void (*ZsqlNeeded)(void *, sqlite3 *, int, const void *);

static void zsql_needed_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, at[0]);
  if (at[1] == ZSQL_RELEASE) {
    zsql_release(c);
  } else {
    ((ZsqlNeeded)c->f[0])(c->app, c->db, (int)at[2], ZSQL_POINTER(void *, at[3]));
  }
}

static inline int sqlite3_collation_needed(sqlite3 *db, void *app,
                                           void (*function)(void *, sqlite3 *, int,
                                                            const char *)) {
  int rc;
  zsql_hook(db, ZSQL_HOOK_COLLATION_NEEDED, zxv_callback(zsql_needed_run),
            (void (*)(void))function, app, 0, &rc);
  return rc;
}

static inline int sqlite3_collation_needed16(sqlite3 *db, void *app,
                                             ZsqlNeeded function) {
  int rc;
  zsql_hook(db, ZSQL_HOOK_COLLATION_NEEDED16, zxv_callback(zsql_needed_run),
            (void (*)(void))function, app, 0, &rc);
  return rc;
}

typedef unsigned (*ZsqlVacuum)(void *, const char *, unsigned, unsigned, unsigned);

static void zsql_vacuum_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, at[0]);
  if (at[1] == ZSQL_RELEASE) {
    zsql_release(c);
  } else {
    at[2] = ((ZsqlVacuum)c->f[0])(c->app, ZSQL_POINTER(char *, at[2]), (unsigned)at[3],
                                  (unsigned)at[4], (unsigned)at[5]);
  }
}

static inline int sqlite3_autovacuum_pages(sqlite3 *db, ZsqlVacuum function, void *app,
                                           void (*destroy)(void *)) {
  ZsqlCall *c = NULL;
  if (function) {
    c = zsql_registration(zxv_callback(zsql_vacuum_run), db, app, destroy);
    if (!c) {
      return SQLITE_NOMEM;
    }
    c->f[0] = (void (*)(void))function;
  } else if (destroy) {
    destroy(app);
  }
  int64_t at[ZSQL_SLOTS] = {zsql_db_at(db), ZSQL_ADDRESS(c)};
  return (int)zsql_engine(ZSQL_ENGINE_AUTOVACUUM_PAGES, at);
}
#endif
