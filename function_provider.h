/* SQL functions, collations and connection hooks written in ZX. */

/* The SQL function call that SQLite is making, newest first. ZX names it by a
 * number, so a context kept past its callback is refused. */
typedef struct EngineContext {
  struct EngineContext *outer;
  sqlite3_context *context;
  uint32_t id;
  /* The arguments that the function can ask for, and those that it did ask for. */
  sqlite3_value **values;
  int count;
  StatementValue *lent;
} EngineContext;

static _Thread_local EngineContext *engine_context;
static _Thread_local uint32_t engine_context_id;

static void context_enter(EngineContext *c, sqlite3_context *context) {
  *c = (EngineContext){engine_context, context, ++engine_context_id, NULL, 0, NULL};
  engine_context = c;
}

static EngineContext *context_record(int64_t id) {
  EngineContext *c = engine_context;
  while (c && c->id != id) {
    c = c->outer;
  }
  if (!c) {
    engine_throw("the SQLite context is no longer valid");
  }
  return c;
}

static sqlite3_context *context_at(int64_t id) {
  return context_record(id)->context;
}

/* at: context, number of the argument, where its handle goes */
static void op_lend_argument(int64_t *at) {
  EngineContext *c = context_record(at[0]);
  int i = (int)at[1];
  at[0] = i >= 0 && i < c->count ? engine_lend(c->values[i], &c->lent, at[2])
                                 : SQLITE_RANGE;
}

typedef struct {
  uint32_t memory;
} EngineAggregate;

static int result_status(sqlite3_context *context, int kind, int64_t value,
                         int64_t size);

/* Run a function with its arguments in its own block. Returns 0 if that is not
 * possible, and -1 if the function did not finish. */
static int function_quick(EngineCall *call, int event, sqlite3_context *context,
                          int count, sqlite3_value **values) {
  if (!call->block || call->busy || !engine_frame ||
      call->owner->runtime != engine_frame->runtime) {
    return 0;
  }
  int64_t row = call->block + (int64_t)offsetof(ZsqlArguments, row);
  ZsqlCell *cells = row_open(row, count);
  if (count && !cells) {
    return 0;
  }
  for (int i = 0; i < count; i++) {
    cells = row_value(row, cells, i, values[i], 0);
  }
  EngineContext c;
  context_enter(&c, context);
  c.values = values;
  c.count = count;
  EngineAggregate *state =
      event == ZSQL_SCALAR ? NULL : sqlite3_aggregate_context(context, 0);
  ZsqlArguments *block = engine_bytes(call->block, sizeof *block);
  block->call = call->guest;
  block->event = event;
  block->context = c.id;
  block->count = count;
  block->state = state ? state->memory : 0;
  block->kind = 0;
  call->busy = 1;
  int ok = engine_run_block(call->guest, event, call->block);
  call->busy = 0;
  if (ok) {
    block = engine_bytes(call->block, sizeof *block);
    if (block->kind) {
      result_status(context, (int)block->kind - 1, block->value, block->size);
    }
  }
  engine_context = c.outer;
  engine_reclaim(&c.lent);
  return ok ? 1 : -1;
}

static void function_event(EngineCall *call, int event, sqlite3_context *context,
                           int count, sqlite3_value **values) {
  int quick = function_quick(call, event, context, count, values);
  if (quick > 0) {
    return;
  }
  if (quick < 0) {
    sqlite3_result_error(context, "the ZX function did not finish", -1);
    return;
  }
  StatementValue *lent = NULL;
  EngineContext c;
  int64_t at[] = {0, count, engine_values(count, values, &lent)};
  context_enter(&c, context);
  at[0] = c.id;
  int ok = (!count || at[2]) && call_run(call, event, at, 3);
  engine_context = c.outer;
  if (engine_frame) {
    engine_reclaim(&lent);
    engine_release((uint32_t)at[2]);
  }
  if (!ok) {
    sqlite3_result_error(context, "the ZX function did not finish", -1);
  }
}

