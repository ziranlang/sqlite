/* Sessions, changesets, changegroups and rebasers. */
#if defined(SQLITE_ENABLE_SESSION)
#define SESSION_NEED() ENGINE_NEED(sqlite3session_create, "SQLITE_ENABLE_SESSION")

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

static int stream_read(void *streams, int event, void *data, int *size) {
  if (!engine_frame) {
    return SQLITE_ERROR;
  }
  int room = *size;
  int64_t at[] = {engine_alloc((size_t)room), room};
  uint32_t copy = (uint32_t)at[0];
  int rc = SQLITE_NOMEM;
  *size = 0;
  if (copy) {
    rc = call_run(streams, event, at, 2) ? (int)at[0] : SQLITE_ERROR;
    if (!rc && at[1] >= 0 && at[1] <= room) {
      *size = (int)at[1];
      memcpy(data, engine_bytes(copy, (uint64_t)at[1]), (size_t)at[1]);
    }
    engine_release(copy);
  }
  return rc;
}

static int stream_input(void *streams, void *data, int *size) {
  return stream_read(streams, ZSQL_STREAM_INPUT, data, size);
}

static int stream_input_b(void *streams, void *data, int *size) {
  return stream_read(streams, ZSQL_STREAM_INPUT_B, data, size);
}

static int stream_output(void *streams, const void *data, int size) {
  if (!engine_frame) {
    return SQLITE_ERROR;
  }
  int64_t at[] = {engine_copy(data, (size_t)size), size};
  uint32_t copy = (uint32_t)at[0];
  int rc = call_run(streams, ZSQL_STREAM_OUTPUT, at, 2) ? (int)at[0] : SQLITE_ERROR;
  engine_release(copy);
  return rc;
}

/* A registration used only during one operation. The program owns it. */
static EngineCall *call_for_now(EngineCall *call, StatementConnection *owner,
                                int64_t guest) {
  engine_bytes(guest, 4);
  *call = (EngineCall){.guest = (uint32_t)guest, .owner = owner};
  return guest ? call : NULL;
}

/* Streams outside a connection run in the image that makes the call. */
static StatementConnection *stream_owner(void) {
  static _Thread_local StatementConnection owner;
  owner.runtime = engine_frame->runtime;
  return &owner;
}

/* ---- sessions ---- */

static void session_release(EngineObject *o) {
  sqlite3session_delete(o->pointer);
  engine_call_free(o->extra);
}

/* at: connection, schema, handle */
static void op_session_create(int64_t *at) {
  SESSION_NEED();
  StatementConnection *c = engine_connection(at[0]);
  const char *schema = engine_text(at[1]);
  sqlite3_session *session = NULL;
  int rc = c && schema ? sqlite3session_create(c->db.connection, schema, &session)
                       : SQLITE_MISUSE;
  if (!rc && !engine_object_new(at[2], session, c, session_release)) {
    sqlite3session_delete(session);
    rc = SQLITE_NOMEM;
  }
  at[0] = rc;
}

/* at: session, question, two integers or texts */
static void op_session(int64_t *at) {
  EngineObject *o = engine_object(at[0], session_release);
  if (!o) {
    at[0] = SQLITE_MISUSE;
    return;
  }
  sqlite3_session *session = o->pointer;
  switch (at[1]) {
  case ZSQL_SESSION_ENABLE:
    at[0] = sqlite3session_enable(session, (int)at[2]);
    break;
  case ZSQL_SESSION_INDIRECT:
    at[0] = sqlite3session_indirect(session, (int)at[2]);
    break;
  case ZSQL_SESSION_ATTACH:
    at[0] = sqlite3session_attach(session, engine_text(at[2]));
    break;
  case ZSQL_SESSION_DIFF: {
    char *error = NULL;
    const char *from = engine_text(at[2]), *table = engine_text(at[3]);
    at[0] = from && table ? sqlite3session_diff(session, from, table, &error)
                          : SQLITE_MISUSE;
    at[1] = engine_copy_text(error);
    sqlite3_free(error);
    break;
  }
  case ZSQL_SESSION_ISEMPTY:
    at[0] = sqlite3session_isempty(session);
    break;
  case ZSQL_SESSION_CHANGESET_SIZE:
    at[0] = sqlite3session_changeset_size(session);
    break;
  case ZSQL_SESSION_MEMORY_USED:
    at[0] = sqlite3session_memory_used(session);
    break;
  default: {
    int op = (int)at[2], value = (int)at[3];
    at[0] = sqlite3session_object_config(session, op, &value);
    at[1] = value;
  }
  }
}

