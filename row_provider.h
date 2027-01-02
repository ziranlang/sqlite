/* Statements that take their parameters and bring a whole row in one call. */
#include "../sql/rows.h"

/* Bind the parameters that the app has set since the last call. */
static int step_bind(int64_t address, ZsqlStep *step, sqlite3_stmt *s) {
  int count = step->bound.count, rc = SQLITE_OK;
  step->bound.count = 0;
  step->bound.used = 0;
  for (int i = 0; i < count && !rc; i++) {
    /* Ending an earlier pointer value can run the app and move its memory. */
    if (i) {
      step = engine_bytes(address, sizeof *step);
    }
    const ZsqlCell *cell = engine_bytes(
        step->bound.cells + (int64_t)i * (int64_t)sizeof *cell, sizeof *cell);
    switch (cell ? cell->type : 0) {
    case SQLITE_INTEGER:
      rc = sqlite3_bind_int64(s, i + 1, cell->value);
      break;
    case SQLITE_FLOAT:
      rc = sqlite3_bind_double(s, i + 1, engine_double(cell->value));
      break;
    case SQLITE_NULL:
      rc = sqlite3_bind_null(s, i + 1);
      break;
    case SQLITE_TEXT:
      rc = sqlite3_bind_text(s, i + 1, row_data(&step->bound, cell), (int)cell->size,
                             SQLITE_TRANSIENT);
      break;
    case SQLITE_BLOB:
      rc = sqlite3_bind_blob(s, i + 1, row_data(&step->bound, cell), (int)cell->size,
                             SQLITE_TRANSIENT);
      break;
    }
  }
  return rc;
}

/* Whether the texts of a value are UTF-8 already. Reading another text converts it. */
static int value_utf8(sqlite3_value *v) {
#if SQLITE_VERSION_NUMBER >= 3040000
  return sqlite3_value_encoding(v) == SQLITE_UTF8;
#else
  (void)v;
  return 0;
#endif
}

/* Put V into cell I of a row, as the functions for columns and values answer. TEXTS
 * asks for the text of every value. Returns the cells, which can move. */
static ZsqlCell *row_value(int64_t address, ZsqlCell *cells, int i, sqlite3_value *v,
                           int texts) {
  ZsqlCell *cell = cells + i;
  int wanted = cell->want;
  cell->type = (unsigned char)sqlite3_value_type(v);
  cell->has = 0;
  cell->value = 0;
  if (texts && cell->type != SQLITE_NULL) {
    /* sqlite3_exec only exposes strings. Convert once, including UTF-16 and blobs. */
    const void *text = sqlite3_value_text(v);
    return row_append(address, cells, i, text, (size_t)sqlite3_value_bytes(v));
  }
  switch (cell->type) {
  case SQLITE_NULL:
    return cells;
  case SQLITE_INTEGER:
    cell->value = sqlite3_value_int64(v);
    break;
  case SQLITE_FLOAT:
    cell->value = engine_bits(sqlite3_value_double(v));
    break;
  case SQLITE_BLOB: {
    int size = sqlite3_value_bytes(v);
    cell->size = (uint32_t)size;
    cell->has = ZSQL_HAS_SIZE;
    return size && (wanted || size <= ROW_SMALL)
               ? row_append(address, cells, i, sqlite3_value_blob(v), (size_t)size)
               : cells;
  }
  default:
    if (!value_utf8(v)) {
      return cells;
    }
    cell->size = (uint32_t)sqlite3_value_bytes(v);
    cell->has = ZSQL_HAS_SIZE;
    return wanted || cell->size <= ROW_SMALL
               ? row_append(address, cells, i, sqlite3_value_text(v), cell->size)
               : cells;
  }
  if (!wanted) {
    return cells;
  }
  const void *text = sqlite3_value_text(v);
  return row_append(address, cells, i, text, (size_t)sqlite3_value_bytes(v));
}