static void function_scalar(sqlite3_context *context, int count, sqlite3_value **v) {
  function_event(sqlite3_user_data(context), ZSQL_SCALAR, context, count, v);
}

static void function_step(sqlite3_context *context, int count, sqlite3_value **v) {
  function_event(sqlite3_user_data(context), ZSQL_AGGREGATE_STEP, context, count, v);
}

static void function_inverse(sqlite3_context *context, int count, sqlite3_value **v) {
  function_event(sqlite3_user_data(context), ZSQL_INVERSE, context, count, v);
}

static void function_value(sqlite3_context *context) {
  function_event(sqlite3_user_data(context), ZSQL_VALUE, context, 0, NULL);
}

static void function_final(sqlite3_context *context) {
  function_event(sqlite3_user_data(context), ZSQL_FINAL, context, 0, NULL);
  EngineAggregate *state = sqlite3_aggregate_context(context, 0);
  if (state && engine_frame) {
    engine_release(state->memory);
    state->memory = 0;
  }
}

/* at: connection, name, argument count, encoding, registration, functions by
 * their event bits, whether the name is UTF-16, whether it is a window function. */
static void op_create_function(int64_t *at) {
  StatementConnection *c = engine_connection(at[0]);
  EngineCall *call = engine_call_take(c, at[4], at);
  if (!call) {
    return;
  }
  sqlite3 *db = c->db.connection;
  int64_t has = at[5];
  call->block =
      at[8] && engine_bytes(at[8], sizeof(ZsqlArguments)) ? (uint32_t)at[8] : 0;
#define ENGINE_HAS(event, function) ((has >> (event)) & 1 ? (function) : NULL)
  void (*scalar)(sqlite3_context *, int, sqlite3_value **) =
      ENGINE_HAS(ZSQL_SCALAR, function_scalar);
  void (*step)(sqlite3_context *, int, sqlite3_value **) =
      ENGINE_HAS(ZSQL_AGGREGATE_STEP, function_step);
  void (*final)(sqlite3_context *) = ENGINE_HAS(ZSQL_FINAL, function_final);
  int count = (int)at[2], encoding = (int)at[3];
  if (at[6]) {
    /* This variant has no destructor. The connection keeps the registration. */
    int rc = sqlite3_create_function16(db, engine_text16(at[1]), count, encoding, call,
                                       scalar, step, final);
    if (rc) {
      engine_call_free(call);
    } else {
      engine_call_keep(call);
    }
    at[0] = rc;
  } else if (at[7]) {
    at[0] = sqlite3_create_window_function(
        db, engine_text(at[1]), count, encoding, call, step, final,
        ENGINE_HAS(ZSQL_VALUE, function_value),
        ENGINE_HAS(ZSQL_INVERSE, function_inverse), engine_call_free);
  } else {
    at[0] = sqlite3_create_function_v2(db, engine_text(at[1]), count, encoding, call,
                                       scalar, step, final, engine_call_free);
  }
#undef ENGINE_HAS
}

static int collation_compare(void *data, int n, const void *a, int m, const void *b) {
  EngineCall *call = data;
  if (!engine_frame) {
    return 0;
  }
  int64_t at[] = {n, engine_copy(a, (size_t)n), m, engine_copy(b, (size_t)m)};
  uint32_t left = (uint32_t)at[1], right = (uint32_t)at[3];
  int ok = call_run(call, ZSQL_EVENT, at, 4);
  engine_release(left);
  engine_release(right);
  return ok ? (int)at[0] : 0;
}

/* at: connection, name, encoding, registration, whether it has a function,
 * whether the name is UTF-16. SQLite does not run the destructor when this fails,
 * so the program frees the registration then. */
