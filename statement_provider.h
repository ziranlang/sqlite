#define BRIDGE_LIBRARY "SQLite"
#include "../sql/bridge.h"
#include "engine_ops.h"
#include "statement_ops.h"

struct EngineCall;
struct Statement;
struct StatementValue;

/* Separate capabilities prevent dispatching C operations on asynchronous
 * database objects or passing a connection in place of a statement. */
/* Backup objects can be finalized after either connection at runtime disposal.
 * Retain both host records until SQLite has finished or rolled back the copy. */
typedef struct {
  SqliteDatabase db;
  unsigned references;
  int destination;
  int memory;
  int readonly;
  int reopening;
  int ruled;
  /* Functions of the ZX program that SQLite calls, and what they can use. */
  ZxRuntime *runtime;
  struct EngineCall *calls;
  struct EngineCall *hooks[ZSQL_HOOK_COUNT];
  struct StatementValue *lent;
  sqlite3_stmt *traced;
  struct Statement *shown;
  int preupdate;
  int sessions;
  const char *notice; /* Why the last call was refused, until the next one. */
} StatementConnection;

static void connection_calls_free(StatementConnection *);
static int hook_authorize(struct EngineCall *, int action, const char *const texts[4]);

static void connection_release(StatementConnection *c) {
  if (!--c->references) {
    database_release(&c->db);
    connection_calls_free(c);
    free(c->db.name);
    free(c);
  }
}

static void connection_collect(void *data) {
  EngineFrame *f = engine_finalize();
  connection_release(data);
  engine_resume(f);
}

static const ZxClass c_connection = {.name = "SQLiteConnection",
                                     .finalize = connection_collect};

static StatementConnection *connection_new(ZxRuntime *r) {
  StatementConnection *c = calloc(1, sizeof *c);
  if (c) {
    c->references = 1;
    c->runtime = r;
  }
  return c;
}

typedef struct {
  sqlite3_backup *backup;
  StatementConnection *src;
  StatementConnection *dest;
} StatementBackup;

static int backup_finish(StatementBackup *b) {
  int rc = sqlite3_backup_finish(b->backup);
  b->backup = NULL;
  b->dest->destination = 0;
  connection_release(b->dest);
  connection_release(b->src);
  return rc;
}

static void backup_release(void *data) {
  StatementBackup *b = data;
  EngineFrame *f = engine_finalize();
  if (b->backup) {
    backup_finish(b);
  }
  free(b);
  engine_resume(f);
}

static const ZxClass c_backup = {.name = "SQLiteBackup", .finalize = backup_release};

static ZxValue statement_backup_init(ZxRuntime *r, StatementConnection *dest,
                                     ZxValue payload) {
  if (!dest || !dest->db.connection || payload.type != ZX_ARRAY ||
      payload.heap->length != 3) {
    return zx_number(SQLITE_MISUSE);
  }
  ZxValue *parts = payload.heap->items;
  StatementConnection *src = zx_userdata_data(parts[0], &c_connection);
  if (!src || !src->db.connection) {
    return zx_number(SQLITE_MISUSE);
  }
  /* Only an idle connection can become a destination. Multiple readers may
   * back up the same source independently. */
  if (dest->references > 1 || src->destination) {
    return zx_number(SQLITE_BUSY);
  }
  const char *to = zx_byte_view(r, parts[1]);
  const char *from = zx_byte_view(r, parts[2]);
  if (!to || !from || memchr(to, 0, parts[1].heap->length) ||
      memchr(from, 0, parts[2].heap->length)) {
    return zx_number(SQLITE_MISUSE);
  }
  StatementBackup *b = malloc(sizeof *b);
  if (!b) {
    return zx_number(SQLITE_NOMEM);
  }
  b->backup = sqlite3_backup_init(dest->db.connection, to, src->db.connection, from);
  if (!b->backup) {
    free(b);
    return zx_number(sqlite3_errcode(dest->db.connection));
  }
  b->src = src;
  b->dest = dest;
  src->references++;
  dest->references++;
  dest->destination = 1;
  return zx_userdata(r, &c_backup, b, zx_void());
}

static ZxValue statement_backup_call(int op, ZxValue handle, int pages) {
  StatementBackup *b = zx_userdata_data(handle, &c_backup);
  if (!b || !b->backup) {
    return zx_number(SQLITE_MISUSE);
  }
  switch (op) {
  case ZSQL_BACKUP_STEP:
    return zx_number(sqlite3_backup_step(b->backup, pages));
  case ZSQL_BACKUP_REMAINING:
    return zx_number(sqlite3_backup_remaining(b->backup));
  case ZSQL_BACKUP_PAGECOUNT:
    return zx_number(sqlite3_backup_pagecount(b->backup));
  case ZSQL_BACKUP_FINISH:
    return zx_number(backup_finish(b));
  default:
    return zx_number(SQLITE_MISUSE);
  }
}

typedef struct Statement {
  sqlite3_stmt *stmt;
  StatementConnection *owner;
  struct StatementValue *values;
  int borrowed;
} Statement;

/* sqlite3_column_value returns an unprotected value. Only pass it to
 * sqlite3_value_dup. Invalidate the protected row copies in either GC order. */
typedef struct StatementValue {
  sqlite3_value *value;
  struct StatementValue *next;
  struct StatementValue **link;
  int borrowed;
} StatementValue;

static void value_invalidate(StatementValue *v) {
  if (v->link) {
    *v->link = v->next;
    if (v->next) {
      v->next->link = v->link;
    }
    v->link = NULL;
    v->next = NULL;
  }
  if (!v->borrowed) {
    sqlite3_value_free(v->value);
  }
  v->value = NULL;
}

static void value_release(void *data) {
  value_invalidate(data);
  free(data);
}

static const ZxClass c_value = {.name = "SQLiteValue", .finalize = value_release};

static void statement_clear_values(Statement *s) {
  while (s->values) {
    value_invalidate(s->values);
  }
}

static ZxValue statement_value(ZxRuntime *r, sqlite3_value *source, Statement *owner,
                               ZxValue parent) {
  StatementValue *v = calloc(1, sizeof *v);
  if (!v) {
    return zx_number(SQLITE_NOMEM);
  }
  v->value = sqlite3_value_dup(source);
  if (!v->value) {
    free(v);
    return zx_number(SQLITE_NOMEM);
  }
  if (owner) {
    v->link = &owner->values;
    v->next = owner->values;
    if (v->next) {
      v->next->link = &v->next;
    }
    owner->values = v;
  }
  return zx_userdata(r, &c_value, v, parent);
}