static void step_row(int64_t address, sqlite3_stmt *s, int texts) {
  int64_t row = address + (int64_t)offsetof(ZsqlStep, row);
  int count = sqlite3_data_count(s);
  ZsqlCell *cells = row_open(row, count);
  /* Under the mutex of the connection its column values are protected ones. */
  sqlite3_mutex *mutex = sqlite3_db_mutex(sqlite3_db_handle(s));
  sqlite3_mutex_enter(mutex);
  for (int i = 0; cells && i < count; i++) {
    cells = row_value(row, cells, i, sqlite3_column_value(s, i), texts);
  }
  sqlite3_mutex_leave(mutex);
}

/* Does what FLAGS of the ZsqlStep at ADDRESS say. */
static int step_run(int64_t address, Statement *h) {
  ZsqlStep *step = engine_bytes(address, sizeof *step);
  int flags = step->flags, rc = SQLITE_OK;
  sqlite3_stmt *s = h->stmt;
  step->flags = flags & (ZSQL_STEP_TEXTS | ZSQL_STEP_DISCARD);
  step->row.count = 0;
  h->owner->notice = NULL;
  if (flags & ZSQL_STEP_END) {
    return statement_finalize(h);
  }
  if (h->owner->destination) {
    return SQLITE_BUSY;
  }
  if (flags & (ZSQL_STEP_RESET | ZSQL_STEP_RUN)) {
    statement_clear_values(h);
  }
  if (flags & ZSQL_STEP_RESET) {
    rc = sqlite3_reset(s);
  }
  step = engine_bytes(address, sizeof *step);
  int bound = step->bound.count ? step_bind(address, step, s) : SQLITE_OK;
  if (bound || !(flags & ZSQL_STEP_RUN)) {
    return bound ? bound : rc;
  }
  /* sqlite3_exec without a row callback still evaluates every expression.
   * Return to the app after any reentry so its next step can settle binds,
   * reset borrowed values and refresh the connection's change counters. */
  do {
    rc = sqlite3_step(s);
  } while (rc == SQLITE_ROW && (flags & ZSQL_STEP_DISCARD) && !engine_frame->called);
  step = engine_bytes(address, sizeof *step);
  step->prepared = sqlite3_stmt_status(s, SQLITE_STMTSTATUS_REPREPARE, 0);
  sqlite3 *db = sqlite3_db_handle(s);
#if SQLITE_VERSION_NUMBER >= 3037000
  step->changes = sqlite3_changes64(db);
#else
  step->changes = sqlite3_changes(db);
#endif
  step->rowid = sqlite3_last_insert_rowid(db);
  if (rc == SQLITE_ROW && !(flags & ZSQL_STEP_DISCARD)) {
    step_row(address, s, flags & ZSQL_STEP_TEXTS);
  }
  return rc;
}

static ZxValue rows_native(ZxRuntime *r, ZxValue self, const ZxValue *args,
                           size_t count) {
  (void)self;
  EngineFrame f;
  engine_enter(r, &f);
  int64_t address = count == 1 && args[0].type == ZX_NUMBER && args[0].number > 0 &&
                            args[0].number <= UINT32_MAX
                        ? (int64_t)args[0].number
                        : 0;
  ZsqlStep *step = engine_bytes(address, sizeof *step);
  if (!step) {
    engine_throw("SQLite: unknown statement");
  }
  Statement *h = engine_statement(step->handle);
  int rc = h ? step_run(address, h) : SQLITE_MISUSE;
  step = engine_bytes(address, sizeof *step);
  step->status = rc;
  engine_leave(&f);
  return zx_void();
}

/* at: connection, text, bytes, operation, flags, where the handle goes. Returns the
 * status, the bytes that the statement took, or -1, and its number of parameters. */
