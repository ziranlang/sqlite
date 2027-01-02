#ifndef ZIRAN_SQLITE_STATEMENT_H
#define ZIRAN_SQLITE_STATEMENT_H
#include <ziran_value.h>
#include <string.h>
#include <stdint.h>
#include "../sql/call.h"
#include "statement_ops.h"
#include "engine_ops.h"
#define SQLITE_SCANSTAT_NLOOP 0
#define SQLITE_SCANSTAT_NVISIT 1
#define SQLITE_SCANSTAT_EST 2
#define SQLITE_SCANSTAT_NAME 3
#define SQLITE_SCANSTAT_EXPLAIN 4
#define SQLITE_SCANSTAT_SELECTID 5
#define SQLITE_SCANSTAT_PARENTID 6
#define SQLITE_SCANSTAT_NCYCLE 7
#define SQLITE_SCANSTAT_COMPLEX 1
#define SQLITE_ABORT 4
#define SQLITE_INTERRUPT 9
#define SQLITE_CHECKPOINT_PASSIVE 0
#define SQLITE_CHECKPOINT_FULL 1
#define SQLITE_CHECKPOINT_RESTART 2
#define SQLITE_CHECKPOINT_TRUNCATE 3
#define SQLITE_TXN_NONE 0
#define SQLITE_TXN_READ 1
#define SQLITE_TXN_WRITE 2
#define SQLITE_STATUS_MEMORY_USED 0
#define SQLITE_STATUS_PAGECACHE_USED 1
#define SQLITE_STATUS_PAGECACHE_OVERFLOW 2
#define SQLITE_STATUS_SCRATCH_USED 3
#define SQLITE_STATUS_SCRATCH_OVERFLOW 4
#define SQLITE_STATUS_MALLOC_SIZE 5
#define SQLITE_STATUS_PARSER_STACK 6
#define SQLITE_STATUS_PAGECACHE_SIZE 7
#define SQLITE_STATUS_SCRATCH_SIZE 8
#define SQLITE_STATUS_MALLOC_COUNT 9
#define SQLITE_DBSTATUS_LOOKASIDE_USED 0
#define SQLITE_DBSTATUS_CACHE_USED 1
#define SQLITE_DBSTATUS_SCHEMA_USED 2
#define SQLITE_DBSTATUS_STMT_USED 3
#define SQLITE_DBSTATUS_LOOKASIDE_HIT 4
#define SQLITE_DBSTATUS_LOOKASIDE_MISS_SIZE 5
#define SQLITE_DBSTATUS_LOOKASIDE_MISS_FULL 6
#define SQLITE_DBSTATUS_CACHE_HIT 7
#define SQLITE_DBSTATUS_CACHE_MISS 8
#define SQLITE_DBSTATUS_CACHE_WRITE 9
#define SQLITE_DBSTATUS_DEFERRED_FKS 10
#define SQLITE_DBSTATUS_CACHE_USED_SHARED 11
#define SQLITE_DBSTATUS_CACHE_SPILL 12
#define SQLITE_DBSTATUS_MAX 12
#define SQLITE_BUSY 5
#define SQLITE_LOCKED 6
#define SQLITE_NOMEM 7
#define SQLITE_READONLY 8
#define SQLITE_IOERR 10
#define SQLITE_IOERR_WRITE (SQLITE_IOERR | (3 << 8))
#define SQLITE_FULL 13
#define SQLITE_CANTOPEN 14
#define SQLITE_NOTADB 26
#define SQLITE_SERIALIZE_NOCOPY 1
#define SQLITE_DESERIALIZE_FREEONCLOSE 1
#define SQLITE_DESERIALIZE_RESIZEABLE 2
#define SQLITE_DESERIALIZE_READONLY 4
#define SQLITE_TOOBIG 18
#define SQLITE_CONSTRAINT 19
#define SQLITE_MISMATCH 20
#define SQLITE_MISUSE 21
#define SQLITE_AUTH 23
#define SQLITE_RANGE 25
#define SQLITE_ROW 100
#define SQLITE_DONE 101
#define SQLITE_OPEN_READONLY 1
#define SQLITE_OPEN_READWRITE 2
#define SQLITE_OPEN_CREATE 4
#define SQLITE_STMTSTATUS_FULLSCAN_STEP 1
#define SQLITE_STMTSTATUS_SORT 2
#define SQLITE_STMTSTATUS_AUTOINDEX 3
#define SQLITE_STMTSTATUS_VM_STEP 4
#define SQLITE_STMTSTATUS_REPREPARE 5
#define SQLITE_STMTSTATUS_RUN 6
#define SQLITE_STMTSTATUS_FILTER_MISS 7
#define SQLITE_STMTSTATUS_FILTER_HIT 8
#define SQLITE_STMTSTATUS_MEMUSED 99
#define SQLITE_PREPARE_PERSISTENT 1
#define SQLITE_PREPARE_NORMALIZE 2
#define SQLITE_PREPARE_NO_VTAB 4
#define SQLITE_CONSTRAINT_UNIQUE (SQLITE_CONSTRAINT | (8 << 8))
#define SQLITE_DBCONFIG_MAINDBNAME 1000
#define SQLITE_DBCONFIG_LOOKASIDE 1001
#define SQLITE_DBCONFIG_ENABLE_FKEY 1002
#define SQLITE_DBCONFIG_ENABLE_TRIGGER 1003
#define SQLITE_DBCONFIG_ENABLE_FTS3_TOKENIZER 1004
#define SQLITE_DBCONFIG_ENABLE_LOAD_EXTENSION 1005
#define SQLITE_DBCONFIG_NO_CKPT_ON_CLOSE 1006
#define SQLITE_DBCONFIG_ENABLE_QPSG 1007
#define SQLITE_DBCONFIG_TRIGGER_EQP 1008
#define SQLITE_DBCONFIG_RESET_DATABASE 1009
#define SQLITE_DBCONFIG_DEFENSIVE 1010
#define SQLITE_DBCONFIG_WRITABLE_SCHEMA 1011
#define SQLITE_DBCONFIG_LEGACY_ALTER_TABLE 1012
#define SQLITE_DBCONFIG_DQS_DML 1013
#define SQLITE_DBCONFIG_DQS_DDL 1014
#define SQLITE_DBCONFIG_ENABLE_VIEW 1015
#define SQLITE_DBCONFIG_LEGACY_FILE_FORMAT 1016
#define SQLITE_DBCONFIG_TRUSTED_SCHEMA 1017
#define SQLITE_DBCONFIG_STMT_SCANSTATUS 1018
#define SQLITE_DBCONFIG_REVERSE_SCANORDER 1019
#define SQLITE_DBCONFIG_ENABLE_ATTACH_CREATE 1020
#define SQLITE_DBCONFIG_ENABLE_ATTACH_WRITE 1021
#define SQLITE_DBCONFIG_ENABLE_COMMENTS 1022
#define SQLITE_DBCONFIG_MAX 1022
#define SQLITE_LIMIT_LENGTH 0
#define SQLITE_UTF8 1
#define SQLITE_UTF16LE 2
#define SQLITE_UTF16BE 3
#define SQLITE_UTF16 4
#define SQLITE_INTEGER 1
#define SQLITE_FLOAT 2
#define SQLITE_TEXT 3
#define SQLITE_BLOB 4
#define SQLITE_NULL 5
#define SQLITE_STATIC ((sqlite3_destructor_type)0)

static inline void zsql_transient(void *unused) {
  (void)unused;
}

#define SQLITE_TRANSIENT zsql_transient
typedef void (*sqlite3_destructor_type)(void *);
typedef long long sqlite3_int64;
typedef unsigned long long sqlite3_uint64;

typedef struct ZsqlName {
  int index;
  char *text;
  struct ZsqlName *next;
} ZsqlName;

/* Application pointers and callbacks never cross the ZX provider boundary.
 * One allocation owns each binding and its case-sensitive name. */
typedef struct ZsqlClientData {
  struct ZsqlClientData *next;
  void *value;
  sqlite3_destructor_type destroy;
} ZsqlClientData;

enum { ZSQL_OPEN_STATE, ZSQL_CLOSING, ZSQL_RELEASING_CLIENTS };

typedef struct sqlite3 {
  zx_value handle;
  char *message;
  unsigned short *message16;
  char *table_type;
  char *table_collation;
  ZsqlName *schemas;
  ZsqlName *files;
  struct sqlite3_mutex *mutex;
  struct sqlite3_value *lent;
  ZsqlClientData *clients;
  int error;
  int system_error;
  struct sqlite3_stmt *first;
  int blobs;
  int closing;
  int deferred_image_close;
  int backup_destination;
  /* The statement with parameters or a reset that SQLite has not got yet. Its next
   * step brings them, and any other call on the connection comes after them. */
  struct sqlite3_stmt *waiting;
  struct sqlite3_stmt *spare; /* A finalized one, whose memory the next one takes. */
  struct sqlite3_stmt *last;  /* Its step was the last call that could change rows. */
  int short_texts;            /* The limit for the length of texts was lowered. */
  unsigned char *image;
  int image_capacity;
  unsigned image_flags;
} sqlite3;

typedef struct sqlite3_value {
  zx_value handle;
  struct sqlite3_value *next;
  int column;
  char *buffer;
  int format;
  struct sqlite3_value *in;
  /* An argument of a SQL function: its cell, and the call that lends its handle. */
  const ZsqlRow *row;
  const int64_t *context;
  struct sqlite3_value **cleanup;
  int lent;
} sqlite3_value;

typedef struct sqlite3_stmt {
  sqlite3_value *values;
  zx_value handle;
  sqlite3 *db;
  struct sqlite3_stmt *next;
  char *sql;
  char *normalized;
  ZsqlName *plan_strings;
  char **parameters;
  int parameter_count;
  int metadata;
  int row_buffers;
  int count;
  char **columns;
  ZsqlStep step;
  int bindable; /* The number of parameters, while they can change. */
  int parameters_known;
  int done;
} sqlite3_stmt;

static inline zx_value zsql_call(int op, zx_value h, int i, zx_value data) {
  return zxv_call3(zxv_native("sqlite.call"),
                   zxv_number(op * 4294967296.0 + (unsigned)i), h, data);
}

/* Values of statements with more parameters than this do not wait, nor do longer texts,
 * nor more bytes of text together. */
enum { ZSQL_MANY_PARAMETERS = 256, ZSQL_SHORT_TEXT = 512, ZSQL_MUCH_TEXT = 1 << 16 };

/* The call alone, so that its callers know the types of all their values. */
static inline void zsql_rows(double step) {
  zxv_call1(zxv_native("sqlite.rows"), zxv_number(step));
}

static inline int zsql_step(sqlite3_stmt *s, int flags) {
  s->step.flags |= flags;
  zsql_rows((double)(uintptr_t)&s->step);
  return s->step.status;
}

static inline void zsql_statement_drop(sqlite3_stmt *s) {
  zsql_row_free(&s->step.row);
  zsql_row_free(&s->step.bound);
  free(s);
}

/* Send what a statement of this connection still has for SQLite. */
static inline int zsql_settle(sqlite3 *db) {
  sqlite3_stmt *s = db->waiting;
  db->last = NULL;
  if (!s) {
    return SQLITE_OK;
  }
  db->waiting = NULL;
  return zsql_step(s, 0);
}

