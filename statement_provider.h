#include "statement_ops.h"

/* Separate capabilities prevent dispatching C operations on asynchronous
 * database objects or passing a connection in place of a statement. */
static const ZxClass c_connection = {"SQLiteConnection", database_finalize, NULL};

typedef struct {
  sqlite3_stmt *stmt;
} Statement;

static void statement_release(void *data) {
  Statement *s = data;
  sqlite3_finalize(s->stmt);
  free(s);
}

static const ZxClass c_statement = {"SQLiteStatement", statement_release, NULL};

/* SQL must not open files outside the checked host open operation. */
static int statement_authorize(void *ctx, int action, const char *a, const char *b,
                               const char *schema, const char *trigger) {
  (void)ctx;
  (void)schema;
  (void)trigger;
  if (action == SQLITE_ATTACH || (action == SQLITE_PRAGMA && b &&
                                  (!sqlite3_stricmp(a, "temp_store_directory") ||
                                   !sqlite3_stricmp(a, "data_store_directory") ||
                                   !sqlite3_stricmp(a, "temp_store")))) {
    return SQLITE_DENY;
  }
  return SQLITE_OK;
}

static ZxValue connection_open(ZxRuntime *r, int flags, char *path, size_t n) {
  SqliteDatabase *db = calloc(1, sizeof *db);
  if (!db) {
    return zx_number(SQLITE_NOMEM);
  }
  int rc = SQLITE_CANTOPEN;
  if (n == 8 && !memcmp(path, ":memory:", 8) &&
      (flags == (SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE) ||
       flags == SQLITE_OPEN_READWRITE || flags == SQLITE_OPEN_READONLY)) {
    rc = sqlite3_open_v2(":memory:", &db->connection, flags, NULL);
  } else if (flags == SQLITE_OPEN_READONLY && !memchr(path, 0, n)) {
    char *base = strrchr(path, '/');
    if (base && valid_name(base + 1, strlen(base + 1))) {
      db->name = malloc(strlen(base + 1) + 1);
      if (!db->name) {
        free(db);
        return zx_number(SQLITE_NOMEM);
      }
      strcpy(db->name, base + 1);
      /* Keep the root slash for files directly under / or C:/. */
      if (base == path || (base - path == 2 && path[1] == ':')) {
        base[1] = 0;
      } else {
        *base = 0;
      }
      if (valid_root(path, strlen(path))) {
        sqlite_host_open_at(db, path, db->name, 1, 0, 0);
        if (db->state == SQLITE_DATABASE_READY) {
          rc = SQLITE_OK;
        }
      }
    }
  }
  if (!rc) {
    rc = sqlite3_exec(db->connection, "PRAGMA temp_store=MEMORY", NULL, NULL, NULL);
  }
  if (!rc) {
    rc = sqlite3_set_authorizer(db->connection, statement_authorize, NULL);
  }
  if (rc) {
    database_finalize(db);
    return zx_number(rc);
  }
  db->state = SQLITE_DATABASE_READY;
  return zx_userdata(r, &c_connection, db, zx_void());
}

