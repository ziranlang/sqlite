/* Virtual tables and R*Tree queries written in C. The same program runs with the native
 * library and on ZX, and both must print the same. */
#include <assert.h>
#include <sqlite3.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void run(sqlite3 *db, const char *sql) {
  char *error = NULL;
  int rc = sqlite3_exec(db, sql, NULL, NULL, &error);
  if (rc) {
    printf("%s: %d %s\n", sql, rc, error ? error : "");
  }
  sqlite3_free(error);
}

static void show(sqlite3 *db, const char *sql) {
  sqlite3_stmt *s = NULL;
  int rc = sqlite3_prepare_v2(db, sql, -1, &s, NULL);
  printf("%s:", sql);
  while (!rc && (rc = sqlite3_step(s)) == SQLITE_ROW) {
    rc = 0;
    for (int i = 0; i < sqlite3_column_count(s); i++) {
      const unsigned char *text = sqlite3_column_text(s, i);
      printf("%c%s", i ? ',' : ' ', text ? (const char *)text : "null");
    }
  }
  if (rc != SQLITE_DONE) {
    printf(" %d %s", rc, sqlite3_errmsg(db));
  }
  printf("\n");
  sqlite3_finalize(s);
}

/* ---- a table of numbers kept by the program ---- */

enum { ROWS = 32 };

typedef struct {
  sqlite3_vtab base;
  sqlite3 *db;
  int used[ROWS];
  sqlite3_int64 number[ROWS];
  char name[ROWS][16];
  char title[32];
} Numbers;

typedef struct {
  sqlite3_vtab_cursor base;
  int row;
  sqlite3_int64 from, to;
  sqlite3_int64 wanted[8];
  int lists;
} Cursor;

static char events[512];

static void event(const char *text) {
  snprintf(events + strlen(events), sizeof events - strlen(events), " %s", text);
}

static void show_events(const char *title) {
  printf("%s:%s\n", title, events);
  events[0] = 0;
}

static int start(sqlite3 *db, void *app, int count, const char *const *arguments,
                 sqlite3_vtab **out, char **error) {
  assert(!strcmp(app, "numbers"));
  if (count > 3 && !strcmp(arguments[3], "broken")) {
    *error = sqlite3_mprintf("%s cannot start", arguments[2]);
    return SQLITE_ERROR;
  }
  Numbers *n = sqlite3_malloc(sizeof(Numbers));
  assert(n);
  memset(n, 0, sizeof *n);
  n->db = db;
  snprintf(n->title, sizeof n->title, "%s", count > 3 ? arguments[3] : "plain");
  int rc = sqlite3_declare_vtab(db, "CREATE TABLE x(number INTEGER, name TEXT, extra)");
  rc = rc ? rc : sqlite3_vtab_config(db, SQLITE_VTAB_CONSTRAINT_SUPPORT, 1);
  rc = rc ? rc : sqlite3_vtab_config(db, SQLITE_VTAB_INNOCUOUS);
  *out = &n->base;
  return rc;
}

static int create(sqlite3 *db, void *app, int count, const char *const *arguments,
                  sqlite3_vtab **out, char **error) {
  event("create");
  return start(db, app, count, arguments, out, error);
}

static int connect(sqlite3 *db, void *app, int count, const char *const *arguments,
                   sqlite3_vtab **out, char **error) {
  event("connect");
  return start(db, app, count, arguments, out, error);
}

static int disconnect(sqlite3_vtab *table) {
  event("disconnect");
  sqlite3_free(table);
  return SQLITE_OK;
}

static int destroy(sqlite3_vtab *table) {
  event("destroy");
  sqlite3_free(table);
  return SQLITE_OK;
}