static int session_filter(void *call, const char *table) {
  if (!engine_frame) {
    return 0;
  }
  int64_t at[] = {engine_copy_text(table)};
  uint32_t text = (uint32_t)at[0];
  int ok = call_run(call, ZSQL_CHANGESET_FILTER, at, 1);
  engine_release(text);
  return ok ? (int)at[0] : 0;
}

/* at: session, registration or null */
static void op_session_filter(int64_t *at) {
  EngineObject *o = engine_object(at[0], session_release);
  if (o) {
    EngineCall *known = o->extra;
    o->extra = at[1] ? engine_call_new(o->owner, at[1]) : NULL;
    sqlite3session_table_filter(o->pointer, o->extra ? session_filter : NULL, o->extra);
    engine_call_free(known);
  }
}

/* at: session, whether a patchset, streams */
static void op_session_output(int64_t *at) {
  EngineObject *o = engine_object(at[0], session_release);
  EngineCall call, *streams = call_for_now(&call, stream_owner(), at[2]);
  int patchset = at[1] != 0, size = 0;
  void *data = NULL;
  int rc = SQLITE_MISUSE;
  if (o && streams) {
    rc = (patchset ? sqlite3session_patchset_strm
                   : sqlite3session_changeset_strm)(o->pointer, stream_output, streams);
  } else if (o) {
    rc = (patchset ? sqlite3session_patchset : sqlite3session_changeset)(o->pointer,
                                                                         &size, &data);
  }
  at[0] = engine_give(rc, data, size, &at[1]);
  at[2] = size;
}

static void op_session_config(int64_t *at) {
  SESSION_NEED();
  int value = (int)at[1];
  at[0] = sqlite3session_config((int)at[0], &value);
  at[1] = value;
}

/* ---- changeset iterators ---- */

typedef struct {
  EngineCall *streams;
  void *data; /* SQLite reads the changeset from here. */
} EngineIterator;

static void iterator_free(EngineIterator *i) {
  engine_call_free(i->streams);
  free(i->data);
  free(i);
}

static void iterator_release(EngineObject *o) {
  sqlite3changeset_finalize(o->pointer);
  iterator_free(o->extra);
}

/* SQLite owns the iterator of a conflict. */
static void iterator_forget(EngineObject *o) {
  (void)o;
}

static EngineObject *engine_iterator(int64_t address) {
  EngineObject *o = engine_object(address, iterator_release);
  return o ? o : engine_object(address, iterator_forget);
}

/* at: handle, size, changeset, streams, flags, whether v2 */
static void op_changeset_start(int64_t *at) {
  SESSION_NEED();
  int size = (int)at[1], flags = (int)at[4], plain = !at[5];
  if (size < 0 || (size && !at[2])) {
    at[0] = SQLITE_MISUSE;
    return;
  }
  const void *view = engine_bytes(at[2], (uint64_t)size);
  EngineIterator *i = calloc(1, sizeof *i);
  sqlite3_changeset_iter *iterator = NULL;
  int rc = SQLITE_NOMEM;
  if (i && at[3]) {
    i->streams = engine_call_new(stream_owner(), at[3]);
    if (i->streams) {
      rc = plain ? sqlite3changeset_start_strm(&iterator, stream_input, i->streams)
                 : sqlite3changeset_start_v2_strm(&iterator, stream_input, i->streams,
                                                  flags);
    }
  } else if (i) {
    i->data = malloc((size_t)size + 1);
    if (i->data) {
      if (size) {
        memcpy(i->data, view, (size_t)size);
      }
      rc = plain ? sqlite3changeset_start(&iterator, size, i->data)
                 : sqlite3changeset_start_v2(&iterator, size, i->data, flags);
    }
  }
  EngineObject *o =
      rc ? NULL : engine_object_new(at[0], iterator, NULL, iterator_release);
  if (o) {
    o->extra = i;
  } else if (i) {
    sqlite3changeset_finalize(iterator);
    iterator_free(i);
    rc = rc ? rc : SQLITE_NOMEM;
  }
  at[0] = rc;
}