/* The handles for a call that must come after everything before it. */
static inline zx_value zsql_db(sqlite3 *db) {
  zsql_settle(db);
  return db->handle;
}

static inline zx_value zsql_stmt(sqlite3_stmt *s) {
  zsql_settle(s->db);
  return s->handle;
}

static inline int64_t zsql_db_at(sqlite3 *db) {
  zsql_settle(db);
  return ZSQL_ADDRESS(&db->handle);
}

static inline int64_t zsql_stmt_at(sqlite3_stmt *s) {
  zsql_settle(s->db);
  return ZSQL_ADDRESS(&s->handle);
}

static inline int64_t zsql_int64(int kind, int64_t address, int i) {
  int64_t at[ZSQL_SLOTS] = {kind, address, i};
  return zsql_native(zxv_native("sqlite.engine"), ZSQL_ENGINE_INT64, at);
}

/* A text or blob in memory of the app's allocator, or NULL. */
static inline char *zsql_copy(int op, int64_t address, int i) {
  int64_t at[ZSQL_SLOTS] = {op, address, i};
  return ZSQL_POINTER(char *,
                      zsql_native(zxv_native("sqlite.engine"), ZSQL_ENGINE_COPY, at));
}

/* Most functions only read the cells of their arguments and need no handle. */
static inline int64_t zsql_value_at(const sqlite3_value *value) {
  sqlite3_value *v = (sqlite3_value *)value;
  if (v->row && !v->lent) {
    int64_t at[ZSQL_SLOTS] = {*v->context, v->column, ZSQL_ADDRESS(&v->handle)};
    v->lent = 1;
    v->next = *v->cleanup;
    *v->cleanup = v;
    zsql_native(zxv_native("sqlite.engine"), ZSQL_ENGINE_LEND_ARGUMENT, at);
  }
  return ZSQL_ADDRESS(&v->handle);
}

static inline zx_value zsql_value(const sqlite3_value *v) {
  zsql_value_at(v);
  return v->handle;
}

static inline int zsql_status(int op, zx_value h, int i) {
  return (int)zxv_as_number(zsql_call(op, h, i, zxv_null()));
}

/* The same for a statement and for a value. Their handles stay in here, so that the
 * callers know the types of all their values. */
static inline int zsql_stmt_status(int op, sqlite3_stmt *s, int i) {
  return zsql_status(op, zsql_stmt(s), i);
}

static inline int zsql_value_status(int op, sqlite3_value *v) {
  return zsql_status(op, zsql_value(v), 0);
}

static inline double zsql_stmt_double(sqlite3_stmt *s, int i) {
  return zxv_as_number(zsql_call(ZSQL_GET_DOUBLE, zsql_stmt(s), i, zxv_null()));
}

static inline double zsql_value_double(sqlite3_value *v) {
  return zxv_as_number(zsql_call(ZSQL_VALUE_DOUBLE, zsql_value(v), 0, zxv_null()));
}

static inline zx_value zsql_item(zx_value result, int i) {
  return zxv_get(result, zxv_number(i));
}

static inline size_t zsql_bytes(int op, const void *p, int n) {
  size_t len = 0;
  if (n >= 0) {
    len = (size_t)n;
  } else if (op == ZSQL_PREPARE16 || op == ZSQL_PREPARE16_LEGACY || op == ZSQL_TEXT16 ||
             op == ZSQL_COMPLETE16) {
    const unsigned char *bytes = p;
    while (bytes[len] || bytes[len + 1]) {
      len += 2;
    }
  } else {
    len = strlen(p);
  }
  return len;
}

static inline zx_value zsql_send(int op, zx_value h, int i, const void *p, int n) {
  size_t len = zsql_bytes(op, p, n);
  return len > 2147483647 ? zxv_number(SQLITE_TOOBIG)
                          : zsql_call(op, h, i, zxv_bytes_from(p, len));
}

/* Only successful lookups occupy space. Engine options are static and the
 * provider forbids ATTACH, so existing schema names also stay valid. */
static inline const char *zsql_name(ZsqlName **names, int op, zx_value h, int i) {
  for (ZsqlName *p = *names; p; p = p->next) {
    if (p->index == i) {
      return p->text;
    }
  }
  zx_value value = zsql_call(op, h, i, zxv_null());
  if (!zxv_is_string(value)) {
    return NULL;
  }
  ZsqlName *entry = malloc(sizeof(ZsqlName));
  if (!entry) {
    return NULL;
  }
  entry->text = zxv_utf8(value);
  if (!entry->text) {
    free(entry);
    return NULL;
  }
  entry->index = i;
  entry->next = *names;
  *names = entry;
  return entry->text;
}

static inline const char *sqlite3_libversion(void) {
  static char *version;
  if (!version) {
    version = zxv_utf8(zsql_call(ZSQL_LIBVERSION, zxv_null(), 0, zxv_null()));
  }
  return version;
}

static inline int sqlite3_libversion_number(void) {
  return zsql_status(ZSQL_LIBVERSION_NUMBER, zxv_null(), 0);
}

static inline const char *sqlite3_sourceid(void) {
  static char *id;
  if (!id) {
    id = zxv_utf8(zsql_call(ZSQL_SOURCEID, zxv_null(), 0, zxv_null()));
  }
  return id;
}

static inline int sqlite3_threadsafe(void) {
  return zsql_status(ZSQL_THREADSAFE, zxv_null(), 0);
}

static inline const char *sqlite3_compileoption_get(int i) {
  static ZsqlName *options;
  return zsql_name(&options, ZSQL_COMPILEOPTION_GET, zxv_null(), i);
}

static inline int sqlite3_compileoption_used(const char *name) {
  return (int)zxv_as_number(
      zsql_send(ZSQL_COMPILEOPTION_USED, zxv_null(), 0, name, -1));
}

static inline int sqlite3_complete16(const void *sql) {
  return (int)zxv_as_number(zsql_send(ZSQL_COMPLETE16, zxv_null(), 0, sql, -1));
}

static inline const char *sqlite3_db_name(sqlite3 *db, int i) {
  return zsql_name(&db->schemas, ZSQL_DB_NAME, zsql_db(db), i);
}

static inline int sqlite3_system_errno(sqlite3 *db) {
  return db->error ? db->system_error : zsql_status(ZSQL_SYSTEM_ERRNO, zsql_db(db), 0);
}

static inline ZsqlClientData **zsql_client_slot(sqlite3 *db, const char *name) {
  ZsqlClientData **slot = &db->clients;
  while (*slot && strcmp((const char *)(*slot + 1), name)) {
    slot = &(*slot)->next;
  }
  return slot;
}

static inline void *sqlite3_get_clientdata(sqlite3 *db, const char *name) {
  if (!db || !name) {
    return NULL;
  }
  ZsqlClientData *entry = *zsql_client_slot(db, name);
  return entry ? entry->value : NULL;
}

static inline int sqlite3_set_clientdata(sqlite3 *db, const char *name, void *value,
                                         sqlite3_destructor_type destroy) {
  if (!db || db->closing || !name) {
    return SQLITE_MISUSE;
  }
  ZsqlClientData **slot = zsql_client_slot(db, name);
  ZsqlClientData *entry = *slot;
  if (!entry) {
    if (!value) {
      return SQLITE_OK;
    }
    size_t length = strlen(name) + 1;
    if (length <= SIZE_MAX - sizeof(*entry)) {
      entry = malloc(sizeof(*entry) + length);
    }
    if (!entry) {
      if (destroy) {
        destroy(value);
      }
      return SQLITE_NOMEM;
    }
    memcpy(entry + 1, name, length);
    entry->next = db->clients;
    db->clients = entry;
    entry->value = value;
    entry->destroy = destroy;
    return SQLITE_OK;
  }
  void *previous = entry->value;
  sqlite3_destructor_type release = entry->destroy;
  if (value) {
    entry->value = value;
    entry->destroy = destroy;
  } else {
    *slot = entry->next;
    free(entry);
  }
  if (release) {
    release(previous);
  }
  return SQLITE_OK;
}

static inline void zsql_image_release(sqlite3 *db) {
  if (db->image_flags & SQLITE_DESERIALIZE_FREEONCLOSE) {
    sqlite3_free(db->image);
  }
  db->image = NULL;
  db->image_capacity = 0;
  db->image_flags = 0;
}

static inline unsigned char *sqlite3_serialize(sqlite3 *db, const char *schema,
                                               sqlite3_int64 *size, unsigned flags) {
  if (size) {
    *size = -1;
  }
  if (!db || db->error || db->backup_destination ||
      (flags & ~SQLITE_SERIALIZE_NOCOPY)) {
    return NULL;
  }
  if (!schema) {
    schema = "main";
  }
  zx_value reply = zsql_send(ZSQL_SERIALIZE, zsql_db(db), (int)flags, schema, -1);
  if (zxv_is_number(reply)) {
    return NULL;
  }
  sqlite3_int64 n = (sqlite3_int64)zxv_as_number(zsql_item(reply, 0));
  if (size) {
    *size = n;
  }
  zx_value bytes = zsql_item(reply, 1);
  if (n < 0 || n > ZSQL_IMAGE_LIMIT || !zxv_is_bytes(bytes) || zxv_length(bytes) != n) {
    return NULL;
  }
  if (!flags) {
    return (unsigned char *)zxv_utf8(bytes);
  }
  /* A native pointer cannot cross ZX. Refresh the same portable backing
   * buffer for a borrowed view, growing only when SQLite has grown it. */
  if (n > db->image_capacity) {
    if (!(db->image_flags & SQLITE_DESERIALIZE_RESIZEABLE)) {
      return NULL;
    }
    unsigned char *larger = realloc(db->image, (size_t)n);
    if (!larger) {
      return NULL;
    }
    db->image = larger;
    db->image_capacity = (int)n;
  }
  if (n && !(db->image_flags & SQLITE_DESERIALIZE_READONLY)) {
    unsigned char *copy = (unsigned char *)zxv_utf8(bytes);
    if (!copy) {
      return NULL;
    }
    memcpy(db->image, copy, (size_t)n);
    free(copy);
  }
  return db->image;
}

static inline int zsql_sync_image(sqlite3 *db) {
  if (db->backup_destination) {
    return SQLITE_BUSY;
  }
  if (!db->image || (db->image_flags &
                     (SQLITE_DESERIALIZE_READONLY | SQLITE_DESERIALIZE_FREEONCLOSE))) {
    return SQLITE_OK;
  }
  return sqlite3_serialize(db, "main", NULL, SQLITE_SERIALIZE_NOCOPY) ? SQLITE_OK
                                                                      : SQLITE_NOMEM;
}