static int best_index(sqlite3_vtab *table, sqlite3_index_info *info) {
  (void)table;
  int next = 1, plan = 0;
  for (int i = 0; i < info->nConstraint; i++) {
    const struct sqlite3_index_constraint *c = &info->aConstraint[i];
    if (!c->usable || c->iColumn != 0) {
      continue;
    }
    if (c->op == SQLITE_INDEX_CONSTRAINT_EQ) {
      int list = sqlite3_vtab_in(info, i, -1);
      sqlite3_value *right = NULL;
      int rc = sqlite3_vtab_rhs_value(info, i, &right);
      printf("[eq %s list %d value %d %d]", sqlite3_vtab_collation(info, i), list, rc,
             right ? sqlite3_value_int(right) : -1);
      if (list) {
        assert(sqlite3_vtab_in(info, i, 1));
      }
      plan = list ? 2 : 1;
      info->aConstraintUsage[i].argvIndex = next++;
      info->aConstraintUsage[i].omit = 1;
      info->idxFlags = list ? 0 : SQLITE_INDEX_SCAN_UNIQUE;
      break;
    }
  }
  for (int i = 0; !plan && i < info->nConstraint; i++) {
    const struct sqlite3_index_constraint *c = &info->aConstraint[i];
    if (c->usable && c->iColumn == 0 && c->op == SQLITE_INDEX_CONSTRAINT_GE) {
      plan = 3;
      info->aConstraintUsage[i].argvIndex = next++;
    }
  }
  if (info->nOrderBy == 1 && !info->aOrderBy[0].iColumn && !info->aOrderBy[0].desc) {
    info->orderByConsumed = 0;
  }
  printf("[distinct %d order %d columns %d]", sqlite3_vtab_distinct(info),
         info->nOrderBy, (int)info->colUsed);
  info->idxNum = plan;
  info->idxStr = sqlite3_mprintf("plan-%d", plan);
  info->needToFreeIdxStr = 1;
  info->estimatedCost = plan ? 5 : 1000;
  info->estimatedRows = plan ? 1 : ROWS;
  return SQLITE_OK;
}

static int open_cursor(sqlite3_vtab *table, sqlite3_vtab_cursor **out) {
  (void)table;
  Cursor *c = sqlite3_malloc(sizeof(Cursor));
  assert(c);
  memset(c, 0, sizeof *c);
  *out = &c->base;
  return SQLITE_OK;
}

static int close_cursor(sqlite3_vtab_cursor *cursor) {
  sqlite3_free(cursor);
  return SQLITE_OK;
}

static void settle(Cursor *c) {
  const Numbers *n = (const Numbers *)c->base.pVtab;
  for (; c->row < ROWS; c->row++) {
    sqlite3_int64 v = n->number[c->row];
    int found = !c->lists && v >= c->from && v <= c->to;
    for (int i = 0; i < c->lists; i++) {
      found |= c->wanted[i] == v;
    }
    if (n->used[c->row] && found) {
      return;
    }
  }
}

static int filter(sqlite3_vtab_cursor *cursor, int plan, const char *text, int count,
                  sqlite3_value **values) {
  Cursor *c = (Cursor *)cursor;
  printf("[filter %s %d]", text, count);
  c->row = 0;
  c->lists = 0;
  c->from = plan == 1 || plan == 3 ? sqlite3_value_int64(values[0]) : INT64_MIN;
  c->to = plan == 1 ? c->from : INT64_MAX;
  if (plan == 2) {
    sqlite3_value *one = NULL;
    int rc = sqlite3_vtab_in_first(values[0], &one);
    while (!rc && one && c->lists < 8) {
      c->wanted[c->lists++] = sqlite3_value_int64(one);
      rc = sqlite3_vtab_in_next(values[0], &one);
    }
    assert(rc == SQLITE_DONE);
  }
  if (c->from == 666) {
    cursor->pVtab->zErrMsg =
        sqlite3_mprintf("%s refuses 666", ((Numbers *)cursor->pVtab)->title);
    return SQLITE_ERROR;
  }
  settle(c);
  return SQLITE_OK;
}

static int next(sqlite3_vtab_cursor *cursor) {
  ((Cursor *)cursor)->row++;
  settle((Cursor *)cursor);
  return SQLITE_OK;
}

static int eof(sqlite3_vtab_cursor *cursor) {
  return ((Cursor *)cursor)->row >= ROWS;
}

