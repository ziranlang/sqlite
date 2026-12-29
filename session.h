#ifndef ZIRAN_SQLITE_SESSION_H
#define ZIRAN_SQLITE_SESSION_H

/* Sessions, changesets, changegroups and rebasers. Included by ziran_sqlite.h, after
 * engine.h. Buffers from these functions are freed with sqlite3_free. */
#define SQLITE_SESSION_OBJCONFIG_SIZE 1
#define SQLITE_SESSION_OBJCONFIG_ROWID 2
#define SQLITE_SESSION_CONFIG_STRMSIZE 1
#define SQLITE_CHANGESETSTART_INVERT 0x0002
#define SQLITE_CHANGESETAPPLY_NOSAVEPOINT 0x0001
#define SQLITE_CHANGESETAPPLY_INVERT 0x0002
#define SQLITE_CHANGESETAPPLY_IGNORENOOP 0x0004
#define SQLITE_CHANGESETAPPLY_FKNOACTION 0x0008
#define SQLITE_CHANGESET_DATA 1
#define SQLITE_CHANGESET_NOTFOUND 2
#define SQLITE_CHANGESET_CONFLICT 3
#define SQLITE_CHANGESET_CONSTRAINT 4
#define SQLITE_CHANGESET_FOREIGN_KEY 5
#define SQLITE_CHANGESET_OMIT 0
#define SQLITE_CHANGESET_REPLACE 1
#define SQLITE_CHANGESET_ABORT 2

typedef struct sqlite3_session {
  zx_value handle;
} sqlite3_session;

typedef struct sqlite3_changegroup {
  zx_value handle;
} sqlite3_changegroup;

typedef struct sqlite3_rebaser {
  zx_value handle;
} sqlite3_rebaser;

/* Texts and values belong to the current change. */
typedef struct sqlite3_changeset_iter {
  zx_value handle;
  char *table;
  unsigned char *keys;
  sqlite3_value *values;
} sqlite3_changeset_iter;

typedef int (*ZsqlInput)(void *, void *, int *);
typedef int (*ZsqlOutput)(void *, const void *, int);
typedef int (*ZsqlTableFilter)(void *, const char *);
typedef int (*ZsqlConflict)(void *, int, sqlite3_changeset_iter *);

/* The input and output functions of one operation, each with its own pointer. */
typedef struct ZsqlStreams {
  ZsqlCall call;
  void *in, *in_b, *out;
} ZsqlStreams;

static void zsql_stream_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlStreams *s = ZSQL_POINTER(ZsqlStreams *, at[0]);
  int event = (int)at[1], size = (int)at[3];
  void *data = ZSQL_POINTER(void *, at[2]);
  if (event == ZSQL_RELEASE) {
    zsql_release(&s->call);
  } else if (event == ZSQL_STREAM_OUTPUT) {
    at[2] = ((ZsqlOutput)s->call.f[2])(s->out, data, size);
  } else {
    int second = event == ZSQL_STREAM_INPUT_B;
    at[2] = ((ZsqlInput)s->call.f[second])(second ? s->in_b : s->in, data, &size);
    at[3] = size;
  }
}

static inline ZsqlStreams *zsql_streams(ZsqlInput input, void *in, ZsqlOutput output,
                                        void *out) {
  ZsqlStreams *s = calloc(1, sizeof(ZsqlStreams));
  if (s) {
    s->call.run = zxv_callback(zsql_stream_run);
    s->call.f[0] = (void (*)(void))input;
    s->call.f[2] = (void (*)(void))output;
    s->in = in;
    s->out = out;
  }
  return s;
}

/* The new buffer of an operation, or a null pointer for an empty one. */
static inline int zsql_buffer(int64_t *at, int *size, void **out) {
  void *data = ZSQL_POINTER(void *, at[1]);
  if (size) {
    *size = at[0] ? 0 : (int)at[2];
  }
  if (out) {
    *out = data;
  } else {
    free(data);
  }
  return (int)at[0];
}

/* ---- sessions ---- */

