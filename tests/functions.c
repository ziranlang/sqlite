/* SQL functions, collations and values passed by pointer. The same program runs with
 * the native library and on ZX, and both must print the same. */
#include <assert.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int released;

static void release(void *data) {
  released += *(int *)data;
}

static void print_rows(sqlite3 *db, const char *sql) {
  sqlite3_stmt *s = NULL;
  int rc = sqlite3_prepare_v2(db, sql, -1, &s, NULL);
  while (!rc && (rc = sqlite3_step(s)) == SQLITE_ROW) {
    for (int i = 0; i < sqlite3_column_count(s); i++) {
      const unsigned char *text = sqlite3_column_text(s, i);
      printf("%s%s", i ? "|" : "", text ? (const char *)text : "NULL");
    }
    puts("");
    rc = SQLITE_OK;
  }
  printf("[%d %s]\n", rc, rc == SQLITE_DONE ? "done" : sqlite3_errmsg(db));
  sqlite3_finalize(s);
}

/* ---- results ---- */

static const char greeting[] = "h\xc3\xa9llo";
static const unsigned short wide[] = {'w', 0xe9, 'd', 0};

static void result(sqlite3_context *context, int count, sqlite3_value **values) {
  assert(count == 1 && sqlite3_user_data(context) == &released);
  switch (sqlite3_value_int(values[0])) {
  case 0:
    sqlite3_result_null(context);
    break;
  case 1:
    sqlite3_result_int(context, -7);
    break;
  case 2:
    sqlite3_result_int64(context, -9007199254740993LL);
    break;
  case 3:
    sqlite3_result_double(context, 0.1);
    break;
  case 4:
    sqlite3_result_blob(context, "a\0b", 3, SQLITE_TRANSIENT);
    break;
  case 5: {
    char *copy = malloc(4);
    memcpy(copy, "xyz", 4);
    sqlite3_result_blob64(context, copy, 3, free);
    break;
  }
  case 6:
    sqlite3_result_text(context, greeting, -1, SQLITE_STATIC);
    break;
  case 7:
    sqlite3_result_text(context, greeting, 1, SQLITE_TRANSIENT);
    break;
  case 8:
    sqlite3_result_text16(context, wide, -1, SQLITE_STATIC);
    break;
  case 9:
    sqlite3_result_text16le(context, "o\0k\0", 4, SQLITE_STATIC);
    break;
  case 10:
    sqlite3_result_text16be(context, "\0o\0k", 4, SQLITE_STATIC);
    break;
  case 11:
    sqlite3_result_text64(context, "\0b\0e", 4, SQLITE_TRANSIENT, SQLITE_UTF16BE);
    break;
  case 12:
    sqlite3_result_error(context, "custom failure", -1);
    break;
  case 13:
    sqlite3_result_error16(context, wide, -1);
    break;
  case 14:
    sqlite3_result_error_toobig(context);
    break;
  case 15:
    sqlite3_result_error_nomem(context);
    break;
  case 16:
    sqlite3_result_error(context, "read only", 4);
    sqlite3_result_error_code(context, SQLITE_READONLY);
    break;
  case 17:
    sqlite3_result_value(context, values[0]);
    break;
  case 18:
    sqlite3_result_zeroblob(context, 5);
    break;
  case 19:
    assert(!sqlite3_result_zeroblob64(context, 6));
    break;
  case 20:
    assert(sqlite3_result_zeroblob64(context, 1ull << 40) == SQLITE_TOOBIG);
    break;
  case 21:
    sqlite3_result_text(context, "[1,2]", -1, SQLITE_STATIC);
    sqlite3_result_subtype(context, 'J');
    break;
  }
}

static void subtype(sqlite3_context *context, int count, sqlite3_value **values) {
  (void)count;
  sqlite3_result_int(context, (int)sqlite3_value_subtype(values[0]));
}