static void op_create_collation(int64_t *at) {
  StatementConnection *c = engine_connection(at[0]);
  EngineCall *call = c ? engine_call_new(c, at[3]) : NULL;
  int (*compare)(void *, int, const void *, int, const void *) =
      at[4] ? collation_compare : NULL;
  int rc = c ? SQLITE_NOMEM : SQLITE_MISUSE;
  if (call && at[5]) {
    rc = sqlite3_create_collation16(c->db.connection, engine_text16(at[1]), (int)at[2],
                                    call, compare);
    if (!rc) {
      engine_call_keep(call);
    }
  } else if (call) {
    rc = sqlite3_create_collation_v2(c->db.connection, engine_text(at[1]), (int)at[2],
                                     call, compare, engine_call_free);
  }
  if (rc) {
    free(call);
  }
  at[0] = rc;
}

static void op_overload_function(int64_t *at) {
  sqlite3 *db = engine_database(at[0]);
  at[0] = db ? sqlite3_overload_function(db, engine_text(at[1]), (int)at[2])
             : SQLITE_MISUSE;
}

static void op_user_data(int64_t *at) {
  sqlite3_context *context = context_at(at[0]);
  EngineCall *call = sqlite3_user_data(context);
  at[0] = call ? call->guest : 0;
  at[1] = at[1] && sqlite3_context_db_handle(context) == engine_database(at[1]);
}

static void op_aggregate_context(int64_t *at) {
  sqlite3_context *context = context_at(at[0]);
  int size = (int)at[1];
  EngineAggregate *state =
      sqlite3_aggregate_context(context, size > 0 ? (int)sizeof *state : 0);
  at[0] = 0;
  if (state) {
    if (!state->memory && size > 0) {
      state->memory = engine_alloc((size_t)size);
      if (state->memory) {
        memset(engine_bytes(state->memory, (uint64_t)size), 0, (size_t)size);
      }
    }
    at[0] = state->memory;
  }
}

static void op_aggregate_count(int64_t *at) {
#ifndef SQLITE_OMIT_DEPRECATED
  ENGINE_NEED(sqlite3_aggregate_count, "deprecated interfaces");
  at[0] = sqlite3_aggregate_count(context_at(at[0]));
#else
  engine_missing("deprecated interfaces");
#endif
}

/* A program pointer that SQLite holds with its destructor. */
typedef struct {
  uint32_t value, release;
} EnginePointer;

static void pointer_free(void *data) {
  EnginePointer *p = data;
  engine_run(p->release, ZSQL_RELEASE, NULL, 0);
  free(p);
}

static EnginePointer *pointer_new(int64_t value, int64_t release) {
  engine_bytes(release, 4);
  EnginePointer *p = malloc(sizeof *p);
  if (p) {
    *p = (EnginePointer){(uint32_t)value, (uint32_t)release};
  }
  return p;
}

static void op_get_auxdata(int64_t *at) {
  EnginePointer *p = sqlite3_get_auxdata(context_at(at[0]), (int)at[1]);
  at[0] = p ? p->value : 0;
}

static void op_set_auxdata(int64_t *at) {
  EnginePointer *p = pointer_new(at[2], at[3]);
  if (p) {
    sqlite3_set_auxdata(context_at(at[0]), (int)at[1], p, pointer_free);
  } else {
    engine_run((uint32_t)at[3], ZSQL_RELEASE, NULL, 0);
  }
}

/* SQLite compares pointer types by name and keeps the string. The prefix stops C
 * extensions in the engine from taking a ZX address for a host pointer. */
static const char *pointer_type(int64_t address) {
  typedef struct TypeName {
    struct TypeName *next;
    char text[];
  } TypeName;

  static _Thread_local TypeName *names;
  const char *type = engine_view(address);
  if (!type) {
    return NULL;
  }
  for (TypeName *name = names; name; name = name->next) {
    if (!strcmp(name->text + 3, type)) {
      return name->text;
    }
  }
  TypeName *name = malloc(sizeof *name + strlen(type) + 4);
  if (!name) {
    return NULL;
  }
  strcpy(name->text, "zx:");
  strcat(name->text, type);
  name->next = names;
  names = name;
  return name->text;
}