static inline int sqlite3session_create(sqlite3 *db, const char *schema,
                                        sqlite3_session **out) {
  sqlite3_session *s = calloc(1, sizeof(sqlite3_session));
  *out = NULL;
  if (!s) {
    return SQLITE_NOMEM;
  }
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&db->handle), ZSQL_ADDRESS(schema),
                            ZSQL_ADDRESS(&s->handle)};
  int rc = (int)zsql_engine(ZSQL_ENGINE_SESSION_CREATE, at);
  if (rc) {
    free(s);
  } else {
    *out = s;
  }
  return rc;
}

static inline void sqlite3session_delete(sqlite3_session *s) {
  if (s) {
    zsql_object_free(&s->handle);
    free(s);
  }
}

static inline int64_t zsql_session(sqlite3_session *s, int question, int64_t a,
                                   int64_t b, int64_t *extra) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&s->handle), question, a, b};
  zsql_engine(ZSQL_ENGINE_SESSION, at);
  if (extra) {
    *extra = at[1];
  }
  return at[0];
}

static inline int sqlite3session_enable(sqlite3_session *s, int enable) {
  return (int)zsql_session(s, ZSQL_SESSION_ENABLE, enable, 0, NULL);
}

static inline int sqlite3session_indirect(sqlite3_session *s, int indirect) {
  return (int)zsql_session(s, ZSQL_SESSION_INDIRECT, indirect, 0, NULL);
}

static inline int sqlite3session_attach(sqlite3_session *s, const char *table) {
  return (int)zsql_session(s, ZSQL_SESSION_ATTACH, ZSQL_ADDRESS(table), 0, NULL);
}

static inline int sqlite3session_diff(sqlite3_session *s, const char *from,
                                      const char *table, char **error) {
  int64_t text = 0;
  int rc = (int)zsql_session(s, ZSQL_SESSION_DIFF, ZSQL_ADDRESS(from),
                             ZSQL_ADDRESS(table), &text);
  if (error) {
    *error = ZSQL_POINTER(char *, text);
  } else {
    free(ZSQL_POINTER(char *, text));
  }
  return rc;
}

static inline int sqlite3session_isempty(sqlite3_session *s) {
  return (int)zsql_session(s, ZSQL_SESSION_ISEMPTY, 0, 0, NULL);
}

static inline sqlite3_int64 sqlite3session_changeset_size(sqlite3_session *s) {
  return zsql_session(s, ZSQL_SESSION_CHANGESET_SIZE, 0, 0, NULL);
}

static inline sqlite3_int64 sqlite3session_memory_used(sqlite3_session *s) {
  return zsql_session(s, ZSQL_SESSION_MEMORY_USED, 0, 0, NULL);
}

static inline int sqlite3session_object_config(sqlite3_session *s, int op,
                                               void *value) {
  int64_t next = 0;
  int rc = (int)zsql_session(s, ZSQL_SESSION_OBJECT_CONFIG, op, *(int *)value, &next);
  *(int *)value = (int)next;
  return rc;
}

static inline int sqlite3session_config(int op, void *value) {
  int64_t at[ZSQL_SLOTS] = {op, *(int *)value};
  int rc = (int)zsql_engine(ZSQL_ENGINE_SESSION_CONFIG, at);
  *(int *)value = (int)at[1];
  return rc;
}

static void zsql_filter_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, at[0]);
  if (at[1] == ZSQL_RELEASE) {
    zsql_release(c);
  } else {
    at[2] = ((ZsqlTableFilter)c->f[0])(c->app, ZSQL_POINTER(char *, at[2]));
  }
}

static inline void sqlite3session_table_filter(sqlite3_session *s,
                                               ZsqlTableFilter filter, void *app) {
  ZsqlCall *c =
      filter ? zsql_registration(zxv_callback(zsql_filter_run), NULL, app, NULL) : NULL;
  if (c) {
    c->f[0] = (void (*)(void))filter;
  }
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&s->handle), ZSQL_ADDRESS(c)};
  zsql_engine(ZSQL_ENGINE_SESSION_FILTER, at);
}

static inline int zsql_session_output(sqlite3_session *s, int patchset, int *size,
                                      void **out, ZsqlOutput output, void *app) {
  ZsqlStreams *streams = output ? zsql_streams(NULL, NULL, output, app) : NULL;
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&s->handle), patchset, ZSQL_ADDRESS(streams)};
  zsql_engine(ZSQL_ENGINE_SESSION_OUTPUT, at);
  free(streams);
  return zsql_buffer(at, size, out);
}