static void test_results(void) {
  sqlite3 *db = NULL;
  int amount = 3;
  assert(!sqlite3_open(":memory:", &db));
  assert(!sqlite3_create_function(db, "result", 1, SQLITE_UTF8 | SQLITE_RESULT_SUBTYPE,
                                  &released, result, NULL, NULL));
  assert(!sqlite3_create_function(db, "subtype", 1, SQLITE_UTF8 | SQLITE_SUBTYPE, NULL,
                                  subtype, NULL, NULL));
  char sql[128];
  for (int i = 0; i <= 21; i++) {
    snprintf(sql, sizeof sql, "SELECT %d, typeof(result(%d)), quote(result(%d))", i, i,
             i);
    print_rows(db, sql);
  }
  print_rows(db, "SELECT subtype(result(21)), subtype('plain')");
  print_rows(db, "SELECT json_array(result(21), '[1,2]')");

  /* Replacement and close run the destructor. Unknown functions fail. */
  assert(!sqlite3_create_function_v2(db, "once", 1, SQLITE_UTF8, &amount, subtype, NULL,
                                     NULL, release));
  assert(!released);
  assert(!sqlite3_create_function_v2(db, "once", 1, SQLITE_UTF8, NULL, NULL, NULL, NULL,
                                     NULL));
  printf("released %d\n", released);
  print_rows(db, "SELECT once(1)");
  assert(sqlite3_create_function_v2(db, "bad", 1001, SQLITE_UTF8, &amount, subtype,
                                    NULL, NULL, release) == SQLITE_MISUSE);
  printf("released %d\n", released);
  static const unsigned short name[] = {'s', 'u', 'b', '1', '6', 0};
  assert(!sqlite3_create_function16(db, name, 1, SQLITE_UTF8 | SQLITE_SUBTYPE, NULL,
                                    subtype, NULL, NULL));
  print_rows(db, "SELECT sub16(json('[]')), sub16(1)");
  assert(!sqlite3_overload_function(db, "ghost", 2));
  print_rows(db, "SELECT ghost(1, 2)");
  assert(!sqlite3_create_function_v2(db, "closing", 1, SQLITE_UTF8, &amount, subtype,
                                     NULL, NULL, release));
  assert(!sqlite3_close(db));
  printf("released %d\n", released);
}

/* ---- aggregates and windows ---- */

typedef struct {
  double sum;
  int rows, inverses;
} Total;

static void total_step(sqlite3_context *context, int count, sqlite3_value **values) {
  Total *t = sqlite3_aggregate_context(context, sizeof(Total));
  assert(count == 1 && t && sqlite3_user_data(context) == &released);
  if (sqlite3_value_numeric_type(values[0]) != SQLITE_NULL) {
    t->sum += sqlite3_value_double(values[0]);
    t->rows++;
  }
}

static void total_inverse(sqlite3_context *context, int count, sqlite3_value **values) {
  Total *t = sqlite3_aggregate_context(context, sizeof(Total));
  assert(count == 1 && t);
  t->sum -= sqlite3_value_double(values[0]);
  t->rows--;
  t->inverses++;
}

static void total_report(sqlite3_context *context) {
  Total *t = sqlite3_aggregate_context(context, 0);
  if (t) {
    char text[64];
    snprintf(text, sizeof text, "%.2f/%d/%d", t->sum, t->rows, t->inverses);
    sqlite3_result_text(context, text, -1, SQLITE_TRANSIENT);
  } else {
    sqlite3_result_text(context, "empty", -1, SQLITE_STATIC);
  }
}

static void count_step(sqlite3_context *context, int count, sqlite3_value **values) {
  (void)count;
  (void)values;
  int *seen = sqlite3_aggregate_context(context, sizeof(int));
  *seen = sqlite3_aggregate_count(context);
}

static void count_final(sqlite3_context *context) {
  int *seen = sqlite3_aggregate_context(context, sizeof(int));
  sqlite3_result_int(context, *seen);
}

