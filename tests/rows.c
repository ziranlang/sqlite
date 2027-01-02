/* Parameters that wait for the next step, rows that come in one call, and the arguments
 * of SQL functions. The same program runs with the native library and on ZX, and both
 * must print the same. */
#include <sqlite3.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static sqlite3 *db;

static void run(const char *sql) {
  char *error = NULL;
  int rc = sqlite3_exec(db, sql, NULL, NULL, &error);
  if (rc) {
    printf("%s: %d %s\n", sql, rc, error ? error : "");
  }
  sqlite3_free(error);
}

static sqlite3_stmt *prepare(const char *sql) {
  sqlite3_stmt *s = NULL;
  int rc = sqlite3_prepare_v2(db, sql, -1, &s, NULL);
  if (rc) {
    printf("%s: %d %s\n", sql, rc, sqlite3_errmsg(db));
  }
  return s;
}

static void show_real(double value) {
  uint64_t bits;
  memcpy(&bits, &value, sizeof bits);
  printf(" real %016llx", (unsigned long long)bits);
}

static void show_bytes(const void *data, int size) {
  const unsigned char *bytes = data;
  unsigned sum = 0;
  for (int i = 0; i < size; i++) {
    sum = sum * 31 + bytes[i];
  }
  printf("%d bytes, sum %u", size, sum);
  for (int i = 0; i < size && i < 12; i++) {
    printf(" %02x", bytes[i]);
  }
}

/* Every way to read a column, in an order that ORDER gives. Each one can convert it. */
static void show_column(sqlite3_stmt *s, int i, unsigned order) {
  printf("  %d:", i);
  for (int k = 0; k < 8; k++, order = order * 5 + 3) {
    switch (order % 8) {
    case 0:
      printf(" type %d", sqlite3_column_type(s, i));
      break;
    case 1:
      printf(" int %d", sqlite3_column_int(s, i));
      break;
    case 2:
      printf(" int64 %lld", (long long)sqlite3_column_int64(s, i));
      break;
    case 3:
      show_real(sqlite3_column_double(s, i));
      break;
    case 4: {
      const unsigned char *text = sqlite3_column_text(s, i);
      printf(" text \"%.40s\" %d", text ? (const char *)text : "(none)",
             sqlite3_column_bytes(s, i));
      break;
    }
    case 5: {
      const void *blob = sqlite3_column_blob(s, i);
      printf(" blob ");
      show_bytes(blob, blob ? sqlite3_column_bytes(s, i) : 0);
      break;
    }
    case 6:
      printf(" bytes %d", sqlite3_column_bytes(s, i));
      break;
    default: {
      const void *wide = sqlite3_column_text16(s, i);
      printf(" wide ");
      show_bytes(wide, wide ? sqlite3_column_bytes16(s, i) : 0);
    }
    }
  }
  putchar('\n');
}

static void show_rows(const char *sql, unsigned order) {
  sqlite3_stmt *s = prepare(sql);
  int rc, row = 0;
  printf("%s\n", sql);
  while ((rc = sqlite3_step(s)) == SQLITE_ROW && row < 20) {
    printf(" row %d of %d columns\n", row++, sqlite3_data_count(s));
    for (int i = 0; i < sqlite3_column_count(s); i++) {
      show_column(s, i, order + (unsigned)(row * 7 + i));
    }
  }
  printf(" end %d, %d\n", rc, sqlite3_finalize(s));
}

/* ---- parameters ---- */

static void show_state(const char *what) {
  printf("%s: changes %d, total %d, rowid %lld, error %d\n", what, sqlite3_changes(db),
         sqlite3_total_changes(db), (long long)sqlite3_last_insert_rowid(db),
         sqlite3_errcode(db));
}

