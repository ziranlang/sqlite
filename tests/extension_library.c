/* Native extensions for extension.c. extension.py builds this file into libraries. */
#include <sqlite3ext.h>
#include <stdlib.h>
#include <string.h>
SQLITE_EXTENSION_INIT1

#ifdef _WIN32
#define EXPORT __declspec(dllexport)
#else
#define EXPORT
#endif

/* ---- functions ---- */

static void twice(sqlite3_context *context, int count, sqlite3_value **values) {
  (void)count;
  switch (sqlite3_value_type(values[0])) {
  case SQLITE_INTEGER:
    sqlite3_result_int64(context, 2 * sqlite3_value_int64(values[0]));
    break;
  case SQLITE_FLOAT:
    sqlite3_result_double(context, 2 * sqlite3_value_double(values[0]));
    break;
  case SQLITE_TEXT:
  case SQLITE_BLOB: {
    int size = sqlite3_value_bytes(values[0]);
    char *both = sqlite3_malloc(2 * size + 1);
    if (!both) {
      sqlite3_result_error_nomem(context);
      return;
    }
    memcpy(both, sqlite3_value_blob(values[0]), (size_t)size);
    memcpy(both + size, sqlite3_value_blob(values[0]), (size_t)size);
    if (sqlite3_value_type(values[0]) == SQLITE_TEXT) {
      sqlite3_result_text(context, both, 2 * size, sqlite3_free);
    } else {
      sqlite3_result_blob(context, both, 2 * size, sqlite3_free);
    }
    break;
  }
  default:
    sqlite3_result_error(context, "nothing to double", -1);
  }
}

/* Run SQL from native code, which can reach functions of the program again. */
static void evaluate(sqlite3_context *context, int count, sqlite3_value **values) {
  (void)count;
  sqlite3 *db = sqlite3_context_db_handle(context);
  sqlite3_stmt *statement = NULL;
  const char *sql = (const char *)sqlite3_value_text(values[0]);
  int rc = sqlite3_prepare_v2(db, sql, -1, &statement, NULL);
  if (!rc && sqlite3_step(statement) == SQLITE_ROW) {
    sqlite3_result_value(context, sqlite3_column_value(statement, 0));
  }
  if (sqlite3_finalize(statement) || rc) {
    sqlite3_result_error(context, sqlite3_errmsg(db), -1);
  }
}

typedef struct {
  sqlite3_int64 product;
  int used;
} Product;

static void product_step(sqlite3_context *context, int count, sqlite3_value **values) {
  (void)count;
  Product *p = sqlite3_aggregate_context(context, sizeof *p);
  if (p) {
    p->product = (p->used ? p->product : 1) * sqlite3_value_int64(values[0]);
    p->used = 1;
  }
}

static void product_final(sqlite3_context *context) {
  Product *p = sqlite3_aggregate_context(context, 0);
  if (p) {
    sqlite3_result_int64(context, p->product);
  }
}

static int backwards(void *data, int na, const void *a, int nb, const void *b) {
  (void)data;
  const unsigned char *x = a, *y = b;
  for (int i = 1; i <= na && i <= nb; i++) {
    if (x[na - i] != y[nb - i]) {
      return x[na - i] - y[nb - i];
    }
  }
  return na - nb;
}

/* ---- the table countdown(start) ---- */

typedef struct {
  sqlite3_vtab_cursor base;
  sqlite3_int64 value;
} Cursor;

static int table_connect(sqlite3 *db, void *data, int count, const char *const *names,
                         sqlite3_vtab **table, char **error) {
  (void)data;
  (void)count;
  (void)names;
  (void)error;
  int rc = sqlite3_declare_vtab(db, "CREATE TABLE x(value, start HIDDEN)");
  *table = rc ? NULL : sqlite3_malloc(sizeof **table);
  if (*table) {
    memset(*table, 0, sizeof **table);
  }
  return rc ? rc : *table ? SQLITE_OK : SQLITE_NOMEM;
}

static int table_disconnect(sqlite3_vtab *table) {
  sqlite3_free(table);
  return SQLITE_OK;
}

static int table_best(sqlite3_vtab *table, sqlite3_index_info *info) {
  for (int i = 0; i < info->nConstraint; i++) {
    if (info->aConstraint[i].iColumn == 1 &&
        info->aConstraint[i].op == SQLITE_INDEX_CONSTRAINT_EQ) {
      if (!info->aConstraint[i].usable) {
        return SQLITE_CONSTRAINT;
      }
      info->aConstraintUsage[i].argvIndex = 1;
      info->aConstraintUsage[i].omit = 1;
      info->estimatedCost = 10;
      return SQLITE_OK;
    }
  }
  table->zErrMsg = sqlite3_mprintf("countdown needs a start");
  return SQLITE_ERROR;
}