/* at: statement, parameter, pointer, type, release */
static void op_bind_pointer(int64_t *at) {
  Statement *s = engine_statement(at[0]);
  EnginePointer *p = s ? pointer_new(at[2], at[4]) : NULL;
  if (p) {
    at[0] =
        sqlite3_bind_pointer(s->stmt, (int)at[1], p, pointer_type(at[3]), pointer_free);
  } else {
    engine_run((uint32_t)at[4], ZSQL_RELEASE, NULL, 0);
    at[0] = s ? SQLITE_NOMEM : SQLITE_MISUSE;
  }
}

static void op_value_pointer(int64_t *at) {
  sqlite3_value *v = engine_value(at[0]);
  EnginePointer *p = v ? sqlite3_value_pointer(v, pointer_type(at[1])) : NULL;
  at[0] = p ? p->value : 0;
}

/* The simple results, which can also come with the end of a call. */
static int result_status(sqlite3_context *context, int kind, int64_t value,
                         int64_t size) {
  const void *data = kind == ZSQL_RESULT_TEXT || kind == ZSQL_RESULT_BLOB
                         ? engine_bytes(value, (uint64_t)size)
                         : NULL;
  switch (kind) {
  case ZSQL_RESULT_NULL:
    sqlite3_result_null(context);
    break;
  case ZSQL_RESULT_INT:
    sqlite3_result_int(context, (int)value);
    break;
  case ZSQL_RESULT_INT64:
    sqlite3_result_int64(context, value);
    break;
  case ZSQL_RESULT_DOUBLE:
    sqlite3_result_double(context, engine_double(value));
    break;
  case ZSQL_RESULT_BLOB:
    sqlite3_result_blob(context, data, (int)size, SQLITE_TRANSIENT);
    break;
  case ZSQL_RESULT_TEXT:
    sqlite3_result_text(context, data, (int)size, SQLITE_TRANSIENT);
    break;
  case ZSQL_RESULT_ERROR_NOMEM:
    sqlite3_result_error_nomem(context);
    break;
  default:
    return SQLITE_MISUSE;
  }
  return SQLITE_OK;
}

/* at: context, kind, value or address, length, encoding, type, release */
static void op_result(int64_t *at) {
  sqlite3_context *context = context_at(at[0]);
  int64_t value = at[2], size = at[3];
  int kind = (int)at[1], length = (int)size;
  const void *data = NULL;
  at[0] = SQLITE_OK;
  if (kind >= ZSQL_RESULT_BLOB && kind <= ZSQL_RESULT_ERROR16 && value) {
    int wide = kind == ZSQL_RESULT_TEXT16 || kind == ZSQL_RESULT_TEXT16LE ||
               kind == ZSQL_RESULT_TEXT16BE || kind == ZSQL_RESULT_ERROR16;
    if (size < 0) {
      length = (int)(wide ? engine_units(value) : strlen(engine_view(value)));
      size = length;
    }
    data = engine_bytes(value, (uint64_t)size);
  }
  switch (kind) {
  case ZSQL_RESULT_BLOB64:
    sqlite3_result_blob64(context, data, (sqlite3_uint64)size, SQLITE_TRANSIENT);
    break;
  case ZSQL_RESULT_TEXT16:
    sqlite3_result_text16(context, data, length, SQLITE_TRANSIENT);
    break;
  case ZSQL_RESULT_TEXT16LE:
    sqlite3_result_text16le(context, data, length, SQLITE_TRANSIENT);
    break;
  case ZSQL_RESULT_TEXT16BE:
    sqlite3_result_text16be(context, data, length, SQLITE_TRANSIENT);
    break;
  case ZSQL_RESULT_TEXT64:
    sqlite3_result_text64(context, data, (sqlite3_uint64)size, SQLITE_TRANSIENT,
                          (unsigned char)at[4]);
    break;
  case ZSQL_RESULT_ERROR:
    sqlite3_result_error(context, data ? data : "", data ? length : 0);
    break;
  case ZSQL_RESULT_ERROR16:
    sqlite3_result_error16(context, data ? data : "\0", data ? length : 0);
    break;
  case ZSQL_RESULT_ERROR_TOOBIG:
    sqlite3_result_error_toobig(context);
    break;
  case ZSQL_RESULT_ERROR_CODE:
    sqlite3_result_error_code(context, (int)value);
    break;
  case ZSQL_RESULT_VALUE: {
    sqlite3_value *source = engine_value(value);
    if (source) {
      sqlite3_result_value(context, source);
    } else {
      sqlite3_result_error_code(context, SQLITE_MISUSE);
    }
    break;
  }
  case ZSQL_RESULT_POINTER: {
    EnginePointer *p = pointer_new(value, at[6]);
    if (p) {
      sqlite3_result_pointer(context, p, pointer_type(at[5]), pointer_free);
    } else {
      engine_run((uint32_t)at[6], ZSQL_RELEASE, NULL, 0);
      sqlite3_result_error_nomem(context);
    }
    break;
  }
  case ZSQL_RESULT_ZEROBLOB:
    sqlite3_result_zeroblob(context, (int)value);
    break;
  case ZSQL_RESULT_ZEROBLOB64:
    at[0] = sqlite3_result_zeroblob64(context, (sqlite3_uint64)value);
    break;
  case ZSQL_RESULT_SUBTYPE:
    sqlite3_result_subtype(context, (unsigned)value);
    break;
  default:
    at[0] = result_status(context, kind, value, size);
  }
}