static void statement_release(void *data) {
  Statement *s = data;
  EngineFrame *f = engine_finalize();
  statement_clear_values(s);
  if (!s->borrowed) {
    sqlite3_finalize(s->stmt);
  }
  free(s);
  engine_resume(f);
}

static const ZxClass c_statement = {.name = "SQLiteStatement",
                                    .finalize = statement_release};

/* SQL must not open files outside the checked host open operation. */
static int statement_authorize(void *ctx, int action, const char *a, const char *b,
                               const char *schema, const char *trigger) {
  StatementConnection *c = ctx;
  /* sqlite3_deserialize prepares ATTACH x AS 'main' synchronously. Accept
   * that one internal operation only. No application SQL runs in this scope. */
  if (action == SQLITE_ATTACH && c && c->reopening && a && !strcmp(a, "x") &&
      !trigger) {
    c->reopening = 0;
    return SQLITE_OK;
  }
  if (action == SQLITE_ATTACH || (action == SQLITE_PRAGMA && b &&
                                  (!sqlite3_stricmp(a, "temp_store_directory") ||
                                   !sqlite3_stricmp(a, "data_store_directory") ||
                                   (!sqlite3_stricmp(a, "temp_store") &&
                                    sqlite3_stricmp(b, "memory") && strcmp(b, "2"))))) {
    return SQLITE_DENY;
  }
  if (c && c->hooks[ZSQL_HOOK_AUTHORIZER]) {
    const char *const texts[] = {a, b, schema, trigger};
    return hook_authorize(c->hooks[ZSQL_HOOK_AUTHORIZER], action, texts);
  }
  return SQLITE_OK;
}

/* The provider's own functions and rules come first, so that an automatic extension of
 * the program can replace a function but not lift a rule. */
static int connection_rules(StatementConnection *c) {
  sqlite3 *db = c->db.connection;
  if (c->ruled) {
    return SQLITE_OK;
  }
  int rc = sql_text_register(db);
  if (!rc) {
    rc = extension_rules(c->runtime, db, 0);
  }
  if (!rc) {
    rc = sqlite3_exec(db, "PRAGMA temp_store=MEMORY", NULL, NULL, NULL);
  }
  if (!rc) {
    rc = sqlite3_set_authorizer(db, statement_authorize, c);
  }
  c->ruled = !rc;
  return rc;
}

/* Finish an open or release a failed one. */
static int connection_prepare(StatementConnection *c, int rc) {
  if (!rc) {
    rc = connection_rules(c);
  }
  if (rc) {
    database_release(&c->db);
  } else {
    c->db.state = SQLITE_DATABASE_READY;
  }
  return rc;
}

static int statement_integer(ZxValue v) {
  return v.type == ZX_NUMBER && v.number >= INT_MIN && v.number <= INT_MAX &&
         (int)v.number == v.number;
}

static ZxValue statement_image(ZxRuntime *r, StatementConnection *c, int op, int flags,
                               ZxValue payload) {
  if (!c || !c->db.connection) {
    return zx_number(SQLITE_MISUSE);
  }
  if (!c->memory) {
    return zx_number(SQLITE_AUTH);
  }
  sqlite3 *db = c->db.connection;
  int load = op == ZSQL_DESERIALIZE;
  if (load && (payload.type != ZX_ARRAY || payload.heap->length != 3)) {
    return zx_number(SQLITE_MISUSE);
  }
  ZxValue name = load ? payload.heap->items[0] : payload;
  const char *schema = zx_byte_view(r, name);
  if (!schema || memchr(schema, 0, name.heap->length)) {
    return zx_number(SQLITE_MISUSE);
  }
  if (!load) {
    if (flags & ~SQLITE_SERIALIZE_NOCOPY) {
      return zx_number(SQLITE_MISUSE);
    }
    sqlite3_int64 size = -1;
    unsigned char *p = sqlite3_serialize(db, schema, &size, SQLITE_SERIALIZE_NOCOPY);
    /* Probe first so a large page count cannot force an unbounded allocation. */
    int allocated = !flags && size >= 0 && size <= ZSQL_IMAGE_LIMIT;
    if (allocated) {
      p = sqlite3_serialize(db, schema, &size, 0);
    }
    ZxValue bytes = zx_void();
    if (p && size >= 0 && size <= ZSQL_IMAGE_LIMIT) {
      bytes = zx_byte_string(r, (const char *)p, (size_t)size);
    }
    if (allocated) {
      sqlite3_free(p);
    }
    ZxValue result[] = {zx_number((double)size), bytes};
    return zx_array(r, result, 2);
  }
  ZxValue data = payload.heap->items[1], capacity = payload.heap->items[2];
  if (!statement_integer(capacity) || capacity.number < 0 ||
      (flags & ~(SQLITE_DESERIALIZE_FREEONCLOSE | SQLITE_DESERIALIZE_RESIZEABLE |
                 SQLITE_DESERIALIZE_READONLY)) ||
      ((flags & SQLITE_DESERIALIZE_RESIZEABLE) &&
       !(flags & SQLITE_DESERIALIZE_FREEONCLOSE))) {
    return zx_number(SQLITE_MISUSE);
  }
  int cap = (int)capacity.number;
  if (cap > ZSQL_IMAGE_LIMIT) {
    return zx_number(SQLITE_TOOBIG);
  }
  if (data.type != ZX_STRING || data.heap->length > (size_t)cap) {
    return zx_number(SQLITE_MISUSE);
  }
  const char *bytes = zx_byte_view(r, data);
  if (!bytes) {
    return zx_number(SQLITE_MISUSE);
  }
  if (sqlite3_stricmp(schema, "main")) {
    return zx_number(SQLITE_ERROR);
  }
  if (c->readonly && !(flags & SQLITE_DESERIALIZE_READONLY)) {
    return zx_number(SQLITE_READONLY);
  }
  if (c->references > 1 || sqlite3_txn_state(db, "main") != SQLITE_TXN_NONE) {
    return zx_number(SQLITE_BUSY);
  }
  /* SQLite owns the private host allocation, never a pointer into movable
   * ZX memory. The portable wrapper separately manages the caller buffer. */
  unsigned char *image = sqlite3_malloc64(cap ? cap : 1);
  if (!image) {
    return zx_number(SQLITE_NOMEM);
  }
  size_t n = data.heap->length;
  memcpy(image, bytes, n);
  if ((size_t)cap > n) {
    memset(image + n, 0, (size_t)cap - n);
  }
  c->reopening = 1;
  int rc = sqlite3_deserialize(db, "main", image, (sqlite3_int64)n, cap,
                               flags | SQLITE_DESERIALIZE_FREEONCLOSE);
  c->reopening = 0;
  if (!rc && (flags & SQLITE_DESERIALIZE_RESIZEABLE)) {
    sqlite3_int64 limit = ZSQL_IMAGE_LIMIT;
    sqlite3_file_control(db, "main", SQLITE_FCNTL_SIZE_LIMIT, &limit);
  }
  return zx_number(rc);
}