static void test_aggregates(void) {
  sqlite3 *db = NULL;
  int amount = 10;
  released = 0;
  assert(!sqlite3_open(":memory:", &db));
  assert(!sqlite3_exec(db,
                       "CREATE TABLE t(g, x);"
                       "INSERT INTO t VALUES(1,1.5),(1,2.5),(2,10),(2,NULL),(2,-4)",
                       NULL, NULL, NULL));
  assert(!sqlite3_create_function(db, "total2", 1, SQLITE_UTF8 | SQLITE_DETERMINISTIC,
                                  &released, NULL, total_step, total_report));
  assert(!sqlite3_create_function(db, "steps", 1, SQLITE_UTF8, NULL, NULL, count_step,
                                  count_final));
  print_rows(db, "SELECT g, total2(x), steps(x) FROM t GROUP BY g ORDER BY g");
  print_rows(db, "SELECT total2(x) FROM t WHERE g = 9");
  assert(!sqlite3_create_window_function(db, "moving", 1, SQLITE_UTF8, &released,
                                         total_step, total_report, total_report,
                                         total_inverse, NULL));
  print_rows(db, "SELECT x, moving(x) OVER (ORDER BY rowid ROWS 1 PRECEDING) FROM t "
                 "WHERE x IS NOT NULL");
  assert(!sqlite3_create_window_function(db, "gone", 1, SQLITE_UTF8, &amount,
                                         total_step, total_report, total_report,
                                         total_inverse, release));
  assert(!sqlite3_close(db));
  printf("released %d\n", released);
}

/* ---- auxiliary data, pointers and the connection ---- */

static int compiled;

typedef struct {
  char prefix[16];
} Pattern;

static void starts(sqlite3_context *context, int count, sqlite3_value **values) {
  assert(count == 2);
  Pattern *p = sqlite3_get_auxdata(context, 0);
  if (!p) {
    p = calloc(1, sizeof *p);
    snprintf(p->prefix, sizeof p->prefix, "%s", sqlite3_value_text(values[0]));
    compiled++;
    sqlite3_set_auxdata(context, 0, p, free);
    p = sqlite3_get_auxdata(context, 0);
    assert(p);
  }
  const char *text = (const char *)sqlite3_value_text(values[1]);
  sqlite3_result_int(context, !strncmp(text, p->prefix, strlen(p->prefix)));
}

static void connection(sqlite3_context *context, int count, sqlite3_value **values) {
  (void)count;
  (void)values;
  sqlite3 *db = sqlite3_context_db_handle(context);
  sqlite3_result_int(context, db == *(sqlite3 **)sqlite3_user_data(context));
}

static void nested(sqlite3_context *context, int count, sqlite3_value **values) {
  assert(count == 1);
  sqlite3 *db = sqlite3_context_db_handle(context);
  sqlite3_stmt *s = NULL;
  int n = sqlite3_value_int(values[0]);
  if (n <= 0) {
    sqlite3_result_int(context, 0);
    return;
  }
  assert(!sqlite3_prepare_v2(db, "SELECT ?1 + nested(?1 - 1)", -1, &s, NULL));
  sqlite3_bind_int(s, 1, n);
  assert(sqlite3_step(s) == SQLITE_ROW);
  sqlite3_result_value(context, sqlite3_column_value(s, 0));
  sqlite3_finalize(s);
}

static void pointer_in(sqlite3_context *context, int count, sqlite3_value **values) {
  assert(count == 1);
  int *right = sqlite3_value_pointer(values[0], "test-counter");
  int *wrong = sqlite3_value_pointer(values[0], "other");
  char text[64];
  snprintf(text, sizeof text, "%d %s %d", right ? (*right)++ : -1, wrong ? "yes" : "no",
           sqlite3_value_type(values[0]) == SQLITE_NULL);
  sqlite3_result_text(context, text, -1, SQLITE_TRANSIENT);
}

static void pointer_out(sqlite3_context *context, int count, sqlite3_value **values) {
  (void)count;
  (void)values;
  sqlite3_result_pointer(context, sqlite3_user_data(context), "test-counter", release);
}