/* ---- connection hooks ---- */

static int hook_commit(void *data) {
  int64_t at[] = {0};
  return !call_run(data, ZSQL_EVENT, at, 1) || at[0];
}

static void hook_rollback(void *data) {
  call_run(data, ZSQL_EVENT, NULL, 0);
}

static void hook_update(void *data, int op, const char *schema, const char *table,
                        sqlite3_int64 row) {
  if (!engine_frame) {
    return;
  }
  int64_t at[] = {op, engine_copy_text(schema), engine_copy_text(table), row};
  uint32_t texts[] = {(uint32_t)at[1], (uint32_t)at[2]};
  call_run(data, ZSQL_EVENT, at, 4);
  engine_release(texts[0]);
  engine_release(texts[1]);
}

static int hook_wal(void *data, sqlite3 *db, const char *schema, int pages) {
  (void)db;
  if (!engine_frame) {
    return SQLITE_OK;
  }
  int64_t at[] = {engine_copy_text(schema), pages};
  uint32_t text = (uint32_t)at[0];
  int ok = call_run(data, ZSQL_EVENT, at, 2);
  engine_release(text);
  return ok ? (int)at[0] : SQLITE_ERROR;
}

#if defined(SQLITE_ENABLE_PREUPDATE_HOOK)

static void hook_preupdate(void *data, sqlite3 *db, int op, const char *schema,
                           const char *table, sqlite3_int64 old_row,
                           sqlite3_int64 new_row) {
  (void)db;
  EngineCall *call = data;
  if (!engine_frame) {
    return;
  }
  int64_t at[] = {op, engine_copy_text(schema), engine_copy_text(table), old_row,
                  new_row};
  uint32_t texts[] = {(uint32_t)at[1], (uint32_t)at[2]};
  call->owner->preupdate++;
  call_run(call, ZSQL_EVENT, at, 5);
  call->owner->preupdate--;
  engine_reclaim(&call->owner->lent);
  engine_release(texts[0]);
  engine_release(texts[1]);
}
#endif