static inline int sqlite3_deserialize(sqlite3 *db, const char *schema,
                                      unsigned char *data, sqlite3_int64 n,
                                      sqlite3_int64 capacity, unsigned flags) {
  /* A live image cannot be transferred twice or freed underneath its
   * current connection if the replacement fails. */
  if (db && data && data == db->image &&
      ((db->image_flags | flags) & SQLITE_DESERIALIZE_FREEONCLOSE)) {
    return SQLITE_MISUSE;
  }
  int rc = SQLITE_MISUSE;
  if (db && !db->error && !db->closing && n >= 0 && capacity >= n &&
      (data || !capacity) &&
      !(flags & ~(SQLITE_DESERIALIZE_FREEONCLOSE | SQLITE_DESERIALIZE_RESIZEABLE |
                  SQLITE_DESERIALIZE_READONLY)) &&
      (!(flags & SQLITE_DESERIALIZE_RESIZEABLE) ||
       (flags & SQLITE_DESERIALIZE_FREEONCLOSE))) {
    rc = capacity > ZSQL_IMAGE_LIMIT ? SQLITE_TOOBIG : zsql_sync_image(db);
    if (!rc) {
      if (!schema) {
        schema = "main";
      }
      zx_value parts[3] = {zxv_bytes_from(schema, strlen(schema)),
                           zxv_bytes_from(data, (unsigned)n),
                           zxv_number((int)capacity)};
      rc = (int)zxv_as_number(zsql_call(ZSQL_DESERIALIZE, zsql_db(db), (int)flags,
                                        zxv_array_from(parts, 3)));
    }
  }
  if (rc) {
    if (flags & SQLITE_DESERIALIZE_FREEONCLOSE) {
      sqlite3_free(data);
    }
  } else {
    zsql_image_release(db);
    db->image = data;
    db->image_capacity = (int)capacity;
    db->image_flags = flags;
  }
  return rc;
}

static inline void zsql_free_names(ZsqlName *entry) {
  while (entry) {
    ZsqlName *next = entry->next;
    free(entry->text);
    free(entry);
    entry = next;
  }
}

static inline void zsql_release_closed(sqlite3 *db) {
  if (db->closing == ZSQL_CLOSING && !db->first && !db->blobs) {
    if (db->deferred_image_close) {
      /* Pending statements and blobs may have committed since close_v2. */
      zsql_sync_image(db);
      zsql_status(ZSQL_CLOSE_V2, zsql_db(db), 0);
    }
    zsql_image_release(db);
    zsql_free_names(db->schemas);
    zsql_free_names(db->files);
    free(db->mutex);
    free(db->table_type);
    free(db->table_collation);
    free(db->message16);
    free(db->message);
    free(db);
  }
}

static inline void zsql_begin_close(sqlite3 *db) {
  /* A destructor may finalize the last statement. Keep the wrapper alive
   * until all client callbacks have returned, even for deferred close_v2. */
  db->closing = ZSQL_RELEASING_CLIENTS;
  while (db->clients) {
    ZsqlClientData *entry = db->clients;
    db->clients = entry->next;
    if (entry->destroy) {
      entry->destroy(entry->value);
    }
    free(entry);
  }
  db->closing = ZSQL_CLOSING;
  if (db->spare) {
    zsql_statement_drop(db->spare);
  }
  zsql_release_closed(db);
}

static inline int zsql_close(sqlite3 *db, int op) {
  if (!db) {
    return SQLITE_OK;
  }
  if (db->closing) {
    return SQLITE_MISUSE;
  }
  if (op == ZSQL_CLOSE_V2 && !db->backup_destination && db->image && !db->image_flags &&
      (db->first || db->blobs)) {
    /* Keep the host image accessible until the last outstanding writer
     * finishes, while rejecting new work through this portable handle. */
    db->deferred_image_close = 1;
    zsql_begin_close(db);
    return SQLITE_OK;
  }
  int rc = zsql_sync_image(db);
  if (rc) {
    return rc;
  }
  rc = db->error ? SQLITE_OK : zsql_status(op, zsql_db(db), 0);
  if (!rc) {
    zsql_begin_close(db);
  }
  return rc;
}

static inline int sqlite3_close(sqlite3 *db) {
  return zsql_close(db, ZSQL_CLOSE);
}

static inline int sqlite3_close_v2(sqlite3 *db) {
  return zsql_close(db, ZSQL_CLOSE_V2);
}

typedef struct sqlite3_backup {
  zx_value handle;
  sqlite3 *dest;
} sqlite3_backup;

static inline sqlite3_backup *sqlite3_backup_init(sqlite3 *dest, const char *dest_name,
                                                  sqlite3 *src, const char *src_name) {
  if (!dest || !src || !dest_name || !src_name || dest->closing || src->closing ||
      dest->error || src->error) {
    return NULL;
  }
  sqlite3_backup *b = malloc(sizeof(sqlite3_backup));
  if (!b) {
    return NULL;
  }
  zx_value parts[3] = {zsql_db(src), zxv_bytes_from(dest_name, strlen(dest_name)),
                       zxv_bytes_from(src_name, strlen(src_name))};
  b->handle = zsql_call(ZSQL_BACKUP_INIT, zsql_db(dest), 0, zxv_array_from(parts, 3));
  if (zxv_is_number(b->handle)) {
    free(b);
    return NULL;
  }
  b->dest = dest;
  dest->backup_destination = 1;
  return b;
}

static inline int sqlite3_backup_step(sqlite3_backup *b, int pages) {
  return b ? zsql_status(ZSQL_BACKUP_STEP, b->handle, pages) : SQLITE_MISUSE;
}

static inline int sqlite3_backup_remaining(sqlite3_backup *b) {
  return b ? zsql_status(ZSQL_BACKUP_REMAINING, b->handle, 0) : 0;
}

static inline int sqlite3_backup_pagecount(sqlite3_backup *b) {
  return b ? zsql_status(ZSQL_BACKUP_PAGECOUNT, b->handle, 0) : 0;
}

static inline int sqlite3_backup_finish(sqlite3_backup *b) {
  if (!b) {
    return SQLITE_OK;
  }
  int rc = zsql_status(ZSQL_BACKUP_FINISH, b->handle, 0);
  b->dest->backup_destination = 0;
  free(b);
  return rc;
}

static inline int sqlite3_sleep(int ms) {
  return zsql_status(ZSQL_SLEEP, zxv_null(), ms);
}

static inline int sqlite3_wal_autocheckpoint(sqlite3 *db, int pages) {
  return zsql_status(ZSQL_WAL_AUTOCHECKPOINT, zsql_db(db), pages);
}

static inline int sqlite3_wal_checkpoint(sqlite3 *db, const char *schema) {
  return (int)zxv_as_number(
      zsql_send(ZSQL_WAL_CHECKPOINT, zsql_db(db), 0, schema ? schema : "", -1));
}

static inline int sqlite3_wal_checkpoint_v2(sqlite3 *db, const char *schema, int mode,
                                            int *log, int *checkpointed) {
  zx_value reply =
      zsql_send(ZSQL_WAL_CHECKPOINT_V2, zsql_db(db), mode, schema ? schema : "", -1);
  if (zxv_is_number(reply)) {
    return (int)zxv_as_number(reply);
  }
  if (log) {
    *log = (int)zxv_as_number(zsql_item(reply, 1));
  }
  if (checkpointed) {
    *checkpointed = (int)zxv_as_number(zsql_item(reply, 2));
  }
  return (int)zxv_as_number(zsql_item(reply, 0));
}

static inline int sqlite3_busy_timeout(sqlite3 *db, int ms) {
  return zsql_status(ZSQL_TIMEOUT, zsql_db(db), ms);
}

static inline int sqlite3_db_config(sqlite3 *db, int op, int value, int *current) {
  if (!db) {
    return SQLITE_MISUSE;
  }
  zx_value reply = zsql_call(ZSQL_DB_CONFIG, zsql_db(db), op, zxv_number(value));
  if (zxv_is_number(reply)) {
    return (int)zxv_as_number(reply);
  }
  if (current) {
    *current = (int)zxv_as_number(zsql_item(reply, 0));
  }
  return SQLITE_OK;
}

static inline int sqlite3_limit(sqlite3 *db, int id, int limit) {
  if (id == SQLITE_LIMIT_LENGTH && limit >= 0) {
    db->short_texts = 1;
  }
  return (int)zxv_as_number(zsql_call(ZSQL_LIMIT, zsql_db(db), id, zxv_number(limit)));
}

static inline int sqlite3_errcode(sqlite3 *db) {
  return !db         ? SQLITE_NOMEM
         : db->error ? db->error
                     : zsql_status(ZSQL_ERROR, zsql_db(db), 0);
}

static inline const char *sqlite3_errstr(int rc) {
  static char *messages[256];
  int k = rc & 255;
  if (!messages[k]) {
    messages[k] = zxv_utf8(zsql_call(ZSQL_ERRSTR, zxv_null(), k, zxv_null()));
  }
  return messages[k];
}

static inline const char *sqlite3_errmsg(sqlite3 *db) {
  if (!db || db->error) {
    return sqlite3_errstr(sqlite3_errcode(db));
  }
  free(db->message);
  db->message = zxv_utf8(zsql_call(ZSQL_MESSAGE, zsql_db(db), 0, zxv_null()));
  return db->message;
}

static inline const void *sqlite3_errmsg16(sqlite3 *db) {
  static const unsigned short oom[] = {'o', 'u', 't', ' ', 'o', 'f', ' ',
                                       'm', 'e', 'm', 'o', 'r', 'y', 0};
  if (!db) {
    return oom;
  }
  free(db->message16);
  db->message16 = NULL;
  zx_value data = db->error ? zxv_number(db->error)
                            : zsql_call(ZSQL_MESSAGE16, zsql_db(db), 0, zxv_null());
  if (zxv_is_number(data)) {
    /* Failed opens and busy backup destinations have only an ASCII errstr. */
    const char *msg = sqlite3_errstr((int)zxv_as_number(data));
    if (!msg) {
      return oom;
    }
    size_t n = strlen(msg);
    db->message16 = calloc(n + 1, sizeof(unsigned short));
    if (db->message16) {
      for (size_t i = 0; i < n; i++) {
        db->message16[i] = (unsigned char)msg[i];
      }
    }
  } else if (zxv_truth(data)) {
    size_t n = zxv_length(data);
    db->message16 = calloc(n + 2, 1);
    if (db->message16) {
      for (size_t i = 0; i < n; i++) {
        ((unsigned char *)db->message16)[i] =
            (unsigned char)zxv_as_number(zsql_item(data, i));
      }
    }
  }
  return db->message16 ? db->message16 : oom;
}

static inline int zsql_prepare(int op, sqlite3 *db, const char *sql, int n,
                               unsigned flags, sqlite3_stmt **out, const void **tail) {
  if (!out) {
    return SQLITE_MISUSE;
  }
  *out = NULL;
  if (!db || !sql || db->error || db->closing) {
    return SQLITE_MISUSE;
  }
  size_t size = zsql_bytes(op, sql, n);
  if (size > 2147483647) {
    return SQLITE_TOOBIG;
  }
  sqlite3_stmt *s = db->spare ? db->spare : calloc(1, sizeof(sqlite3_stmt));
  if (!s) {
    return SQLITE_NOMEM;
  }
  db->spare = NULL;
  s->db = db;
  s->step.handle = ZSQL_ADDRESS(&s->handle);
  int64_t at[ZSQL_SLOTS] = {zsql_db_at(db), ZSQL_ADDRESS(sql), (int64_t)size, op,
                            flags,          s->step.handle};
  zsql_native(zxv_native("sqlite.engine"), ZSQL_ENGINE_PREPARE, at);
  int rc = (int)at[0];
  if (tail && at[1] >= 0) {
    *tail = sql + at[1];
  }
  if (rc || !zxv_truth(s->handle)) {
    if (db->spare) {
      zsql_statement_drop(s);
    } else {
      db->spare = s;
    }
    return rc;
  }
  s->bindable = s->parameters_known = at[2] <= ZSQL_MANY_PARAMETERS ? (int)at[2] : 0;
  s->next = db->first;
  db->first = s;
  *out = s;
  return SQLITE_OK;
}

