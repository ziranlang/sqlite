/* Sessions, changesets, changegroups and rebasers. The same program runs with the
 * native library and on ZX, and both must print the same. */
#include <assert.h>
#include <sqlite3.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  unsigned char *data;
  int size, at;
} Buffer;

static void run(sqlite3 *db, const char *sql) {
  char *error = NULL;
  int rc = sqlite3_exec(db, sql, NULL, NULL, &error);
  if (rc) {
    printf("%s: %d %s\n", sql, rc, error ? error : "");
  }
  sqlite3_free(error);
}

static void show(sqlite3 *db, const char *title, const char *sql) {
  sqlite3_stmt *s = NULL;
  assert(!sqlite3_prepare_v2(db, sql, -1, &s, NULL));
  printf("%s:", title);
  while (sqlite3_step(s) == SQLITE_ROW) {
    printf(" (");
    for (int i = 0; i < sqlite3_column_count(s); i++) {
      const unsigned char *text = sqlite3_column_text(s, i);
      printf("%s%s", i ? "," : "", text ? (const char *)text : "null");
    }
    printf(")");
  }
  printf("\n");
  sqlite3_finalize(s);
}

static sqlite3 *start(const char *rows) {
  sqlite3 *db = NULL;
  assert(!sqlite3_open(":memory:", &db));
  run(db, "CREATE TABLE t(id INTEGER PRIMARY KEY, name TEXT, size REAL);"
          "CREATE TABLE u(id INTEGER PRIMARY KEY, data BLOB)");
  run(db, rows);
  return db;
}

static void print_value(sqlite3_value *v) {
  const unsigned char *text = v ? sqlite3_value_text(v) : NULL;
  printf(" %s", !v ? "-" : text ? (const char *)text : "null");
}

static void print_changes(sqlite3_changeset_iter *i) {
  while (sqlite3changeset_next(i) == SQLITE_ROW) {
    const char *table = NULL;
    unsigned char *keys = NULL;
    int columns = 0, op = 0, indirect = 0, count = 0;
    assert(!sqlite3changeset_op(i, &table, &columns, &op, &indirect));
    assert(!sqlite3changeset_pk(i, &keys, &count) && count == columns);
    printf("  %s %s%s key %d%d",
           op == SQLITE_INSERT   ? "insert"
           : op == SQLITE_DELETE ? "delete"
                                 : "update",
           table, indirect ? " indirect" : "", keys[0], keys[1]);
    for (int c = 0; c < columns; c++) {
      sqlite3_value *before = NULL, *after = NULL;
      if (op != SQLITE_INSERT) {
        assert(!sqlite3changeset_old(i, c, &before));
      }
      if (op != SQLITE_DELETE) {
        assert(!sqlite3changeset_new(i, c, &after));
      }
      print_value(before);
      printf(" >");
      print_value(after);
    }
    printf("\n");
  }
}

static void print_set(const char *title, int size, void *data) {
  sqlite3_changeset_iter *i = NULL;
  printf("%s: %d bytes\n", title, size);
  assert(!sqlite3changeset_start(&i, size, data));
  print_changes(i);
  assert(!sqlite3changeset_finalize(i));
}

static int write_buffer(void *out, const void *data, int size) {
  Buffer *b = out;
  unsigned char *next = sqlite3_realloc(b->data, b->size + size);
  if (!next) {
    return SQLITE_NOMEM;
  }
  memcpy(next + b->size, data, (size_t)size);
  b->data = next;
  b->size += size;
  return SQLITE_OK;
}

static int read_buffer(void *in, void *data, int *size) {
  Buffer *b = in;
  int left = b->size - b->at;
  *size = *size > left ? left : *size > 100 ? 100 : *size;
  if (*size) {
    memcpy(data, b->data + b->at, (size_t)*size);
  }
  b->at += *size;
  return SQLITE_OK;
}

static int only_t(void *app, const char *table) {
  ++*(int *)app;
  return !strcmp(table, "t");
}

static int decide(void *app, int kind, sqlite3_changeset_iter *i) {
  const char *table = NULL;
  int columns = 0, op = 0;
  if (kind == SQLITE_CHANGESET_FOREIGN_KEY) {
    int count = -1;
    assert(!sqlite3changeset_fk_conflicts(i, &count));
    printf("  foreign keys %d\n", count);
    return SQLITE_CHANGESET_OMIT;
  }
  assert(!sqlite3changeset_op(i, &table, &columns, &op, NULL));
  printf("  conflict %d op %d on %s", kind, op, table);
  if (kind == SQLITE_CHANGESET_DATA || kind == SQLITE_CHANGESET_CONFLICT) {
    sqlite3_value *v = NULL;
    assert(!sqlite3changeset_conflict(i, 1, &v));
    printf(" there");
    print_value(v);
  }
  printf("\n");
  return kind == SQLITE_CHANGESET_NOTFOUND ? SQLITE_CHANGESET_OMIT : *(int *)app;
}