/* at: connection, column, whether the new value, handle */
static void op_preupdate_value(int64_t *at) {
#if defined(SQLITE_ENABLE_PREUPDATE_HOOK)
  StatementConnection *c = engine_connection(at[0]);
  sqlite3_value *value = NULL;
  at[0] = SQLITE_MISUSE;
  if (c && c->preupdate) {
    at[0] = (at[2] ? sqlite3_preupdate_new : sqlite3_preupdate_old)(c->db.connection,
                                                                    (int)at[1], &value);
    if (!at[0]) {
      at[0] = engine_lend(value, &c->lent, at[3]);
    }
  }
#else
  (void)at;
  engine_missing("SQLITE_ENABLE_PREUPDATE_HOOK");
#endif
}

static void op_preupdate_info(int64_t *at) {
#if defined(SQLITE_ENABLE_PREUPDATE_HOOK)
  StatementConnection *c = engine_connection(at[0]);
  int kind = (int)at[1];
  at[0] = 0;
  if (c && c->preupdate) {
    sqlite3 *db = c->db.connection;
    at[0] = kind == ZSQL_PREUPDATE_COUNT   ? sqlite3_preupdate_count(db)
            : kind == ZSQL_PREUPDATE_DEPTH ? sqlite3_preupdate_depth(db)
                                           : sqlite3_preupdate_blobwrite(db);
  }
#else
  (void)at;
  engine_missing("SQLITE_ENABLE_PREUPDATE_HOOK");
#endif
}

static int hook_busy(void *data, int count) {
  int64_t at[] = {count};
  return call_run(data, ZSQL_EVENT, at, 1) ? (int)at[0] : 0;
}

/* The provider's own rules come first. ZX can only refuse more. */
static int hook_authorize(EngineCall *call, int action, const char *const texts[4]) {
  if (!engine_frame) {
    return SQLITE_DENY;
  }
  int64_t at[5] = {action};
  uint32_t copies[4];
  for (int i = 0; i < 4; ++i) {
    at[i + 1] = copies[i] = engine_copy_text(texts[i]);
  }
  int ok = call_run(call, ZSQL_EVENT, at, 5);
  for (int i = 0; i < 4; ++i) {
    engine_release(copies[i]);
  }
  return ok ? (int)at[0] : SQLITE_DENY;
}

static void hook_text(EngineCall *call, const char *text, int64_t value) {
  if (engine_frame) {
    int64_t at[] = {engine_copy_text(text), value};
    uint32_t copy = (uint32_t)at[0];
    call_run(call, ZSQL_EVENT, at, 2);
    engine_release(copy);
  }
}

#ifndef SQLITE_OMIT_DEPRECATED
static void hook_trace(void *data, const char *sql) {
  hook_text(data, sql, 0);
}

static void hook_profile(void *data, const char *sql, sqlite3_uint64 time) {
  hook_text(data, sql, (int64_t)time);
}
#endif

static int hook_trace_v2(unsigned event, void *data, void *subject, void *detail) {
  EngineCall *call = data;
  if (!engine_frame) {
    return 0;
  }
  int64_t at[] = {event, 0};
  sqlite3_stmt *outer = call->owner->traced;
  if (event == SQLITE_TRACE_STMT) {
    at[1] = engine_copy_text(detail);
  } else if (event == SQLITE_TRACE_PROFILE) {
    memcpy(&at[1], detail, sizeof at[1]);
  }
  uint32_t text = event == SQLITE_TRACE_STMT ? (uint32_t)at[1] : 0;
  call->owner->traced = event == SQLITE_TRACE_CLOSE ? NULL : subject;
  Statement *shown = call->owner->shown;
  call->owner->shown = NULL;
  int ok = call_run(call, ZSQL_EVENT, at, 2);
  if (call->owner->shown) {
    statement_clear_values(call->owner->shown);
    call->owner->shown->stmt = NULL;
  }
  call->owner->shown = shown;
  call->owner->traced = outer;
  engine_release(text);
  return ok ? (int)at[0] : 0;
}

/* at: connection, statement, handle. Whether the trace callback is about this
 * statement. Without one, lend the statement that SQLite runs for itself. */