static inline int sqlite3_prepare_v3(sqlite3 *db, const char *sql, int n,
                                     unsigned flags, sqlite3_stmt **out,
                                     const char **tail) {
  const void *end = NULL;
  int rc = zsql_prepare(ZSQL_PREPARE, db, sql, n, flags, out, &end);
  if (tail && end) {
    *tail = end;
  }
  return rc;
}

static inline int sqlite3_prepare16_v3(sqlite3 *db, const void *sql, int n,
                                       unsigned flags, sqlite3_stmt **out,
                                       const void **tail) {
  return zsql_prepare(ZSQL_PREPARE16, db, sql, n, flags, out, tail);
}

static inline int sqlite3_prepare16_v2(sqlite3 *db, const void *sql, int n,
                                       sqlite3_stmt **out, const void **tail) {
  return sqlite3_prepare16_v3(db, sql, n, 0, out, tail);
}

static inline int sqlite3_prepare16(sqlite3 *db, const void *sql, int n,
                                    sqlite3_stmt **out, const void **tail) {
  return zsql_prepare(ZSQL_PREPARE16_LEGACY, db, sql, n, 0, out, tail);
}

static inline int sqlite3_prepare(sqlite3 *db, const char *sql, int n,
                                  sqlite3_stmt **out, const char **tail) {
  const void *end = NULL;
  int rc = zsql_prepare(ZSQL_PREPARE_LEGACY, db, sql, n, 0, out, &end);
  if (tail && end) {
    *tail = end;
  }
  return rc;
}

static inline int sqlite3_prepare_v2(sqlite3 *db, const char *sql, int n,
                                     sqlite3_stmt **out, const char **tail) {
  return sqlite3_prepare_v3(db, sql, n, 0, out, tail);
}

static inline sqlite3 *sqlite3_db_handle(sqlite3_stmt *s) {
  return s->db;
}

static inline sqlite3_stmt *sqlite3_next_stmt(sqlite3 *db, sqlite3_stmt *s) {
  return s ? s->next : db->first;
}

static inline void zsql_free_values(sqlite3_value *v) {
  while (v) {
    sqlite3_value *next = v->next;
    free(v->buffer);
    free(v);
    v = next;
  }
}

static inline void zsql_clear_values(sqlite3_stmt *s) {
  zsql_free_values(s->values);
  s->values = NULL;
}

static inline void zsql_clear_columns(sqlite3_stmt *s) {
  zsql_clear_values(s);
  for (int i = 0; i < s->count; i++) {
    free(s->columns[i]);
  }
  free(s->columns);
  s->row_buffers = 0;
  s->metadata = 0;
  s->columns = NULL;
  s->count = 0;
}

/* Free what a statement kept, except the rooms for its rows and parameters. */
static inline void zsql_statement_clear(sqlite3_stmt *s) {
  zsql_clear_columns(s);
  for (int j = 0; j < s->parameter_count; j++) {
    free(s->parameters[j]);
  }
  free(s->parameters);
  zsql_free_names(s->plan_strings);
  free(s->sql);
  free(s->normalized);
}

static inline void zsql_statement_free(sqlite3_stmt *s) {
  zsql_statement_clear(s);
  zsql_statement_drop(s);
}

static inline int sqlite3_finalize(sqlite3_stmt *s) {
  if (!s) {
    return SQLITE_OK;
  }
  sqlite3 *db = s->db;
  if (db->waiting == s) {
    db->waiting = NULL;
  }
  zsql_settle(db);
  s->step.flags = 0;
  int rc = zsql_step(s, ZSQL_STEP_END);
  sqlite3_stmt **link = &db->first;
  while (*link != s) {
    link = &(*link)->next;
  }
  *link = s->next;
  if (db->closing || db->spare) {
    zsql_release_closed(db);
    zsql_statement_free(s);
    return rc;
  }
  zsql_statement_clear(s);
  ZsqlRow row = s->step.row, bound = s->step.bound;
  memset(s, 0, sizeof *s);
  memset((void *)(uintptr_t)row.cells, 0, row.room * sizeof(ZsqlCell));
  row.count = bound.count = 0;
  bound.used = 0;
  s->step.row = row;
  s->step.bound = bound;
  db->spare = s;
  return rc;
}

static inline int sqlite3_stmt_status(sqlite3_stmt *s, int op, int reset) {
  return (int)zxv_as_number(
      zsql_call(ZSQL_STMT_STATUS, zsql_stmt(s), op, zxv_number(reset)));
}

enum { ZSQL_ROW_SLOTS = 3, ZSQL_NAME_SLOT = 3, ZSQL_COLUMN_SLOTS = 13 };

/* Text and blob buffers belong to one row. Names and declared types survive
 * until finalization or automatic recompilation by sqlite3_step. */
static inline void zsql_clear_row(sqlite3_stmt *s) {
  zsql_clear_values(s);
  if (!s->row_buffers) {
    return;
  }
  s->row_buffers = 0;
  for (int i = 0; i < s->count; i += ZSQL_COLUMN_SLOTS) {
    for (int j = i; j < i + ZSQL_ROW_SLOTS; j++) {
      free(s->columns[j]);
      s->columns[j] = NULL;
    }
  }
}

static inline int sqlite3_step(sqlite3_stmt *s) {
  sqlite3 *db = s->db;
  if (s->row_buffers || s->values) {
    if (s->metadata) {
      zsql_clear_row(s);
    } else {
      zsql_clear_columns(s);
    }
  }
  if (db->waiting && db->waiting != s) {
    zsql_settle(db);
  }
  db->waiting = db->last = NULL;
  s->bindable = 0;
  s->step.flags |= ZSQL_STEP_RUN;
  int before = s->step.prepared;
  zsql_rows((double)(uintptr_t)&s->step);
  int rc = s->step.status;
  db->last = s;
  s->done = rc == SQLITE_DONE;
  if (before != s->step.prepared && s->columns) {
    zsql_clear_columns(s);
  }
  return rc;
}

static inline int sqlite3_reset(sqlite3_stmt *s) {
  sqlite3 *db = s->db;
  if (s->row_buffers || s->values) {
    zsql_clear_row(s);
  }
  if (db->waiting && db->waiting != s) {
    zsql_settle(db);
  }
  s->step.row.count = 0;
  s->bindable = s->parameters_known;
  if (s->done) {
    /* A statement that came to its end holds no lock, so its reset can wait. */
    s->done = 0;
    s->step.flags |= ZSQL_STEP_RESET;
    db->waiting = s;
    return SQLITE_OK;
  }
  db->waiting = NULL;
  return zsql_step(s, ZSQL_STEP_RESET);
}

static inline int sqlite3_clear_bindings(sqlite3_stmt *s) {
  return zsql_stmt_status(ZSQL_CLEAR, s, 0);
}

/* The names and positions belong to the SQL text, so reset and automatic
 * reprepare leave them intact. Share the statement's name table in both
 * directions. Limit reverse scans to statements eligible for deferred binds. */
static inline int zsql_parameter_names(sqlite3_stmt *s, int count) {
  if (!s->parameters) {
    s->parameters = calloc(count, sizeof(char *));
    if (!s->parameters) {
      return 0;
    }
    s->parameter_count = count;
  }
  return 1;
}

/* Keep the provider call out of the typed lookup loop. A hit must not flush
 * the other parameters waiting for the next step. */
static inline int zsql_lookup_parameter(sqlite3_stmt *s, const char *name) {
  int index = (int)zxv_as_number(zsql_send(ZSQL_INDEX, zsql_stmt(s), 0, name, -1));
  if (index > 0 && index <= s->parameters_known &&
      zsql_parameter_names(s, s->parameters_known) && !s->parameters[index - 1]) {
    size_t size = strlen(name) + 1;
    char *copy = malloc(size);
    if (copy) {
      memcpy(copy, name, size);
      s->parameters[index - 1] = copy;
    }
  }
  return index;
}

static inline int sqlite3_bind_parameter_index(sqlite3_stmt *s, const char *name) {
  if (s->parameters_known) {
    for (int i = 0; i < s->parameter_count; i++) {
      if (s->parameters[i] && !strcmp(s->parameters[i], name)) {
        return i + 1;
      }
    }
  }
  return zsql_lookup_parameter(s, name);
}

/* Make S the statement that waits. Returns 0 if memory is full. */
static inline int zsql_wait(sqlite3_stmt *s) {
  ZsqlRow *row = &s->step.bound;
  if ((int)row->room < s->parameters_known) {
    free((void *)(uintptr_t)row->cells);
    row->cells =
        (uint32_t)(uintptr_t)malloc((size_t)s->parameters_known * sizeof(ZsqlCell));
    row->room = row->cells ? (uint32_t)s->parameters_known : 0;
    if (!row->cells) {
      return 0;
    }
  }
  if (s->db->waiting) {
    zsql_settle(s->db);
  }
  s->db->waiting = s;
  return 1;
}

/* The cell of parameter I if its value can wait for the next step, where SQLite takes
 * it without an error. */
static inline ZsqlCell *zsql_parameter(sqlite3_stmt *s, int i, int type) {
  ZsqlRow *row = &s->step.bound;
  if (i < 1 || i > s->bindable || (s->db->waiting != s && !zsql_wait(s))) {
    return NULL;
  }
  ZsqlCell *cell = (ZsqlCell *)(uintptr_t)row->cells + i - 1;
  if (i > row->count) {
    /* Only gaps need clearing. The caller fills the current cell. */
    for (int j = row->count; j < i - 1; j++) {
      ((ZsqlCell *)(uintptr_t)row->cells)[j].type = 0;
    }
    row->count = i;
  }
  cell->type = (unsigned char)type;
  cell->has = 0;
  return cell;
}

static inline int sqlite3_bind_null(sqlite3_stmt *s, int i) {
  return zsql_parameter(s, i, SQLITE_NULL) ? SQLITE_OK
                                           : zsql_stmt_status(ZSQL_NULL, s, i);
}

static inline zx_value zsql_encode_int64(sqlite3_int64 x) {
  unsigned char bytes[8];
  uint64_t bits = (uint64_t)x;
  for (int j = 0; j < 8; j++) {
    bytes[j] = (unsigned char)(bits & 255);
    bits >>= 8;
  }
  return zxv_bytes_from(bytes, 8);
}

static inline void sqlite3_set_last_insert_rowid(sqlite3 *db, sqlite3_int64 x) {
  zsql_call(ZSQL_SET_LAST_INSERT_ROWID, zsql_db(db), 0, zsql_encode_int64(x));
}

static inline int sqlite3_txn_state(sqlite3 *db, const char *schema) {
  return (int)zxv_as_number(
      zsql_send(ZSQL_TXN_STATE, zsql_db(db), schema != NULL, schema ? schema : "", -1));
}

static inline int sqlite3_db_readonly(sqlite3 *db, const char *schema) {
  return (int)zxv_as_number(zsql_send(ZSQL_DB_READONLY, zsql_db(db), schema != NULL,
                                      schema ? schema : "", -1));
}