static void test_parameters(void) {
  static char large[70100];
  for (size_t i = 0; i < sizeof large; i++) {
    large[i] = (char)('a' + i % 23);
  }
  run("CREATE TABLE t(id INTEGER PRIMARY KEY, a, b TEXT, c BLOB, d REAL)");
  sqlite3_stmt *s = prepare("INSERT INTO t(a, b, c, d) VALUES(?, ?, ?, ?)");
  static const int sizes[] = {0, 1, 12, 255, 256, 257, 511, 512, 513, 5000, 69999};
  for (int i = 0; i < 11; i++) {
    sqlite3_bind_int64(s, 1, (sqlite3_int64)i << 40);
    sqlite3_bind_text(s, 2, large + i, sizes[i], SQLITE_TRANSIENT);
    sqlite3_bind_blob(s, 3, large + 2 * i % 7, sizes[10 - i], SQLITE_STATIC);
    sqlite3_bind_double(s, 4, i / 8.0);
    int step = sqlite3_step(s);
    printf("insert %d: step %d, reset %d\n", i, step, sqlite3_reset(s));
  }
  show_state("inserted");
  /* Values stay from one run to the next, until they are cleared. */
  sqlite3_bind_null(s, 2);
  sqlite3_step(s);
  sqlite3_reset(s);
  sqlite3_bind_text(s, 2, "a", -1, SQLITE_STATIC);
  sqlite3_bind_text(s, 2, "changed twice", 7, SQLITE_STATIC);
  sqlite3_bind_zeroblob(s, 3, 5);
  sqlite3_step(s);
  printf("bind in a run: %d\n", sqlite3_bind_int(s, 1, 5));
  sqlite3_reset(s);
  printf("bind outside: %d", sqlite3_bind_int(s, 0, 5));
  printf(" %d\n", sqlite3_bind_int(s, 5, 5));
  sqlite3_clear_bindings(s);
  sqlite3_bind_int(s, 1, -3);
  char *sql = sqlite3_expanded_sql(s);
  printf("%s\n", sql);
  sqlite3_free(sql);
  sqlite3_step(s);
  printf("finalize: %d\n", sqlite3_finalize(s));
  show_state("finished");
  show_rows(
      "SELECT id, a, length(b), b, length(c), c, d, typeof(a), typeof(b), typeof(c) "
      "FROM t",
      1);

  /* Statements take turns while their values wait. */
  sqlite3_stmt *find = prepare("SELECT a, length(b) FROM t WHERE id = ?");
  sqlite3_stmt *change = prepare("UPDATE t SET a = ? WHERE id = ?");
  for (int i = 1; i <= 15; i++) {
    sqlite3_bind_int(change, 1, i * 11);
    sqlite3_bind_int(find, 1, i);
    sqlite3_bind_int(change, 2, i);
    int first = sqlite3_step(change), second = sqlite3_step(find);
    printf("%d: %d %d, %d %lld %d\n", i, first, second, sqlite3_changes(db),
           (long long)sqlite3_column_int64(find, 0), sqlite3_column_int(find, 1));
    sqlite3_reset(find);
    sqlite3_reset(change);
  }
  sqlite3_bind_int(change, 1, 999);
  sqlite3_finalize(change);
  sqlite3_bind_int(find, 1, 2);
  run("UPDATE t SET a = 1000 WHERE id = 2");
  printf("find %d", sqlite3_step(find));
  printf(" %d\n", sqlite3_column_int(find, 0));
  sqlite3_finalize(find);

  /* More parameters than can wait, and one that is named twice. */
  char *text = malloc(8000);
  strcpy(text, "SELECT ?1");
  for (int i = 2; i <= 300; i++) {
    sprintf(text + strlen(text), " + ?%d", i);
  }
  s = prepare(text);
  for (int i = 1; i <= 300; i++) {
    sqlite3_bind_int(s, i, i);
  }
  printf("sum %d", sqlite3_step(s));
  printf(" %d\n", sqlite3_column_int(s, 0));
  sqlite3_finalize(s);
  free(text);
  s = prepare("SELECT :a, @b, $c, :a || @b, ?9");
  sqlite3_bind_text(s, sqlite3_bind_parameter_index(s, ":a"), "one", -1, SQLITE_STATIC);
  sqlite3_bind_text(s, sqlite3_bind_parameter_index(s, "@b"), "two", -1, SQLITE_STATIC);
  sqlite3_bind_double(s, sqlite3_bind_parameter_index(s, "$c"), -0.5);
  printf("%d parameters, %d\n", sqlite3_bind_parameter_count(s), sqlite3_step(s));
  for (int i = 0; i < 5; i++) {
    show_column(s, i, 4);
  }
  sqlite3_finalize(s);
}