static void op_traced_statement(int64_t *at) {
  StatementConnection *c = engine_connection(at[0]);
  Statement *s = engine_statement(at[1]);
  if (at[1] || !c || !c->traced) {
    at[0] = s && c && s->stmt == c->traced;
    return;
  }
  s = calloc(1, sizeof *s);
  at[0] = s != NULL;
  if (s) {
    s->stmt = c->shown ? NULL : c->traced;
    s->owner = c;
    s->borrowed = 1;
    c->shown = c->shown ? c->shown : s;
    engine_handle(at[2],
                  zx_userdata(engine_frame->runtime, &c_statement, s, zx_void()));
  }
}

static void hook_collation(EngineCall *call, int encoding, uint32_t name) {
  int64_t at[] = {encoding, name};
  call_run(call, ZSQL_EVENT, at, 2);
  engine_release(name);
}

static void hook_collation_needed(void *data, sqlite3 *db, int encoding,
                                  const char *name) {
  (void)db;
  if (engine_frame) {
    hook_collation(data, encoding, engine_copy_text(name));
  }
}

static void hook_collation_needed16(void *data, sqlite3 *db, int encoding,
                                    const void *name) {
  (void)db;
  if (engine_frame) {
    hook_collation(data, encoding, engine_copy_text16(name));
  }
}

#if defined(SQLITE_ENABLE_UNLOCK_NOTIFY)
/* SQLite joins the waiting connections with the same callback in one call. ZX
 * separates them by their own function. */
static void hook_unlock(void **calls, int count) {
  uint32_t list = engine_frame ? engine_alloc((size_t)count * ENGINE_POINTER) : 0;
  if (!list) {
    return;
  }
  for (int i = 0; i < count; ++i) {
    engine_store_pointer(list + (int64_t)i * ENGINE_POINTER,
                         ((EngineCall *)calls[i])->guest);
  }
  int64_t at[] = {list, count};
  call_run(calls[0], ZSQL_EVENT, at, 2);
  engine_release(list);
}
#endif

/* at: connection, hook, registration or null, mask or step count. Returns the
 * status, the previous registration and any other previous pointer. */