static void op_changeset_next(int64_t *at) {
  EngineObject *o = engine_object(at[0], iterator_release);
  if (o) {
    engine_reclaim(&o->values);
  }
  at[0] = o ? sqlite3changeset_next(o->pointer) : SQLITE_MISUSE;
}

/* Returns the status, table name, columns, operation and whether indirect. */
static void op_changeset_op(int64_t *at) {
  EngineObject *o = engine_iterator(at[0]);
  const char *table = NULL;
  int columns = 0, op = 0, indirect = 0;
  at[0] = o ? sqlite3changeset_op(o->pointer, &table, &columns, &op, &indirect)
            : SQLITE_MISUSE;
  at[1] = at[0] ? 0 : engine_copy_text(table);
  at[2] = columns;
  at[3] = op;
  at[4] = indirect;
}

static void op_changeset_pk(int64_t *at) {
  EngineObject *o = engine_iterator(at[0]);
  unsigned char *keys = NULL;
  int columns = 0;
  at[0] = o ? sqlite3changeset_pk(o->pointer, &keys, &columns) : SQLITE_MISUSE;
  at[1] = at[0] ? 0 : engine_copy(keys, (size_t)columns);
  at[2] = columns;
}

/* at: iterator, which value, column, handle. Returns the status and whether there is
 * a value, or the number of foreign key conflicts. */
static void op_changeset_value(int64_t *at) {
  EngineObject *o = engine_iterator(at[0]);
  int kind = (int)at[1], column = (int)at[2], rc = SQLITE_MISUSE, count = 0;
  sqlite3_value *value = NULL;
  if (o && kind == ZSQL_CHANGESET_FK) {
    rc = sqlite3changeset_fk_conflicts(o->pointer, &count);
  } else if (o) {
    rc = (kind == ZSQL_CHANGESET_OLD ? sqlite3changeset_old
          : kind == ZSQL_CHANGESET_NEW
              ? sqlite3changeset_new
              : sqlite3changeset_conflict)(o->pointer, column, &value);
    if (!rc && value) {
      rc = engine_lend(value, &o->values, at[3]);
      count = !rc;
    }
  }
  at[0] = rc;
  at[1] = count;
}

static void op_changeset_finalize(int64_t *at) {
  EngineObject *o = engine_object(at[0], iterator_release);
  at[0] = SQLITE_MISUSE;
  if (o) {
    engine_reclaim(&o->values);
    at[0] = sqlite3changeset_finalize(o->pointer);
    iterator_free(o->extra);
    o->pointer = NULL;
  }
}

/* ---- changesets ---- */

static int changeset_input(int64_t size, int64_t address, void **data) {
  *data = size > 0 ? engine_data(address, (uint64_t)size) : NULL;
  return size < 0 || size > INT_MAX || (size && !*data) ? SQLITE_MISUSE : SQLITE_OK;
}

/* at: operation, two sizes and changesets, streams */
static void op_changeset_transform(int64_t *at) {
  SESSION_NEED();
  EngineCall call, *streams = call_for_now(&call, stream_owner(), at[5]);
  void *a = NULL, *b = NULL, *data = NULL;
  int join = at[0] == ZSQL_CHANGESET_CONCAT, size = 0;
  int rc = changeset_input(at[1], at[2], &a);
  rc = rc ? rc : changeset_input(at[3], at[4], &b);
  if (!rc && streams) {
    rc = join ? sqlite3changeset_concat_strm(stream_input, streams, stream_input_b,
                                             streams, stream_output, streams)
              : sqlite3changeset_invert_strm(stream_input, streams, stream_output,
                                             streams);
  } else if (!rc) {
    rc = join ? sqlite3changeset_concat((int)at[1], a, (int)at[3], b, &size, &data)
              : sqlite3changeset_invert((int)at[1], a, &size, &data);
  }
  at[0] = engine_give(rc, data, size, &at[1]);
  at[2] = size;
}