static int column(sqlite3_vtab_cursor *cursor, sqlite3_context *context, int i) {
  const Numbers *n = (const Numbers *)cursor->pVtab;
  int row = ((Cursor *)cursor)->row;
  if (sqlite3_vtab_nochange(context)) {
    event("unchanged");
    return SQLITE_OK;
  }
  if (!i) {
    sqlite3_result_int64(context, n->number[row]);
  } else if (i == 1) {
    sqlite3_result_text(context, n->name[row], -1, SQLITE_TRANSIENT);
  } else {
    sqlite3_result_text(context, n->title, -1, SQLITE_TRANSIENT);
  }
  return SQLITE_OK;
}

static int rowid(sqlite3_vtab_cursor *cursor, sqlite3_int64 *out) {
  *out = ((Cursor *)cursor)->row + 1;
  return SQLITE_OK;
}

static int update(sqlite3_vtab *table, int count, sqlite3_value **values,
                  sqlite3_int64 *out) {
  Numbers *n = (Numbers *)table;
  int row = sqlite3_value_type(values[0]) == SQLITE_NULL
                ? -1
                : (int)sqlite3_value_int64(values[0]) - 1;
  if (count == 1) {
    n->used[row] = 0;
    return SQLITE_OK;
  }
  for (int i = 0; row < 0 && i < ROWS; i++) {
    if (n->used[i] && n->number[i] == sqlite3_value_int64(values[2])) {
      int mode = sqlite3_vtab_on_conflict(n->db);
      printf("[conflict %d]", mode);
      if (mode == SQLITE_IGNORE) {
        return SQLITE_OK;
      }
      if (mode != SQLITE_REPLACE) {
        return SQLITE_CONSTRAINT;
      }
      row = i;
    }
  }
  for (int i = 0; row < 0; i++) {
    row = n->used[i] ? -1 : i;
  }
  if (sqlite3_value_nochange(values[3])) {
    event("same name");
  } else {
    const unsigned char *text = sqlite3_value_text(values[3]);
    snprintf(n->name[row], sizeof n->name[row], "%s", text ? (const char *)text : "");
  }
  n->used[row] = 1;
  n->number[row] = sqlite3_value_int64(values[2]);
  *out = row + 1;
  return SQLITE_OK;
}

static int begin(sqlite3_vtab *table) {
  (void)table;
  event("begin");
  return SQLITE_OK;
}

static int sync_table(sqlite3_vtab *table) {
  (void)table;
  event("sync");
  return SQLITE_OK;
}

static int commit(sqlite3_vtab *table) {
  (void)table;
  event("commit");
  return SQLITE_OK;
}

static int rollback(sqlite3_vtab *table) {
  (void)table;
  event("rollback");
  return SQLITE_OK;
}

static int savepoint(sqlite3_vtab *table, int number) {
  (void)table;
  (void)number;
  event("savepoint");
  return SQLITE_OK;
}

static int release(sqlite3_vtab *table, int number) {
  (void)table;
  (void)number;
  event("release");
  return SQLITE_OK;
}

static int rollback_to(sqlite3_vtab *table, int number) {
  (void)table;
  (void)number;
  event("rollback-to");
  return SQLITE_OK;
}

static void describe(sqlite3_context *context, int count, sqlite3_value **values) {
  char *text = sqlite3_mprintf("%s of %d: %s", sqlite3_user_data(context), count,
                               sqlite3_value_text(values[0]));
  sqlite3_result_text(context, text, -1, sqlite3_free);
}

static int find_function(sqlite3_vtab *table, int count, const char *name,
                         void (**function)(sqlite3_context *, int, sqlite3_value **),
                         void **app) {
  (void)table;
  if (count == 1 && !sqlite3_stricmp(name, "describe")) {
    *function = describe;
    *app = "the table";
    return 1;
  }
  return 0;
}

static int rename_table(sqlite3_vtab *table, const char *name) {
  snprintf(((Numbers *)table)->title, 32, "was renamed to %s", name);
  return SQLITE_OK;
}

static int integrity(sqlite3_vtab *table, const char *schema, const char *name,
                     int flags, char **error) {
  (void)table;
  *error = sqlite3_mprintf("%s.%s has a problem (%d)", schema, name, flags);
  return SQLITE_OK;
}

static const sqlite3_module numbers = {
    4,          create,      connect,      best_index,    disconnect,
    destroy,    open_cursor, close_cursor, filter,        next,
    eof,        column,      rowid,        update,        begin,
    sync_table, commit,      rollback,     find_function, rename_table,
    savepoint,  release,     rollback_to,  NULL,          integrity};