static void op_hook(int64_t *at) {
  StatementConnection *c = engine_connection(at[0]);
  int kind = (int)at[1], extra = (int)at[3];
  if (!c || kind < 0 || kind >= ZSQL_HOOK_COUNT) {
    engine_run((uint32_t)at[2], ZSQL_RELEASE, NULL, 0);
    at[0] = SQLITE_MISUSE;
    at[1] = at[2] = 0;
    return;
  }
  EngineCall *call = at[2] ? engine_call_take(c, at[2], at) : NULL;
  if (at[2] && !call) {
    at[1] = at[2] = 0;
    return;
  }
  /* The three trace interfaces share one callback in SQLite. */
  int slot = kind == ZSQL_HOOK_TRACE_V2             ? ZSQL_HOOK_TRACE
             : kind == ZSQL_HOOK_COLLATION_NEEDED16 ? ZSQL_HOOK_COLLATION_NEEDED
                                                    : kind;
  EngineCall *known = c->hooks[slot];
  sqlite3 *db = c->db.connection;
  void *previous = known;
  int rc = SQLITE_OK;
  switch (kind) {
  case ZSQL_HOOK_COMMIT:
    previous = sqlite3_commit_hook(db, call ? hook_commit : NULL, call);
    break;
  case ZSQL_HOOK_ROLLBACK:
    previous = sqlite3_rollback_hook(db, call ? hook_rollback : NULL, call);
    break;
  case ZSQL_HOOK_UPDATE:
    previous = sqlite3_update_hook(db, call ? hook_update : NULL, call);
    break;
  case ZSQL_HOOK_WAL:
    previous = sqlite3_wal_hook(db, call ? hook_wal : NULL, call);
    break;
  case ZSQL_HOOK_PREUPDATE:
#if defined(SQLITE_ENABLE_PREUPDATE_HOOK)
    ENGINE_NEED(sqlite3_preupdate_hook, "SQLITE_ENABLE_PREUPDATE_HOOK");
    previous = sqlite3_preupdate_hook(db, call ? hook_preupdate : NULL, call);
    break;
#else
    engine_missing("SQLITE_ENABLE_PREUPDATE_HOOK");
#endif
  case ZSQL_HOOK_PROGRESS:
    sqlite3_progress_handler(db, extra, call ? hook_commit : NULL, call);
    break;
  case ZSQL_HOOK_BUSY:
    rc = sqlite3_busy_handler(db, call ? hook_busy : NULL, call);
    break;
  case ZSQL_HOOK_AUTHORIZER:
    /* As in SQLite, a new authorizer expires the prepared statements and a removed
     * one does not. */
    rc = call ? sqlite3_set_authorizer(db, statement_authorize, c) : SQLITE_OK;
    break;
#ifndef SQLITE_OMIT_DEPRECATED
  case ZSQL_HOOK_TRACE:
    ENGINE_NEED(sqlite3_trace, "deprecated interfaces");
    previous = sqlite3_trace(db, call ? hook_trace : NULL, call);
    break;
  case ZSQL_HOOK_PROFILE:
    ENGINE_NEED(sqlite3_profile, "deprecated interfaces");
    previous = sqlite3_profile(db, call ? hook_profile : NULL, call);
    break;
#endif
  case ZSQL_HOOK_TRACE_V2:
    rc = sqlite3_trace_v2(db, (unsigned)extra, call ? hook_trace_v2 : NULL, call);
    break;
  case ZSQL_HOOK_UNLOCK:
#if defined(SQLITE_ENABLE_UNLOCK_NOTIFY)
    ENGINE_NEED(sqlite3_unlock_notify, "SQLITE_ENABLE_UNLOCK_NOTIFY");
    /* The callback can run now, or later from another connection. */
    rc = sqlite3_unlock_notify(db, call ? hook_unlock : NULL, call);
    break;
#else
    engine_missing("SQLITE_ENABLE_UNLOCK_NOTIFY");
#endif
  case ZSQL_HOOK_COLLATION_NEEDED:
    rc = sqlite3_collation_needed(db, call, call ? hook_collation_needed : NULL);
    break;
  case ZSQL_HOOK_COLLATION_NEEDED16:
    rc = sqlite3_collation_needed16(db, call, call ? hook_collation_needed16 : NULL);
    break;
  default:
    engine_missing("deprecated interfaces");
  }
  c->hooks[slot] = call;
  at[0] = rc;
  at[1] = known ? known->guest : 0;
  at[2] = previous == known ? 0 : (int64_t)(uint32_t)(uintptr_t)previous;
  free(known);
}

static unsigned hook_autovacuum(void *data, const char *schema, unsigned pages,
                                unsigned free_pages, unsigned page_size) {
  if (!engine_frame) {
    return 0;
  }
  int64_t at[] = {engine_copy_text(schema), pages, free_pages, page_size};
  uint32_t text = (uint32_t)at[0];
  int ok = call_run(data, ZSQL_EVENT, at, 4);
  engine_release(text);
  return ok ? (unsigned)at[0] : 0;
}

static void op_autovacuum_pages(int64_t *at) {
#if SQLITE_VERSION_NUMBER >= 3037000
  StatementConnection *c = engine_connection(at[0]);
  EngineCall *call = at[1] ? engine_call_take(c, at[1], at) : NULL;
  if (call) {
    at[0] = sqlite3_autovacuum_pages(c->db.connection, hook_autovacuum, call,
                                     engine_call_free);
  } else if (!at[1]) {
    at[0] = c ? sqlite3_autovacuum_pages(c->db.connection, NULL, NULL, NULL)
              : SQLITE_MISUSE;
  }
#else
  (void)at;
  engine_missing("sqlite3_autovacuum_pages");
#endif
}