static ZxValue statement_int64(ZxRuntime *r, sqlite3_int64 x) {
  uint64_t bits = (uint64_t)x;
  unsigned char bytes[8];
  for (int j = 0; j < 8; j++) {
    bytes[j] = (unsigned char)bits;
    bits >>= 8;
  }
  return zx_numeric_array(r, ZX_TA_U8, bytes, 8);
}

static sqlite3_int64 statement_decode_int64(const char *data) {
  uint64_t bits = 0;
  for (int j = 7; j >= 0; j--) {
    bits = (bits << 8) | ((const unsigned char *)data)[j];
  }
  return (sqlite3_int64)bits;
}

typedef struct {
  sqlite3_blob *blob;
  StatementConnection *owner;
} StatementBlob;

static void blob_release(void *data) {
  StatementBlob *item = data;
  EngineFrame *f = engine_finalize();
  sqlite3_blob_close(item->blob);
  free(item);
  engine_resume(f);
}

static const ZxClass c_blob = {.name = "SQLiteBlob", .finalize = blob_release};

static ZxValue statement_blob_open(ZxRuntime *r, ZxValue parent, sqlite3 *conn,
                                   int flags, ZxValue value) {
  if (!conn || value.type != ZX_ARRAY || value.heap->length != 4) {
    return zx_number(SQLITE_MISUSE);
  }
  const char *parts[4];
  for (int j = 0; j < 4; j++) {
    ZxValue part = value.heap->items[j];
    parts[j] = zx_byte_view(r, part);
    if (!parts[j] || (j == 3 ? part.heap->length != 8
                             : memchr(parts[j], 0, part.heap->length) != NULL)) {
      return zx_number(SQLITE_MISUSE);
    }
  }
  StatementBlob *item = malloc(sizeof *item);
  if (!item) {
    return zx_number(SQLITE_NOMEM);
  }
  int rc = sqlite3_blob_open(conn, parts[0], parts[1], parts[2],
                             statement_decode_int64(parts[3]), flags, &item->blob);
  if (rc) {
    free(item);
    return zx_number(rc);
  }
  item->owner = zx_userdata_data(parent, &c_connection);
  return zx_userdata(r, &c_blob, item, parent);
}

static ZxValue statement_blob_call(ZxRuntime *r, int op, ZxValue handle, int offset,
                                   ZxValue value) {
  StatementBlob *item = zx_userdata_data(handle, &c_blob);
  if (!item || !item->blob) {
    return zx_number(SQLITE_MISUSE);
  }
  sqlite3_blob *blob = item->blob;
  if (op == ZSQL_BLOB_CLOSE) {
    item->blob = NULL;
    return zx_number(sqlite3_blob_close(blob));
  }
  if (item->owner->destination) {
    return zx_number(SQLITE_BUSY);
  }
  if (op == ZSQL_BLOB_BYTES) {
    return zx_number(sqlite3_blob_bytes(blob));
  }
  if (op == ZSQL_BLOB_REOPEN) {
    const char *row = zx_byte_view(r, value);
    if (!row || value.heap->length != 8) {
      return zx_number(SQLITE_MISUSE);
    }
    return zx_number(sqlite3_blob_reopen(blob, statement_decode_int64(row)));
  }
  if (op == ZSQL_BLOB_WRITE && value.type == ZX_STRING) {
    const char *data = zx_byte_view(r, value);
    if (!data) {
      return zx_number(SQLITE_MISUSE);
    }
    if (value.heap->length > INT_MAX) {
      return zx_number(SQLITE_TOOBIG);
    }
    return zx_number(sqlite3_blob_write(blob, data, (int)value.heap->length, offset));
  }
  if (!statement_integer(value)) {
    return zx_number(SQLITE_MISUSE);
  }
  int n = (int)value.number;
  if (n < 0 || offset < 0 || n > sqlite3_blob_bytes(blob) - offset) {
    /* Let SQLite set the connection error or report an aborted handle without
     * allocating a buffer for an invalid range. */
    char unused;
    return zx_number(op == ZSQL_BLOB_READ
                         ? sqlite3_blob_read(blob, &unused, n, offset)
                         : sqlite3_blob_write(blob, &unused, n, offset));
  }
  if (op != ZSQL_BLOB_READ) {
    return zx_number(SQLITE_MISUSE);
  }
  void *data = malloc(n ? (size_t)n : 1);
  if (!data) {
    return zx_number(SQLITE_NOMEM);
  }
  int rc = sqlite3_blob_read(blob, data, n, offset);
  ZxValue result = rc ? zx_number(rc) : zx_numeric_array(r, ZX_TA_U8, data, (size_t)n);
  free(data);
  return result;
}