static void op_prepare(int64_t *at) {
  StatementConnection *c = engine_connection(at[0]);
  int op = (int)at[3], flags = (int)at[4];
  int wide = op == ZSQL_PREPARE16 || op == ZSQL_PREPARE16_LEGACY;
  if (!c || (flags & ~(SQLITE_PREPARE_PERSISTENT | SQLITE_PREPARE_NORMALIZE |
                       SQLITE_PREPARE_NO_VTAB))) {
    at[0] = SQLITE_MISUSE;
    at[1] = -1;
    return;
  }
  /* SQLite copies a text of bytes before it can run the app, which can move it. */
  const char *text =
      wide ? engine_data(at[1], (uint64_t)at[2]) : engine_bytes(at[1], (uint64_t)at[2]);
  ZxValue handle;
  ZxRuntime *r = engine_frame->runtime;
  int rc = statement_prepare(r, c, engine_value_at(at[0]), op, text, (int)at[2], flags,
                             &handle, &at[1], &at[2]);
  if (handle.type == ZX_USERDATA) {
    engine_handle((uint32_t)at[5], handle);
  }
  at[0] = rc;
}

/* at: kind, connection, statement or value, column. Returns a whole number. */
static void op_int64(int64_t *at) {
  int kind = (int)at[0];
  if (kind == ZSQL_INT64_COLUMN) {
    Statement *s = engine_statement(at[1]);
    at[0] = s ? sqlite3_column_int64(s->stmt, (int)at[2]) : 0;
    return;
  }
  if (kind == ZSQL_INT64_VALUE) {
    sqlite3_value *v = engine_value(at[1]);
    at[0] = v ? sqlite3_value_int64(v) : 0;
    return;
  }
  sqlite3 *db = engine_database(at[1]);
  at[0] = !db                             ? 0
          : kind == ZSQL_INT64_ROWID      ? sqlite3_last_insert_rowid(db)
          : kind == ZSQL_INT64_CHANGES    ? sqlite3_changes(db)
          : kind == ZSQL_INT64_TOTAL      ? sqlite3_total_changes(db)
          : kind == ZSQL_INT64_AUTOCOMMIT ? sqlite3_get_autocommit(db)
#if SQLITE_VERSION_NUMBER >= 3037000
          : kind == ZSQL_INT64_CHANGES64 ? sqlite3_changes64(db)
          : kind == ZSQL_INT64_TOTAL64   ? sqlite3_total_changes64(db)
#endif
                                       : 0;
}

/* at: operation, statement or value, column. Returns a copy of a text or blob in the
 * app's memory and its size. */
static void op_copy(int64_t *at) {
  int op = (int)at[0], i = (int)at[2];
  const void *data = NULL;
  int size = 0;
  if (op == ZSQL_GET_TEXT || op == ZSQL_GET_BLOB || op == ZSQL_GET_TEXT16) {
    Statement *h = engine_statement(at[1]);
    sqlite3_stmt *s = h ? h->stmt : NULL;
    data = !s                      ? NULL
           : op == ZSQL_GET_TEXT   ? (const void *)sqlite3_column_text(s, i)
           : op == ZSQL_GET_TEXT16 ? sqlite3_column_text16(s, i)
                                   : sqlite3_column_blob(s, i);
    size = !data                   ? 0
           : op == ZSQL_GET_TEXT16 ? sqlite3_column_bytes16(s, i)
                                   : sqlite3_column_bytes(s, i);
  } else {
    sqlite3_value *v = engine_value(at[1]);
    data = !v                          ? NULL
           : op == ZSQL_VALUE_TEXT     ? (const void *)sqlite3_value_text(v)
           : op == ZSQL_VALUE_TEXT16   ? sqlite3_value_text16(v)
           : op == ZSQL_VALUE_TEXT16LE ? sqlite3_value_text16le(v)
           : op == ZSQL_VALUE_TEXT16BE ? sqlite3_value_text16be(v)
           : op == ZSQL_VALUE_BLOB     ? sqlite3_value_blob(v)
                                       : NULL;
    size = !data                                            ? 0
           : op == ZSQL_VALUE_TEXT || op == ZSQL_VALUE_BLOB ? sqlite3_value_bytes(v)
                                                            : sqlite3_value_bytes16(v);
  }
  at[0] = engine_copy(data, (size_t)size);
  at[1] = size;
}