static inline int sqlite3session_changeset(sqlite3_session *s, int *size, void **out) {
  return zsql_session_output(s, 0, size, out, NULL, NULL);
}

static inline int sqlite3session_patchset(sqlite3_session *s, int *size, void **out) {
  return zsql_session_output(s, 1, size, out, NULL, NULL);
}

static inline int sqlite3session_changeset_strm(sqlite3_session *s, ZsqlOutput output,
                                                void *app) {
  return zsql_session_output(s, 0, NULL, NULL, output, app);
}

static inline int sqlite3session_patchset_strm(sqlite3_session *s, ZsqlOutput output,
                                               void *app) {
  return zsql_session_output(s, 1, NULL, NULL, output, app);
}

/* ---- changeset iterators ---- */

static inline void zsql_iter_clear(sqlite3_changeset_iter *i) {
  free(i->table);
  free(i->keys);
  zsql_free_values(i->values);
  i->table = NULL;
  i->keys = NULL;
  i->values = NULL;
}

static inline int zsql_changeset_start(sqlite3_changeset_iter **out, int size,
                                       const void *data, ZsqlInput input, void *app,
                                       int flags, int v2) {
  sqlite3_changeset_iter *i = calloc(1, sizeof(sqlite3_changeset_iter));
  ZsqlStreams *streams = input ? zsql_streams(input, app, NULL, NULL) : NULL;
  *out = NULL;
  if (!i || (input && !streams)) {
    free(i);
    free(streams);
    return SQLITE_NOMEM;
  }
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&i->handle), size,  ZSQL_ADDRESS(data),
                            ZSQL_ADDRESS(streams),    flags, v2};
  int rc = (int)zsql_engine(ZSQL_ENGINE_CHANGESET_START, at);
  if (rc) {
    free(i);
  } else {
    *out = i;
  }
  return rc;
}

static inline int sqlite3changeset_start(sqlite3_changeset_iter **out, int size,
                                         void *data) {
  return zsql_changeset_start(out, size, data, NULL, NULL, 0, 0);
}

static inline int sqlite3changeset_start_v2(sqlite3_changeset_iter **out, int size,
                                            void *data, int flags) {
  return zsql_changeset_start(out, size, data, NULL, NULL, flags, 1);
}

static inline int sqlite3changeset_start_strm(sqlite3_changeset_iter **out,
                                              ZsqlInput input, void *app) {
  return zsql_changeset_start(out, 0, NULL, input, app, 0, 0);
}

static inline int sqlite3changeset_start_v2_strm(sqlite3_changeset_iter **out,
                                                 ZsqlInput input, void *app,
                                                 int flags) {
  return zsql_changeset_start(out, 0, NULL, input, app, flags, 1);
}

static inline int sqlite3changeset_next(sqlite3_changeset_iter *i) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&i->handle)};
  zsql_iter_clear(i);
  return (int)zsql_engine(ZSQL_ENGINE_CHANGESET_NEXT, at);
}

static inline int sqlite3changeset_op(sqlite3_changeset_iter *i, const char **table,
                                      int *columns, int *op, int *indirect) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&i->handle)};
  int rc = (int)zsql_engine(ZSQL_ENGINE_CHANGESET_OP, at);
  char *text = ZSQL_POINTER(char *, at[1]);
  if (rc) {
    return rc;
  }
  if (i->table) {
    free(text);
  } else {
    i->table = text;
  }
  *table = i->table;
  *columns = (int)at[2];
  *op = (int)at[3];
  if (indirect) {
    *indirect = (int)at[4];
  }
  return SQLITE_OK;
}

static inline int sqlite3changeset_pk(sqlite3_changeset_iter *i, unsigned char **keys,
                                      int *columns) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&i->handle)};
  int rc = (int)zsql_engine(ZSQL_ENGINE_CHANGESET_PK, at);
  if (rc) {
    return rc;
  }
  free(i->keys);
  i->keys = ZSQL_POINTER(unsigned char *, at[1]);
  *keys = i->keys;
  if (columns) {
    *columns = (int)at[2];
  }
  return SQLITE_OK;
}