static ZxValue statement_value_call(ZxRuntime *r, int op, ZxValue handle) {
  StatementValue *item = zx_userdata_data(handle, &c_value);
  if (!item || !item->value) {
    return zx_number(SQLITE_MISUSE);
  }
  sqlite3_value *v = item->value;
  const void *p;
  switch (op) {
  case ZSQL_VALUE_DUP:
    return statement_value(r, v, NULL, zx_void());
  case ZSQL_VALUE_FREE:
    if (item->link) {
      return zx_number(SQLITE_MISUSE);
    }
    value_invalidate(item);
    return zx_number(SQLITE_OK);
  case ZSQL_VALUE_INT64:
    return statement_int64(r, sqlite3_value_int64(v));
  case ZSQL_VALUE_INT:
    return zx_number(sqlite3_value_int(v));
  case ZSQL_VALUE_DOUBLE:
    return zx_number(sqlite3_value_double(v));
  case ZSQL_VALUE_TYPE:
    return zx_number(sqlite3_value_type(v));
  case ZSQL_VALUE_NUMERIC_TYPE:
    return zx_number(sqlite3_value_numeric_type(v));
  case ZSQL_VALUE_BYTES:
    return zx_number(sqlite3_value_bytes(v));
  case ZSQL_VALUE_BYTES16:
    return zx_number(sqlite3_value_bytes16(v));
  case ZSQL_VALUE_SUBTYPE:
    return zx_number(sqlite3_value_subtype(v));
  case ZSQL_VALUE_NOCHANGE:
    return zx_number(sqlite3_value_nochange(v));
  case ZSQL_VALUE_FROMBIND:
    return zx_number(sqlite3_value_frombind(v));
#if SQLITE_VERSION_NUMBER >= 3040000
  case ZSQL_VALUE_ENCODING:
    return zx_number(sqlite3_value_encoding(v));
#endif
  case ZSQL_VALUE_BLOB:
  case ZSQL_VALUE_TEXT:
    p = op == ZSQL_VALUE_BLOB ? sqlite3_value_blob(v) : sqlite3_value_text(v);
    return p ? zx_numeric_array(r, ZX_TA_U8, p, (size_t)sqlite3_value_bytes(v))
             : zx_void();
  case ZSQL_VALUE_TEXT16:
  case ZSQL_VALUE_TEXT16LE:
  case ZSQL_VALUE_TEXT16BE:
    p = op == ZSQL_VALUE_TEXT16LE   ? sqlite3_value_text16le(v)
        : op == ZSQL_VALUE_TEXT16BE ? sqlite3_value_text16be(v)
                                    : sqlite3_value_text16(v);
    return p ? zx_numeric_array(r, ZX_TA_U8, p, (size_t)sqlite3_value_bytes16(v))
             : zx_void();
  default:
    return zx_number(SQLITE_MISUSE);
  }
}

static ZxValue statement_utf16(ZxRuntime *r, const unsigned char *p) {
  if (!p) {
    return zx_void();
  }
  size_t n = 0;
  while (p[n] || p[n + 1]) {
    n += 2;
  }
  return zx_numeric_array(r, ZX_TA_U8, p, n);
}

/* Shared Linux libraries may enable metadata without defining the option
 * in sqlite3.h. Keep the provider linkable on hosts built without it. */
#if defined(__ELF__) && defined(__GNUC__) && !defined(SQLITE_ENABLE_COLUMN_METADATA)
#pragma weak sqlite3_column_database_name
#pragma weak sqlite3_column_table_name
#pragma weak sqlite3_column_origin_name
#pragma weak sqlite3_column_database_name16
#pragma weak sqlite3_column_table_name16
#pragma weak sqlite3_column_origin_name16
#endif

static ZxValue statement_origin(ZxRuntime *r, sqlite3_stmt *s, int op, int i) {
  if (i < 0 || i >= sqlite3_column_count(s)) {
    return zx_void();
  }
#if defined(SQLITE_ENABLE_COLUMN_METADATA) || (defined(__ELF__) && defined(__GNUC__))
  static const char *(*const utf8[])(sqlite3_stmt *, int) = {
      sqlite3_column_database_name, sqlite3_column_table_name,
      sqlite3_column_origin_name};
  static const void *(*const utf16[])(sqlite3_stmt *, int) = {
      sqlite3_column_database_name16, sqlite3_column_table_name16,
      sqlite3_column_origin_name16};
  if (op >= ZSQL_COLUMN_DATABASE_NAME16) {
    int k = op - ZSQL_COLUMN_DATABASE_NAME16;
    if (utf16[k]) {
      return statement_utf16(r, utf16[k](s, i));
    }
  } else {
    int k = op - ZSQL_COLUMN_DATABASE_NAME;
    if (utf8[k]) {
      const char *text = utf8[k](s, i);
      return text ? zx_utf8(r, text) : zx_void();
    }
  }
#else
  (void)r;
  (void)op;
#endif
  engine_throw("SQLite column origins require SQLITE_ENABLE_COLUMN_METADATA");
}

/* The shared engine may omit the optional scan API. Its public header still
 * declares the functions even when the library does not export them. */
#if SQLITE_VERSION_NUMBER >= 3041000 && defined(__ELF__) && defined(__GNUC__) &&       \
    !defined(SQLITE_ENABLE_STMT_SCANSTATUS)
#pragma weak sqlite3_stmt_scanstatus
#pragma weak sqlite3_stmt_scanstatus_v2
#pragma weak sqlite3_stmt_scanstatus_reset
#endif

static ZxValue statement_scan(ZxRuntime *r, sqlite3_stmt *s, int request, int idx,
                              ZxValue args) {
#if SQLITE_VERSION_NUMBER >= 3041000 && (defined(SQLITE_ENABLE_STMT_SCANSTATUS) ||     \
                                         (defined(__ELF__) && defined(__GNUC__)))
#ifndef SQLITE_ENABLE_STMT_SCANSTATUS
  if (!sqlite3_stmt_scanstatus || !sqlite3_stmt_scanstatus_v2 ||
      !sqlite3_stmt_scanstatus_reset) {
    engine_throw("SQLite scan statistics require SQLITE_ENABLE_STMT_SCANSTATUS");
  }
#endif
  if (request == ZSQL_SCANSTATUS_RESET) {
    sqlite3_stmt_scanstatus_reset(s);
    return zx_number(SQLITE_OK);
  }
  if (args.type != ZX_ARRAY || args.heap->length != 2 ||
      !statement_integer(args.heap->items[0]) ||
      !statement_integer(args.heap->items[1])) {
    return zx_number(SQLITE_MISUSE);
  }
  int op = (int)args.heap->items[0].number;
  int flags = (int)args.heap->items[1].number;
  if (op < SQLITE_SCANSTAT_NLOOP || op > SQLITE_SCANSTAT_NCYCLE ||
      (flags & ~SQLITE_SCANSTAT_COMPLEX)) {
    return zx_number(SQLITE_MISUSE);
  }

  union {
    sqlite3_int64 count;
    double estimate;
    int id;
    const char *text;
  } result = {0};

  int rc = flags ? sqlite3_stmt_scanstatus_v2(s, idx, op, flags, &result)
                 : sqlite3_stmt_scanstatus(s, idx, op, &result);
  if (rc) {
    return zx_number(rc);
  }
  ZxValue v;
  switch (op) {
  case SQLITE_SCANSTAT_NAME:
  case SQLITE_SCANSTAT_EXPLAIN:
    v = result.text ? zx_utf8(r, result.text) : zx_void();
    break;
  case SQLITE_SCANSTAT_SELECTID:
  case SQLITE_SCANSTAT_PARENTID:
    v = zx_number(result.id);
    break;
  case SQLITE_SCANSTAT_EST:
    v = zx_number(result.estimate);
    break;
  default:
    v = statement_int64(r, result.count);
    break;
  }
  return zx_array(r, &v, 1);