static void test_pointers(void) {
  sqlite3 *db = NULL;
  sqlite3_stmt *s = NULL;
  int counter = 40;
  released = 0;
  assert(!sqlite3_open(":memory:", &db));
  assert(
      !sqlite3_create_function(db, "starts", 2, SQLITE_UTF8, NULL, starts, NULL, NULL));
  print_rows(db, "WITH w(x) AS (VALUES('alpha'),('beta'),('alps')) "
                 "SELECT x, starts('al', x) FROM w");
  printf("compiled %d\n", compiled);
  assert(!sqlite3_create_function(db, "connection", 0, SQLITE_UTF8, &db, connection,
                                  NULL, NULL));
  assert(
      !sqlite3_create_function(db, "nested", 1, SQLITE_UTF8, NULL, nested, NULL, NULL));
  print_rows(db, "SELECT connection(), nested(6)");
  assert(!sqlite3_create_function(db, "pointer_in", 1, SQLITE_UTF8, NULL, pointer_in,
                                  NULL, NULL));
  assert(!sqlite3_create_function(db, "pointer_out", 0, SQLITE_UTF8, &counter,
                                  pointer_out, NULL, NULL));
  assert(
      !sqlite3_prepare_v2(db, "SELECT pointer_in(?1), pointer_in(?1)", -1, &s, NULL));
  assert(!sqlite3_bind_pointer(s, 1, &counter, "test-counter", release));
  assert(sqlite3_step(s) == SQLITE_ROW);
  printf("%s, %s\n", sqlite3_column_text(s, 0), sqlite3_column_text(s, 1));
  assert(!released);
  assert(sqlite3_bind_pointer(s, 9, &counter, "test-counter", release) != SQLITE_OK);
  printf("released %d\n", released);
  assert(!sqlite3_reset(s) && !sqlite3_bind_pointer(s, 1, NULL, "test-counter", NULL));
  printf("released %d\n", released);
  assert(!sqlite3_finalize(s));
  print_rows(db, "SELECT pointer_in(pointer_out()), pointer_in(5)");
  printf("released %d\n", released);
  assert(!sqlite3_close(db));
}

/* ---- collations ---- */

static int backwards(void *data, int n, const void *a, int m, const void *b) {
  int size = n < m ? n : m;
  int order = memcmp(a, b, (size_t)size);
  ++*(int *)data;
  return order ? -order : m - n;
}

static int units(void *data, int n, const void *a, int m, const void *b) {
  (void)data;
  const unsigned char *x = a, *y = b;
  int order = n - m;
  for (int i = 0; !order && i + 1 < n; i += 2) {
    order = (x[i] | x[i + 1] << 8) - (y[i] | y[i + 1] << 8);
  }
  return order;
}

static void needed(void *data, sqlite3 *db, int encoding, const char *name) {
  printf("needs %s %d\n", name, encoding);
  assert(!sqlite3_create_collation(db, name, SQLITE_UTF8, data, backwards));
}

static void needed16(void *data, sqlite3 *db, int encoding, const void *name) {
  const unsigned short *text = name;
  printf("needs %c%c %d\n", text[0], text[1], encoding);
  assert(!sqlite3_create_collation16(db, name, SQLITE_UTF16LE, data, units));
}

static void test_collations(void) {
  sqlite3 *db = NULL;
  int calls = 0, amount = 5;
  released = 0;
  assert(!sqlite3_open(":memory:", &db));
  assert(!sqlite3_exec(db,
                       "CREATE TABLE t(x); INSERT INTO t VALUES('b'),('abc'),('ab')",
                       NULL, NULL, NULL));
  assert(!sqlite3_create_collation(db, "back", SQLITE_UTF8, &calls, backwards));
  print_rows(db, "SELECT x FROM t ORDER BY x COLLATE back");
  printf("compared %d\n", calls > 0);
  assert(!sqlite3_create_collation_v2(db, "owned", SQLITE_UTF8, &amount, backwards,
                                      release));
  assert(!sqlite3_create_collation_v2(db, "owned", SQLITE_UTF8, NULL, NULL, NULL));
  printf("released %d\n", released);
  assert(sqlite3_create_collation_v2(db, "owned", 77, &amount, backwards, release) ==
         SQLITE_MISUSE);
  printf("released %d\n", released);
  print_rows(db, "SELECT x FROM t ORDER BY x COLLATE missing");
  assert(!sqlite3_collation_needed(db, &calls, needed));
  print_rows(db, "SELECT x FROM t ORDER BY x COLLATE missing");
  assert(!sqlite3_collation_needed16(db, &calls, needed16));
  print_rows(db, "SELECT x FROM t ORDER BY x COLLATE u6, x COLLATE missing");
  assert(!sqlite3_close(db));
}

int main(void) {
  test_results();
  test_aggregates();
  test_pointers();
  test_collations();
  return 0;
}