static int statement_integer(ZxValue v) {
  return v.type == ZX_NUMBER && v.number >= INT_MIN && v.number <= INT_MAX &&
         (int)v.number == v.number;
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

static ZxValue statement_call(ZxRuntime *r, ZxValue self, const ZxValue *args,
                              size_t count) {
  (void)self;
  if (count != 4 || !statement_integer(args[0]) || !statement_integer(args[2])) {
    return zx_number(SQLITE_MISUSE);
  }
  int op = (int)args[0].number, i = (int)args[2].number;
  ZxValue value = args[3];
  if (op == ZSQL_SLEEP) {
    return zx_number(sqlite3_sleep(i));
  }
  if (op == ZSQL_ERRSTR) {
    return zx_utf8(r, sqlite3_errstr(i));
  }
  SqliteDatabase *db = zx_userdata_data(args[1], &c_connection);
  Statement *holder = zx_userdata_data(args[1], &c_statement);
  sqlite3 *conn = db ? db->connection : NULL;
  sqlite3_stmt *s = holder ? holder->stmt : NULL;
  int connection_op =
      op <= ZSQL_PREPARE || (op >= ZSQL_GET_AUTOCOMMIT && op <= ZSQL_CLOSE_V2);
  if (op != ZSQL_OPEN && (connection_op ? !conn : !s)) {
    return zx_number(SQLITE_MISUSE);
  }
  if (op == ZSQL_PREPARE &&
      (i & ~(SQLITE_PREPARE_PERSISTENT | SQLITE_PREPARE_NORMALIZE |
             SQLITE_PREPARE_NO_VTAB))) {
    return zx_number(SQLITE_MISUSE);
  }
  if (op == ZSQL_OPEN || op == ZSQL_PREPARE || op == ZSQL_INDEX || op == ZSQL_TEXT ||
      op == ZSQL_BLOB || op == ZSQL_INT64) {
    const char *data = value.type == ZX_STRING ? zx_byte_view(r, value) : NULL;
    if (!data) {
      return zx_number(SQLITE_MISUSE);
    }
    size_t n = value.heap->length;
    if (n > INT_MAX) {
      return zx_number(SQLITE_TOOBIG);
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
      uint64_t bits = 0;
      for (int j = 7; j >= 0; j--) {
        bits = (bits << 8) | ((const unsigned char *)data)[j];
      }
      return zx_number(sqlite3_bind_int64(s, i, (sqlite3_int64)bits));
    }
    char *text = malloc(n + 1);
    if (!text) {
      return zx_number(SQLITE_NOMEM);
    }
    memcpy(text, data, n);
    text[n] = 0;
    ZxValue result;
    if (op == ZSQL_OPEN) {
      result = connection_open(r, i, text, n);
    } else if (op == ZSQL_INDEX) {
      result = zx_number(sqlite3_bind_parameter_index(s, text));
    } else {
      const char *tail = text;
      sqlite3_stmt *stmt = NULL;
      int rc = sqlite3_prepare_v3(conn, text, (int)n, (unsigned)i, &stmt, &tail);
      ZxValue handle = zx_void();
      if (stmt) {
        Statement *item = malloc(sizeof *item);
        if (!item) {
          sqlite3_finalize(stmt);
          rc = SQLITE_NOMEM;
        } else {
          item->stmt = stmt;
          handle = zx_userdata(r, &c_statement, item, args[1]);
        }
      }
      ZxValue parts[] = {zx_number(rc), handle, zx_number(tail ? tail - text : 0)};
      result = zx_array(r, parts, 3);
    }
    free(text);
    return result;
  }
  switch (op) {
  case ZSQL_CLOSE:
  case ZSQL_CLOSE_V2: {
    int rc = op == ZSQL_CLOSE ? sqlite3_close(conn) : sqlite3_close_v2(conn);
    if (!rc) {
      db->connection = NULL;
      db->state = SQLITE_DATABASE_CLOSED;
    }
    return zx_number(rc);
  }
  case ZSQL_ERROR:
    return zx_number(sqlite3_errcode(conn));
  case ZSQL_MESSAGE:
    return zx_utf8(r, sqlite3_errmsg(conn));
  case ZSQL_TIMEOUT:
    return zx_number(sqlite3_busy_timeout(conn, i));
  case ZSQL_LIMIT:
    return zx_number(
        statement_integer(value) ? sqlite3_limit(conn, i, (int)value.number) : -1);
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
  case ZSQL_FINALIZE:
    holder->stmt = NULL;
    return zx_number(sqlite3_finalize(s));
  case ZSQL_RESET:
    return zx_number(sqlite3_reset(s));
  case ZSQL_STEP:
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
  case ZSQL_NAME: {
    const char *name = sqlite3_column_name(s, i);
    return name ? zx_utf8(r, name) : zx_void();
  }
  case ZSQL_TYPE:
    return zx_number(sqlite3_column_type(s, i));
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