static const char *const rows =
    "INSERT INTO t VALUES(1, 'one', 1.5), (2, 'two', 2.5), (3, 'three', NULL);"
    "INSERT INTO u VALUES(1, x'0102')";

static void make_changes(sqlite3 *db) {
  run(db,
      "INSERT INTO t VALUES(4, 'four', 4); UPDATE t SET name = 'second' WHERE id = 2;"
      "DELETE FROM t WHERE id = 3; INSERT INTO u VALUES(2, x'ff')");
}

static void test_sessions(void) {
  sqlite3 *db = start(rows);
  sqlite3_session *s = NULL;
  int asked = 0, value = -1;
  assert(!sqlite3session_create(db, "main", &s));
  printf("enabled %d", sqlite3session_enable(s, -1));
  printf(" %d", sqlite3session_enable(s, 0));
  printf(" %d indirect %d", sqlite3session_enable(s, 1),
         sqlite3session_indirect(s, -1));
  assert(!sqlite3session_object_config(s, SQLITE_SESSION_OBJCONFIG_SIZE, &value));
  value = 1;
  assert(!sqlite3session_object_config(s, SQLITE_SESSION_OBJCONFIG_SIZE, &value));
  printf(" sized %d empty %d\n", value, sqlite3session_isempty(s));
  sqlite3session_table_filter(s, only_t, &asked);
  assert(!sqlite3session_attach(s, NULL));
  make_changes(db);
  assert(sqlite3session_indirect(s, 1) == 1);
  run(db, "INSERT INTO t VALUES(5, NULL, 5)");
  int size = 0, patch_size = 0;
  void *data = NULL, *patch = NULL;
  assert(!sqlite3session_changeset(s, &size, &data));
  printf("asked %d empty %d memory %d estimate %d\n", asked, sqlite3session_isempty(s),
         sqlite3session_memory_used(s) > 0, sqlite3session_changeset_size(s) >= size);
  print_set("changeset", size, data);
  assert(!sqlite3session_patchset(s, &patch_size, &patch));
  print_set("patchset", patch_size, patch);

  Buffer stream = {0};
  assert(!sqlite3session_changeset_strm(s, write_buffer, &stream));
  printf("stream %d", stream.size == size && !memcmp(stream.data, data, (size_t)size));
  sqlite3_free(stream.data);
  stream = (Buffer){0};
  assert(!sqlite3session_patchset_strm(s, write_buffer, &stream));
  printf(" patch %d\n",
         stream.size == patch_size && !memcmp(stream.data, patch, (size_t)patch_size));
  sqlite3_free(stream.data);
  sqlite3session_delete(s);

  assert(!sqlite3session_create(db, "main", &s));
  char *error = NULL;
  int rc = sqlite3session_diff(s, "absent", "t", &error);
  printf("diff %d %s\n", rc, error ? error : "-");
  sqlite3_free(error);
  assert(!sqlite3session_attach(s, "t"));
  run(db, "CREATE TEMP TABLE t(id INTEGER PRIMARY KEY, name TEXT, size REAL);"
          "INSERT INTO temp.t VALUES(1, 'one', 1.5), (2, 'changed', 0)");
  rc = sqlite3session_diff(s, "temp", "t", &error);
  printf("diff %d %s\n", rc, error ? error : "-");
  sqlite3_free(error);
  void *difference = NULL;
  assert(!sqlite3session_changeset(s, &size, &difference));
  print_set("difference", size, difference);
  sqlite3_free(difference);
  sqlite3session_delete(s);
  sqlite3_free(data);
  sqlite3_free(patch);
  assert(!sqlite3_close(db));
}

/* The changes of a script as a changeset. */
static void *record(const char *before, const char *sql, int *size) {
  sqlite3 *db = start(before);
  sqlite3_session *s = NULL;
  void *data = NULL;
  assert(!sqlite3session_create(db, "main", &s) && !sqlite3session_attach(s, NULL));
  run(db, sql);
  assert(!sqlite3session_changeset(s, size, &data));
  sqlite3session_delete(s);
  assert(!sqlite3_close(db));
  return data;
}