static inline int sqlite3_table_column_metadata(sqlite3 *db, const char *schema,
                                                const char *table, const char *column,
                                                const char **type,
                                                const char **collation, int *required,
                                                int *primary, int *increment) {
  if (!db || db->error || db->closing || !table) {
    return SQLITE_MISUSE;
  }
  zx_value names[3] = {schema ? zxv_bytes_from(schema, strlen(schema)) : zxv_null(),
                       zxv_bytes_from(table, strlen(table)),
                       column ? zxv_bytes_from(column, strlen(column)) : zxv_null()};
  zx_value result =
      zsql_call(ZSQL_TABLE_COLUMN_METADATA, zsql_db(db), 0, zxv_array_from(names, 3));
  if (zxv_is_number(result)) {
    return (int)zxv_as_number(result);
  }
  free(db->table_type);
  free(db->table_collation);
  zx_value t = zsql_item(result, 1), c = zsql_item(result, 2);
  db->table_type = type && zxv_is_string(t) ? zxv_utf8(t) : NULL;
  db->table_collation = collation && zxv_is_string(c) ? zxv_utf8(c) : NULL;
  if (type) {
    *type = db->table_type;
  }
  if (collation) {
    *collation = db->table_collation;
  }
  if ((type && zxv_is_string(t) && !*type) ||
      (collation && zxv_is_string(c) && !*collation)) {
    return SQLITE_NOMEM;
  }
  if (required) {
    *required = (int)zxv_as_number(zsql_item(result, 3));
  }
  if (primary) {
    *primary = (int)zxv_as_number(zsql_item(result, 4));
  }
  if (increment) {
    *increment = (int)zxv_as_number(zsql_item(result, 5));
  }
  return (int)zxv_as_number(zsql_item(result, 0));
}

static inline int sqlite3_db_cacheflush(sqlite3 *db) {
  return zsql_status(ZSQL_DB_CACHEFLUSH, zsql_db(db), 0);
}

static inline int sqlite3_db_release_memory(sqlite3 *db) {
  return zsql_status(ZSQL_DB_RELEASE_MEMORY, zsql_db(db), 0);
}

static inline void sqlite3_interrupt(sqlite3 *db) {
  zsql_status(ZSQL_INTERRUPT, zsql_db(db), 0);
}

static inline int sqlite3_is_interrupted(sqlite3 *db) {
  return zsql_status(ZSQL_IS_INTERRUPTED, zsql_db(db), 0);
}

static inline int sqlite3_db_status(sqlite3 *db, int op, int *current, int *high,
                                    int reset) {
  zx_value reply = zsql_call(ZSQL_DB_STATUS, zsql_db(db), op, zxv_number(reset));
  if (zxv_is_number(reply)) {
    return (int)zxv_as_number(reply);
  }
  *current = (int)zxv_as_number(zsql_item(reply, 0));
  *high = (int)zxv_as_number(zsql_item(reply, 1));
  return SQLITE_OK;
}

static inline int sqlite3_bind_value(sqlite3_stmt *s, int i, const sqlite3_value *v) {
  return (int)zxv_as_number(zsql_call(ZSQL_BIND_VALUE, zsql_stmt(s), i, zsql_value(v)));
}

static inline int sqlite3_bind_zeroblob64(sqlite3_stmt *s, int i, sqlite3_uint64 n) {
  return (int)zxv_as_number(zsql_call(ZSQL_BIND_ZEROBLOB64, zsql_stmt(s), i,
                                      zsql_encode_int64((sqlite3_int64)n)));
}

static inline int zsql_bind_int64(sqlite3_stmt *s, int i, sqlite3_int64 x) {
  return (int)zxv_as_number(
      zsql_call(ZSQL_INT64, zsql_stmt(s), i, zsql_encode_int64(x)));
}

static inline int sqlite3_bind_int64(sqlite3_stmt *s, int i, sqlite3_int64 x) {
  ZsqlCell *cell = zsql_parameter(s, i, SQLITE_INTEGER);
  if (cell) {
    cell->value = x;
    return SQLITE_OK;
  }
  return zsql_bind_int64(s, i, x);
}

typedef struct sqlite3_blob {
  zx_value handle;
  sqlite3 *db;
} sqlite3_blob;

static inline zx_value zsql_blob(sqlite3_blob *b) {
  zsql_settle(b->db);
  return b->handle;
}

static inline int sqlite3_blob_open(sqlite3 *db, const char *schema, const char *table,
                                    const char *column, sqlite3_int64 row, int flags,
                                    sqlite3_blob **out) {
  if (!out) {
    return SQLITE_MISUSE;
  }
  *out = NULL;
  if (!db || db->error || db->closing || !schema || !table || !column) {
    return SQLITE_MISUSE;
  }
  sqlite3_blob *b = malloc(sizeof(sqlite3_blob));
  if (!b) {
    return SQLITE_NOMEM;
  }
  zx_value parts[4] = {zxv_bytes_from(schema, strlen(schema)),
                       zxv_bytes_from(table, strlen(table)),
                       zxv_bytes_from(column, strlen(column)), zsql_encode_int64(row)};
  b->handle = zsql_call(ZSQL_BLOB_OPEN, zsql_db(db), flags, zxv_array_from(parts, 4));
  if (zxv_is_number(b->handle)) {
    int rc = (int)zxv_as_number(b->handle);
    free(b);
    return rc;
  }
  b->db = db;
  db->blobs++;
  *out = b;
  return SQLITE_OK;
}

static inline int sqlite3_blob_close(sqlite3_blob *b) {
  if (!b) {
    return SQLITE_OK;
  }
  int rc = zsql_status(ZSQL_BLOB_CLOSE, zsql_blob(b), 0);
  b->db->blobs--;
  zsql_release_closed(b->db);
  free(b);
  return rc;
}

static inline int sqlite3_blob_bytes(sqlite3_blob *b) {
  return b ? zsql_status(ZSQL_BLOB_BYTES, zsql_blob(b), 0) : 0;
}

static inline int sqlite3_blob_reopen(sqlite3_blob *b, sqlite3_int64 row) {
  if (!b) {
    return SQLITE_MISUSE;
  }
  return (int)zxv_as_number(
      zsql_call(ZSQL_BLOB_REOPEN, zsql_blob(b), 0, zsql_encode_int64(row)));
}

static inline int sqlite3_blob_read(sqlite3_blob *b, void *dst, int n, int offset) {
  if (!b || (!dst && n > 0)) {
    return SQLITE_MISUSE;
  }
  zx_value data = zsql_call(ZSQL_BLOB_READ, zsql_blob(b), offset, zxv_number(n));
  if (zxv_is_number(data)) {
    return (int)zxv_as_number(data);
  }
  if (zxv_length(data) != n) {
    return SQLITE_ERROR;
  }
  for (int j = 0; j < n; j++) {
    ((unsigned char *)dst)[j] = (unsigned char)zxv_as_number(zsql_item(data, j));
  }
  return SQLITE_OK;
}

static inline int sqlite3_blob_write(sqlite3_blob *b, const void *src, int n,
                                     int offset) {
  if (!b || (!src && n > 0)) {
    return SQLITE_MISUSE;
  }
  /* Reject impossible ranges before copying any caller memory. */
  if (n < 0 || offset < 0 || n > sqlite3_blob_bytes(b) - offset) {
    return (int)zxv_as_number(
        zsql_call(ZSQL_BLOB_WRITE, zsql_blob(b), offset, zxv_number(n)));
  }
  return (int)zxv_as_number(
      zsql_send(ZSQL_BLOB_WRITE, zsql_blob(b), offset, n ? src : "", n));
}

static inline int sqlite3_bind_int(sqlite3_stmt *s, int i, int x) {
  return sqlite3_bind_int64(s, i, x);
}

static inline int zsql_bind_double(sqlite3_stmt *s, int i, double x) {
  return (int)zxv_as_number(zsql_call(ZSQL_DOUBLE, zsql_stmt(s), i, zxv_number(x)));
}

static inline int sqlite3_bind_double(sqlite3_stmt *s, int i, double x) {
  ZsqlCell *cell = zsql_parameter(s, i, SQLITE_FLOAT);
  if (cell) {
    cell->value = zsql_bits(x);
    return SQLITE_OK;
  }
  return zsql_bind_double(s, i, x);
}

static inline int zsql_bind_data(int op, sqlite3_stmt *s, int i, const void *p, int n) {
  return (int)zxv_as_number(zsql_send(op, zsql_stmt(s), i, p, n));
}

static inline int zsql_bind_kept(int op, sqlite3_stmt *s, int i, const void *p, int n) {
  if (!p) {
    return sqlite3_bind_null(s, i);
  }
  size_t size = n >= 0 ? (size_t)n : op == ZSQL_TEXT ? strlen(p) : 0;
  ZsqlCell *cell =
      (op == ZSQL_TEXT || op == ZSQL_BLOB) && size <= 2147483647
          ? zsql_parameter(s, i, op == ZSQL_TEXT ? SQLITE_TEXT : SQLITE_BLOB)
          : NULL;
  if (!cell) {
    return zsql_bind_data(op, s, i, p, n);
  }
  if (size <= ZSQL_SHORT_TEXT && !s->db->short_texts &&
      s->step.bound.used < ZSQL_MUCH_TEXT &&
      zsql_cell_put(&s->step.bound, cell, p, size)) {
    return SQLITE_OK;
  }
  cell->value = ZSQL_ADDRESS(p);
  cell->size = (uint32_t)size;
  cell->has = ZSQL_HAS_ADDRESS;
  return zsql_settle(s->db);
}

/* Keep the destructor in the public entry. Passing it through another function
 * makes every ordinary bind pay for a second call with a function pointer. */
#define ZSQL_BIND_RELEASE(data, release)                                               \
  do {                                                                                 \
    if ((data) && (release) && (release) != SQLITE_TRANSIENT) {                        \
      (release)((void *)(data));                                                       \
    }                                                                                  \
  } while (0)

static inline int sqlite3_bind_text(sqlite3_stmt *s, int i, const char *p, int n,
                                    sqlite3_destructor_type destroy) {
  int rc = zsql_bind_kept(ZSQL_TEXT, s, i, p, n);
  ZSQL_BIND_RELEASE(p, destroy);
  return rc;
}

static inline int sqlite3_bind_text16(sqlite3_stmt *s, int i, const void *p, int n,
                                      sqlite3_destructor_type destroy) {
  int rc = zsql_bind_kept(ZSQL_TEXT16, s, i, p, n);
  ZSQL_BIND_RELEASE(p, destroy);
  return rc;
}

static inline int sqlite3_bind_text64(sqlite3_stmt *s, int i, const char *p,
                                      sqlite3_uint64 n, sqlite3_destructor_type destroy,
                                      unsigned char enc) {
  if (n > 2147483647 || enc < SQLITE_UTF8 || enc > SQLITE_UTF16) {
    ZSQL_BIND_RELEASE(p, destroy);
    return n > 2147483647 ? SQLITE_TOOBIG : SQLITE_MISUSE;
  }
  int op = enc == SQLITE_UTF8      ? ZSQL_TEXT
           : enc == SQLITE_UTF16LE ? ZSQL_TEXT16LE
           : enc == SQLITE_UTF16BE ? ZSQL_TEXT16BE
                                   : ZSQL_TEXT16;
  int rc = zsql_bind_kept(op, s, i, p, (int)n);
  ZSQL_BIND_RELEASE(p, destroy);
  return rc;
}

