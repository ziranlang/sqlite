#include "zx/memory.h"

/* Calls between the SQLite engine and functions of a ZX program. The engine keeps
 * host records. Only addresses in the image's C memory reach the program. */
typedef struct EngineText {
  struct EngineText *next;
  char data[];
} EngineText;

typedef struct EngineFrame {
  struct EngineFrame *outer;
  ZxRuntime *runtime;
  EngineText *texts;
  ZxValue error;
  ZxRoots roots;
  int failed;
} EngineFrame;

/* The call from ZX that the engine is running for on this thread, if any. */
static _Thread_local EngineFrame *engine_frame;

static void engine_enter(ZxRuntime *r, EngineFrame *f) {
  *f = (EngineFrame){.outer = engine_frame,
                     .runtime = r,
                     .error = zx_void(),
                     .roots = {r->roots, NULL, 1}};
  f->roots.values = &f->error;
  r->roots = &f->roots;
  engine_frame = f;
}

static void engine_unwind(EngineFrame *f) {
  while (f->texts) {
    EngineText *text = f->texts;
    f->texts = text->next;
    free(text);
  }
  engine_frame = f->outer;
  f->runtime->roots = f->roots.parent;
}

/* Continue the exception or the end of a callback once SQLite has returned. */
static void engine_leave(EngineFrame *f) {
  engine_unwind(f);
  if (f->runtime->trapped) {
    zx_trap_continue(f->runtime);
  }
  if (f->failed) {
    zx_throw(f->runtime, f->error);
  }
}

static _Noreturn void engine_throw(const char *text) {
  EngineFrame *f = engine_frame;
  ZxValue error = zx_utf8(f->runtime, text);
  engine_unwind(f);
  zx_throw(f->runtime, error);
}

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

static ZxMemory *engine_linear(void) {
  return &engine_frame->runtime->memory;
}

/* Only an operation can end the program this way, never a callback. */
static _Noreturn void engine_trap(void) {
  ZxMemory *m = engine_linear();
  engine_unwind(engine_frame);
  zx_memory_trap(m);
}

static int engine_inside(int64_t address, uint64_t size) {
  uint64_t end = engine_linear()->size;
  return address > 0 && (uint64_t)address <= end && size <= end - (uint64_t)address;
}

/* SIZE bytes of C memory at ADDRESS, or NULL for a null pointer. The memory of some
 * hosts moves when it grows, so a view ends at the next allocation or callback. */
static void *engine_bytes(int64_t address, uint64_t size) {
  if (!address) {
    return NULL;
  }
  if (!engine_inside(address, size)) {
    engine_trap();
  }
  return engine_linear()->base + address;
}

/* The same for text that a callback returned, or NULL if it is not valid. */
static char *engine_peek(int64_t address) {
  if (!engine_inside(address, 1)) {
    return NULL;
  }
  char *text = (char *)engine_linear()->base + address;
  return memchr(text, 0, engine_linear()->size - (size_t)address) ? text : NULL;
}

static char *engine_view(int64_t address) {
  char *text = engine_peek(address);
  if (address && !text) {
    engine_trap();
  }
  return text;
}

/* The size of text in two-byte units, without its terminator. */
static size_t engine_units(int64_t address) {
  size_t size = 0;
  for (;;) {
    const char *unit = engine_bytes(address + (int64_t)size, 2);
    if (!unit || !(unit[0] || unit[1])) {
      return size;
    }
    size += 2;
  }
}

/* A copy that lasts until the operation returns. */
static void *engine_data(int64_t address, uint64_t size) {
  const void *view = engine_bytes(address, size);
  if (!view) {
    return NULL;
  }
  EngineText *copy = malloc(sizeof *copy + (size_t)size + 2);
  if (!copy) {
    engine_throw("SQLite is out of memory");
  }
  memcpy(copy->data, view, (size_t)size);
  copy->data[size] = copy->data[size + 1] = 0;
  copy->next = engine_frame->texts;
  engine_frame->texts = copy;
  return copy->data;
}