/* Reuse the same caller buffer for distinct names, then reuse the statement
 * across resets and a schema change. Finalization must drop all old names. */
static void test_named_parameters(void) {
  run("CREATE TABLE named(x)");
  sqlite3_stmt *s = prepare("SELECT :a, @a, :A, :a, ?8 FROM named UNION ALL "
                            "SELECT :a, @a, :A, :a, ?8");
  printf("named %d %s\n", sqlite3_bind_parameter_count(s),
         sqlite3_bind_parameter_name(s, 2));
  for (int i = 0; i < 3; i++) {
    char key[] = ":a";
    sqlite3_bind_int(s, sqlite3_bind_parameter_index(s, key), 10 + i);
    key[0] = '@';
    sqlite3_bind_int(s, sqlite3_bind_parameter_index(s, key), 20 + i);
    sqlite3_bind_int(s, sqlite3_bind_parameter_index(s, ":A"), 30 + i);
    sqlite3_bind_int(s, sqlite3_bind_parameter_index(s, "?8"), 40 + i);
    int rc = sqlite3_step(s);
    printf("named %d %s %d", rc, sqlite3_bind_parameter_name(s, 1),
           sqlite3_bind_parameter_index(s, "$a"));
    for (int j = 0; j < 5; j++) {
      printf(" %d", sqlite3_column_int(s, j));
    }
    putchar('\n');
    sqlite3_reset(s);
    if (!i) {
      run("ALTER TABLE named ADD COLUMN y");
    }
  }
  sqlite3_finalize(s);
  s = prepare("SELECT @a, :a");
  printf("new index %d\n", sqlite3_bind_parameter_index(s, ":a"));
  sqlite3_finalize(s);
}

static int destroyed;

static void destroy(void *data) {
  (void)data;
  destroyed++;
}

static void test_limits(void) {
  sqlite3_stmt *s = prepare("SELECT length(?), length(?)");
  printf("limit %d\n", sqlite3_limit(db, SQLITE_LIMIT_LENGTH, 100));
  printf("short %d\n", sqlite3_bind_text(s, 1, "ten bytes.", 10, destroy));
  char text[200];
  memset(text, 'x', sizeof text);
  printf("long %d", sqlite3_bind_text(s, 2, text, 150, destroy));
  printf(", error %d %s\n", sqlite3_errcode(db), sqlite3_errmsg(db));
  printf("step %d", sqlite3_step(s));
  printf(": %d\n", sqlite3_column_int(s, 0));
  sqlite3_limit(db, SQLITE_LIMIT_LENGTH, 1000000);
  sqlite3_reset(s);
  printf("again %d", sqlite3_bind_text(s, 2, text, 150, SQLITE_TRANSIENT));
  memset(text, 0, sizeof text);
  printf(", step %d", sqlite3_step(s));
  printf(": %d\n", sqlite3_column_int(s, 1));
  sqlite3_finalize(s);
  printf("destroyed %d\n", destroyed);
}

/* ---- mistakes ---- */