static inline int sqlite3_bind_blob(sqlite3_stmt *s, int i, const void *p, int n,
                                    sqlite3_destructor_type destroy) {
  if (n < 0) {
    return SQLITE_MISUSE;
  }
  int rc = zsql_bind_kept(ZSQL_BLOB, s, i, p, n);
  ZSQL_BIND_RELEASE(p, destroy);
  return rc;
}

static inline int sqlite3_bind_blob64(sqlite3_stmt *s, int i, const void *p,
                                      sqlite3_uint64 n,
                                      sqlite3_destructor_type destroy) {
  if (n > 2147483647) {
    ZSQL_BIND_RELEASE(p, destroy);
    return SQLITE_TOOBIG;
  }
  int rc = zsql_bind_kept(ZSQL_BLOB, s, i, p, (int)n);
  ZSQL_BIND_RELEASE(p, destroy);
  return rc;
}

#undef ZSQL_BIND_RELEASE

static inline int sqlite3_column_count(sqlite3_stmt *s) {
  return s->step.row.count ? s->step.row.count : zsql_stmt_status(ZSQL_COUNT, s, 0);
}

/* The cell of a column for an answer that SQLite must give. That can convert the
 * value, so the rest of the row asks SQLite about it too. */
static inline void zsql_ask(ZsqlCell *cell) {
  if (cell) {
    cell->want = 1;
    cell->type = cell->has = 0;
  }
}

/* The same before a call that converts the value. SQLite converts one that was read as
 * a blob in another way, so read it there too. */
static inline void zsql_ask_column(sqlite3_stmt *s, int i) {
  ZsqlCell *cell = zsql_cell(&s->step.row, i);
  if (cell && cell->has & ZSQL_HAS_BLOB) {
    free(zsql_copy(ZSQL_GET_BLOB, zsql_stmt_at(s), i));
  }
  zsql_ask(cell);
}

static inline const void *zsql_cell_blob(const ZsqlRow *row, ZsqlCell *cell) {
  if (cell->type == SQLITE_TEXT) {
    cell->has |= ZSQL_HAS_BLOB;
  }
  return cell->size ? zsql_cell_text(row, cell) : NULL;
}

/* Whether the bytes of a cell are here and answer as they are, unless its type is
 * EXCEPT. */
static inline int zsql_cell_text_of(const ZsqlRow *row, const ZsqlCell *cell,
                                    int except) {
  return row && cell && cell->has & ZSQL_HAS_TEXT && cell->type != except;
}

static inline int zsql_cell_is(const ZsqlCell *cell, int type) {
  return cell && (cell->type == type || cell->type == SQLITE_NULL);
}

static inline int sqlite3_column_type(sqlite3_stmt *s, int i) {
  ZsqlCell *cell = zsql_cell(&s->step.row, i);
  return cell && cell->type ? cell->type : zsql_stmt_status(ZSQL_TYPE, s, i);
}

static inline int sqlite3_column_bytes(sqlite3_stmt *s, int i) {
  ZsqlCell *cell = zsql_cell(&s->step.row, i);
  if (cell && cell->has) {
    return (int)cell->size;
  }
  if (cell && cell->type == SQLITE_NULL) {
    return 0;
  }
  zsql_ask(cell);
  return zsql_stmt_status(ZSQL_BYTES, s, i);
}

/* SQLite reads the signed decimal prefix, ignoring a fraction or exponent.
 * Row text has a trailing zero, and an embedded zero also ends the prefix. */
static inline sqlite3_int64 zsql_text_integer(const char *p) {
  while (*p == ' ' || (*p >= '\t' && *p <= '\r')) {
    p++;
  }
  int negative = *p == '-';
  if (negative || *p == '+') {
    p++;
  }
  sqlite3_int64 value = 0;
  while (*p >= '0' && *p <= '9') {
    int digit = *p++ - '0';
    if (value > INT64_MAX / 10 || (value == INT64_MAX / 10 && digit > INT64_MAX % 10)) {
      return negative ? INT64_MIN : INT64_MAX;
    }
    value = value * 10 + digit;
  }
  return negative ? -value : value;
}

/* Both column reads and SQL function arguments have the same cell format. */
static inline int zsql_can_convert_integer(const ZsqlCell *cell) {
  return cell && (cell->type == SQLITE_FLOAT ||
                  (cell->type == SQLITE_TEXT && (cell->has & ZSQL_HAS_TEXT)));
}

static inline sqlite3_int64 zsql_convert_integer(const ZsqlRow *row,
                                                 const ZsqlCell *cell) {
  if (cell->type == SQLITE_TEXT) {
    return zsql_text_integer(zsql_cell_text(row, cell));
  }
  /* Clamp before casting. The first double above INT64_MAX is exactly 2^63. */
  double x = zsql_double(cell->value);
  if (x >= 9223372036854775808.0) {
    return INT64_MAX;
  }
  if (x <= -9223372036854775808.0) {
    return INT64_MIN;
  }
  return (sqlite3_int64)x;
}

static inline sqlite3_int64 sqlite3_column_int64(sqlite3_stmt *s, int i) {
  ZsqlCell *cell = zsql_cell(&s->step.row, i);
  if (zsql_cell_is(cell, SQLITE_INTEGER)) {
    return cell->value;
  }
  if (zsql_can_convert_integer(cell)) {
    return zsql_convert_integer(&s->step.row, cell);
  }
  return zsql_int64(ZSQL_INT64_COLUMN, zsql_stmt_at(s), i);
}

static inline int sqlite3_column_int(sqlite3_stmt *s, int i) {
  return (int)sqlite3_column_int64(s, i);
}

static inline double sqlite3_column_double(sqlite3_stmt *s, int i) {
  ZsqlCell *cell = zsql_cell(&s->step.row, i);
  return cell && cell->type == SQLITE_FLOAT   ? zsql_double(cell->value)
         : zsql_cell_is(cell, SQLITE_INTEGER) ? (double)cell->value
                                              : zsql_stmt_double(s, i);
}

static inline sqlite3_int64 zsql_decode_int64(zx_value bytes) {
  uint64_t bits = 0;
  for (int j = 7; j >= 0; j--) {
    bits = (bits << 8) | (unsigned int)zxv_as_number(zsql_item(bytes, j));
  }
  return (sqlite3_int64)bits;
}

/* A plan can change after reprepare. Keep each distinct returned string alive
 * through finalization without accumulating copies on repeated measurements. */
static inline const char *zsql_plan_string(sqlite3_stmt *s, zx_value value) {
  char *text = zxv_utf8(value);
  if (!text) {
    return NULL;
  }
  for (ZsqlName *p = s->plan_strings; p; p = p->next) {
    if (!strcmp(p->text, text)) {
      free(text);
      return p->text;
    }
  }
  ZsqlName *entry = calloc(1, sizeof(ZsqlName));
  if (!entry) {
    free(text);
    return NULL;
  }
  entry->text = text;
  entry->next = s->plan_strings;
  s->plan_strings = entry;
  return text;
}

static inline int sqlite3_stmt_scanstatus_v2(sqlite3_stmt *s, int idx, int op,
                                             int flags, void *out) {
  if (!s || !out) {
    return SQLITE_MISUSE;
  }
  zx_value args[] = {zxv_number(op), zxv_number(flags)};
  zx_value reply =
      zsql_call(ZSQL_SCANSTATUS, zsql_stmt(s), idx, zxv_array_from(args, 2));
  if (zxv_is_number(reply)) {
    return (int)zxv_as_number(reply);
  }
  zx_value v = zsql_item(reply, 0);
  switch (op) {
  case SQLITE_SCANSTAT_NAME:
  case SQLITE_SCANSTAT_EXPLAIN: {
    const char *text = NULL;
    if (zxv_is_string(v)) {
      text = zsql_plan_string(s, v);
      if (!text) {
        return SQLITE_NOMEM;
      }
    }
    *(const char **)out = text;
    break;
  }
  case SQLITE_SCANSTAT_SELECTID:
  case SQLITE_SCANSTAT_PARENTID:
    *(int *)out = (int)zxv_as_number(v);
    break;
  case SQLITE_SCANSTAT_EST:
    *(double *)out = zxv_as_number(v);
    break;
  default:
    *(sqlite3_int64 *)out = zsql_decode_int64(v);
    break;
  }
  return SQLITE_OK;
}

static inline int sqlite3_stmt_scanstatus(sqlite3_stmt *s, int idx, int op, void *out) {
  return sqlite3_stmt_scanstatus_v2(s, idx, op, 0, out);
}

static inline void sqlite3_stmt_scanstatus_reset(sqlite3_stmt *s) {
  zsql_stmt_status(ZSQL_SCANSTATUS_RESET, s, 0);
}

static inline int sqlite3_stmt_explain(sqlite3_stmt *s, int mode) {
  int rc = zsql_stmt_status(ZSQL_STMT_EXPLAIN, s, mode);
  if (!rc) {
    zsql_clear_columns(s);
  }
  return rc;
}

static inline sqlite3_int64 sqlite3_memory_used(void) {
  return zsql_decode_int64(zsql_call(ZSQL_MEMORY_USED, zxv_null(), 0, zxv_null()));
}

static inline sqlite3_int64 sqlite3_memory_highwater(int reset) {
  return zsql_decode_int64(
      zsql_call(ZSQL_MEMORY_HIGHWATER, zxv_null(), reset, zxv_null()));
}

static inline int sqlite3_release_memory(int bytes) {
  return zsql_status(ZSQL_RELEASE_MEMORY, zxv_null(), bytes);
}

static inline int sqlite3_status(int op, int *current, int *high, int reset) {
  zx_value reply = zsql_call(ZSQL_STATUS, zxv_null(), op, zxv_number(reset));
  if (zxv_is_number(reply)) {
    return (int)zxv_as_number(reply);
  }
  *current = (int)zxv_as_number(zsql_item(reply, 0));
  *high = (int)zxv_as_number(zsql_item(reply, 1));
  return SQLITE_OK;
}

static inline int sqlite3_status64(int op, sqlite3_int64 *current, sqlite3_int64 *high,
                                   int reset) {
  zx_value reply = zsql_call(ZSQL_STATUS64, zxv_null(), op, zxv_number(reset));
  if (zxv_is_number(reply)) {
    return (int)zxv_as_number(reply);
  }
  *current = zsql_decode_int64(zsql_item(reply, 0));
  *high = zsql_decode_int64(zsql_item(reply, 1));
  return SQLITE_OK;
}

static inline sqlite3_value *sqlite3_column_value(sqlite3_stmt *s, int i) {
  if (!s || i < 0) {
    return NULL;
  }
  for (sqlite3_value *v = s->values; v; v = v->next) {
    if (v->column == i) {
      return v;
    }
  }
  sqlite3_value *v = calloc(1, sizeof(sqlite3_value));
  if (!v) {
    return NULL;
  }
  v->handle = zsql_call(ZSQL_COLUMN_VALUE, zsql_stmt(s), i, zxv_null());
  if (zxv_is_number(v->handle)) {
    free(v);
    return NULL;
  }
  v->column = i;
  v->next = s->values;
  s->values = v;
  return v;
}

static inline sqlite3_value *sqlite3_value_dup(const sqlite3_value *source) {
  if (!source) {
    return NULL;
  }
  sqlite3_value *v = calloc(1, sizeof(sqlite3_value));
  if (!v) {
    return NULL;
  }
  v->handle = zsql_call(ZSQL_VALUE_DUP, zsql_value(source), 0, zxv_null());
  if (zxv_is_number(v->handle)) {
    free(v);
    return NULL;
  }
  v->column = -1;
  return v;
}