static inline int zsql_changeset_value(sqlite3_changeset_iter *i, int kind, int column,
                                       sqlite3_value **out) {
  sqlite3_value *v = calloc(1, sizeof(sqlite3_value));
  *out = NULL;
  if (!v) {
    return SQLITE_NOMEM;
  }
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&i->handle), kind, column,
                            ZSQL_ADDRESS(&v->handle)};
  int rc = (int)zsql_engine(ZSQL_ENGINE_CHANGESET_VALUE, at);
  if (rc || !at[1]) {
    free(v);
  } else {
    v->next = i->values;
    i->values = v;
    *out = v;
  }
  return rc;
}

static inline int sqlite3changeset_old(sqlite3_changeset_iter *i, int column,
                                       sqlite3_value **out) {
  return zsql_changeset_value(i, ZSQL_CHANGESET_OLD, column, out);
}

static inline int sqlite3changeset_new(sqlite3_changeset_iter *i, int column,
                                       sqlite3_value **out) {
  return zsql_changeset_value(i, ZSQL_CHANGESET_NEW, column, out);
}

static inline int sqlite3changeset_conflict(sqlite3_changeset_iter *i, int column,
                                            sqlite3_value **out) {
  return zsql_changeset_value(i, ZSQL_CHANGESET_CONFLICT, column, out);
}

static inline int sqlite3changeset_fk_conflicts(sqlite3_changeset_iter *i, int *out) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&i->handle), ZSQL_CHANGESET_FK};
  int rc = (int)zsql_engine(ZSQL_ENGINE_CHANGESET_VALUE, at);
  if (!rc) {
    *out = (int)at[1];
  }
  return rc;
}

static inline int sqlite3changeset_finalize(sqlite3_changeset_iter *i) {
  if (!i) {
    return SQLITE_OK;
  }
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&i->handle)};
  int rc = (int)zsql_engine(ZSQL_ENGINE_CHANGESET_FINALIZE, at);
  zsql_iter_clear(i);
  free(i);
  return rc;
}

/* ---- changesets ---- */

static inline int sqlite3changeset_invert(int size, const void *data, int *out_size,
                                          void **out) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_CHANGESET_INVERT, size, ZSQL_ADDRESS(data)};
  zsql_engine(ZSQL_ENGINE_CHANGESET_TRANSFORM, at);
  return zsql_buffer(at, out_size, out);
}

static inline int sqlite3changeset_concat(int a_size, void *a, int b_size, void *b,
                                          int *out_size, void **out) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_CHANGESET_CONCAT, a_size, ZSQL_ADDRESS(a), b_size,
                            ZSQL_ADDRESS(b)};
  zsql_engine(ZSQL_ENGINE_CHANGESET_TRANSFORM, at);
  return zsql_buffer(at, out_size, out);
}

static inline int sqlite3changeset_invert_strm(ZsqlInput input, void *in,
                                               ZsqlOutput output, void *out) {
  ZsqlStreams *streams = zsql_streams(input, in, output, out);
  if (!streams) {
    return SQLITE_NOMEM;
  }
  int64_t at[ZSQL_SLOTS] = {ZSQL_CHANGESET_INVERT, 0, 0, 0, 0, ZSQL_ADDRESS(streams)};
  zsql_engine(ZSQL_ENGINE_CHANGESET_TRANSFORM, at);
  free(streams);
  return (int)at[0];
}

static inline int sqlite3changeset_concat_strm(ZsqlInput input_a, void *in_a,
                                               ZsqlInput input_b, void *in_b,
                                               ZsqlOutput output, void *out) {
  ZsqlStreams *streams = zsql_streams(input_a, in_a, output, out);
  if (!streams) {
    return SQLITE_NOMEM;
  }
  streams->call.f[1] = (void (*)(void))input_b;
  streams->in_b = in_b;
  int64_t at[ZSQL_SLOTS] = {ZSQL_CHANGESET_CONCAT, 0, 0, 0, 0, ZSQL_ADDRESS(streams)};
  zsql_engine(ZSQL_ENGINE_CHANGESET_TRANSFORM, at);
  free(streams);
  return (int)at[0];
}