static void test_errors(void) {
  /* A discarded result can fail after several rows. Do not run the next
   * statement, and leave the connection usable. */
  run("CREATE TABLE after_error(x)");
  char *error = NULL;
  int rc = sqlite3_exec(
      db,
      "SELECT 1 UNION ALL SELECT 2 UNION ALL "
      "SELECT abs(-9223372036854775808); INSERT INTO after_error VALUES(1)",
      NULL, NULL, &error);
  printf("discard error %d %s\n", rc, error ? error : "none");
  sqlite3_free(error);
  show_rows("SELECT count(*) FROM after_error", 0);
  run("CREATE TABLE u(a INTEGER UNIQUE NOT NULL, b CHECK(b < 10))");
  sqlite3_stmt *s = prepare("INSERT INTO u VALUES(?, ?)");
  static const int values[][2] = {{1, 1}, {1, 2}, {2, 20}, {3, 3}, {3, 9}, {4, 4}};
  for (int i = 0; i < 6; i++) {
    sqlite3_bind_int(s, 1, values[i][0]);
    sqlite3_bind_int(s, 2, values[i][1]);
    int step = sqlite3_step(s);
    printf("step %d, %s, extended %d", step, sqlite3_errmsg(db),
           sqlite3_extended_errcode(db));
    int reset = sqlite3_reset(s);
    printf(", reset %d, %s, changes %d, rowid %lld\n", reset, sqlite3_errmsg(db),
           sqlite3_changes(db), (long long)sqlite3_last_insert_rowid(db));
  }
  sqlite3_bind_null(s, 1);
  printf("null %d", sqlite3_step(s));
  printf(", finalize %d", sqlite3_finalize(s));
  printf(", %s\n", sqlite3_errmsg(db));
  /* A step after the end starts again. */
  s = prepare("SELECT a FROM u ORDER BY a");
  for (int i = 0; i < 9; i++) {
    int rc = sqlite3_step(s);
    printf("%d:%d:%d ", rc, sqlite3_data_count(s), sqlite3_column_int(s, 0));
  }
  printf("busy %d\n", sqlite3_stmt_busy(s));
  sqlite3_reset(s);
  printf("after the reset: %d %d %d\n", sqlite3_column_type(s, 0),
         sqlite3_data_count(s), sqlite3_stmt_busy(s));
  printf("step %d", sqlite3_step(s));
  printf(", outside: %d %d\n", sqlite3_column_type(s, 4), sqlite3_column_type(s, -1));
  sqlite3_finalize(s);
}

/* ---- other statements, columns and connections in between ---- */

static int on_row(void *data, int count, char **values, char **names) {
  int *rows = data;
  sqlite3_stmt *s = prepare("SELECT count(*), ?");
  sqlite3_bind_text(s, 1, values[0], -1, SQLITE_TRANSIENT);
  sqlite3_step(s);
  printf("row %d:", ++*rows);
  for (int i = 0; i < count; i++) {
    printf(" %s=%s", names[i], values[i] ? values[i] : "NULL");
  }
  printf(", inner %s\n", sqlite3_column_text(s, 1));
  sqlite3_finalize(s);
  return *rows == 5;
}

static void test_changes(void) {
  int rows = 0;
  char *error = NULL;
  int rc = sqlite3_exec(db,
                        "SELECT 1 AS x, NULL AS y; SELECT a, b AS bb, 'text' FROM u; "
                        "SELECT 7 UNION SELECT 8 UNION SELECT 9",
                        on_row, &rows, &error);
  printf("exec %d %s\n", rc, error);
  sqlite3_free(error);
  sqlite3_stmt *s = prepare("SELECT * FROM u WHERE a >= ?");
  sqlite3_bind_int(s, 1, 3);
  for (int i = 0; i < 3; i++) {
    printf("step %d", sqlite3_step(s));
    for (int k = 0; k < sqlite3_column_count(s); k++) {
      const char *type = sqlite3_column_decltype(s, k);
      printf(", %s %s = %s", sqlite3_column_name(s, k), type ? type : "any",
             sqlite3_column_text(s, k));
    }
    printf(", prepared %d\n", sqlite3_stmt_status(s, SQLITE_STMTSTATUS_REPREPARE, 0));
    sqlite3_reset(s);
    run(i ? "ALTER TABLE u RENAME COLUMN b TO second"
          : "ALTER TABLE u ADD COLUMN extra TEXT DEFAULT 'more'");
  }
  sqlite3_finalize(s);

  /* A trigger adds rows of its own. */
  run("CREATE TABLE log(x); CREATE TRIGGER watch AFTER INSERT ON u BEGIN INSERT INTO "
      "log "
      "VALUES(new.a), (new.a + 100); END");
  s = prepare("INSERT INTO u(a) VALUES(?)");
  for (int i = 50; i < 53; i++) {
    sqlite3_bind_int(s, 1, i);
    sqlite3_step(s);
    show_state("trigger");
    sqlite3_reset(s);
  }
  sqlite3_finalize(s);

  /* Statements of other shapes take the memory of earlier ones. */
  for (int i = 1; i < 12; i++) {
    char sql[200] = "SELECT ?";
    for (int k = 1; k < i * 5 % 9 + 1; k++) {
      strcat(sql, ", ?");
    }
    s = prepare(sql);
    for (int k = 0; k < sqlite3_column_count(s); k++) {
      if ((i + k) % 3) {
        sqlite3_bind_int(s, k + 1, i * k);
      }
    }
    if (i % 4) {
      printf("%d columns, step %d:", sqlite3_column_count(s), sqlite3_step(s));
      for (int k = 0; k < sqlite3_column_count(s); k++) {
        const unsigned char *text = sqlite3_column_text(s, k);
        printf(" %s", text ? (const char *)text : "NULL");
      }
      putchar('\n');
    }
    sqlite3_finalize(s);
  }
}