#else
  (void)r;
  (void)s;
  (void)request;
  (void)idx;
  (void)args;
  engine_throw("SQLite scan statistics require SQLite 3.41+ with "
               "SQLITE_ENABLE_STMT_SCANSTATUS");
#endif
}

static ZxValue statement_table_metadata(ZxRuntime *r, sqlite3 *conn, ZxValue names) {
  if (!conn || names.type != ZX_ARRAY || names.heap->length != 3) {
    return zx_number(SQLITE_MISUSE);
  }
  const char *parts[3] = {NULL, NULL, NULL};
  for (int k = 0; k < 3; ++k) {
    ZxValue name = names.heap->items[k];
    if (k != 1 && name.type == ZX_NULL) {
      continue;
    }
    if (name.type != ZX_STRING || !(parts[k] = zx_byte_view(r, name)) ||
        memchr(parts[k], 0, name.heap->length)) {
      return zx_number(SQLITE_MISUSE);
    }
  }
  const char *type = NULL, *collation = NULL;
  int required = 0, primary = 0, increment = 0;
  int rc = sqlite3_table_column_metadata(conn, parts[0], parts[1], parts[2], &type,
                                         &collation, &required, &primary, &increment);
  /* Copy both borrowed strings before any further SQLite call. */
  ZxValue result[] = {zx_number(rc),
                      type ? zx_utf8(r, type) : zx_null(),
                      collation ? zx_utf8(r, collation) : zx_null(),
                      zx_number(required),
                      zx_number(primary),
                      zx_number(increment)};
  return zx_array(r, result, 6);
}

/* Refuse a call that would let native code in, or return SQLITE_OK. */
static int connection_refuse(StatementConnection *c) {
  c->notice = extension_refusal(c->runtime);
  return c->notice ? SQLITE_AUTH : SQLITE_OK;
}

static ZxValue statement_notice(ZxRuntime *r, const char *text, int op) {
  if (op == ZSQL_MESSAGE) {
    return zx_utf8(r, text);
  }
  if (op != ZSQL_MESSAGE16) {
    return zx_number(SQLITE_AUTH);
  }
  unsigned short wide[256];
  size_t n = 0;
  while (text[n] && n < sizeof wide / sizeof *wide) {
    wide[n] = (unsigned char)text[n];
    n++;
  }
  return zx_numeric_array(r, ZX_TA_U8, wide, n * sizeof *wide);
}

/* Prepare one statement of a text with N bytes. */
static int statement_prepare(ZxRuntime *r, StatementConnection *c, ZxValue owner,
                             int op, const char *text, int n, int flags,
                             ZxValue *handle, int64_t *used, int64_t *parameters) {
  sqlite3 *db = c->db.connection;
  sqlite3_stmt *stmt = NULL;
  const char *tail = text;
  int rc;
  *handle = zx_void();
  if (op == ZSQL_PREPARE16_LEGACY || op == ZSQL_PREPARE16) {
    const void *end = text;
    rc = op == ZSQL_PREPARE16_LEGACY
             ? sqlite3_prepare16(db, text, n, &stmt, &end)
             : sqlite3_prepare16_v3(db, text, n, (unsigned)flags, &stmt, &end);
    tail = end;
  } else if (op == ZSQL_PREPARE_LEGACY) {
    rc = sqlite3_prepare(db, text, n, &stmt, &tail);
  } else {
    rc = sqlite3_prepare_v3(db, text, n, (unsigned)flags, &stmt, &tail);
  }
  *used = tail ? tail - text : 0;
  *parameters = 0;
  if (stmt) {
    Statement *item = calloc(1, sizeof *item);
    if (!item) {
      sqlite3_finalize(stmt);
      return SQLITE_NOMEM;
    }
    item->stmt = stmt;
    item->owner = c;
    *handle = zx_userdata(r, &c_statement, item, owner);
    *parameters = sqlite3_bind_parameter_count(stmt);
  }
  return rc;
}

static int statement_finalize(Statement *h) {
  if (h->borrowed) {
    return SQLITE_MISUSE;
  }
  sqlite3_stmt *s = h->stmt;
  statement_clear_values(h);
  h->stmt = NULL;
  return sqlite3_finalize(s);
}