static void zsql_apply_run(double address) {
  int64_t *at = ZSQL_POINTER(int64_t *, address);
  ZsqlCall *c = ZSQL_POINTER(ZsqlCall *, at[0]);
  if (at[1] == ZSQL_CHANGESET_FILTER) {
    at[2] = ((ZsqlTableFilter)c->f[0])(c->app, ZSQL_POINTER(char *, at[2]));
  } else if (at[1] == ZSQL_CHANGESET_RESOLVE) {
    sqlite3_changeset_iter i = {0};
    i.handle = *ZSQL_POINTER(zx_value *, at[3]);
    at[2] = ((ZsqlConflict)c->f[1])(c->app, (int)at[2], &i);
    zsql_iter_clear(&i);
  }
}

static inline int zsql_changeset_apply(sqlite3 *db, int size, void *data,
                                       ZsqlInput input, void *in,
                                       ZsqlTableFilter filter, ZsqlConflict conflict,
                                       void *app, void **rebase, int *rebase_size,
                                       int flags, int v2) {
  ZsqlStreams *streams = input ? zsql_streams(input, in, NULL, NULL) : NULL;
  ZsqlCall *c = zsql_registration(zxv_callback(zsql_apply_run), db, app, NULL);
  if (!c || (input && !streams)) {
    free(c);
    free(streams);
    return SQLITE_NOMEM;
  }
  c->f[0] = (void (*)(void))filter;
  c->f[1] = (void (*)(void))conflict;
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&db->handle),
                            size,
                            ZSQL_ADDRESS(data),
                            ZSQL_ADDRESS(streams),
                            ZSQL_ADDRESS(c),
                            filter != NULL,
                            rebase != NULL,
                            flags,
                            v2};
  zsql_engine(ZSQL_ENGINE_CHANGESET_APPLY, at);
  free(c);
  free(streams);
  return zsql_buffer(at, rebase_size, rebase);
}

static inline int sqlite3changeset_apply(sqlite3 *db, int size, void *data,
                                         ZsqlTableFilter filter, ZsqlConflict conflict,
                                         void *app) {
  return zsql_changeset_apply(db, size, data, NULL, NULL, filter, conflict, app, NULL,
                              NULL, 0, 0);
}

static inline int sqlite3changeset_apply_v2(sqlite3 *db, int size, void *data,
                                            ZsqlTableFilter filter,
                                            ZsqlConflict conflict, void *app,
                                            void **rebase, int *rebase_size,
                                            int flags) {
  return zsql_changeset_apply(db, size, data, NULL, NULL, filter, conflict, app, rebase,
                              rebase_size, flags, 1);
}

static inline int sqlite3changeset_apply_strm(sqlite3 *db, ZsqlInput input, void *in,
                                              ZsqlTableFilter filter,
                                              ZsqlConflict conflict, void *app) {
  return zsql_changeset_apply(db, 0, NULL, input, in, filter, conflict, app, NULL, NULL,
                              0, 0);
}

static inline int sqlite3changeset_apply_v2_strm(sqlite3 *db, ZsqlInput input, void *in,
                                                 ZsqlTableFilter filter,
                                                 ZsqlConflict conflict, void *app,
                                                 void **rebase, int *rebase_size,
                                                 int flags) {
  return zsql_changeset_apply(db, 0, NULL, input, in, filter, conflict, app, rebase,
                              rebase_size, flags, 1);
}

/* ---- changegroups ---- */

static inline int sqlite3changegroup_new(sqlite3_changegroup **out) {
  sqlite3_changegroup *g = calloc(1, sizeof(sqlite3_changegroup));
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(g ? &g->handle : NULL)};
  int rc = g ? (int)zsql_engine(ZSQL_ENGINE_CHANGEGROUP_NEW, at) : SQLITE_NOMEM;
  if (rc) {
    free(g);
    g = NULL;
  }
  *out = g;
  return rc;
}

static inline void sqlite3changegroup_delete(sqlite3_changegroup *g) {
  if (g) {
    zsql_object_free(&g->handle);
    free(g);
  }
}