static void test_connections(void) {
  sqlite3 *first, *second;
  const char *root = getenv("SQLITE_TEST_DIR");
  char path[512];
  snprintf(path, sizeof path, "%s/rows.db", root ? root : ".");
  sqlite3_open(path, &first);
  sqlite3_open(path, &second);
  sqlite3_exec(first, "CREATE TABLE t(a)", NULL, NULL, NULL);
  sqlite3_stmt *add, *other, *read;
  sqlite3_prepare_v2(first, "INSERT INTO t VALUES(?)", -1, &add, NULL);
  sqlite3_prepare_v2(second, "INSERT INTO t VALUES(?)", -1, &other, NULL);
  sqlite3_prepare_v2(second, "SELECT a FROM t ORDER BY rowid", -1, &read, NULL);
  for (int i = 0; i < 3; i++) {
    sqlite3_bind_int(add, 1, i);
    sqlite3_bind_int(other, 1, i + 10);
    int one = sqlite3_step(add);
    sqlite3_reset(add);
    int two = sqlite3_step(other);
    sqlite3_reset(other);
    printf("both wrote %d %d\n", one, two);
  }
  printf("reads %d", sqlite3_step(read));
  sqlite3_bind_int(add, 1, 5);
  printf(", the other waits %d", sqlite3_step(add));
  printf(" %s", sqlite3_errmsg(first));
  printf(", reset %d\n", sqlite3_reset(add));
  for (int rc = SQLITE_ROW; rc == SQLITE_ROW; rc = sqlite3_step(read)) {
    printf("%d ", sqlite3_column_int(read, 0));
  }
  printf("\nthe end lets it write: %d\n", sqlite3_step(add));
  printf("close with statements %d", sqlite3_close(first));
  sqlite3_finalize(add);
  printf(", without %d\n", sqlite3_close(first));
  sqlite3_reset(other);
  sqlite3_bind_int(other, 1, 1);
  printf("close later %d\n", sqlite3_close_v2(second));
  printf("still works %d\n", sqlite3_step(other));
  sqlite3_finalize(other);
  sqlite3_finalize(read);
}

/* ---- values and functions ---- */

static void show_value(sqlite3_value *v, unsigned order) {
  for (int k = 0; k < 7; k++, order = order * 5 + 3) {
    switch (order % 8) {
    case 0:
      printf(" type %d", sqlite3_value_type(v));
      break;
    case 1:
      printf(" int64 %lld", (long long)sqlite3_value_int64(v));
      break;
    case 2:
      show_real(sqlite3_value_double(v));
      break;
    case 3: {
      const unsigned char *text = sqlite3_value_text(v);
      printf(" text \"%.40s\" %d", text ? (const char *)text : "(none)",
             sqlite3_value_bytes(v));
      break;
    }
    case 4: {
      const void *blob = sqlite3_value_blob(v);
      printf(" blob ");
      show_bytes(blob, blob ? sqlite3_value_bytes(v) : 0);
      break;
    }
    case 5: {
      const void *wide = sqlite3_value_text16(v);
      printf(" wide ");
      show_bytes(wide, wide ? sqlite3_value_bytes16(v) : 0);
      break;
    }
    case 6:
      printf(" bytes %d", sqlite3_value_bytes(v));
      break;
    default:
      printf(" numeric %d", sqlite3_value_numeric_type(v));
    }
  }
}

static sqlite3_value *kept;