static void test_apply(void) {
  int size = 0, back = 0, asked = 0, replace = SQLITE_CHANGESET_REPLACE;
  void *data = record(rows,
                      "INSERT INTO t VALUES(4, 'four', 4);"
                      "UPDATE t SET name = 'second' WHERE id = 2;"
                      "DELETE FROM t WHERE id = 3; INSERT INTO u VALUES(2, x'ff')",
                      &size);
  void *inverse = NULL;
  const char *all = "SELECT * FROM t";
  sqlite3 *db = start(rows);
  assert(!sqlite3changeset_apply(db, size, data, NULL, decide, &replace));
  show(db, "applied", all);
  assert(!sqlite3changeset_invert(size, data, &back, &inverse));
  assert(!sqlite3changeset_apply(db, back, inverse, NULL, decide, &replace));
  show(db, "reversed", all);
  assert(!sqlite3changeset_apply(db, size, data, only_t, decide, &asked));
  printf("asked %d", asked);
  show(db, "", "SELECT count(*) FROM u");
  assert(!sqlite3_close(db));

  /* Conflicts of each kind */
  db = start("INSERT INTO t VALUES(2, 'mine', 2.5), (4, 'taken', 0)");
  void *rebase = NULL;
  int rebase_size = 0;
  assert(!sqlite3changeset_apply_v2(db, size, data, NULL, decide, &replace, &rebase,
                                    &rebase_size, 0));
  printf("rebase buffer %d %d\n", rebase_size > 0, rebase != NULL);
  show(db, "replaced", all);
  assert(!sqlite3_close(db));
  db = start("INSERT INTO t VALUES(2, 'mine', 2.5), (4, 'taken', 0)");
  int abort = SQLITE_CHANGESET_ABORT;
  printf("abort %d\n", sqlite3changeset_apply(db, size, data, NULL, decide, &abort));
  show(db, "kept", all);
  assert(!sqlite3_close(db));

  /* The same through streams */
  Buffer in = {data, size, 0}, out = {0};
  db = start(rows);
  assert(!sqlite3changeset_apply_strm(db, read_buffer, &in, NULL, decide, &replace));
  show(db, "streamed", all);
  in.at = 0;
  assert(!sqlite3changeset_apply_v2_strm(db, read_buffer, &in, NULL, decide, &replace,
                                         NULL, NULL, SQLITE_CHANGESETAPPLY_INVERT));
  show(db, "inverted", all);
  assert(!sqlite3_close(db));
  in.at = 0;
  assert(!sqlite3changeset_invert_strm(read_buffer, &in, write_buffer, &out));
  printf("inverse stream %d\n",
         out.size == back && !memcmp(out.data, inverse, (size_t)back));

  sqlite3_changeset_iter *i = NULL;
  in.at = 0;
  assert(!sqlite3changeset_start_strm(&i, read_buffer, &in));
  print_changes(i);
  assert(!sqlite3changeset_finalize(i));
  in.at = 0;
  assert(!sqlite3changeset_start_v2_strm(&i, read_buffer, &in,
                                         SQLITE_CHANGESETSTART_INVERT));
  printf("inverted stream\n");
  print_changes(i);
  assert(!sqlite3changeset_finalize(i));
  assert(!sqlite3changeset_start_v2(&i, size, data, SQLITE_CHANGESETSTART_INVERT));
  printf("inverted\n");
  print_changes(i);
  assert(!sqlite3changeset_finalize(i));

  int more_size = 0, both_size = 0;
  void *more =
      record(rows, "UPDATE t SET size = 9 WHERE id = 1; DELETE FROM t WHERE id = 2",
             &more_size);
  void *both = NULL;
  assert(!sqlite3changeset_concat(size, data, more_size, more, &both_size, &both));
  print_set("joined", both_size, both);
  Buffer a = {data, size, 0}, b = {more, more_size, 0}, joined = {0};
  assert(!sqlite3changeset_concat_strm(read_buffer, &a, read_buffer, &b, write_buffer,
                                       &joined));
  printf("joined stream %d\n",
         joined.size == both_size && !memcmp(joined.data, both, (size_t)both_size));
  sqlite3_free(joined.data);
  sqlite3_free(both);
  sqlite3_free(more);
  sqlite3_free(out.data);
  sqlite3_free(rebase);
  sqlite3_free(inverse);
  sqlite3_free(data);
}

static void test_foreign_keys(void) {
  int size = 0, omit = SQLITE_CHANGESET_OMIT;
  const char *tables = "CREATE TABLE p(id INTEGER PRIMARY KEY);"
                       "CREATE TABLE c(id INTEGER PRIMARY KEY, p REFERENCES p(id));"
                       "INSERT INTO p VALUES(1)";
  void *data = record(tables, "DELETE FROM p WHERE id = 1", &size);
  sqlite3 *db = start(tables);
  run(db, "PRAGMA foreign_keys = 1; INSERT INTO c VALUES(1, 1)");
  assert(!sqlite3changeset_apply(db, size, data, NULL, decide, &omit));
  show(db, "parents", "SELECT count(*) FROM p");
  sqlite3_free(data);
  assert(!sqlite3_close(db));
}