static int table_open(sqlite3_vtab *table, sqlite3_vtab_cursor **cursor) {
  (void)table;
  Cursor *c = sqlite3_malloc(sizeof *c);
  if (!c) {
    return SQLITE_NOMEM;
  }
  memset(c, 0, sizeof *c);
  *cursor = &c->base;
  return SQLITE_OK;
}

static int table_close(sqlite3_vtab_cursor *cursor) {
  sqlite3_free(cursor);
  return SQLITE_OK;
}

static int table_filter(sqlite3_vtab_cursor *cursor, int index, const char *name,
                        int count, sqlite3_value **values) {
  (void)index;
  (void)name;
  ((Cursor *)cursor)->value = count ? sqlite3_value_int64(values[0]) : 0;
  return SQLITE_OK;
}

static int table_next(sqlite3_vtab_cursor *cursor) {
  ((Cursor *)cursor)->value--;
  return SQLITE_OK;
}

static int table_eof(sqlite3_vtab_cursor *cursor) {
  return ((Cursor *)cursor)->value <= 0;
}

static int table_column(sqlite3_vtab_cursor *cursor, sqlite3_context *context,
                        int column) {
  if (!column) {
    sqlite3_result_int64(context, ((Cursor *)cursor)->value);
  }
  return SQLITE_OK;
}

static int table_rowid(sqlite3_vtab_cursor *cursor, sqlite3_int64 *row) {
  *row = ((Cursor *)cursor)->value;
  return SQLITE_OK;
}

static const sqlite3_module countdown = {
    .iVersion = 1,
    .xConnect = table_connect,
    .xBestIndex = table_best,
    .xDisconnect = table_disconnect,
    .xOpen = table_open,
    .xClose = table_close,
    .xFilter = table_filter,
    .xNext = table_next,
    .xEof = table_eof,
    .xColumn = table_column,
    .xRowid = table_rowid,
};

/* ---- the file system "counted" ---- */

static sqlite3_vfs counted;
static int opened;

static int counted_open(sqlite3_vfs *vfs, const char *name, sqlite3_file *file,
                        int flags, int *result) {
  sqlite3_vfs *base = vfs->pAppData;
  opened++;
  return base->xOpen(base, name, file, flags, result);
}

static void files_opened(sqlite3_context *context, int count, sqlite3_value **values) {
  (void)count;
  (void)values;
  sqlite3_result_int(context, opened);
}

/* ---- entry points ---- */

static int functions(sqlite3 *db) {
  int rc =
      sqlite3_create_function(db, "twice", 1, SQLITE_UTF8, NULL, twice, NULL, NULL);
  if (!rc) {
    rc = sqlite3_create_function(db, "evaluate", 1, SQLITE_UTF8, NULL, evaluate, NULL,
                                 NULL);
  }
  if (!rc) {
    rc = sqlite3_create_function(db, "product", 1, SQLITE_UTF8, NULL, NULL,
                                 product_step, product_final);
  }
  if (!rc) {
    rc = sqlite3_create_collation(db, "backwards", SQLITE_UTF8, NULL, backwards);
  }
  return rc;
}

EXPORT int sqlite3_extension_init(sqlite3 *db, char **error,
                                  const sqlite3_api_routines *api) {
  SQLITE_EXTENSION_INIT2(api);
  (void)error;
  return functions(db);
}

EXPORT int countdown_init(sqlite3 *db, char **error, const sqlite3_api_routines *api) {
  SQLITE_EXTENSION_INIT2(api);
  (void)error;
  return sqlite3_create_module(db, "countdown", &countdown, NULL);
}

EXPORT int files_init(sqlite3 *db, char **error, const sqlite3_api_routines *api) {
  SQLITE_EXTENSION_INIT2(api);
  (void)error;
  sqlite3_vfs *base = sqlite3_vfs_find(NULL);
  counted = *base;
  counted.zName = "counted";
  counted.pNext = NULL;
  counted.pAppData = base;
  counted.xOpen = counted_open;
  int rc = sqlite3_vfs_register(&counted, 0);
  if (!rc) {
    rc = sqlite3_create_function(db, "files_opened", 0, SQLITE_UTF8, NULL, files_opened,
                                 NULL, NULL);
  }
  /* The file system must outlive this connection. */
  return rc ? rc : SQLITE_OK_LOAD_PERMANENTLY;
}

EXPORT int message_init(sqlite3 *db, char **error, const sqlite3_api_routines *api) {
  SQLITE_EXTENSION_INIT2(api);
  (void)db;
  *error = sqlite3_mprintf("needs version %d", 9);
  return SQLITE_ERROR;
}

EXPORT int silent_init(sqlite3 *db, char **error, const sqlite3_api_routines *api) {
  SQLITE_EXTENSION_INIT2(api);
  (void)db;
  (void)error;
  return SQLITE_BUSY;
}