static int changeset_conflict(void *call, int kind, sqlite3_changeset_iter *iterator) {
  uint32_t cell = engine_frame ? engine_alloc(16) : 0;
  if (!cell) {
    return SQLITE_CHANGESET_ABORT;
  }
  EngineObject *o = engine_object_new(cell, iterator, NULL, iterator_forget);
  int64_t at[] = {kind, cell};
  int ok = o && call_run(call, ZSQL_CHANGESET_RESOLVE, at, 2);
  if (o) {
    engine_reclaim(&o->values);
    o->pointer = NULL;
  }
  engine_release(cell);
  return ok ? (int)at[0] : SQLITE_CHANGESET_ABORT;
}

/* at: connection, size, changeset, streams, callbacks, whether it has a filter,
 * whether to return a rebase buffer, flags, whether v2 */
static void op_changeset_apply(int64_t *at) {
  SESSION_NEED();
  StatementConnection *c = engine_connection(at[0]);
  int size = (int)at[1], flags = (int)at[7], plain = !at[8], rebased = 0;
  void *data = NULL, *rebase = NULL;
  int rc = c ? changeset_input(at[1], at[2], &data) : SQLITE_MISUSE;
  if (rc) {
    at[0] = rc;
    at[1] = 0;
    return;
  }
  EngineCall input, answers;
  EngineCall *streams = call_for_now(&input, c, at[3]);
  EngineCall *calls = call_for_now(&answers, c, at[4]);
  int (*filter)(void *, const char *) = at[5] ? session_filter : NULL;
  void **out = at[6] ? &rebase : NULL;
  sqlite3 *db = c->db.connection;
  if (plain) {
    rc = streams ? sqlite3changeset_apply_strm(db, stream_input, streams, filter,
                                               changeset_conflict, calls)
                 : sqlite3changeset_apply(db, size, data, filter, changeset_conflict,
                                          calls);
  } else {
    rc = streams ? sqlite3changeset_apply_v2_strm(db, stream_input, streams, filter,
                                                  changeset_conflict, calls, out,
                                                  &rebased, flags)
                 : sqlite3changeset_apply_v2(db, size, data, filter, changeset_conflict,
                                             calls, out, &rebased, flags);
  }
  at[0] = engine_give(rc, rebase, rebased, &at[1]);
  at[2] = rebased;
}

/* ---- changegroups and rebasers ---- */

static void changegroup_release(EngineObject *o) {
  sqlite3changegroup_delete(o->pointer);
}

static void op_changegroup_new(int64_t *at) {
  SESSION_NEED();
  sqlite3_changegroup *group = NULL;
  int rc = sqlite3changegroup_new(&group);
  if (!rc && !engine_object_new(at[0], group, NULL, changegroup_release)) {
    sqlite3changegroup_delete(group);
    rc = SQLITE_NOMEM;
  }
  at[0] = rc;
}

/* The group reads the schema of this connection until it is deleted. */
static void op_changegroup_schema(int64_t *at) {
#if SQLITE_VERSION_NUMBER >= 3050000
  EngineObject *o = engine_object(at[0], changegroup_release);
  StatementConnection *c = engine_connection(at[1]);
  const char *schema = engine_text(at[2]);
  at[0] = o && c && schema
              ? sqlite3changegroup_schema(o->pointer, c->db.connection, schema)
              : SQLITE_MISUSE;
  if (!at[0]) {
    object_own(o, c);
  }
#else
  (void)at;
  engine_missing("sqlite3changegroup_schema");
#endif
}