static void test_groups(void) {
  int a_size = 0, b_size = 0, size = 0;
  void *a = record(rows, "INSERT INTO t VALUES(8, 'eight', 8)", &a_size);
  void *b = record("INSERT INTO t VALUES(8, 'eight', 8)",
                   "DELETE FROM t WHERE id = 8;"
                   "INSERT INTO u VALUES(6, x'01')",
                   &b_size);
  void *data = NULL;
  sqlite3_changegroup *g = NULL;
  assert(!sqlite3changegroup_new(&g));
  assert(!sqlite3changegroup_add(g, a_size, a) &&
         !sqlite3changegroup_add(g, b_size, b));
  assert(!sqlite3changegroup_output(g, &size, &data));
  print_set("group", size, data);
  Buffer out = {0};
  assert(!sqlite3changegroup_output_strm(g, write_buffer, &out));
  printf("group stream %d\n",
         out.size == size && !memcmp(out.data, data, (size_t)size));
  sqlite3changegroup_delete(g);
  sqlite3_free(out.data);
  sqlite3_free(data);

  /* A schema with one more column widens older changes. */
  sqlite3 *db = start(rows);
  run(db, "ALTER TABLE t ADD COLUMN extra DEFAULT 'added'");
  Buffer in = {a, a_size, 0};
  assert(!sqlite3changegroup_new(&g) && !sqlite3changegroup_schema(g, db, "main"));
  assert(!sqlite3changegroup_add_strm(g, read_buffer, &in));
  sqlite3_changeset_iter *i = NULL;
  assert(!sqlite3changeset_start(&i, b_size, b));
  while (sqlite3changeset_next(i) == SQLITE_ROW) {
    const char *table = NULL;
    int columns = 0, op = 0;
    assert(!sqlite3changeset_op(i, &table, &columns, &op, NULL));
    if (!strcmp(table, "u")) {
      assert(!sqlite3changegroup_add_change(g, i));
    }
  }
  assert(!sqlite3changeset_finalize(i));
  assert(!sqlite3changegroup_output(g, &size, &data));
  print_set("widened", size, data);
  sqlite3changegroup_delete(g);
  sqlite3_free(data);
  sqlite3_free(a);
  sqlite3_free(b);
  assert(!sqlite3_close(db));
}

static void test_rebaser(void) {
  int theirs_size = 0, mine_size = 0, rebase_size = 0, size = 0;
  int replace = SQLITE_CHANGESET_REPLACE;
  void *theirs =
      record(rows, "UPDATE t SET name = 'theirs' WHERE id = 1", &theirs_size);
  void *mine =
      record(rows, "UPDATE t SET name = 'mine', size = 7 WHERE id = 1", &mine_size);
  void *rebase = NULL, *data = NULL;
  sqlite3 *db = start(rows);
  run(db, "UPDATE t SET name = 'mine', size = 7 WHERE id = 1");
  assert(!sqlite3changeset_apply_v2(db, theirs_size, theirs, NULL, decide, &replace,
                                    &rebase, &rebase_size, 0));
  show(db, "after theirs", "SELECT * FROM t WHERE id = 1");
  assert(!sqlite3_close(db));
  sqlite3_rebaser *r = NULL;
  assert(!sqlite3rebaser_create(&r));
  assert(!sqlite3rebaser_configure(r, rebase_size, rebase));
  assert(!sqlite3rebaser_rebase(r, mine_size, mine, &size, &data));
  print_set("mine", mine_size, mine);
  print_set("rebased", size, data);
  Buffer in = {mine, mine_size, 0}, out = {0};
  assert(!sqlite3rebaser_rebase_strm(r, read_buffer, &in, write_buffer, &out));
  printf("rebased stream %d\n",
         out.size == size && !memcmp(out.data, data, (size_t)size));
  sqlite3rebaser_delete(r);
  sqlite3_free(out.data);
  sqlite3_free(data);
  sqlite3_free(rebase);
  sqlite3_free(theirs);
  sqlite3_free(mine);
}

int main(void) {
  int size = -1;
  assert(!sqlite3session_config(SQLITE_SESSION_CONFIG_STRMSIZE, &size));
  printf("stream size %d", size);
  size = 64;
  assert(!sqlite3session_config(SQLITE_SESSION_CONFIG_STRMSIZE, &size));
  printf(" %d\n", size);
  test_sessions();
  test_apply();
  test_foreign_keys();
  test_groups();
  test_rebaser();
  return 0;
}