static void look(sqlite3_context *c, int count, sqlite3_value **values) {
  static unsigned order;
  printf("  look(%d):", count);
  for (int i = 0; i < count; i++) {
    show_value(values[i], order++);
    putchar(i + 1 < count ? '|' : '\n');
  }
  if (count > 1) {
    sqlite3_value_free(kept);
    kept = sqlite3_value_dup(values[1]);
  }
  sqlite3_result_value(c, values[count - 1]);
}

/* A function that runs statements while it has its arguments. */
static void nested(sqlite3_context *c, int count, sqlite3_value **values) {
  (void)count;
  sqlite3_stmt *s = prepare("SELECT ? || upper(?), look(?, ?)");
  sqlite3_bind_value(s, 1, values[0]);
  sqlite3_bind_text(s, 2, (const char *)sqlite3_value_text(values[1]), -1,
                    SQLITE_TRANSIENT);
  sqlite3_bind_int(s, 3, sqlite3_value_int(values[0]));
  sqlite3_bind_value(s, 4, values[1]);
  sqlite3_step(s);
  sqlite3_result_text(c, (const char *)sqlite3_column_text(s, 0), -1, SQLITE_TRANSIENT);
  sqlite3_finalize(s);
  printf("  still %lld %s\n", (long long)sqlite3_value_int64(values[0]),
         sqlite3_value_text(values[1]));
}

typedef struct {
  int count;
  double sum;
  sqlite3_value *largest;
} Total;

static void total_step(sqlite3_context *c, int count, sqlite3_value **values) {
  Total *t = sqlite3_aggregate_context(c, sizeof *t);
  t->count += count;
  t->sum += sqlite3_value_double(values[0]);
  if (!t->largest ||
      sqlite3_value_double(values[0]) > sqlite3_value_double(t->largest)) {
    sqlite3_value_free(t->largest);
    t->largest = sqlite3_value_dup(values[0]);
  }
}

static void total_end(sqlite3_context *c) {
  Total *t = sqlite3_aggregate_context(c, 0);
  char text[100] = "nothing";
  if (t) {
    snprintf(text, sizeof text, "%d values, %.3f, %s", t->count, t->sum,
             sqlite3_value_text(t->largest));
    sqlite3_value_free(t->largest);
  }
  sqlite3_result_text(c, text, -1, SQLITE_TRANSIENT);
}

/* Discarded rows still evaluate their functions. Alternate which arguments
 * borrow handles and read the same converted value twice. */
static void discarded(sqlite3_context *c, int count, sqlite3_value **values) {
  int i = sqlite3_value_int(values[0]) % count;
  const unsigned char *text = sqlite3_value_text(values[i]);
  printf("discard %d %s %s\n", i, text, sqlite3_value_text(values[i]));
  sqlite3_result_value(c, values[count - i - 1]);
}

static void test_functions(void) {
  sqlite3_create_function(db, "discarded", 3, SQLITE_UTF8, NULL, discarded, NULL, NULL);
  run("WITH v(i) AS (VALUES(1),(2),(3),(4)) SELECT discarded(i, i+10, i+20) FROM v");
  sqlite3_create_function(db, "look", -1, SQLITE_UTF8, NULL, look, NULL, NULL);
  sqlite3_create_function(db, "nested", 2, SQLITE_UTF8, NULL, nested, NULL, NULL);
  run("SELECT nested(1, 'first') UNION ALL SELECT nested(2, 'second')");
  sqlite3_create_function(db, "total", 1, SQLITE_UTF8, NULL, NULL, total_step,
                          total_end);
  show_rows("SELECT look(1, 'two', 3.5, NULL, x'0102ff'), look('12abc', '7', x'3132'), "
            "look(zeroblob(3000)), look(-9223372036854775807 - 1, 1e300)",
            2);
  printf("kept:");
  show_value(kept, 0);
  putchar('\n');
  show_rows("SELECT nested(id, 'name' || id) FROM t WHERE id < 4", 4);
  show_rows("SELECT total(id), total(d) FROM t; ", 4);
  show_rows("SELECT total(id) FROM t WHERE id < 0", 4);
  show_rows("SELECT a > 50, group_concat(length(b)), total(id) FROM t GROUP BY a > 50",
            0);
  sqlite3_value_free(kept);
}