static void removed(void *app) {
  printf("removed %s\n", (char *)app);
}

static void test_table(void) {
  sqlite3 *db = NULL;
  assert(!sqlite3_open(":memory:", &db));
  assert(!sqlite3_create_module_v2(db, "numbers", &numbers, "numbers", removed));
  assert(!sqlite3_overload_function(db, "describe", 1));
  run(db, "CREATE VIRTUAL TABLE bad USING numbers(broken)");
  events[0] = 0;
  run(db, "CREATE VIRTUAL TABLE n USING numbers(title)");
  run(db, "INSERT INTO n(number, name) VALUES(5, 'five'), (7, 'seven'), (9, 'nine')");
  show_events("insert");
  show(db, "SELECT rowid, number, name, extra FROM n");
  show(db, "SELECT name FROM n WHERE number = 7");
  show(db, "SELECT name FROM n WHERE number IN (9, 5, 100)");
  show(db, "SELECT DISTINCT name FROM n WHERE number >= 7 ORDER BY name DESC");
  show(db, "SELECT name FROM n WHERE number = 666");
  show(db, "SELECT describe(name) FROM n WHERE number = 5");
  events[0] = 0;
  run(db, "UPDATE n SET number = 6 WHERE number = 5");
  show_events("\nupdate");
  run(db, "DELETE FROM n WHERE number = 9");
  run(db, "INSERT OR IGNORE INTO n(number, name) VALUES(7, 'other')");
  run(db, "INSERT INTO n(number, name) VALUES(7, 'other')");
  run(db, "INSERT OR REPLACE INTO n(number, name) VALUES(7, 'replaced')");
  show(db, "SELECT group_concat(number || name) FROM n");
  events[0] = 0;
  run(db, "BEGIN; SAVEPOINT a; INSERT INTO n(number, name) VALUES(1, 'one');"
          "SAVEPOINT b; INSERT INTO n(number, name) VALUES(2, 'two'); ROLLBACK TO b;"
          "RELEASE a; ROLLBACK");
  show_events("transaction");
  run(db, "ALTER TABLE n RENAME TO m");
  show(db, "SELECT extra FROM m WHERE number = 6");
  show(db, "PRAGMA integrity_check(m)");
  events[0] = 0;
  run(db, "DROP TABLE m");
  show_events("drop");
  run(db, "CREATE VIRTUAL TABLE again USING numbers");
  events[0] = 0;
  assert(!sqlite3_close(db));
  show_events("close");
}

/* ---- a module that also works without CREATE VIRTUAL TABLE ---- */

static int simple_connect(sqlite3 *db, void *app, int count,
                          const char *const *arguments, sqlite3_vtab **out,
                          char **error) {
  (void)app;
  (void)count;
  (void)arguments;
  (void)error;
  int rc = sqlite3_declare_vtab(db, "CREATE TABLE x(value)");
  *out = sqlite3_malloc(sizeof(sqlite3_vtab));
  assert(*out);
  memset(*out, 0, sizeof(sqlite3_vtab));
  return rc;
}

static int simple_disconnect(sqlite3_vtab *table) {
  sqlite3_free(table);
  return SQLITE_OK;
}

static int simple_index(sqlite3_vtab *table, sqlite3_index_info *info) {
  (void)table;
  info->estimatedCost = 10;
  return SQLITE_OK;
}

typedef struct {
  sqlite3_vtab_cursor base;
  int i;
} Simple;

static int simple_open(sqlite3_vtab *table, sqlite3_vtab_cursor **out) {
  (void)table;
  *out = sqlite3_malloc(sizeof(Simple));
  assert(*out);
  memset(*out, 0, sizeof(Simple));
  return SQLITE_OK;
}

static int simple_filter(sqlite3_vtab_cursor *cursor, int plan, const char *text,
                         int count, sqlite3_value **values) {
  (void)values;
  assert(!plan && !text && !count);
  ((Simple *)cursor)->i = 0;
  return SQLITE_OK;
}

static int simple_next(sqlite3_vtab_cursor *cursor) {
  ((Simple *)cursor)->i++;
  return SQLITE_OK;
}