static inline void sqlite3_value_free(sqlite3_value *v) {
  if (v && v->column == -1) {
    zsql_status(ZSQL_VALUE_FREE, v->handle, 0);
    free(v->buffer);
    free(v);
  }
}

static inline ZsqlCell *zsql_argument(const sqlite3_value *v) {
  return v->row ? zsql_cell(v->row, v->column) : NULL;
}

static inline void zsql_ask_value(sqlite3_value *v) {
  ZsqlCell *cell = zsql_argument(v);
  if (cell && cell->has & ZSQL_HAS_BLOB) {
    free(zsql_copy(ZSQL_VALUE_BLOB, zsql_value_at(v), 0));
  }
  zsql_ask(cell);
}

static inline int sqlite3_value_type(sqlite3_value *v) {
  ZsqlCell *cell = zsql_argument(v);
  return cell && cell->type ? cell->type : zsql_value_status(ZSQL_VALUE_TYPE, v);
}

static inline int sqlite3_value_numeric_type(sqlite3_value *v) {
  ZsqlCell *cell = zsql_argument(v);
  if (cell && cell->type && cell->type != SQLITE_TEXT) {
    return cell->type;
  }
  zsql_ask_value(v);
  v->format = 0;
  return zsql_value_status(ZSQL_VALUE_NUMERIC_TYPE, v);
}

static inline int sqlite3_value_bytes(sqlite3_value *v) {
  ZsqlCell *cell = zsql_argument(v);
  if (cell && cell->has) {
    return (int)cell->size;
  }
  if (cell && cell->type == SQLITE_NULL) {
    return 0;
  }
  zsql_ask(cell);
  v->format = 0;
  return zsql_value_status(ZSQL_VALUE_BYTES, v);
}

static inline int sqlite3_value_bytes16(sqlite3_value *v) {
  zsql_ask_value(v);
  v->format = 0;
  return zsql_value_status(ZSQL_VALUE_BYTES16, v);
}

static inline unsigned int sqlite3_value_subtype(sqlite3_value *v) {
  return zsql_value_status(ZSQL_VALUE_SUBTYPE, v);
}

static inline int sqlite3_value_nochange(sqlite3_value *v) {
  return zsql_value_status(ZSQL_VALUE_NOCHANGE, v);
}

static inline int sqlite3_value_frombind(sqlite3_value *v) {
  return zsql_value_status(ZSQL_VALUE_FROMBIND, v);
}

static inline int sqlite3_value_encoding(sqlite3_value *v) {
  return zsql_value_status(ZSQL_VALUE_ENCODING, v);
}

static inline sqlite3_int64 sqlite3_value_int64(sqlite3_value *v) {
  ZsqlCell *cell = zsql_argument(v);
  if (zsql_cell_is(cell, SQLITE_INTEGER)) {
    return cell->value;
  }
  if (zsql_can_convert_integer(cell)) {
    return zsql_convert_integer(v->row, cell);
  }
  return zsql_int64(ZSQL_INT64_VALUE, zsql_value_at(v), 0);
}

static inline int sqlite3_value_int(sqlite3_value *v) {
  return (int)sqlite3_value_int64(v);
}

static inline double sqlite3_value_double(sqlite3_value *v) {
  ZsqlCell *cell = zsql_argument(v);
  return cell && cell->type == SQLITE_FLOAT   ? zsql_double(cell->value)
         : zsql_cell_is(cell, SQLITE_INTEGER) ? (double)cell->value
                                              : zsql_value_double(v);
}

static inline char *zsql_value_buffer(sqlite3_value *v, int op) {
  if (v->format == op && v->buffer) {
    return v->buffer;
  }
  zsql_ask_value(v);
  free(v->buffer);
  v->format = op;
  v->buffer = zsql_copy(op, zsql_value_at(v), 0);
  return v->buffer;
}

static inline const unsigned char *sqlite3_value_text(sqlite3_value *v) {
  ZsqlCell *cell = zsql_argument(v);
  if (cell && cell->type == SQLITE_NULL) {
    return NULL;
  }
  return (const unsigned char *)(zsql_cell_text_of(v->row, cell, SQLITE_BLOB)
                                     ? zsql_cell_text(v->row, cell)
                                     : zsql_value_buffer(v, ZSQL_VALUE_TEXT));
}

static inline const void *sqlite3_value_blob(sqlite3_value *v) {
  ZsqlCell *cell = zsql_argument(v);
  if (cell && cell->type == SQLITE_NULL) {
    return NULL;
  }
  return zsql_cell_text_of(v->row, cell, 0) ? zsql_cell_blob(v->row, cell)
                                            : zsql_value_buffer(v, ZSQL_VALUE_BLOB);
}

static inline const void *sqlite3_value_text16(sqlite3_value *v) {
  return zsql_value_buffer(v, ZSQL_VALUE_TEXT16);
}

static inline const void *sqlite3_value_text16le(sqlite3_value *v) {
  return zsql_value_buffer(v, ZSQL_VALUE_TEXT16LE);
}

static inline const void *sqlite3_value_text16be(sqlite3_value *v) {
  return zsql_value_buffer(v, ZSQL_VALUE_TEXT16BE);
}

static inline int sqlite3_get_autocommit(sqlite3 *db) {
  return (int)zsql_int64(ZSQL_INT64_AUTOCOMMIT, zsql_db_at(db), 0);
}

static inline int sqlite3_changes(sqlite3 *db) {
  return db->last ? (int)db->last->step.changes
                  : (int)zsql_int64(ZSQL_INT64_CHANGES, zsql_db_at(db), 0);
}

static inline int sqlite3_total_changes(sqlite3 *db) {
  return (int)zsql_int64(ZSQL_INT64_TOTAL, zsql_db_at(db), 0);
}

static inline sqlite3_int64 sqlite3_changes64(sqlite3 *db) {
  return db->last ? db->last->step.changes
                  : zsql_int64(ZSQL_INT64_CHANGES64, zsql_db_at(db), 0);
}

static inline sqlite3_int64 sqlite3_total_changes64(sqlite3 *db) {
  return zsql_int64(ZSQL_INT64_TOTAL64, zsql_db_at(db), 0);
}

static inline sqlite3_int64 sqlite3_last_insert_rowid(sqlite3 *db) {
  return db->last ? db->last->step.rowid
                  : zsql_int64(ZSQL_INT64_ROWID, zsql_db_at(db), 0);
}

static inline int sqlite3_extended_errcode(sqlite3 *db) {
  return !db || db->error ? sqlite3_errcode(db)
                          : zsql_status(ZSQL_EXTENDED_ERRCODE, zsql_db(db), 0);
}

static inline int sqlite3_error_offset(sqlite3 *db) {
  return zsql_status(ZSQL_ERROR_OFFSET, zsql_db(db), 0);
}

static inline int sqlite3_extended_result_codes(sqlite3 *db, int enabled) {
  return zsql_status(ZSQL_EXTENDED_RESULT_CODES, zsql_db(db), enabled);
}

static inline int sqlite3_bind_parameter_count(sqlite3_stmt *s) {
  return s->parameters_known ? s->parameters_known
                             : zsql_stmt_status(ZSQL_BIND_PARAMETER_COUNT, s, 0);
}

static inline int sqlite3_stmt_readonly(sqlite3_stmt *s) {
  return zsql_stmt_status(ZSQL_STMT_READONLY, s, 0);
}

static inline int sqlite3_stmt_busy(sqlite3_stmt *s) {
  return zsql_stmt_status(ZSQL_STMT_BUSY, s, 0);
}

static inline int sqlite3_stmt_isexplain(sqlite3_stmt *s) {
  return zsql_stmt_status(ZSQL_STMT_ISEXPLAIN, s, 0);
}

static inline int sqlite3_data_count(sqlite3_stmt *s) {
  return s->step.row.count ? s->step.row.count
                           : zsql_stmt_status(ZSQL_DATA_COUNT, s, 0);
}

static inline int sqlite3_bind_zeroblob(sqlite3_stmt *s, int i, int n) {
  return (int)zxv_as_number(
      zsql_call(ZSQL_BIND_ZEROBLOB, zsql_stmt(s), i, zxv_number(n)));
}

static inline char *zsql_string(sqlite3_stmt *s, int op, int i) {
  zx_value data = zsql_call(op, zsql_stmt(s), i, zxv_null());
  return zxv_truth(data) ? zxv_utf8(data) : NULL;
}

static inline const char *sqlite3_sql(sqlite3_stmt *s) {
  if (!s->sql) {
    s->sql = zsql_string(s, ZSQL_SQL, 0);
  }
  return s->sql;
}

static inline char *sqlite3_expanded_sql(sqlite3_stmt *s) {
  return zsql_string(s, ZSQL_EXPANDED_SQL, 0);
}

static inline const char *sqlite3_bind_parameter_name(sqlite3_stmt *s, int i) {
  if (!s->parameters) {
    int n = sqlite3_bind_parameter_count(s);
    if (i < 1 || i > n) {
      return NULL;
    }
    if (!zsql_parameter_names(s, n)) {
      return NULL;
    }
  }
  if (i < 1 || i > s->parameter_count) {
    return NULL;
  }
  if (!s->parameters[i - 1]) {
    s->parameters[i - 1] = zsql_string(s, ZSQL_BIND_PARAMETER_NAME, i);
  }
  return s->parameters[i - 1];
}

/* The names of the columns stay the same from row to row, so find them at once. */
static inline char *zsql_column_kept(sqlite3_stmt *s, int i, int offset) {
  int slot = ZSQL_COLUMN_SLOTS * i + offset;
  return i >= 0 && slot < s->count ? s->columns[slot] : NULL;
}

static inline char *zsql_column(sqlite3_stmt *s, int i, int op) {
  if (!s->columns) {
    int n = sqlite3_column_count(s);
    if (n <= 0) {
      return NULL;
    }
    s->columns = calloc(n * ZSQL_COLUMN_SLOTS, sizeof(char *));
    if (!s->columns) {
      return NULL;
    }
    s->count = n * ZSQL_COLUMN_SLOTS;
  }
  if (i < 0 || i >= s->count / ZSQL_COLUMN_SLOTS) {
    return NULL;
  }
  /* Keep row data first so reset can release it without invalidating metadata. */
  int origin = op >= ZSQL_COLUMN_DATABASE_NAME && op <= ZSQL_COLUMN_ORIGIN_NAME16;
  int offset = origin                  ? 7 + (op - ZSQL_COLUMN_DATABASE_NAME)
               : op == ZSQL_DECLTYPE16 ? 6
               : op == ZSQL_NAME16     ? 5
               : op == ZSQL_DECLTYPE   ? 4
               : op == ZSQL_NAME       ? ZSQL_NAME_SLOT
               : op == ZSQL_GET_TEXT16 ? 2
               : op == ZSQL_GET_TEXT   ? 1
                                       : 0;
  int slot = ZSQL_COLUMN_SLOTS * i + offset;
  if (s->columns[slot]) {
    return s->columns[slot];
  }
  if (offset < ZSQL_ROW_SLOTS) {
    s->row_buffers = 1;
    zsql_ask_column(s, i);
    return s->columns[slot] = zsql_copy(op, zsql_stmt_at(s), i);
  }
  zx_value data = zsql_call(op, zsql_stmt(s), i, zxv_null());
  if (!zxv_truth(data)) {
    return NULL;
  }
  if (offset >= ZSQL_ROW_SLOTS) {
    s->metadata = 1;
  }
  if (op == ZSQL_NAME || op == ZSQL_DECLTYPE ||
      (origin && op <= ZSQL_COLUMN_ORIGIN_NAME)) {
    return s->columns[slot] = zxv_utf8(data);
  }
  int n = (int)zxv_length(data);
  char *p = calloc((size_t)n + 2, 1);
  if (!p) {
    return NULL;
  }
  for (int j = 0; j < n; j++) {
    p[j] = (char)zxv_as_number(zsql_item(data, j));
  }
  p[n] = 0;
  s->columns[slot] = p;
  return p;
}