static ZxValue statement_call(ZxRuntime *r, ZxValue self, const ZxValue *args,
                              size_t count) {
  (void)self;
  if (count != 4 || !statement_integer(args[0]) || !statement_integer(args[2])) {
    return zx_number(SQLITE_MISUSE);
  }
  int op = (int)args[0].number, i = (int)args[2].number;
  ZxValue value = args[3];
  if (op >= ZSQL_VALUE_TYPE && op <= ZSQL_VALUE_FREE) {
    return statement_value_call(r, op, args[1]);
  }
  switch (op) {
  case ZSQL_MEMORY_USED:
    return statement_int64(r, sqlite3_memory_used());
  case ZSQL_MEMORY_HIGHWATER:
    return statement_int64(r, sqlite3_memory_highwater(i));
  case ZSQL_RELEASE_MEMORY:
    return zx_number(sqlite3_release_memory(i));
  case ZSQL_STATUS:
  case ZSQL_STATUS64: {
    if (!statement_integer(value)) {
      return zx_number(SQLITE_MISUSE);
    }
    int reset = value.number != 0;
    if (op == ZSQL_STATUS64) {
      sqlite3_int64 current = 0, high = 0;
      int rc = sqlite3_status64(i, &current, &high, reset);
      if (rc) {
        return zx_number(rc);
      }
      ZxValue parts[] = {statement_int64(r, current), statement_int64(r, high)};
      return zx_array(r, parts, 2);
    }
    int current = 0, high = 0;
    int rc = sqlite3_status(i, &current, &high, reset);
    if (rc) {
      return zx_number(rc);
    }
    ZxValue parts[] = {zx_number(current), zx_number(high)};
    return zx_array(r, parts, 2);
  }
  case ZSQL_LIBVERSION:
    return zx_utf8(r, sqlite3_libversion());
  case ZSQL_LIBVERSION_NUMBER:
    return zx_number(sqlite3_libversion_number());
  case ZSQL_SOURCEID:
    return zx_utf8(r, sqlite3_sourceid());
  case ZSQL_THREADSAFE:
    return zx_number(sqlite3_threadsafe());
  case ZSQL_COMPILEOPTION_GET: {
    const char *option = sqlite3_compileoption_get(i);
    return option ? zx_utf8(r, option) : zx_void();
  }
  }
  if (op == ZSQL_SLEEP) {
    return zx_number(sqlite3_sleep(i));
  }
  if (op == ZSQL_ERRSTR) {
    return zx_utf8(r, sqlite3_errstr(i));
  }
  if (op >= ZSQL_BACKUP_STEP && op <= ZSQL_BACKUP_FINISH) {
    return statement_backup_call(op, args[1], i);
  }
  StatementConnection *c = zx_userdata_data(args[1], &c_connection);
  if (op == ZSQL_BACKUP_INIT) {
    return statement_backup_init(r, c, value);
  }
  if (c && c->destination) {
    if (op == ZSQL_MESSAGE) {
      return zx_utf8(r, sqlite3_errstr(SQLITE_BUSY));
    }
    return zx_number(SQLITE_BUSY);
  }
  if (op == ZSQL_SERIALIZE || op == ZSQL_DESERIALIZE) {
    return statement_image(r, c, op, i, value);
  }
  SqliteDatabase *db = c ? &c->db : NULL;
  Statement *holder = zx_userdata_data(args[1], &c_statement);
  sqlite3 *conn = db ? db->connection : NULL;
  sqlite3_stmt *s = holder ? holder->stmt : NULL;
  if (c && c->notice) {
    if (conn && (op == ZSQL_ERROR || op == ZSQL_EXTENDED_ERRCODE ||
                 op == ZSQL_MESSAGE || op == ZSQL_MESSAGE16)) {
      return statement_notice(r, c->notice, op);
    }
    c->notice = NULL;
  } else if (s) {
    holder->owner->notice = NULL;
  }
  if (op == ZSQL_TABLE_COLUMN_METADATA) {
    return statement_table_metadata(r, conn, value);
  }
  if (op == ZSQL_BLOB_OPEN) {
    return statement_blob_open(r, args[1], conn, i, value);
  }
  if (op >= ZSQL_BLOB_BYTES && op <= ZSQL_BLOB_CLOSE) {
    return statement_blob_call(r, op, args[1], i, value);
  }
  int prepare16 = op == ZSQL_PREPARE16 || op == ZSQL_PREPARE16_LEGACY;
  int bind16 = op == ZSQL_TEXT16 || op == ZSQL_TEXT16LE || op == ZSQL_TEXT16BE;
  int prepare = op == ZSQL_PREPARE || op == ZSQL_PREPARE_LEGACY;
  int global_text = op == ZSQL_COMPILEOPTION_USED || op == ZSQL_COMPLETE16;
  int checkpoint = op == ZSQL_WAL_CHECKPOINT || op == ZSQL_WAL_CHECKPOINT_V2;
  int connection_op = checkpoint || op == ZSQL_WAL_AUTOCHECKPOINT ||
                      op == ZSQL_DB_CONFIG || prepare16 || op <= ZSQL_PREPARE ||
                      (op >= ZSQL_PREPARE_LEGACY && op <= ZSQL_DB_NAME) ||
                      (op >= ZSQL_GET_AUTOCOMMIT && op <= ZSQL_CLOSE_V2);
  if (!global_text && (connection_op ? !conn : !s)) {
    return zx_number(SQLITE_MISUSE);
  }
  if ((prepare16 || prepare) &&
      (i & ~(SQLITE_PREPARE_PERSISTENT | SQLITE_PREPARE_NORMALIZE |
             SQLITE_PREPARE_NO_VTAB))) {
    return zx_number(SQLITE_MISUSE);
  }
  if (checkpoint || global_text || prepare16 || bind16 || prepare ||
      op == ZSQL_TXN_STATE || op == ZSQL_DB_READONLY || op == ZSQL_INDEX ||
      op == ZSQL_TEXT || op == ZSQL_BLOB || op == ZSQL_INT64) {
    const char *data = value.type == ZX_STRING ? zx_byte_view(r, value) : NULL;
    if (!data) {
      return zx_number(SQLITE_MISUSE);
    }
    size_t n = value.heap->length;
    if (n > INT_MAX) {
      return zx_number(SQLITE_TOOBIG);
    }
    if (op == ZSQL_COMPLETE16 && (n & 1)) {
      return zx_number(SQLITE_MISUSE);
    }
    if (op == ZSQL_TEXT16) {
      return zx_number(sqlite3_bind_text16(s, i, data, (int)n, SQLITE_TRANSIENT));
    }
    if (bind16) {
      unsigned char enc = op == ZSQL_TEXT16LE ? SQLITE_UTF16LE : SQLITE_UTF16BE;
      return zx_number(sqlite3_bind_text64(s, i, data, n, SQLITE_TRANSIENT, enc));
    }
    if (op == ZSQL_TEXT) {
      return zx_number(sqlite3_bind_text(s, i, data, (int)n, SQLITE_TRANSIENT));
    }
    if (op == ZSQL_BLOB) {
      return zx_number(sqlite3_bind_blob(s, i, data, (int)n, SQLITE_TRANSIENT));
    }
    if (op == ZSQL_INT64) {
      if (n != 8) {
        return zx_number(SQLITE_MISUSE);
      }
      return zx_number(sqlite3_bind_int64(s, i, statement_decode_int64(data)));
    }
    char *text = malloc(n + 2);
    if (!text) {
      return zx_number(SQLITE_NOMEM);
    }
    memcpy(text, data, n);
    text[n] = text[n + 1] = 0;
    ZxValue result;
    if (op == ZSQL_COMPLETE16) {
      result = zx_number(sqlite3_complete16(text));
    } else if (op == ZSQL_COMPILEOPTION_USED) {
      result = zx_number(sqlite3_compileoption_used(text));
    } else if (op == ZSQL_WAL_CHECKPOINT) {
      result = zx_number(sqlite3_wal_checkpoint(conn, text));
    } else if (op == ZSQL_WAL_CHECKPOINT_V2) {
      int log = -1, checkpointed = -1;
      int rc = sqlite3_wal_checkpoint_v2(conn, text, i, &log, &checkpointed);
      ZxValue parts[] = {zx_number(rc), zx_number(log), zx_number(checkpointed)};
      result = zx_array(r, parts, 3);
    } else if (op == ZSQL_DB_READONLY) {
      result = zx_number(sqlite3_db_readonly(conn, i ? text : NULL));
    } else if (op == ZSQL_TXN_STATE) {
      result = zx_number(sqlite3_txn_state(conn, i ? text : NULL));
    } else if (op == ZSQL_INDEX) {
      result = zx_number(sqlite3_bind_parameter_index(s, text));
    } else {
      ZxValue handle;
      int64_t tail, parameters;
      int rc = statement_prepare(r, c, args[1], op, text, (int)n, i, &handle, &tail,
                                 &parameters);
      ZxValue parts[] = {zx_number(rc), handle, zx_number((double)tail)};
      result = zx_array(r, parts, 3);
    }
    free(text);
    return result;
  }
  switch (op) {
  case ZSQL_CLOSE:
  case ZSQL_CLOSE_V2: {
    /* Sessions use the connection until they are deleted. */
    if (c->sessions) {
      return zx_number(SQLITE_BUSY);
    }
    /* A connection with open objects lives on until the last one is released. */
    int last = !sqlite3_next_stmt(conn, NULL) && c->references == 1;
    int rc = op == ZSQL_CLOSE ? sqlite3_close(conn) : sqlite3_close_v2(conn);
    if (!rc) {
      db->connection = NULL;
      db->state = SQLITE_DATABASE_CLOSED;
      if (last) {
        connection_calls_free(c);
      }
    }
    return zx_number(rc);
  }
  case ZSQL_ERROR:
    return zx_number(sqlite3_errcode(conn));
  case ZSQL_MESSAGE:
    return zx_utf8(r, sqlite3_errmsg(conn));
  case ZSQL_SYSTEM_ERRNO:
    return zx_number(sqlite3_system_errno(conn));
  case ZSQL_MESSAGE16:
    return statement_utf16(r, sqlite3_errmsg16(conn));
#if SQLITE_VERSION_NUMBER >= 3039000
  case ZSQL_DB_NAME: {
    const char *name = sqlite3_db_name(conn, i);
    return name ? zx_utf8(r, name) : zx_void();
  }
#endif
  case ZSQL_WAL_AUTOCHECKPOINT:
    return zx_number(sqlite3_wal_autocheckpoint(conn, i));
  case ZSQL_TIMEOUT:
    return zx_number(sqlite3_busy_timeout(conn, i));
  case ZSQL_DB_CONFIG: {
    if (!statement_integer(value)) {
      return zx_number(SQLITE_MISUSE);
    }
    /* Only 1002..1022 in SQLite 3.50.4 take (int, int *). Never forward
     * pointer-bearing or unknown varargs signatures from a ZX caller. */
    if (i < SQLITE_DBCONFIG_ENABLE_FKEY || i > 1022) {
      return zx_number(SQLITE_ERROR);
    }
    int setting = (int)value.number;
    if ((i == SQLITE_DBCONFIG_DEFENSIVE && setting == 0) ||
        (i == SQLITE_DBCONFIG_ENABLE_FTS3_TOKENIZER && setting > 0) ||
        (i == SQLITE_DBCONFIG_ENABLE_LOAD_EXTENSION && setting > 0 &&
         connection_refuse(c))) {
      return zx_number(SQLITE_AUTH);
    }
    int current = 0;
    int rc = sqlite3_db_config(conn, i, setting, &current);
    if (rc) {
      return zx_number(rc);
    }
    ZxValue result = zx_number(current);
    return zx_array(r, &result, 1);
  }
  case ZSQL_LIMIT:
    return zx_number(
        statement_integer(value) ? sqlite3_limit(conn, i, (int)value.number) : -1);
  case ZSQL_SET_LAST_INSERT_ROWID:
  case ZSQL_BIND_ZEROBLOB64: {
    const char *bytes = value.type == ZX_STRING ? zx_byte_view(r, value) : NULL;
    if (!bytes || value.heap->length != 8) {
      return zx_number(SQLITE_MISUSE);
    }
    sqlite3_int64 x = statement_decode_int64(bytes);
    if (op == ZSQL_BIND_ZEROBLOB64) {
      return zx_number(sqlite3_bind_zeroblob64(s, i, (sqlite3_uint64)x));
    }
    sqlite3_set_last_insert_rowid(conn, x);
    return zx_number(SQLITE_OK);
  }
  case ZSQL_BIND_VALUE: {
    StatementValue *v = zx_userdata_data(value, &c_value);
    return zx_number(v && v->value ? sqlite3_bind_value(s, i, v->value)
                                   : SQLITE_MISUSE);
  }
  case ZSQL_DB_STATUS: {
    int current = 0, high = 0;
    if (!statement_integer(value)) {
      return zx_number(SQLITE_MISUSE);
    }
    int rc = sqlite3_db_status(conn, i, &current, &high, value.number != 0);
    if (rc) {
      return zx_number(rc);
    }
    ZxValue parts[] = {zx_number(current), zx_number(high)};
    return zx_array(r, parts, 2);
  }
  case ZSQL_DB_CACHEFLUSH:
    return zx_number(sqlite3_db_cacheflush(conn));
  case ZSQL_DB_RELEASE_MEMORY:
    return zx_number(sqlite3_db_release_memory(conn));
  case ZSQL_INTERRUPT:
    sqlite3_interrupt(conn);
    return zx_number(SQLITE_OK);
#if SQLITE_VERSION_NUMBER >= 3041000
  case ZSQL_IS_INTERRUPTED:
    return zx_number(sqlite3_is_interrupted(conn));
#endif
  case ZSQL_GET_AUTOCOMMIT:
    return zx_number(sqlite3_get_autocommit(conn));
  case ZSQL_CHANGES:
    return zx_number(sqlite3_changes(conn));
  case ZSQL_TOTAL_CHANGES:
    return zx_number(sqlite3_total_changes(conn));
  case ZSQL_CHANGES64:
    return statement_int64(r, sqlite3_changes64(conn));
  case ZSQL_TOTAL_CHANGES64:
    return statement_int64(r, sqlite3_total_changes64(conn));
  case ZSQL_LAST_INSERT_ROWID:
    return statement_int64(r, sqlite3_last_insert_rowid(conn));
  case ZSQL_EXTENDED_ERRCODE:
    return zx_number(sqlite3_extended_errcode(conn));
  case ZSQL_ERROR_OFFSET:
    return zx_number(sqlite3_error_offset(conn));
  case ZSQL_EXTENDED_RESULT_CODES:
    return zx_number(sqlite3_extended_result_codes(conn, i));
  case ZSQL_BIND_PARAMETER_COUNT:
    return zx_number(sqlite3_bind_parameter_count(s));
  case ZSQL_STMT_READONLY:
    return zx_number(sqlite3_stmt_readonly(s));
  case ZSQL_SCANSTATUS:
  case ZSQL_SCANSTATUS_RESET:
    return statement_scan(r, s, op, i, value);
  case ZSQL_STMT_EXPLAIN: {
#if SQLITE_VERSION_NUMBER >= 3043000
    if (i < 0 || i > 2) {
      return zx_number(SQLITE_MISUSE);
    }
    if (holder->owner->destination) {
      return zx_number(SQLITE_BUSY);
    }
    int rc = sqlite3_stmt_explain(s, i);
    if (!rc) {
      statement_clear_values(holder);
    }
    return zx_number(rc);
#else
    engine_throw("sqlite3_stmt_explain requires SQLite 3.43 or newer");
#endif
  }
  case ZSQL_STMT_STATUS:
    /* SQLite indexes an internal array with the supplied counter number. */
    if (!statement_integer(value) ||
        ((i < SQLITE_STMTSTATUS_FULLSCAN_STEP || i > SQLITE_STMTSTATUS_FILTER_HIT) &&
         i != SQLITE_STMTSTATUS_MEMUSED)) {
      return zx_number(SQLITE_MISUSE);
    }
    return zx_number(sqlite3_stmt_status(s, i, value.number != 0));
  case ZSQL_STMT_BUSY:
    return zx_number(sqlite3_stmt_busy(s));
  case ZSQL_STMT_ISEXPLAIN:
    return zx_number(sqlite3_stmt_isexplain(s));
  case ZSQL_DATA_COUNT:
    return zx_number(sqlite3_data_count(s));
  case ZSQL_BIND_ZEROBLOB:
    return zx_number(statement_integer(value)
                         ? sqlite3_bind_zeroblob(s, i, (int)value.number)
                         : SQLITE_MISUSE);
  case ZSQL_SQL:
  case ZSQL_BIND_PARAMETER_NAME:
  case ZSQL_DECLTYPE: {
    const char *text = op == ZSQL_SQL        ? sqlite3_sql(s)
                       : op == ZSQL_DECLTYPE ? sqlite3_column_decltype(s, i)
                                             : sqlite3_bind_parameter_name(s, i);
    return text ? zx_utf8(r, text) : zx_void();
  }
  case ZSQL_EXPANDED_SQL: {
    char *text = sqlite3_expanded_sql(s);
    ZxValue result = text ? zx_utf8(r, text) : zx_void();
    sqlite3_free(text);
    return result;
  }
  case ZSQL_COLUMN_VALUE:
    if (i < 0 || i >= sqlite3_data_count(s)) {
      return zx_number(SQLITE_RANGE);
    }
    return statement_value(r, sqlite3_column_value(s, i), holder, args[1]);
  case ZSQL_FINALIZE:
    return zx_number(statement_finalize(holder));
  case ZSQL_RESET:
    statement_clear_values(holder);
    return zx_number(sqlite3_reset(s));
  case ZSQL_STEP:
    if (holder->owner->destination) {
      return zx_number(SQLITE_BUSY);
    }
    statement_clear_values(holder);
    return zx_number(sqlite3_step(s));
  case ZSQL_CLEAR:
    return zx_number(sqlite3_clear_bindings(s));
  case ZSQL_NULL:
    return zx_number(sqlite3_bind_null(s, i));
  case ZSQL_DOUBLE:
    return zx_number(value.type == ZX_NUMBER ? sqlite3_bind_double(s, i, value.number)
                                             : SQLITE_MISUSE);
  case ZSQL_COUNT:
    return zx_number(sqlite3_column_count(s));
  case ZSQL_COLUMN_DATABASE_NAME:
  case ZSQL_COLUMN_TABLE_NAME:
  case ZSQL_COLUMN_ORIGIN_NAME:
  case ZSQL_COLUMN_DATABASE_NAME16:
  case ZSQL_COLUMN_TABLE_NAME16:
  case ZSQL_COLUMN_ORIGIN_NAME16:
    return statement_origin(r, s, op, i);
  case ZSQL_NAME: {
    const char *name = sqlite3_column_name(s, i);
    return name ? zx_utf8(r, name) : zx_void();
  }
  case ZSQL_TYPE:
    return zx_number(sqlite3_column_type(s, i));
  case ZSQL_NAME16:
  case ZSQL_DECLTYPE16: {
    const unsigned char *p = op == ZSQL_NAME16 ? sqlite3_column_name16(s, i)
                                               : sqlite3_column_decltype16(s, i);
    return statement_utf16(r, p);
  }
  case ZSQL_BYTES16:
    return zx_number(sqlite3_column_bytes16(s, i));
  case ZSQL_GET_TEXT16: {
    const void *p = sqlite3_column_text16(s, i);
    return p ? zx_numeric_array(r, ZX_TA_U8, p, (size_t)sqlite3_column_bytes16(s, i))
             : zx_void();
  }
  case ZSQL_BYTES:
    return zx_number(sqlite3_column_bytes(s, i));
  case ZSQL_GET_TEXT:
  case ZSQL_GET_BLOB: {
    const void *p =
        op == ZSQL_GET_TEXT ? sqlite3_column_text(s, i) : sqlite3_column_blob(s, i);
    return p ? zx_numeric_array(r, ZX_TA_U8, p, (size_t)sqlite3_column_bytes(s, i))
             : zx_void();
  }
  case ZSQL_GET_INT64: {
    return statement_int64(r, sqlite3_column_int64(s, i));
  }
  case ZSQL_GET_DOUBLE:
    return zx_number(sqlite3_column_double(s, i));
  case ZSQL_GET_INT:
    return zx_number(sqlite3_column_int(s, i));
  default:
    return zx_number(SQLITE_MISUSE);
  }
}