static void read_integer(sqlite3_context *c, int count, sqlite3_value **values) {
  (void)count;
  sqlite3_result_int64(c, sqlite3_value_int64(values[0]));
}

/* Read the same values through a statement and a SQL function. Include both
 * sides of the signed limits, fractions, embedded zeros and long digit runs. */
static void test_integer_reads(void) {
  sqlite3_create_function(db, "read_integer", 1, SQLITE_UTF8, NULL, read_integer, NULL,
                          NULL);
  sqlite3_stmt *s = prepare(
      "WITH data(x) AS (VALUES(NULL),(0),(-0.0),(-1.99),(1.99),(1e999),(-1e999),"
      "(9223372036854774784.0),(9223372036854775808.0),(-9223372036854775808.0),"
      "(-9223372036854774784.0),('9223372036854775807'),('9223372036854775808'),"
      "('-9223372036854775808'),('-9223372036854775809'),('000009223372036854775809'),"
      "('  +123.4e5'),(' -0042xyz'),('1e8'),('0x12'),(''),('+'),('--2'),"
      "(char(9,10,11,12,13)||'-73'),('12'||char(0)||'34'),(x'2d3432'),"
      "(printf('%0300d',42)),('123456789012345678901234567890')) "
      "SELECT x, read_integer(x) FROM data");
  while (sqlite3_step(s) == SQLITE_ROW) {
    sqlite3_int64 column = sqlite3_column_int64(s, 0);
    int narrow = sqlite3_column_int(s, 0);
    printf("integer %lld %d %lld %d\n", column, narrow, sqlite3_column_int64(s, 1),
           sqlite3_column_type(s, 0));
  }
  sqlite3_finalize(s);
}

static void test_conversions(void) {
  for (unsigned order = 0; order < 8; order++) {
    show_rows("SELECT 42, -7.25, '12.5 and more', x'31322e35', NULL, '', x'', 1e20, "
              "'\xc3\xa4\xe2\x82\xac', 9223372036854775807",
              order);
  }
  sqlite3_stmt *s = prepare("SELECT 5, 'text', NULL, 2.5");
  sqlite3_step(s);
  for (int i = 0; i < 4; i++) {
    sqlite3_value *v = sqlite3_column_value(s, i), *copy = sqlite3_value_dup(v);
    printf("value %d:", i);
    show_value(copy, (unsigned)i);
    putchar('\n');
    show_column(s, i, (unsigned)i);
    sqlite3_value_free(copy);
  }
  sqlite3_finalize(s);
}

/* A database with texts of 16 bits converts each of them. */
static void test_wide(void) {
  sqlite3 *narrow = db;
  sqlite3_open(":memory:", &db);
  run("PRAGMA encoding = 'UTF-16le'; CREATE TABLE t(id INTEGER PRIMARY KEY, a, b TEXT, "
      "d)");
  sqlite3_stmt *s = prepare("INSERT INTO t(a, b, d) VALUES(?, ?, ?)");
  for (int i = 0; i < 4; i++) {
    char text[40];
    snprintf(text, sizeof text, "text \xc3\xa4 %d", i * 50);
    sqlite3_bind_text(s, 1, text, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(s, 2, i * 25);
    sqlite3_bind_text(s, 3, text + 8, -1, SQLITE_TRANSIENT);
    sqlite3_step(s);
    sqlite3_reset(s);
  }
  sqlite3_finalize(s);
  show_rows("SELECT a, b, d, a || b FROM t", 3);
  int rows = 0;
  sqlite3_exec(db, "SELECT id, b, NULL, x'4142', d FROM t ORDER BY id", on_row, &rows,
               NULL);
  test_integer_reads();
  test_functions();
  printf("close %d\n", sqlite3_close(db));
  db = narrow;
}

int main(void) {
  sqlite3_open(":memory:", &db);
  test_parameters();
  test_named_parameters();
  test_limits();
  test_errors();
  test_changes();
  test_connections();
  test_functions();
  test_integer_reads();
  test_conversions();
  kept = NULL;
  test_wide();
  printf("close %d\n", sqlite3_close(db));
  return 0;
}