/* at: group, size, changeset, streams, iterator */
static void op_changegroup_add(int64_t *at) {
  EngineObject *o = engine_object(at[0], changegroup_release);
  EngineObject *i = at[4] ? engine_iterator(at[4]) : NULL;
  EngineCall call, *streams = call_for_now(&call, stream_owner(), at[3]);
  void *data = NULL;
  int rc = o ? changeset_input(at[1], at[2], &data) : SQLITE_MISUSE;
  if (!rc && at[4]) {
#if SQLITE_VERSION_NUMBER >= 3050000
    rc = i ? sqlite3changegroup_add_change(o->pointer, i->pointer) : SQLITE_MISUSE;
#else
    (void)i;
    engine_missing("sqlite3changegroup_add_change");
#endif
  } else if (!rc) {
    rc = streams ? sqlite3changegroup_add_strm(o->pointer, stream_input, streams)
                 : sqlite3changegroup_add(o->pointer, (int)at[1], data);
  }
  at[0] = rc;
}

/* at: group, streams */
static void op_changegroup_output(int64_t *at) {
  EngineObject *o = engine_object(at[0], changegroup_release);
  EngineCall call, *streams = call_for_now(&call, stream_owner(), at[1]);
  void *data = NULL;
  int size = 0;
  int rc = !o ? SQLITE_MISUSE
           : streams
               ? sqlite3changegroup_output_strm(o->pointer, stream_output, streams)
               : sqlite3changegroup_output(o->pointer, &size, &data);
  at[0] = engine_give(rc, data, size, &at[1]);
  at[2] = size;
}

static void rebaser_release(EngineObject *o) {
  sqlite3rebaser_delete(o->pointer);
}

static void op_rebaser_create(int64_t *at) {
  SESSION_NEED();
  sqlite3_rebaser *rebaser = NULL;
  int rc = sqlite3rebaser_create(&rebaser);
  if (!rc && !engine_object_new(at[0], rebaser, NULL, rebaser_release)) {
    sqlite3rebaser_delete(rebaser);
    rc = SQLITE_NOMEM;
  }
  at[0] = rc;
}

/* at: rebaser, size, rebase buffer */
static void op_rebaser_configure(int64_t *at) {
  EngineObject *o = engine_object(at[0], rebaser_release);
  void *data = NULL;
  int rc = o ? changeset_input(at[1], at[2], &data) : SQLITE_MISUSE;
  at[0] = rc ? rc : sqlite3rebaser_configure(o->pointer, (int)at[1], data);
}

/* at: rebaser, size, changeset, streams */
static void op_rebaser_rebase(int64_t *at) {
  EngineObject *o = engine_object(at[0], rebaser_release);
  EngineCall call, *streams = call_for_now(&call, stream_owner(), at[3]);
  void *data = NULL, *out = NULL;
  int size = 0;
  int rc = o ? changeset_input(at[1], at[2], &data) : SQLITE_MISUSE;
  if (!rc) {
    rc = streams ? sqlite3rebaser_rebase_strm(o->pointer, stream_input, streams,
                                              stream_output, streams)
                 : sqlite3rebaser_rebase(o->pointer, (int)at[1], data, &size, &out);
  }
  at[0] = engine_give(rc, out, size, &at[1]);
  at[2] = size;
}
#else
#define SESSION_MISSING(name)                                                          \
  static void op_##name(int64_t *at) {                                                 \
    (void)at;                                                                          \
    engine_missing("SQLITE_ENABLE_SESSION");                                           \
  }
SESSION_MISSING(session_create)
SESSION_MISSING(session)
SESSION_MISSING(session_filter)
SESSION_MISSING(session_output)
SESSION_MISSING(session_config)
SESSION_MISSING(changeset_start)
SESSION_MISSING(changeset_next)
SESSION_MISSING(changeset_op)
SESSION_MISSING(changeset_pk)
SESSION_MISSING(changeset_value)
SESSION_MISSING(changeset_finalize)
SESSION_MISSING(changeset_transform)
SESSION_MISSING(changeset_apply)
SESSION_MISSING(changegroup_new)
SESSION_MISSING(changegroup_schema)
SESSION_MISSING(changegroup_add)
SESSION_MISSING(changegroup_output)
SESSION_MISSING(rebaser_create)
SESSION_MISSING(rebaser_configure)
SESSION_MISSING(rebaser_rebase)
#undef SESSION_MISSING
#endif