static char *engine_text(int64_t address) {
  const char *text = engine_view(address);
  return text ? engine_data(address, strlen(text)) : NULL;
}

static void *engine_text16(int64_t address) {
  return address ? engine_data(address, engine_units(address)) : NULL;
}

static uint32_t engine_alloc(size_t size) {
  return size < UINT32_MAX / 2 ? zx_memory_alloc(engine_linear(), (uint32_t)size) : 0;
}

static void engine_release(uint32_t address) {
  if (address) {
    zx_memory_free(engine_linear(), address);
  }
}

/* A copy with two zero bytes after it, which end text of either unit size. */
static uint32_t engine_copy(const void *data, size_t size) {
  uint32_t address = data ? engine_alloc(size + 2) : 0;
  if (address) {
    char *to = engine_bytes(address, size + 2);
    memcpy(to, data, size);
    to[size] = to[size + 1] = 0;
  }
  return address;
}

static uint32_t engine_copy_text(const char *text) {
  return engine_copy(text, text ? strlen(text) : 0);
}

static uint32_t engine_copy_text16(const char *text) {
  size_t size = 0;
  while (text && (text[size] || text[size + 1])) {
    size += 2;
  }
  return engine_copy(text, size);
}

static void engine_store(int64_t address, const void *data, size_t size) {
  void *to = engine_bytes(address, size);
  if (to) {
    memcpy(to, data, size);
  }
}

/* A pointer in C memory takes eight bytes. */
enum { ENGINE_POINTER = 8 };

static void engine_store_pointer(int64_t address, uint32_t pointer) {
  uint64_t value = pointer;
  engine_store(address, &value, sizeof value);
}

static uint32_t engine_pointer_at(int64_t address) {
  uint64_t value = 0;
  memcpy(&value, engine_bytes(address, sizeof value), sizeof value);
  return (uint32_t)value;
}

static ZxValue engine_value_at(int64_t address) {
  return engine_bytes(address, 4)
             ? zx_memory_load_value(engine_linear(), (uint32_t)address)
             : zx_void();
}

static void engine_handle(int64_t address, ZxValue handle) {
  engine_bytes(address, 4);
  zx_memory_store_value(engine_linear(), (uint32_t)address, handle);
}

static double engine_double(int64_t bits) {
  double value;
  memcpy(&value, &bits, sizeof value);
  return value;
}

static int64_t engine_bits(double value) {
  int64_t bits;
  memcpy(&bits, &value, sizeof bits);
  return bits;
}

/* Run the ZX function of a registration. AT holds its arguments and results.
 * Returns 0 if it threw or no ZX call is active, as when a runtime ends. */
static int engine_run(uint32_t call, int event, int64_t *at, size_t count) {
  EngineFrame *f = engine_frame;
  if (!f || !call || f->runtime->trapped || (f->failed && event != ZSQL_RELEASE)) {
    return 0;
  }
  ZxRuntime *r = f->runtime;
  size_t size = count * sizeof *at;
  int64_t head[] = {call, event};
  uint32_t address = engine_alloc(sizeof head + size);
  if (!address) {
    return 0;
  }
  char *slots = engine_bytes(address, sizeof head + size);
  memcpy(slots, head, sizeof head);
  if (size) {
    memcpy(slots + sizeof head, at, size);
  }
  ZxValue argument = zx_number(address), result = zx_void();
  int ok = zx_protected_call(r, engine_value_at(call), &argument, 1, &result);
  engine_frame = f;
  if (ok && size) {
    memcpy(at, (char *)engine_bytes(address, sizeof head + size) + sizeof head, size);
  } else if (!ok && !f->failed) {
    f->failed = 1;
    f->error = result;
  }
  engine_release(address);
  return ok;
}

/* The collector must not run the program. Take the frame away and restore it. */
static EngineFrame *engine_finalize(void) {
  EngineFrame *f = engine_frame;
  engine_frame = NULL;
  return f;
}

static void engine_resume(EngineFrame *f) {
  engine_frame = f;
}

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

static const ZxClass c_object = {"SQLiteObject", object_release, NULL};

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