static inline int sqlite3changegroup_schema(sqlite3_changegroup *g, sqlite3 *db,
                                            const char *schema) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&g->handle), ZSQL_ADDRESS(&db->handle),
                            ZSQL_ADDRESS(schema)};
  return (int)zsql_engine(ZSQL_ENGINE_CHANGEGROUP_SCHEMA, at);
}

static inline int sqlite3changegroup_add(sqlite3_changegroup *g, int size, void *data) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&g->handle), size, ZSQL_ADDRESS(data)};
  return (int)zsql_engine(ZSQL_ENGINE_CHANGEGROUP_ADD, at);
}

static inline int sqlite3changegroup_add_strm(sqlite3_changegroup *g, ZsqlInput input,
                                              void *in) {
  ZsqlStreams *streams = zsql_streams(input, in, NULL, NULL);
  if (!streams) {
    return SQLITE_NOMEM;
  }
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&g->handle), 0, 0, ZSQL_ADDRESS(streams)};
  int rc = (int)zsql_engine(ZSQL_ENGINE_CHANGEGROUP_ADD, at);
  free(streams);
  return rc;
}

static inline int sqlite3changegroup_add_change(sqlite3_changegroup *g,
                                                sqlite3_changeset_iter *i) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&g->handle), 0, 0, 0,
                            ZSQL_ADDRESS(&i->handle)};
  return (int)zsql_engine(ZSQL_ENGINE_CHANGEGROUP_ADD, at);
}

static inline int sqlite3changegroup_output(sqlite3_changegroup *g, int *size,
                                            void **out) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&g->handle)};
  zsql_engine(ZSQL_ENGINE_CHANGEGROUP_OUTPUT, at);
  return zsql_buffer(at, size, out);
}

static inline int sqlite3changegroup_output_strm(sqlite3_changegroup *g,
                                                 ZsqlOutput output, void *out) {
  ZsqlStreams *streams = zsql_streams(NULL, NULL, output, out);
  if (!streams) {
    return SQLITE_NOMEM;
  }
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&g->handle), ZSQL_ADDRESS(streams)};
  zsql_engine(ZSQL_ENGINE_CHANGEGROUP_OUTPUT, at);
  free(streams);
  return (int)at[0];
}

/* ---- rebasers ---- */

static inline int sqlite3rebaser_create(sqlite3_rebaser **out) {
  sqlite3_rebaser *r = calloc(1, sizeof(sqlite3_rebaser));
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(r ? &r->handle : NULL)};
  int rc = r ? (int)zsql_engine(ZSQL_ENGINE_REBASER_CREATE, at) : SQLITE_NOMEM;
  if (rc) {
    free(r);
    r = NULL;
  }
  *out = r;
  return rc;
}

static inline void sqlite3rebaser_delete(sqlite3_rebaser *r) {
  if (r) {
    zsql_object_free(&r->handle);
    free(r);
  }
}

static inline int sqlite3rebaser_configure(sqlite3_rebaser *r, int size,
                                           const void *rebase) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&r->handle), size, ZSQL_ADDRESS(rebase)};
  return (int)zsql_engine(ZSQL_ENGINE_REBASER_CONFIGURE, at);
}

static inline int sqlite3rebaser_rebase(sqlite3_rebaser *r, int size, const void *data,
                                        int *out_size, void **out) {
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&r->handle), size, ZSQL_ADDRESS(data)};
  zsql_engine(ZSQL_ENGINE_REBASER_REBASE, at);
  return zsql_buffer(at, out_size, out);
}

static inline int sqlite3rebaser_rebase_strm(sqlite3_rebaser *r, ZsqlInput input,
                                             void *in, ZsqlOutput output, void *out) {
  ZsqlStreams *streams = zsql_streams(input, in, output, out);
  if (!streams) {
    return SQLITE_NOMEM;
  }
  int64_t at[ZSQL_SLOTS] = {ZSQL_ADDRESS(&r->handle), 0, 0, ZSQL_ADDRESS(streams)};
  zsql_engine(ZSQL_ENGINE_REBASER_REBASE, at);
  free(streams);
  return (int)at[0];
}
#endif