static int simple_eof(sqlite3_vtab_cursor *cursor) {
  return ((Simple *)cursor)->i >= 4;
}

static int simple_column(sqlite3_vtab_cursor *cursor, sqlite3_context *context, int i) {
  (void)i;
  sqlite3_result_int(context, ((Simple *)cursor)->i * ((Simple *)cursor)->i);
  return SQLITE_OK;
}

static int simple_rowid(sqlite3_vtab_cursor *cursor, sqlite3_int64 *out) {
  *out = ((Simple *)cursor)->i;
  return SQLITE_OK;
}

static const sqlite3_module squares = {.xConnect = simple_connect,
                                       .xBestIndex = simple_index,
                                       .xDisconnect = simple_disconnect,
                                       .xOpen = simple_open,
                                       .xClose = close_cursor,
                                       .xFilter = simple_filter,
                                       .xNext = simple_next,
                                       .xEof = simple_eof,
                                       .xColumn = simple_column,
                                       .xRowid = simple_rowid};

static void test_simple(void) {
  sqlite3 *db = NULL;
  assert(!sqlite3_open(":memory:", &db));
  assert(!sqlite3_create_module(db, "squares", &squares, NULL));
  assert(!sqlite3_create_module(db, "others", &squares, NULL));
  show(db, "SELECT value FROM squares WHERE value > 0");
  show(db, "SELECT count(*) FROM others");
  const char *keep[] = {"squares", NULL};
  assert(!sqlite3_drop_modules(db, keep));
  show(db, "SELECT count(*) FROM squares");
  show(db, "SELECT count(*) FROM others");
  printf("outside %d\n", sqlite3_declare_vtab(db, "CREATE TABLE x(y)"));
  assert(!sqlite3_drop_modules(db, NULL));
  show(db, "SELECT count(*) FROM squares");
  assert(!sqlite3_close(db));
}

/* ---- R*Tree ---- */

static int inside(sqlite3_rtree_geometry *g, int count, sqlite3_rtree_dbl *c,
                  int *out) {
  assert(!strcmp(g->pContext, "geometry") && g->nParam == 2 && count == 4);
  if (!g->pUser) {
    g->pUser = sqlite3_malloc(8);
    memset(g->pUser, 0, 8);
    g->xDelUser = sqlite3_free;
  }
  ++*(int *)g->pUser;
  *out = c[0] <= g->aParam[0] && c[1] >= g->aParam[0] && c[2] <= g->aParam[1] &&
         c[3] >= g->aParam[1];
  return SQLITE_OK;
}

static int nearest(sqlite3_rtree_query_info *q) {
  assert(!strcmp(q->pContext, "query") && q->nCoord == 4);
  assert(sqlite3_value_type(q->apSqlParam[0]) == SQLITE_FLOAT);
  double d = q->aCoord[0] - q->aParam[0];
  q->rScore = q->iLevel ? 0 : d < 0 ? -d : d;
  q->eWithin = q->iLevel ? PARTLY_WITHIN : FULLY_WITHIN;
  return q->nParam == 1 ? SQLITE_OK : SQLITE_ERROR;
}

static void test_rtree(void) {
  sqlite3 *db = NULL;
  assert(!sqlite3_open(":memory:", &db));
  assert(!sqlite3_rtree_geometry_callback(db, "inside", inside, "geometry"));
  assert(!sqlite3_rtree_query_callback(db, "nearest", nearest, "query", removed));
  run(db,
      "CREATE VIRTUAL TABLE area USING rtree(id, x0, x1, y0, y1);"
      "WITH RECURSIVE c(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM c WHERE i < 200)"
      "INSERT INTO area SELECT i, i, i + 2, i * 2, i * 2 + 6 FROM c");
  show(db, "SELECT id FROM area WHERE id MATCH inside(50.5, 104.0) ORDER BY id");
  show(db, "SELECT id FROM area WHERE id MATCH nearest(77.25) LIMIT 5");
  show(db, "SELECT id FROM area WHERE id MATCH nearest(1.0, 2.0)");
  assert(!sqlite3_close(db));
}

int main(void) {
  test_table();
  test_simple();
  test_rtree();
  return 0;
}