static inline const char *sqlite3_column_database_name(sqlite3_stmt *s, int i) {
  return zsql_column(s, i, ZSQL_COLUMN_DATABASE_NAME);
}

static inline const char *sqlite3_column_table_name(sqlite3_stmt *s, int i) {
  return zsql_column(s, i, ZSQL_COLUMN_TABLE_NAME);
}

static inline const char *sqlite3_column_origin_name(sqlite3_stmt *s, int i) {
  return zsql_column(s, i, ZSQL_COLUMN_ORIGIN_NAME);
}

static inline const void *sqlite3_column_database_name16(sqlite3_stmt *s, int i) {
  return zsql_column(s, i, ZSQL_COLUMN_DATABASE_NAME16);
}

static inline const void *sqlite3_column_table_name16(sqlite3_stmt *s, int i) {
  return zsql_column(s, i, ZSQL_COLUMN_TABLE_NAME16);
}

static inline const void *sqlite3_column_origin_name16(sqlite3_stmt *s, int i) {
  return zsql_column(s, i, ZSQL_COLUMN_ORIGIN_NAME16);
}

static inline int sqlite3_column_bytes16(sqlite3_stmt *s, int i) {
  zsql_ask_column(s, i);
  return zsql_stmt_status(ZSQL_BYTES16, s, i);
}

static inline const void *sqlite3_column_text16(sqlite3_stmt *s, int i) {
  return zsql_column(s, i, ZSQL_GET_TEXT16);
}

static inline const void *sqlite3_column_name16(sqlite3_stmt *s, int i) {
  return zsql_column(s, i, ZSQL_NAME16);
}

static inline const void *sqlite3_column_decltype16(sqlite3_stmt *s, int i) {
  return zsql_column(s, i, ZSQL_DECLTYPE16);
}

static inline const unsigned char *sqlite3_column_text(sqlite3_stmt *s, int i) {
  ZsqlCell *cell = zsql_cell(&s->step.row, i);
  if (cell && cell->type == SQLITE_NULL) {
    return NULL;
  }
  return (const unsigned char *)(zsql_cell_text_of(&s->step.row, cell, SQLITE_BLOB)
                                     ? zsql_cell_text(&s->step.row, cell)
                                     : zsql_column(s, i, ZSQL_GET_TEXT));
}

static inline const void *sqlite3_column_blob(sqlite3_stmt *s, int i) {
  ZsqlCell *cell = zsql_cell(&s->step.row, i);
  if (cell && cell->type == SQLITE_NULL) {
    return NULL;
  }
  return zsql_cell_text_of(&s->step.row, cell, 0) ? zsql_cell_blob(&s->step.row, cell)
                                                  : zsql_column(s, i, ZSQL_GET_BLOB);
}

static inline const char *sqlite3_column_name(sqlite3_stmt *s, int i) {
  const char *kept = zsql_column_kept(s, i, ZSQL_NAME_SLOT);
  return kept ? kept : zsql_column(s, i, ZSQL_NAME);
}

static inline const char *sqlite3_column_decltype(sqlite3_stmt *s, int i) {
  return zsql_column(s, i, ZSQL_DECLTYPE);
}

/* The provider has already converted the row to strings. The common loop
 * needs only the checked number of cells and the current text buffer. */
static inline int zsql_exec_texts(const ZsqlRow *data, int n, char **row) {
  if (data->count != n) {
    return 0;
  }
  const ZsqlCell *cells = (const ZsqlCell *)(uintptr_t)data->cells;
  char *texts = (char *)(uintptr_t)data->texts;
  for (int i = 0; i < n; i++) {
    if (cells[i].has & ZSQL_HAS_TEXT) {
      row[i] = texts + cells[i].text;
    } else if (cells[i].type == SQLITE_NULL) {
      row[i] = NULL;
    } else {
      return i;
    }
  }
  return n;
}

/* The texts of a row and then the names of its columns. ROW is the list of the row
 * before, or null for the first one. */
static inline char **zsql_row_texts(sqlite3_stmt *s, int n, char **row) {
  if (!row) {
    row = calloc(2 * (size_t)n, sizeof(char *));
    if (!row) {
      return NULL;
    }
    for (int i = 0; i < n; i++) {
      row[n + i] = (char *)sqlite3_column_name(s, i);
    }
  }
  for (int i = zsql_exec_texts(&s->step.row, n, row); i < n; i++) {
    row[i] = (char *)sqlite3_column_text(s, i);
  }
  return row;
}

/* The loop only passes ordinary C pointers and counts. Keep the callback in
 * its caller's frame so ZX can compile the loop with a typed call signature. */
typedef int (*ZsqlRowCallback)(void *, int, char **, char **);

static inline int zsql_exec_rows(sqlite3_stmt *s, ZsqlRowCallback *callback,
                                 void *ctx) {
  char **row = NULL;
  int stop = 0;
  s->step.flags = ZSQL_STEP_TEXTS;
  while (sqlite3_step(s) == SQLITE_ROW) {
    int n = sqlite3_data_count(s);
    row = zsql_row_texts(s, n, row);
    if (!row) {
      return SQLITE_NOMEM;
    }
    if ((*callback)(ctx, n, row, row + n)) {
      stop = SQLITE_ABORT;
      break;
    }
  }
  free(row);
  return stop;
}

static inline int sqlite3_exec(sqlite3 *db, const char *sql,
                               int (*callback)(void *, int, char **, char **),
                               void *ctx, char **error) {
  int rc = SQLITE_OK;
  if (error) {
    *error = NULL;
  }
  while (!rc && sql && *sql) {
    sqlite3_stmt *s = NULL;
    const char *tail = NULL;
    int stop = 0;
    rc = sqlite3_prepare_v2(db, sql, -1, &s, &tail);
    if (rc) {
      break;
    }
    sql = tail;
    /* A comment or an empty statement compiles to nothing. */
    if (!s) {
      continue;
    }
    while (*sql == ' ' || (*sql >= '\t' && *sql <= '\r')) {
      sql++;
    }
    if (callback) {
      stop = zsql_exec_rows(s, &callback, ctx);
    } else {
      s->step.flags = ZSQL_STEP_DISCARD;
      while (sqlite3_step(s) == SQLITE_ROW) {
        /* Evaluate every row, including any SQL functions with side effects. */
      }
    }
    rc = sqlite3_finalize(s);
    rc = stop ? stop : rc;
  }
  if (rc && error) {
    const char *msg =
        rc == sqlite3_errcode(db) ? sqlite3_errmsg(db) : sqlite3_errstr(rc);
    *error = malloc(strlen(msg) + 1);
    if (*error) {
      strcpy(*error, msg);
    }
  }
  return rc;
}

/* Match SQLite's default maximum single allocation, including 64-bit calls. */
#define ZSQL_MAX_ALLOC 0x7ffffeff

static inline void *sqlite3_malloc64(sqlite3_uint64 n) {
  return n && n <= ZSQL_MAX_ALLOC ? malloc((size_t)n) : NULL;
}

static inline void *sqlite3_malloc(int n) {
  return n > 0 ? sqlite3_malloc64(n) : NULL;
}

static inline void *sqlite3_realloc64(void *ptr, sqlite3_uint64 n) {
  if (!n) {
    sqlite3_free(ptr);
    return NULL;
  }
  return n <= ZSQL_MAX_ALLOC ? realloc(ptr, (size_t)n) : NULL;
}

static inline void *sqlite3_realloc(void *ptr, int n) {
  return sqlite3_realloc64(ptr, n > 0 ? n : 0);
}

typedef struct {
  char **items;
  int used, capacity, rows, cols, rc;
} ZsqlTable;

static inline char *zsql_table_copy(const char *src) {
  size_t n = strlen(src) + 1;
  char *dest = sqlite3_malloc64(n);
  if (dest) {
    memcpy(dest, src, n);
  }
  return dest;
}

static inline int zsql_table_row(void *context, int n, char **row, char **names) {
  ZsqlTable *t = context;
  if (t->rows && n != t->cols) {
    return t->rc = SQLITE_ERROR;
  }
  int extra = t->rows ? n : 2 * n;
  int limit = ZSQL_MAX_ALLOC / sizeof(char *);
  if (extra > limit - t->used) {
    return t->rc = SQLITE_NOMEM;
  }
  int needed = t->used + extra;
  if (needed > t->capacity) {
    int capacity = needed <= limit / 2 ? 2 * needed : limit;
    char **items = sqlite3_realloc64(t->items, capacity * sizeof(char *));
    if (!items) {
      return t->rc = SQLITE_NOMEM;
    }
    t->items = items;
    t->capacity = capacity;
  }
  t->cols = n;
  for (int header = !t->rows; header >= 0; header--) {
    char **values = header ? names : row;
    for (int j = 0; j < n; j++) {
      char *copy = values[j] ? zsql_table_copy(values[j]) : NULL;
      if (values[j] && !copy) {
        return t->rc = SQLITE_NOMEM;
      }
      t->items[t->used++] = copy;
    }
  }
  t->rows++;
  return 0;
}

static inline void sqlite3_free_table(char **table) {
  if (!table) {
    return;
  }
  char **end = (char **)table[-1];
  for (char **p = table; p != end; p++) {
    sqlite3_free(*p);
  }
  sqlite3_free(table - 1);
}

static inline int sqlite3_get_table(sqlite3 *db, const char *sql, char ***result,
                                    int *rows, int *cols, char **error) {
  /* The hidden first entry records the end, since NULL is a valid field. */
  ZsqlTable t = {0};
  *result = NULL;
  if (rows) {
    *rows = 0;
  }
  if (cols) {
    *cols = 0;
  }
  if (error) {
    *error = NULL;
  }
  t.used = 1;
  t.capacity = 16;
  t.items = sqlite3_malloc(t.capacity * sizeof(char *));
  if (!t.items) {
    return SQLITE_NOMEM;
  }
  int rc = sqlite3_exec(db, sql, zsql_table_row, &t, error);
  t.items[0] = (char *)(t.items + t.used);
  if (rc) {
    sqlite3_free_table(t.items + 1);
    if (t.rc && error) {
      sqlite3_free(*error);
      *error =
          t.rc == SQLITE_ERROR
              ? zsql_table_copy(
                    "sqlite3_get_table() called with two or more incompatible queries")
              : NULL;
    }
    return t.rc ? t.rc : rc;
  }
  *result = t.items + 1;
  if (rows) {
    *rows = t.rows;
  }
  if (cols) {
    *cols = t.cols;
  }
  return SQLITE_OK;
}
#endif
