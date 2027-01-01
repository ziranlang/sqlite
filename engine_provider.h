/* An optional function that the linked SQLite lacks. */
static _Noreturn void engine_missing(const char *name) {
  char text[128];
  snprintf(text, sizeof text, "SQLite was built without %s", name);
  engine_throw(text);
}

#ifdef ENGINE_WEAK
#define ENGINE_NEED(function, option)                                                  \
  do {                                                                                 \
    if (!(function)) {                                                                 \
      engine_missing(option);                                                          \
    }                                                                                  \
  } while (0)
#else
#define ENGINE_NEED(function, option) ((void)0)
#endif

static StatementConnection *engine_connection(int64_t address) {
  StatementConnection *c = zx_userdata_data(engine_value_at(address), &c_connection);
  if (c) {
    c->notice = NULL;
  }
  return c && c->db.connection && !c->destination ? c : NULL;
}

static sqlite3 *engine_database(int64_t address) {
  StatementConnection *c = engine_connection(address);
  return c ? c->db.connection : NULL;
}

static Statement *engine_statement(int64_t address) {
  Statement *s = zx_userdata_data(engine_value_at(address), &c_statement);
  return s && s->stmt ? s : NULL;
}

static sqlite3_value *engine_value(int64_t address) {
  StatementValue *v = zx_userdata_data(engine_value_at(address), &c_value);
  return v ? v->value : NULL;
}

/* Lend a value to ZX until its list is cleared. */
static int engine_lend(sqlite3_value *source, StatementValue **list, int64_t address) {
  StatementValue *v = calloc(1, sizeof *v);
  if (!v) {
    return SQLITE_NOMEM;
  }
  v->value = source;
  v->borrowed = 1;
  v->link = list;
  v->next = *list;
  if (v->next) {
    v->next->link = &v->next;
  }
  *list = v;
  engine_handle(address, zx_userdata(engine_frame->runtime, &c_value, v, zx_void()));
  return SQLITE_OK;
}

static void engine_reclaim(StatementValue **list) {
  while (*list) {
    value_invalidate(*list);
  }
}

/* An array of handles for a callback's arguments. */
static uint32_t engine_values(int count, sqlite3_value **values,
                              StatementValue **list) {
  if (count <= 0 || !engine_frame) {
    return 0;
  }
  uint32_t address = engine_alloc((size_t)count * 4);
  if (address) {
    memset(engine_bytes(address, (size_t)count * 4), 0, (size_t)count * 4);
    for (int i = 0; i < count; ++i) {
      if (engine_lend(values[i], list, address + (int64_t)i * 4)) {
        engine_reclaim(list);
        engine_release(address);
        return 0;
      }
    }
  }
  return address;
}

/* A ZX registration that SQLite holds as its application pointer. */
typedef struct EngineCall {
  uint32_t guest;
  StatementConnection *owner;
  struct EngineCall *next; /* Kept by the connection when SQLite has no destructor. */
} EngineCall;

static EngineCall *engine_call_new(StatementConnection *owner, int64_t guest) {
  engine_bytes(guest, 4);
  EngineCall *call = calloc(1, sizeof *call);
  if (call) {
    call->guest = (uint32_t)guest;
    call->owner = owner;
  }
  return call;
}

/* The same for a registration that the program gives away. AT is the status if there
 * is no record, and the registration is released then. */
static EngineCall *engine_call_take(StatementConnection *owner, int64_t guest,
                                    int64_t *at) {
  EngineCall *call = owner ? engine_call_new(owner, guest) : NULL;
  if (!call) {
    engine_bytes(guest, 4);
    engine_run((uint32_t)guest, ZSQL_RELEASE, NULL, 0);
    *at = owner ? SQLITE_NOMEM : SQLITE_MISUSE;
  }
  return call;
}

/* The record can be gone when a finalizer still makes SQLite call back. Another
 * image can reach a connection only through a shared cache. */
static int call_run(void *data, int event, int64_t *at, size_t count) {
  EngineCall *call = data;
  return engine_frame && call->owner->runtime == engine_frame->runtime &&
         engine_run(call->guest, event, at, count);
}

static void engine_call_free(void *call) {
  if (call) {
    call_run(call, ZSQL_RELEASE, NULL, 0);
    free(call);
  }
}

static void engine_call_keep(EngineCall *call) {
  call->next = call->owner->calls;
  call->owner->calls = call;
}

/* Release the registrations without a destructor after SQLite has closed. */
static void connection_calls_free(StatementConnection *c) {
  engine_reclaim(&c->lent);
  while (c->calls) {
    EngineCall *call = c->calls;
    c->calls = call->next;
    engine_call_free(call);
  }
  for (int i = 0; i < ZSQL_HOOK_COUNT; ++i) {
    EngineCall *call = c->hooks[i];
    c->hooks[i] = NULL;
    engine_call_free(call);
  }
}

/* Host objects with a ZX handle other than connections and statements. */
typedef struct EngineObject {
  void (*release)(struct EngineObject *);
  void *pointer;
  void *extra;
  StatementConnection *owner;
  StatementValue *values;
} EngineObject;

static void object_end(EngineObject *o) {
  engine_reclaim(&o->values);
  if (o->pointer) {
    o->release(o);
    o->pointer = NULL;
    if (o->owner) {
      o->owner->sessions--;
      connection_release(o->owner);
      o->owner = NULL;
    }
  }
}

static void object_release(void *data) {
  EngineFrame *f = engine_finalize();
  object_end(data);
  free(data);
  engine_resume(f);
}

static const ZxClass c_object = {.name = "SQLiteObject", .finalize = object_release};

/* Keep the connection that a session or changegroup uses open. */
static void object_own(EngineObject *o, StatementConnection *owner) {
  if (!o->owner) {
    o->owner = owner;
    owner->references++;
    owner->sessions++;
  }
}

static EngineObject *engine_object_new(int64_t handle, void *pointer,
                                       StatementConnection *owner,
                                       void (*release)(EngineObject *)) {
  EngineObject *o = calloc(1, sizeof *o);
  if (o) {
    o->pointer = pointer;
    o->release = release;
    if (owner) {
      object_own(o, owner);
    }
    engine_handle(handle, zx_userdata(engine_frame->runtime, &c_object, o, zx_void()));
  }
  return o;
}

/* The release function is also the type of an object. */
static EngineObject *engine_object(int64_t address, void (*release)(EngineObject *)) {
  EngineObject *o = zx_userdata_data(engine_value_at(address), &c_object);
  return o && o->pointer && o->release == release ? o : NULL;
}

static void op_object_free(int64_t *at) {
  EngineObject *o = zx_userdata_data(engine_value_at(at[0]), &c_object);
  if (o) {
    object_end(o);
  }
}

/* Give a buffer from SQLite to the program, which frees it with sqlite3_free. */
static int engine_give(int rc, void *data, int64_t size, int64_t *address) {
  *address = 0;
  if (!rc && data && size > 0) {
    *address = engine_copy(data, (size_t)size);
    rc = *address ? SQLITE_OK : SQLITE_NOMEM;
  }
  sqlite3_free(data);
  return rc;
}
