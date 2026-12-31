#include <sqlite3.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int row(void *p, int n, char **values, char **names) {
  assert(n == 2 && !strcmp(names[0], "v") && !strcmp(values[0], "42") && !values[1]);
  ++*(int *)p;
  return 0;
}

static void count_release(void *value) {
  ++*(int *)value;
}

static void release_statement(void *value) {
  sqlite3_stmt **stmt = value;
  assert(sqlite3_finalize(*stmt) == SQLITE_OK);
  *stmt = NULL;
}

static void database_config(void) {
  sqlite3 *a = NULL, *b = NULL;
  assert(!sqlite3_open(":memory:", &a));
  assert(!sqlite3_open(":memory:", &b));
  int current = 42;
  assert(sqlite3_db_config(a, -1, 1, &current) == SQLITE_ERROR && current == 42);
  assert(sqlite3_db_config(a, SQLITE_DBCONFIG_MAX + 1, 0, &current) == SQLITE_ERROR);
  assert(current == 42);
#ifndef NATIVE_REFERENCE
  assert(sqlite3_db_config(a, SQLITE_DBCONFIG_MAINDBNAME, 0, &current) == SQLITE_ERROR);
  assert(sqlite3_db_config(a, SQLITE_DBCONFIG_LOOKASIDE, 0, &current) == SQLITE_ERROR);
  assert(current == 42);
#endif
  for (int op = SQLITE_DBCONFIG_ENABLE_FKEY; op <= SQLITE_DBCONFIG_MAX; ++op) {
    int initial = -1;
    assert(!sqlite3_db_config(a, op, -7, &initial));
    assert(initial == 0 || initial == 1);
    current = 42;
#ifndef NATIVE_REFERENCE
    if (op == SQLITE_DBCONFIG_DEFENSIVE ||
        op == SQLITE_DBCONFIG_ENABLE_LOAD_EXTENSION ||
        op == SQLITE_DBCONFIG_ENABLE_FTS3_TOKENIZER) {
      assert(initial == (op == SQLITE_DBCONFIG_DEFENSIVE));
      assert(sqlite3_db_config(a, op, !initial, &current) == SQLITE_AUTH);
      assert(current == 42);
      assert(!sqlite3_db_config(a, op, -1, &current) && current == initial);
      assert(!sqlite3_db_config(a, op, initial, NULL));
      continue;
    }
#endif
    assert(!sqlite3_db_config(a, op, 9, &current) && current == 1);
    assert(!sqlite3_db_config(a, op, -5, &current) && current == 1);
    assert(!sqlite3_db_config(a, op, 0, &current) && current == 0);
    assert(!sqlite3_db_config(a, op, -1, &current) && current == 0);
    assert(!sqlite3_db_config(a, op, initial, NULL));
    assert(!sqlite3_db_config(a, op, -1, &current) && current == initial);
  }
  const char *schema = "create table p(id integer primary key);"
                       "create table c(id references p(id))";
  const char *insert = "insert into c values(1)";
  assert(!sqlite3_exec(a, schema, NULL, NULL, NULL));
  assert(!sqlite3_exec(b, schema, NULL, NULL, NULL));
  assert(!sqlite3_db_config(b, SQLITE_DBCONFIG_ENABLE_FKEY, 0, NULL));
  assert(!sqlite3_db_config(a, SQLITE_DBCONFIG_ENABLE_FKEY, 2, &current) && current);
  assert(!sqlite3_db_config(b, SQLITE_DBCONFIG_ENABLE_FKEY, -1, &current) && !current);
  assert(sqlite3_exec(a, insert, NULL, NULL, NULL) == SQLITE_CONSTRAINT);
  assert(!sqlite3_exec(b, insert, NULL, NULL, NULL));
  assert(!sqlite3_db_config(a, SQLITE_DBCONFIG_ENABLE_FKEY, 0, NULL));
  assert(!sqlite3_exec(a, insert, NULL, NULL, NULL));
#ifndef NATIVE_REFERENCE
  assert(sqlite3_exec(a, "attach ':memory:' as other", NULL, NULL, NULL) ==
         SQLITE_AUTH);
  assert(!sqlite3_exec(a, "pragma temp_store=MeMoRy", NULL, NULL, NULL));
  assert(!sqlite3_exec(a, "pragma temp_store=2", NULL, NULL, NULL));
  assert(sqlite3_exec(a, "pragma temp_store=0", NULL, NULL, NULL) == SQLITE_AUTH);
  assert(sqlite3_exec(a, "pragma temp_store=1", NULL, NULL, NULL) == SQLITE_AUTH);
  assert(sqlite3_exec(a, "pragma temp_store_directory='/tmp'", NULL, NULL, NULL) ==
         SQLITE_AUTH);
  assert(sqlite3_exec(a, "pragma temp_store=file", NULL, NULL, NULL) == SQLITE_AUTH);
#endif
  assert(!sqlite3_close(a));
  assert(!sqlite3_close(b));
}

static void client_data(void) {
  sqlite3 *a = NULL, *b = NULL;
  sqlite3_stmt *stmt = NULL;
  int first = 0, second = 0, other = 0;
  char key[] = "client";
  assert(!sqlite3_open(":memory:", &a));
  assert(!sqlite3_open(":memory:", &b));
  assert(!sqlite3_get_clientdata(a, key));
  assert(!sqlite3_set_clientdata(a, key, &first, count_release));
  assert(!sqlite3_set_clientdata(b, key, &other, count_release));
  key[0] = 'C';
  assert(!sqlite3_get_clientdata(a, key));
  assert(sqlite3_get_clientdata(a, "client") == &first);
  assert(!sqlite3_set_clientdata(a, key, &other, NULL));
  assert(!sqlite3_set_clientdata(a, "client", &second, count_release));
  assert(first == 1 && second == 0 && other == 0);
  assert(sqlite3_get_clientdata(a, "client") == &second);
  assert(sqlite3_get_clientdata(b, "client") == &other);
  assert(!sqlite3_set_clientdata(a, key, NULL, count_release));
  assert(!sqlite3_get_clientdata(a, key));
  assert(!sqlite3_set_clientdata(a, "unknown", NULL, count_release));
  assert(!sqlite3_prepare_v2(a, "SELECT 1", -1, &stmt, NULL));
  assert(sqlite3_close(a) == SQLITE_BUSY && !second);
  assert(sqlite3_get_clientdata(a, "client") == &second);
  assert(!sqlite3_close_v2(a) && second == 1);
  assert(!sqlite3_finalize(stmt) && second == 1);
  assert(!sqlite3_set_clientdata(b, "client", NULL, NULL) && other == 1);
  assert(!sqlite3_prepare_v2(b, "SELECT 2", -1, &stmt, NULL));
  assert(!sqlite3_set_clientdata(b, "", &stmt, release_statement));
  assert(!sqlite3_close_v2(b) && !stmt && first == 1 && other == 1);
}

static void engine_counters(void) {
  sqlite3_int64 current = -1, peak = -1;
  int used = -1, high = -1;
  assert(!sqlite3_status64(SQLITE_STATUS_MEMORY_USED, &current, &peak, 0));
  assert(current >= 0 && peak >= current);
  assert(current == sqlite3_memory_used() && peak == sqlite3_memory_highwater(0));
  assert(!sqlite3_status(SQLITE_STATUS_MEMORY_USED, &used, &high, 1));
  assert(used == current && high == peak && sqlite3_memory_highwater(0) == current);
  assert(sqlite3_memory_highwater(1) == current);
  for (int op = SQLITE_STATUS_MEMORY_USED; op <= SQLITE_STATUS_MALLOC_COUNT; op++) {
    assert(!sqlite3_status(op, &used, &high, 0));
    assert(!sqlite3_status64(op, &current, &peak, 1));
    assert(used == current && high == peak);
  }
  used = high = -7;
  current = peak = -9;
  assert(sqlite3_status(-1, &used, &high, 0) == SQLITE_MISUSE);
  assert(sqlite3_status64(10, &current, &peak, 1) == SQLITE_MISUSE);
  assert(used == -7 && high == -7 && current == -9 && peak == -9);
  assert(sqlite3_release_memory(4096) >= 0);
}

static void engine_info(void) {
  sqlite3 *db = NULL;
  sqlite3_stmt *s = NULL;
  assert(!sqlite3_open(":memory:", &db));
  assert(!sqlite3_system_errno(db));
  engine_counters();
  const char *main_name = sqlite3_db_name(db, 0);
  assert(main_name && !strcmp(main_name, "main"));
  assert(!sqlite3_db_name(db, -1) && !sqlite3_db_name(db, 2147483647));
  assert(!sqlite3_exec(db, "create temp table t(x)", NULL, NULL, NULL));
  assert(!strcmp(sqlite3_db_name(db, 1), "temp") && !strcmp(main_name, "main"));
  const char *version = sqlite3_libversion();
  const char *source = sqlite3_sourceid();
  assert(!sqlite3_prepare_v2(db, "select sqlite_version(),sqlite_source_id()", -1, &s,
                             NULL));
  assert(sqlite3_step(s) == SQLITE_ROW);
  assert(!strcmp(version, (const char *)sqlite3_column_text(s, 0)));
  assert(!strcmp(source, (const char *)sqlite3_column_text(s, 1)));
  assert(!sqlite3_finalize(s));
  int number = 0;
  const char *p = version;
  for (int part = 0; part < 3; part++) {
    int component = 0;
    while (*p >= '0' && *p <= '9') {
      component = component * 10 + *p++ - '0';
    }
    number = number * 1000 + component;
    if (part != 2) {
      assert(*p++ == '.');
    }
  }
  assert(sqlite3_libversion_number() == number);
  assert(!sqlite3_compileoption_get(-1));
  assert(!sqlite3_compileoption_used("ZIRAN_UNKNOWN_OPTION"));
  const char *first = sqlite3_compileoption_get(0);
  assert(first && sqlite3_compileoption_used(first));
  assert(sqlite3_compileoption_used("SQLITE_THREADSAFE"));
  int found = 0;
  for (int i = 0;; i++) {
    const char *opt = sqlite3_compileoption_get(i);
    if (!opt) {
      break;
    }
    assert(sqlite3_compileoption_used(opt));
    if (!strncmp(opt, "THREADSAFE=", 11)) {
      found = 1;
      assert(sqlite3_threadsafe() == opt[11] - '0');
    }
  }
  assert(found && !strcmp(first, sqlite3_compileoption_get(0)));
  unsigned short sql[] = {'s', 'e', 'l', 'e', 'c', 't', ' ', 39, 0x3bb, 39, ';', 0};
  assert(sqlite3_complete16(sql) == 1);
  sql[10] = 0;
  assert(sqlite3_complete16(sql) == 0);
  assert(sqlite3_exec(db, "select λ", NULL, NULL, NULL) == SQLITE_ERROR);
  const unsigned short *msg = sqlite3_errmsg16(db);
  assert(msg);
  while (*msg && *msg != 0x3bb) {
    msg++;
  }
  assert(*msg == 0x3bb);
  assert(!sqlite3_close(db));
#ifndef NATIVE_REFERENCE
  assert(sqlite3_open("relative", &db) == SQLITE_CANTOPEN);
  msg = sqlite3_errmsg16(db);
  assert(msg && msg[0] == 'u' && msg[1] == 'n');
  assert(!sqlite3_close(db));
#endif
}

static void connection_state(void) {
  sqlite3 *db = NULL;
  sqlite3_stmt *s = NULL, *other = NULL;
  const char *tail = NULL;
  assert(!sqlite3_open(":memory:", &db));
  assert(sqlite3_get_autocommit(db));
  assert(!sqlite3_exec(db, "create table q(x BLOB unique); begin", NULL, NULL, NULL));
  assert(!sqlite3_get_autocommit(db));
  assert(!sqlite3_prepare_v3(db, "insert into q(rowid,x) values(:key,?3);more", -1,
                             SQLITE_PREPARE_PERSISTENT, &s, &tail));
  assert(!strcmp(tail, "more") && !sqlite3_stmt_readonly(s));
  assert(sqlite3_db_handle(s) == db && sqlite3_next_stmt(db, NULL) == s);
  assert(sqlite3_bind_parameter_count(s) == 3);
  const char *key = sqlite3_bind_parameter_name(s, 1);
  assert(!strcmp(key, ":key") && !sqlite3_bind_parameter_name(s, 2));
  assert(!strcmp(sqlite3_bind_parameter_name(s, 3), "?3"));
  assert(!sqlite3_bind_parameter_name(s, 4));
  assert(!sqlite3_bind_int64(s, 1, 9007199254740993LL));
  assert(!sqlite3_bind_zeroblob(s, 3, 7));
  assert(!strcmp(sqlite3_sql(s), "insert into q(rowid,x) values(:key,?3);"));
  char *expanded = sqlite3_expanded_sql(s);
  assert(expanded && strstr(expanded, "9007199254740993"));
  sqlite3_free(expanded);
  assert(sqlite3_step(s) == SQLITE_DONE && !strcmp(key, ":key"));
  assert(sqlite3_last_insert_rowid(db) == 9007199254740993LL);
  assert(sqlite3_changes(db) == 1 && sqlite3_changes64(db) == 1);
  assert(!sqlite3_exec(db, "insert into q values(NULL)", NULL, NULL, NULL));
  assert(sqlite3_total_changes(db) == 2 && sqlite3_total_changes64(db) == 2);
  assert(!sqlite3_prepare_v2(db, "select x,1 from q order by rowid", -1, &other, NULL));
  assert(sqlite3_next_stmt(db, other) == s && !sqlite3_next_stmt(db, s));
  assert(!sqlite3_finalize(s));
  assert(sqlite3_stmt_readonly(other) && !sqlite3_stmt_busy(other));
  assert(!sqlite3_data_count(other) && !sqlite3_stmt_isexplain(other));
  const char *decl = sqlite3_column_decltype(other, 0);
  assert(!strcmp(decl, "BLOB"));
  assert(!sqlite3_column_decltype(other, 1));
  assert(sqlite3_step(other) == SQLITE_ROW && sqlite3_stmt_busy(other));
  assert(sqlite3_data_count(other) == 2 && sqlite3_column_bytes(other, 0) == 7);
  assert(!strcmp(decl, "BLOB"));
  assert(sqlite3_stmt_status(other, SQLITE_STMTSTATUS_VM_STEP, 1) > 0);
  assert(!sqlite3_stmt_status(other, SQLITE_STMTSTATUS_VM_STEP, 0));
  assert(!sqlite3_finalize(other) && !sqlite3_next_stmt(db, NULL));
  assert(!sqlite3_prepare_v2(db, "select * from q", -1, &s, NULL));
  assert(!strcmp(sqlite3_column_name(s, 0), "x"));
  assert(!sqlite3_exec(db, "alter table q rename column x to y", NULL, NULL, NULL));
  assert(sqlite3_step(s) == SQLITE_ROW && !strcmp(sqlite3_column_name(s, 0), "y"));
  assert(!sqlite3_finalize(s));
  assert(!sqlite3_extended_result_codes(db, 1));
  assert(sqlite3_exec(db, "insert into q values(zeroblob(7))", NULL, NULL, NULL) ==
         SQLITE_CONSTRAINT_UNIQUE);
  assert(sqlite3_extended_errcode(db) == SQLITE_CONSTRAINT_UNIQUE);
  assert(!sqlite3_exec(db, "rollback", NULL, NULL, NULL) && sqlite3_get_autocommit(db));
  assert(sqlite3_prepare_v2(db, "select from", -1, &s, NULL) == SQLITE_ERROR);
  assert(sqlite3_error_offset(db) == 7);
  assert(!sqlite3_prepare_v2(db, "explain select 1", -1, &s, NULL));
  assert(sqlite3_stmt_isexplain(s) == 1);
  assert(!sqlite3_close_v2(db));
  assert(sqlite3_step(s) == SQLITE_ROW);
  assert(!sqlite3_finalize(s));
}

static void incremental_blobs(void) {
  sqlite3 *db = NULL;
  sqlite3_blob *b = NULL;
  sqlite3_stmt *s = NULL;
  char data[5] = "abcd";
  assert(!sqlite3_open(":memory:", &db));
  assert(!sqlite3_exec(db,
                       "create table t(x); insert into t(rowid,x) values"
                       "(9007199254740993,zeroblob(5)),(-2,'abc'),(3,NULL);begin",
                       NULL, NULL, NULL));
  assert(sqlite3_blob_open(db, "main", "t", "x", 3, 0, &b) == SQLITE_ERROR && !b);
  assert(!sqlite3_blob_open(db, "main", "t", "x", 9007199254740993LL, 1, &b));
  assert(sqlite3_close(db) == SQLITE_BUSY);
  assert(sqlite3_blob_bytes(b) == 5);
  assert(!sqlite3_blob_write(b, "\377\0x", 3, 2));
  assert(sqlite3_blob_write(b, "xx", 2, 4) == SQLITE_ERROR);
  assert(sqlite3_blob_read(b, data, 1, -1) == SQLITE_ERROR && data[0] == 'a');
  assert(!sqlite3_blob_read(b, data, 0, 5));
  assert(!sqlite3_blob_read(b, data + 1, 3, 2) && !memcmp(data, "a\377\0x", 4));
  assert(!sqlite3_blob_reopen(b, -2) && sqlite3_blob_bytes(b) == 3);
  assert(!sqlite3_blob_write(b, "z", 1, 0));
  assert(!sqlite3_blob_close(b) && !sqlite3_get_autocommit(db));
  assert(!sqlite3_exec(db, "rollback", NULL, NULL, NULL));
  assert(!sqlite3_blob_open(db, "main", "t", "x", -2, 0, &b));
  assert(!sqlite3_blob_read(b, data, 3, 0) && !memcmp(data, "abc", 3));
  assert(sqlite3_blob_write(b, "z", 1, 0) == SQLITE_READONLY);
  assert(sqlite3_blob_reopen(b, 42) == SQLITE_ERROR);
  assert(sqlite3_blob_bytes(b) == 0);
  assert(sqlite3_blob_read(b, data, 1, 0) == SQLITE_ABORT);
  assert(!sqlite3_blob_close(b) && !sqlite3_blob_close(NULL));
  assert(!sqlite3_blob_open(db, "main", "t", "x", -2, 1, &b));
  assert(!sqlite3_exec(db, "update t set x='xyz' where rowid=-2", NULL, NULL, NULL));
  assert(sqlite3_blob_read(b, data, 1, 0) == SQLITE_ABORT);
  assert(!sqlite3_blob_close(b));
  assert(!sqlite3_blob_open(db, "main", "t", "x", -2, 1, &b));
  assert(!sqlite3_blob_write(b, "q", 1, 1));
  assert(!sqlite3_blob_close(b));
  assert(!sqlite3_blob_open(db, "main", "t", "x", -2, 0, &b));
  assert(!sqlite3_prepare_v2(db, "select 1", -1, &s, NULL));
  assert(!sqlite3_close_v2(db));
  assert(!sqlite3_finalize(s));
  assert(!sqlite3_blob_read(b, data, 3, 0) && !memcmp(data, "xqz", 3));
  assert(!sqlite3_blob_close(b));
}

static void column_values(void) {
  sqlite3 *db = NULL;
  sqlite3_stmt *s = NULL;
  assert(!sqlite3_open(":memory:", &db));
  assert(!sqlite3_prepare_v2(
      db, "select ?1, '42.5', x'ff0078', NULL, 'Aé', '', 9007199254740993", -1, &s,
      NULL));
  assert(!sqlite3_bind_int(s, 1, -17));
  assert(sqlite3_step(s) == SQLITE_ROW);
  sqlite3_value *v = sqlite3_value_dup(sqlite3_column_value(s, 0));
  assert(v && sqlite3_value_frombind(v) && !sqlite3_value_nochange(v));
  assert(sqlite3_value_type(v) == SQLITE_INTEGER && sqlite3_value_int(v) == -17);
  assert(!sqlite3_value_subtype(v) &&
         !strcmp((const char *)sqlite3_value_text(v), "-17"));
  sqlite3_value_free(v);
  v = sqlite3_value_dup(sqlite3_column_value(s, 1));
  assert(sqlite3_value_type(v) == SQLITE_TEXT &&
         sqlite3_value_encoding(v) == SQLITE_UTF8);
  assert(sqlite3_value_numeric_type(v) == SQLITE_FLOAT &&
         sqlite3_value_double(v) == 42.5);
  sqlite3_value_free(v);
  sqlite3_value *binary = sqlite3_value_dup(sqlite3_column_value(s, 2));
  v = sqlite3_value_dup(sqlite3_column_value(s, 3));
  assert(v && sqlite3_value_type(v) == SQLITE_NULL && !sqlite3_value_text(v));
  assert(!sqlite3_value_blob(v) && !sqlite3_value_bytes(v));
  sqlite3_value_free(v);
  v = sqlite3_value_dup(sqlite3_column_value(s, 4));
  assert(!memcmp(sqlite3_value_text16le(v), "A\0\351\0\0\0", 6));
  assert(!memcmp(sqlite3_value_text16be(v), "\0A\0\351\0\0", 6));
  assert(sqlite3_value_text16(v) && sqlite3_value_bytes16(v) == 4);
  assert(!memcmp(sqlite3_value_text(v), "A\303\251", 4));
  sqlite3_value_free(v);
  v = sqlite3_value_dup(sqlite3_column_value(s, 5));
  assert(sqlite3_value_text(v) && !sqlite3_value_bytes(v));
  sqlite3_value_free(v);
  v = sqlite3_value_dup(sqlite3_column_value(s, 6));
  assert(sqlite3_step(s) == SQLITE_DONE);
  assert(!sqlite3_reset(s) && sqlite3_step(s) == SQLITE_ROW);
  assert(sqlite3_column_value(s, 0));
  assert(!sqlite3_close_v2(db) && !sqlite3_finalize(s));
  assert(sqlite3_value_int64(v) == 9007199254740993LL);
  sqlite3_value_free(v);
  assert(sqlite3_value_bytes(binary) == 3 &&
         !memcmp(sqlite3_value_blob(binary), "\377\0x", 3));
  sqlite3_value_free(binary);
  assert(!sqlite3_value_dup(NULL));
  sqlite3_value_free(NULL);
}

static void bound_null(void) {
  sqlite3 *db = NULL;
  sqlite3_stmt *stmt = NULL;
  assert(sqlite3_open_v2(":memory:", &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
                         NULL) == SQLITE_OK);
  assert(!strcmp(sqlite3_errstr(SQLITE_BUSY), "database is locked"));
  assert(sqlite3_sleep(1) >= 1);
  assert(!sqlite3_prepare_v2(db, "select ?1, ?1 is null", -1, &stmt, NULL));
  assert(sqlite3_column_count(stmt) == 2);
  assert(!sqlite3_bind_int(stmt, 1, 42));
  assert(!sqlite3_bind_null(stmt, 1));
  assert(sqlite3_step(stmt) == SQLITE_ROW);
  assert(sqlite3_column_type(stmt, 0) == SQLITE_NULL);
  assert(sqlite3_column_type(stmt, 1) == SQLITE_INTEGER);
  assert(sqlite3_column_int(stmt, 1) == 1);
  assert(!sqlite3_finalize(stmt));
  assert(!sqlite3_close(db));
}

static int scalar(sqlite3 *db, const char *sql) {
  sqlite3_stmt *s = NULL;
  assert(!sqlite3_prepare_v2(db, sql, -1, &s, NULL));
  assert(sqlite3_step(s) == SQLITE_ROW);
  int result = sqlite3_column_int(s, 0);
  assert(!sqlite3_finalize(s));
  return result;
}

static void database_images(void) {
  sqlite3 *src = NULL, *dest = NULL;
  sqlite3_int64 n = 0, size = 0;
  assert(!sqlite3_open(":memory:", &src));
  assert(!sqlite3_open(":memory:", &dest));
  assert(!sqlite3_exec(src, "create table t(x); insert into t values(x'ff0001')", NULL,
                       NULL, NULL));
  assert(!sqlite3_serialize(src, "main", &n, SQLITE_SERIALIZE_NOCOPY) && n > 0);
  unsigned char *image = sqlite3_serialize(src, NULL, &size, 0);
  assert(image && size == n && !memcmp(image, "SQLite format 3", 16));
  assert(!sqlite3_close(src));
  assert(!sqlite3_serialize(dest, "missing", &size, 0) && size == -1);
  assert(sqlite3_deserialize(dest, "temp", image, n, n, 0) == SQLITE_ERROR);
#ifndef NATIVE_REFERENCE
  assert(sqlite3_deserialize(dest, "main", image, -1, n, 0) == SQLITE_MISUSE);
  assert(sqlite3_deserialize(dest, "main", image, n, n - 1, 0) == SQLITE_MISUSE);
  assert(sqlite3_deserialize(dest, "main", image, n, 1LL << 40, 0) == SQLITE_TOOBIG);
  assert(sqlite3_deserialize(dest, "main", image, n, n,
                             SQLITE_DESERIALIZE_RESIZEABLE) == SQLITE_MISUSE);
#endif
  assert(!sqlite3_deserialize(dest, "main", image, n, n, 0));
  assert(scalar(dest, "select x=x'ff0001' from t") == 1);
#ifndef NATIVE_REFERENCE
  sqlite3_stmt *reader = NULL;
  assert(!sqlite3_prepare_v2(dest, "select x from t", -1, &reader, NULL));
  assert(sqlite3_step(reader) == SQLITE_ROW);
  unsigned char *busy = sqlite3_serialize(dest, "main", NULL, 0);
  assert(busy && sqlite3_deserialize(dest, "main", busy, n, n,
                                     SQLITE_DESERIALIZE_FREEONCLOSE) == SQLITE_BUSY);
  assert(!sqlite3_finalize(reader));
#endif
  assert(sqlite3_exec(dest, "insert into t values(zeroblob(32768))", NULL, NULL,
                      NULL) == SQLITE_FULL);
  assert(!sqlite3_exec(dest, "update t set x=47", NULL, NULL, NULL));
  assert(sqlite3_serialize(dest, "main", &size, SQLITE_SERIALIZE_NOCOPY) == image &&
         size == n);
  unsigned char *copy = sqlite3_serialize(dest, "main", NULL, 0);
  assert(copy && copy != image && !memcmp(copy, image, (size_t)n));
  sqlite3_stmt *pending = NULL;
  assert(!sqlite3_prepare_v2(dest, "update t set x=48", -1, &pending, NULL));
  assert(sqlite3_close(dest) == SQLITE_BUSY);
  assert(!sqlite3_close_v2(dest));
  assert(sqlite3_step(pending) == SQLITE_DONE);
  assert(!sqlite3_finalize(pending));
  assert(!sqlite3_open(":memory:", &dest));
  assert(!sqlite3_deserialize(dest, NULL, image, n, n, SQLITE_DESERIALIZE_READONLY));
  assert(scalar(dest, "select x from t") == 48);
  assert(sqlite3_serialize(dest, "main", NULL, SQLITE_SERIALIZE_NOCOPY) == image);
  assert(sqlite3_exec(dest, "delete from t", NULL, NULL, NULL) == SQLITE_READONLY);
  assert(!sqlite3_deserialize(dest, "main", copy, n, n,
                              SQLITE_DESERIALIZE_FREEONCLOSE |
                                  SQLITE_DESERIALIZE_RESIZEABLE));
  sqlite3_free(image);
  assert(scalar(dest, "select x from t") == 47);
#ifndef NATIVE_REFERENCE
  assert(sqlite3_exec(dest, "attach 'x' as other", NULL, NULL, NULL) == SQLITE_AUTH);
#endif
  assert(
      !sqlite3_exec(dest, "insert into t values(zeroblob(32768))", NULL, NULL, NULL));
  assert(sqlite3_serialize(dest, "main", &size, SQLITE_SERIALIZE_NOCOPY) && size > n);
  unsigned char *grown = sqlite3_serialize(dest, "main", &size, 0);
  assert(grown && !sqlite3_close(dest));
  assert(!sqlite3_open(":memory:", &dest));
  assert(!sqlite3_deserialize(dest, "main", grown, size, size,
                              SQLITE_DESERIALIZE_FREEONCLOSE));
  assert(scalar(dest, "select length(x) from t where rowid=2") == 32768);
  unsigned char *room = sqlite3_malloc64(size + 65536);
  assert(room);
  memcpy(room, sqlite3_serialize(dest, "main", NULL, SQLITE_SERIALIZE_NOCOPY),
         (size_t)size);
  assert(!sqlite3_deserialize(dest, "main", room, size, size + 65536, 0));
  assert(
      !sqlite3_exec(dest, "insert into t values(zeroblob(16384))", NULL, NULL, NULL));
  assert(sqlite3_serialize(dest, "main", &n, SQLITE_SERIALIZE_NOCOPY) == room);
  assert(n > size && n <= size + 65536);
  assert(!sqlite3_close(dest));
  sqlite3_free(room);
}

static void online_backup(void) {
  sqlite3 *src = NULL, *dest = NULL;
  assert(!sqlite3_open(":memory:", &src));
  assert(!sqlite3_open(":memory:", &dest));
  assert(!sqlite3_exec(
      src, "create table data(x); insert into data values(zeroblob(131072))", NULL,
      NULL, NULL));
  assert(!sqlite3_exec(dest, "create table old(x); insert into old values(7)", NULL,
                       NULL, NULL));
  assert(!sqlite3_backup_init(dest, "main", dest, "main"));
  assert(sqlite3_errcode(dest) == SQLITE_ERROR);
  assert(!sqlite3_backup_init(dest, "main", src, "missing"));
  assert(sqlite3_errcode(dest) == SQLITE_ERROR &&
         strstr(sqlite3_errmsg(dest), "missing"));
  assert(!sqlite3_backup_finish(NULL));
  sqlite3_backup *b = sqlite3_backup_init(dest, "main", src, "main");
  assert(b && sqlite3_backup_step(b, 1) == SQLITE_OK);
  assert(sqlite3_backup_pagecount(b) > 1 &&
         sqlite3_backup_remaining(b) == sqlite3_backup_pagecount(b) - 1);
  assert(!sqlite3_backup_finish(b));
  assert(scalar(dest, "select x from old") == 7);
  assert(!sqlite3_exec(src, "begin; insert into data values(1)", NULL, NULL, NULL));
  b = sqlite3_backup_init(dest, "main", src, "main");
  assert(b && sqlite3_backup_step(b, 1) == SQLITE_BUSY);
  assert(!sqlite3_exec(src, "rollback", NULL, NULL, NULL));
  assert(sqlite3_backup_step(b, 1) == SQLITE_OK);
  assert(!sqlite3_exec(src, "insert into data values(zeroblob(3))", NULL, NULL, NULL));
  assert(sqlite3_backup_step(b, -1) == SQLITE_DONE);
  assert(!sqlite3_backup_remaining(b) && sqlite3_backup_pagecount(b) > 1);
  assert(!sqlite3_backup_finish(b));
  assert(scalar(dest, "select sum(length(x)) from data") == 131075);
  b = sqlite3_backup_init(dest, "main", src, "main");
  assert(b && sqlite3_close(src) == SQLITE_BUSY);
  assert(!sqlite3_close_v2(src));
  assert(sqlite3_backup_step(b, -1) == SQLITE_DONE);
  assert(!sqlite3_backup_finish(b));
  assert(!sqlite3_close(dest));
}

static int released;

static void release_text(void *p) {
  assert(p);
  released++;
}

static void no_origin(sqlite3_stmt *s, int i) {
  assert(!sqlite3_column_database_name(s, i));
  assert(!sqlite3_column_table_name(s, i));
  assert(!sqlite3_column_origin_name(s, i));
  assert(!sqlite3_column_database_name16(s, i));
  assert(!sqlite3_column_table_name16(s, i));
  assert(!sqlite3_column_origin_name16(s, i));
}

static void scan_statistics(void) {
  sqlite3 *db = NULL;
  sqlite3_stmt *s = NULL;
  assert(!sqlite3_open(":memory:", &db));
  assert(!sqlite3_exec(db, "create table items(v); insert into items values(3),(1),(2)",
                       NULL, NULL, NULL));
  const char *sql = "select v from items where v>? order by v";
  assert(!sqlite3_prepare_v2(db, sql, -1, &s, NULL));
  assert(!sqlite3_bind_int(s, 1, 1));
  assert(!strcmp(sqlite3_column_name(s, 0), "v"));
  assert(sqlite3_step(s) == SQLITE_ROW && sqlite3_column_int(s, 0) == 2);
  assert(sqlite3_stmt_explain(s, 2) != SQLITE_OK);
  assert(sqlite3_column_int(s, 0) == 2);
  assert(sqlite3_step(s) == SQLITE_ROW && sqlite3_step(s) == SQLITE_DONE);
  sqlite3_int64 loops = -2, visits = -2, cycles = -2;
  double est = -2;
  int id = -1, parent = -1;
  const char *name = NULL, *plan = NULL, *sort = NULL;
  assert(!sqlite3_stmt_scanstatus(s, 0, SQLITE_SCANSTAT_NLOOP, &loops) && loops == 1);
  assert(!sqlite3_stmt_scanstatus(s, 0, SQLITE_SCANSTAT_NVISIT, &visits) &&
         visits == 3);
  assert(!sqlite3_stmt_scanstatus(s, 0, SQLITE_SCANSTAT_EST, &est) && est > 0);
  assert(!sqlite3_stmt_scanstatus(s, 0, SQLITE_SCANSTAT_NAME, &name) &&
         !strcmp(name, "items"));
  assert(!sqlite3_stmt_scanstatus(s, 0, SQLITE_SCANSTAT_EXPLAIN, &plan) &&
         strstr(plan, "SCAN items"));
  assert(!sqlite3_stmt_scanstatus(s, 0, SQLITE_SCANSTAT_SELECTID, &id) && id > 0);
  assert(!sqlite3_stmt_scanstatus(s, 0, SQLITE_SCANSTAT_PARENTID, &parent) &&
         parent == 0);
  assert(!sqlite3_stmt_scanstatus_v2(s, -1, SQLITE_SCANSTAT_NCYCLE, 0, &cycles) &&
         cycles >= -1);
  assert(sqlite3_stmt_scanstatus(s, 1, SQLITE_SCANSTAT_NVISIT, &visits) && visits == 3);
  assert(!sqlite3_stmt_scanstatus_v2(s, 1, SQLITE_SCANSTAT_EXPLAIN,
                                     SQLITE_SCANSTAT_COMPLEX, &sort));
  assert(sort && strstr(sort, "ORDER BY"));
  const char *missing = name;
  assert(!sqlite3_stmt_scanstatus_v2(s, 1, SQLITE_SCANSTAT_NAME,
                                     SQLITE_SCANSTAT_COMPLEX, &missing) &&
         !missing);
  assert(sqlite3_stmt_scanstatus_v2(s, 99, SQLITE_SCANSTAT_SELECTID,
                                    SQLITE_SCANSTAT_COMPLEX, &id) &&
         id > 0);
  sqlite3_stmt_scanstatus_reset(s);
  assert(!sqlite3_stmt_scanstatus(s, 0, SQLITE_SCANSTAT_NVISIT, &visits) && !visits);
  assert(!strcmp(name, "items") && strstr(plan, "SCAN items"));
  assert(!sqlite3_reset(s));
  assert(!sqlite3_stmt_explain(s, 2) && sqlite3_stmt_isexplain(s) == 2);
  assert(sqlite3_column_count(s) == 4 && !strcmp(sqlite3_column_name(s, 3), "detail"));
  assert(sqlite3_step(s) == SQLITE_ROW && sqlite3_column_int(s, 0) == id);
  assert(strstr((const char *)sqlite3_column_text(s, 3), "SCAN items"));
  assert(!sqlite3_reset(s));
  assert(!sqlite3_stmt_explain(s, 1) && sqlite3_stmt_isexplain(s) == 1);
  assert(sqlite3_column_count(s) == 8 && !strcmp(sqlite3_column_name(s, 1), "opcode"));
  assert(sqlite3_step(s) == SQLITE_ROW && sqlite3_column_text(s, 1));
  assert(!sqlite3_reset(s));
  assert(!sqlite3_stmt_explain(s, 0) && !sqlite3_stmt_isexplain(s));
  assert(!strcmp(sqlite3_sql(s), sql) && sqlite3_column_count(s) == 1);
  assert(sqlite3_step(s) == SQLITE_ROW && sqlite3_column_int(s, 0) == 2);
  assert(!sqlite3_finalize(s));
  assert(!sqlite3_close(db));
}

static void column_origins(void) {
  sqlite3 *db = NULL;
  sqlite3_stmt *s = NULL;
  assert(!sqlite3_open(":memory:", &db));
  assert(!sqlite3_exec(
      db,
      "create table café(id,clé); insert into café values(1,2),(2,3);"
      "create temp table tags(id,label); insert into tags values(1,'a'),(2,'b')",
      NULL, NULL, NULL));
  assert(
      !sqlite3_prepare_v2(db,
                          "select a.clé as renamed,b.label as renamed,a.id+1 as expr "
                          "from café a join tags b on a.id=b.id",
                          -1, &s, NULL));
  assert(!strcmp(sqlite3_column_name(s, 0), "renamed"));
  const char *schema = sqlite3_column_database_name(s, 0);
  const char *table = sqlite3_column_table_name(s, 0);
  const char *column = sqlite3_column_origin_name(s, 0);
  assert(!strcmp(schema, "main") && !strcmp(table, "café") && !strcmp(column, "clé"));
  assert(!strcmp(sqlite3_column_database_name(s, 1), "temp"));
  assert(!strcmp(sqlite3_column_table_name(s, 1), "tags"));
  assert(!strcmp(sqlite3_column_origin_name(s, 1), "label"));
  no_origin(s, -1);
  no_origin(s, 2);
  no_origin(s, 3);
  assert(sqlite3_step(s) == SQLITE_ROW && sqlite3_step(s) == SQLITE_ROW);
  assert(!sqlite3_reset(s));
  assert(!strcmp(schema, "main") && !strcmp(table, "café") && !strcmp(column, "clé"));
  const unsigned short main16[] = {'m', 'a', 'i', 'n', 0};
  const unsigned short cafe16[] = {'c', 'a', 'f', 0xe9, 0};
  const unsigned short key16[] = {'c', 'l', 0xe9, 0};
  const void *schema16 = sqlite3_column_database_name16(s, 0);
  const void *table16 = sqlite3_column_table_name16(s, 0);
  const void *column16 = sqlite3_column_origin_name16(s, 0);
  assert(sqlite3_step(s) == SQLITE_ROW && !sqlite3_reset(s));
  assert(!memcmp(schema16, main16, sizeof main16));
  assert(!memcmp(table16, cafe16, sizeof cafe16));
  assert(!memcmp(column16, key16, sizeof key16));
  assert(!sqlite3_finalize(s));
  assert(!sqlite3_prepare_v2(db, "select * from café", -1, &s, NULL));
  assert(!strcmp(sqlite3_column_origin_name(s, 1), "clé"));
  assert(!sqlite3_exec(db, "alter table café rename column clé to updated", NULL, NULL,
                       NULL));
  assert(sqlite3_step(s) == SQLITE_ROW);
  assert(!strcmp(sqlite3_column_origin_name(s, 1), "updated"));
  assert(!sqlite3_finalize(s));
  assert(!sqlite3_close(db));
}

static void utf16_statements(void) {
  sqlite3 *db = NULL;
  sqlite3_stmt *s = NULL;
  const void *tail = NULL;
  const unsigned short sql[] = {'s', 'e',  'l', 'e', 'c', 't', ' ',
                                39,  0xe9, 39,  ';', 'x', 0};
  assert(!sqlite3_open(":memory:", &db));
  assert(!sqlite3_prepare_v2(db, "select sqlite_version()", -1, &s, NULL));
  assert(sqlite3_step(s) == SQLITE_ROW);
  printf("SQLite engine %s\n", (const char *)sqlite3_column_text(s, 0));
  assert(!sqlite3_finalize(s));
  assert(!sqlite3_prepare16_v3(db, sql, -1, SQLITE_PREPARE_PERSISTENT, &s, &tail));
  assert(tail == sql + 11 && sqlite3_step(s) == SQLITE_ROW);
  assert(sqlite3_column_bytes16(s, 0) == 2);
  assert(!strcmp((const char *)sqlite3_column_text(s, 0), "\303\251"));
  assert(!sqlite3_finalize(s));
  assert(!sqlite3_prepare16_v2(db, sql, 20, &s, &tail) && tail == sql + 10);
  assert(!sqlite3_finalize(s));
  assert(!sqlite3_prepare16(db, sql, 22, &s, &tail) && tail == sql + 11);
  assert(!sqlite3_finalize(s));

  const char *big = "\376\377\0s\0e\0l\0e\0c\0t\0 \0?\0\0\0x";
  assert(!sqlite3_prepare16_v2(db, big, 22, &s, NULL));
  assert(sqlite3_bind_text16(s, 2, sql, 2, release_text) == SQLITE_RANGE);
  assert(released == 1);
  assert(!sqlite3_bind_text64(s, 1, "", 0, SQLITE_STATIC, SQLITE_UTF16));
  assert(sqlite3_step(s) == SQLITE_ROW && sqlite3_column_type(s, 0) == SQLITE_TEXT);
  assert(!sqlite3_column_bytes16(s, 0) &&
         !memcmp(sqlite3_column_text16(s, 0), "\0", 2));
  assert(!sqlite3_finalize(s));

  assert(!sqlite3_exec(db, "create table t(x TEXT); insert into t values('abc'),('d')",
                       NULL, NULL, NULL));
  assert(!sqlite3_prepare_v2(db, "select x from t", -1, &s, NULL));
  const void *name = sqlite3_column_name16(s, 0);
  const void *type = sqlite3_column_decltype16(s, 0);
  assert(sqlite3_step(s) == SQLITE_ROW && sqlite3_column_bytes16(s, 0) == 6);
  assert(!memcmp(sqlite3_column_text16(s, 0), "a\0b\0c\0\0", 8));
  assert(sqlite3_step(s) == SQLITE_ROW &&
         !memcmp(sqlite3_column_text16(s, 0), "d\0\0", 4));
  assert(!memcmp(name, "x\0\0", 4) && !memcmp(type, "T\0E\0X\0T\0\0", 10));
  assert(!sqlite3_finalize(s));

  assert(!sqlite3_prepare_v2(db, "select ?,?,?,?,hex(?),hex(?),?", -1, &s, NULL));
  unsigned short text[] = {'A', 0, 0xd83d, 0xde00, 0};
  const char *le = "A\0\0\0\075\330\0\336";
  const char *be = "\0A\0\0\330\075\336\0";
  assert(!sqlite3_bind_text16(s, 1, text, 8, SQLITE_TRANSIENT));
  text[0] = 'B';
  assert(!sqlite3_bind_text16(s, 2, text, -1, SQLITE_TRANSIENT));
  assert(!sqlite3_bind_text64(s, 3, le, 8, SQLITE_STATIC, SQLITE_UTF16LE));
  assert(!sqlite3_bind_text64(s, 4, be, 8, SQLITE_STATIC, SQLITE_UTF16BE));
  assert(!sqlite3_bind_text16(s, 5, "\376\377\0Zx", 5, SQLITE_TRANSIENT));
  assert(!sqlite3_bind_text64(s, 6, "\330\0", 2, release_text, SQLITE_UTF16BE));
  assert(!sqlite3_bind_text16(s, 7, NULL, -1, release_text));
  assert(sqlite3_step(s) == SQLITE_ROW);
  assert(!memcmp(sqlite3_column_text16(s, 0), le, 8));
  assert(sqlite3_column_bytes16(s, 0) == 8 && sqlite3_column_bytes(s, 0) == 6);
  assert(!strcmp((const char *)sqlite3_column_text(s, 1), "B"));
  assert(!memcmp(sqlite3_column_text16(s, 2), le, 8));
  sqlite3_value *v = sqlite3_value_dup(sqlite3_column_value(s, 3));
  assert(!strcmp((const char *)sqlite3_column_text(s, 4), "5A"));
  assert(!strcmp((const char *)sqlite3_column_text(s, 5), "EDA080"));
  assert(!sqlite3_column_text16(s, 6) && !sqlite3_column_bytes16(s, 6));
  assert(!sqlite3_finalize(s) && released == 2);
  assert(!memcmp(sqlite3_value_text16be(v), be, 8) && sqlite3_value_bytes16(v) == 8);
  assert(!memcmp(sqlite3_value_text16le(v), le, 8));
  assert(!memcmp(sqlite3_value_text16(v), le, 8));
  sqlite3_value_free(v);
  assert(!sqlite3_close(db));
}

static void table_metadata(void) {
  sqlite3 *db = NULL;
  const char *type = NULL, *coll = NULL;
  int nn = -1, pk = -1, ai = -1;
  assert(!sqlite3_open(":memory:", &db));
  assert(!sqlite3_exec(db,
                       "create table t(id INTEGER PRIMARY KEY AUTOINCREMENT,"
                       "label TEXT COLLATE NOCASE NOT NULL, raw);"
                       "create view v as select label from t",
                       NULL, NULL, NULL));
  assert(!sqlite3_table_column_metadata(db, NULL, "t", "label", &type, &coll, &nn, &pk,
                                        &ai));
  assert(!strcmp(type, "TEXT") && !strcmp(coll, "NOCASE") && nn && !pk && !ai);
  assert(!sqlite3_table_column_metadata(db, "main", "t", "rowid", &type, &coll, &nn,
                                        &pk, &ai));
  assert(!strcmp(type, "INTEGER") && !strcmp(coll, "BINARY") && !nn && pk && ai);
  assert(!sqlite3_table_column_metadata(db, NULL, "t", "raw", &type, NULL, NULL, &pk,
                                        NULL));
  assert(!type && !pk);
  assert(!sqlite3_table_column_metadata(db, NULL, "t", "label", NULL, &coll, NULL, NULL,
                                        NULL));
  assert(!strcmp(coll, "NOCASE"));
  assert(sqlite3_table_column_metadata(db, NULL, "t", "missing", NULL, NULL, NULL, NULL,
                                       NULL) == SQLITE_ERROR);
  assert(sqlite3_errcode(db) == SQLITE_ERROR && strstr(sqlite3_errmsg(db), "missing"));
  assert(sqlite3_table_column_metadata(db, NULL, "v", "label", NULL, NULL, NULL, NULL,
                                       NULL) == SQLITE_ERROR);
  assert(sqlite3_table_column_metadata(db, "absent", "t", NULL, NULL, NULL, NULL, NULL,
                                       NULL) == SQLITE_ERROR);
  assert(!sqlite3_table_column_metadata(db, NULL, "t", NULL, NULL, NULL, NULL, NULL,
                                        NULL));
  assert(sqlite3_errcode(db) == SQLITE_OK);
  assert(!sqlite3_exec(db, "create temp table t(label BLOB)", NULL, NULL, NULL));
  assert(!sqlite3_table_column_metadata(db, NULL, "t", "label", &type, NULL, NULL, NULL,
                                        NULL));
  assert(!strcmp(type, "BLOB"));
  assert(!sqlite3_table_column_metadata(db, "main", "t", "label", &type, &coll, NULL,
                                        NULL, NULL));
  assert(!strcmp(type, "TEXT") && !strcmp(coll, "NOCASE"));
  assert(!sqlite3_close(db));
}

static void database_status(void) {
  sqlite3 *db = NULL;
  sqlite3_stmt *source = NULL, *dest = NULL;
  const char *tail = NULL;
  assert(!sqlite3_open(":memory:", &db));
  assert(!sqlite3_db_readonly(db, "main") && sqlite3_db_readonly(db, "nope") == -1);
  assert(sqlite3_txn_state(db, NULL) == SQLITE_TXN_NONE);
  assert(sqlite3_txn_state(db, "nope") == -1);
  assert(
      !sqlite3_exec(db, "create table t(x); begin; select * from t", NULL, NULL, NULL));
  assert(sqlite3_txn_state(db, "main") == SQLITE_TXN_READ);
  assert(!sqlite3_exec(db, "insert into t values(1)", NULL, NULL, NULL));
  assert(sqlite3_txn_state(db, NULL) == SQLITE_TXN_WRITE);
  sqlite3_set_last_insert_rowid(db, -9007199254740993LL);
  assert(sqlite3_last_insert_rowid(db) == -9007199254740993LL);
  assert(!sqlite3_db_cacheflush(db));
  assert(!sqlite3_exec(db, "commit", NULL, NULL, NULL));
  assert(!sqlite3_db_release_memory(db));
  assert(!sqlite3_prepare(db, "select 9007199254740993;tail", -1, &source, &tail));
  assert(!strcmp(tail, "tail") && sqlite3_step(source) == SQLITE_ROW);
  assert(!sqlite3_prepare_v2(db, "select ?, ?, ?", -1, &dest, NULL));
  int current = -1, high = -1;
  assert(!sqlite3_db_status(db, SQLITE_DBSTATUS_STMT_USED, &current, &high, 1));
  assert(current > 0 && high == 0);
  assert(sqlite3_db_status(db, SQLITE_DBSTATUS_MAX + 1, &current, &high, 0) ==
         SQLITE_ERROR);
  assert(!sqlite3_bind_value(dest, 1, sqlite3_column_value(source, 0)));
  assert(!sqlite3_finalize(source));
  assert(!sqlite3_bind_blob64(dest, 2, "a\0b", 3, SQLITE_TRANSIENT));
  assert(sqlite3_bind_zeroblob64(dest, 3, 4294967297ULL) == SQLITE_TOOBIG);
  assert(!sqlite3_bind_zeroblob64(dest, 3, 11));
  assert(sqlite3_step(dest) == SQLITE_ROW);
  assert(sqlite3_column_int64(dest, 0) == 9007199254740993LL);
  assert(sqlite3_column_bytes(dest, 1) == 3 &&
         !memcmp(sqlite3_column_blob(dest, 1), "a\0b", 3));
  assert(sqlite3_column_bytes(dest, 2) == 11);
  assert(!sqlite3_finalize(dest));
  assert(!sqlite3_prepare_v2(db,
                             "with recursive r(v) as (values(1) union all "
                             "select v+1 from r where v<100) select v from r",
                             -1, &dest, NULL));
  assert(sqlite3_step(dest) == SQLITE_ROW && !sqlite3_is_interrupted(db));
  sqlite3_interrupt(db);
  assert(sqlite3_is_interrupted(db) == 1 && sqlite3_step(dest) == SQLITE_INTERRUPT);
  assert(sqlite3_finalize(dest) == SQLITE_INTERRUPT);
  assert(!sqlite3_close(db));
}

static void result_tables(void) {
  assert(!sqlite3_malloc(-1) && !sqlite3_malloc64(0));
  char *p = sqlite3_malloc(4);
  assert(p);
  strcpy(p, "abc");
  p = sqlite3_realloc(p, 32);
  assert(p && !strcmp(p, "abc"));
  assert(!sqlite3_realloc64(p, 4294967300ULL) && !strcmp(p, "abc"));
  p = sqlite3_realloc64(p, 4);
  assert(p && !strcmp(p, "abc") && !sqlite3_realloc(p, -1));
  sqlite3_free(sqlite3_malloc64(32));
  sqlite3_free_table(NULL);
  sqlite3 *db = NULL;
  char **table = NULL, *error = NULL;
  int rows = -1, cols = -1;
  assert(!sqlite3_open(":memory:", &db));
  assert(!sqlite3_get_table(db, "create table t(x); select x from t", &table, &rows,
                            &cols, &error));
  assert(!rows && !cols && !error);
  sqlite3_free_table(table);
  assert(sqlite3_get_table(db, "select 1; select 1,2", &table, &rows, &cols, &error) ==
         SQLITE_ERROR);
  assert(!table && !rows && !cols && error && strstr(error, "incompatible"));
  sqlite3_free(error);
  assert(sqlite3_get_table(db, "select 1; select missing", &table, NULL, NULL,
                           &error) == SQLITE_ERROR);
  assert(!table && error && strstr(error, "missing"));
  sqlite3_free(error);
  assert(!sqlite3_get_table(
      db,
      "select 'first' as a,NULL as b; with recursive r(v) as (values(1) "
      "union all select v+1 from r where v<40) select v,'' from r",
      &table, &rows, &cols, &error));
  assert(!sqlite3_close(db));
  assert(rows == 41 && cols == 2 && !error);
  assert(!strcmp(table[0], "a") && !strcmp(table[1], "b"));
  assert(!strcmp(table[2], "first") && !table[3]);
  assert(!strcmp(table[82], "40") && !strcmp(table[83], ""));
  sqlite3_free_table(table);
}

static void wal_checkpoints(void) {
  sqlite3 *db = NULL;
  sqlite3_stmt *stmt = NULL;
  assert(!sqlite3_open(":memory:", &db));
  assert(!sqlite3_wal_autocheckpoint(db, 17));
  assert(!sqlite3_prepare_v2(db, "PRAGMA wal_autocheckpoint", -1, &stmt, NULL));
  assert(sqlite3_step(stmt) == SQLITE_ROW && sqlite3_column_int(stmt, 0) == 17);
  assert(!sqlite3_finalize(stmt));
  assert(!sqlite3_wal_autocheckpoint(db, 0));
  assert(!sqlite3_wal_checkpoint(db, NULL));
  assert(sqlite3_wal_checkpoint(db, "missing") == SQLITE_ERROR);
  int log = 11, done = 12;
  assert(
      !sqlite3_wal_checkpoint_v2(db, "main", SQLITE_CHECKPOINT_PASSIVE, &log, &done));
  assert(log == -1 && done == -1);
  log = done = 13;
  assert(sqlite3_wal_checkpoint_v2(db, "missing", SQLITE_CHECKPOINT_FULL, &log,
                                   &done) == SQLITE_ERROR);
  assert(log == -1 && done == -1);
  assert(!sqlite3_wal_checkpoint_v2(db, NULL, SQLITE_CHECKPOINT_RESTART, NULL, NULL));
  assert(!sqlite3_wal_checkpoint_v2(db, "", SQLITE_CHECKPOINT_TRUNCATE, NULL, &done));
  log = 14;
  assert(sqlite3_wal_checkpoint_v2(db, "main", 99, &log, NULL) == SQLITE_MISUSE);
  assert(log == -1);
  assert(!sqlite3_close(db));
}

static void open16_database(void) {
  const unsigned short memory[] = {':', 'm', 'e', 'm', 'o', 'r', 'y', ':', 0};
  const unsigned short swapped[] = {0xfffe, 0x3a00, 0x6d00, 0x6500, 0x6d00,
                                    0x6f00, 0x7200, 0x7900, 0x3a00, 0};
  sqlite3 *db = NULL;
  sqlite3_stmt *s = NULL;
  assert(!sqlite3_open16(memory, &db));
  assert(!sqlite3_exec(db, "create table t(x); insert into t values('λ🌍')", NULL, NULL,
                       NULL));
  assert(!sqlite3_prepare_v2(db, "pragma encoding", -1, &s, NULL));
  assert(sqlite3_step(s) == SQLITE_ROW);
  const char *encoding = *(const unsigned char *)memory ? "UTF-16le" : "UTF-16be";
  assert(!strcmp((const char *)sqlite3_column_text(s, 0), encoding));
  assert(!sqlite3_finalize(s));
  assert(!sqlite3_prepare_v2(db, "select x, length(cast(x as blob)) from t", -1, &s,
                             NULL));
  assert(sqlite3_step(s) == SQLITE_ROW && sqlite3_column_int(s, 1) == 6);
  assert(!strcmp((const char *)sqlite3_column_text(s, 0), "λ🌍"));
  assert(!sqlite3_finalize(s));
  assert(!sqlite3_close(db));
  assert(!sqlite3_open16(swapped, &db));
  assert(!sqlite3_close(db));
#ifndef NATIVE_REFERENCE
  const unsigned short file[] = {'/', 't', 'm', 'p', '/', 0x3bb, 0};
  assert(sqlite3_open16(file, &db) == SQLITE_CANTOPEN);
  assert(db && sqlite3_errcode(db) == SQLITE_CANTOPEN && sqlite3_errmsg16(db));
  assert(!sqlite3_close(db));
  const unsigned short near_match[] = {':', 'm', 'e', 'm', 'o', 'r', 'y', 0x13a, 0};
  assert(sqlite3_open16(near_match, &db) == SQLITE_CANTOPEN);
  assert(!sqlite3_close(db));
  assert(sqlite3_open16(NULL, &db) == SQLITE_CANTOPEN && !db);
  assert(sqlite3_open16(memory, NULL) == SQLITE_MISUSE);
#endif
}

int main(void) {
  open16_database();
  wal_checkpoints();
  database_config();
  client_data();
  database_images();
  engine_info();
  table_metadata();
  database_status();
  result_tables();
  scan_statistics();
  column_origins();
  utf16_statements();
  online_backup();
  bound_null();
  column_values();
  incremental_blobs();
  connection_state();
  sqlite3 *db = NULL;
  sqlite3_stmt *s = NULL;
  const char *tail = NULL;
  int rows = 0;
  assert(sqlite3_open(":memory:", &db) == SQLITE_OK);
  assert(!sqlite3_busy_timeout(db, 50));
  int limit = sqlite3_limit(db, SQLITE_LIMIT_LENGTH, 32);
  sqlite3_str *builder = sqlite3_str_new(db);
  sqlite3_str_appendchar(builder, 40, 'x');
  assert(sqlite3_str_errcode(builder) == SQLITE_TOOBIG);
  assert(!sqlite3_str_finish(builder));
  sqlite3_limit(db, SQLITE_LIMIT_LENGTH, limit);
  assert(!sqlite3_exec(
      db, "create table t(v); insert into t values(42); select v,NULL from t", row,
      &rows, NULL));
  assert(rows == 1);
  char *msg = NULL;
  assert(sqlite3_exec(db, "select bad from t", NULL, NULL, &msg) == SQLITE_ERROR);
  assert(msg && strstr(msg, "bad"));
  sqlite3_free(msg);
  assert(sqlite3_errcode(db) == SQLITE_ERROR && strstr(sqlite3_errmsg(db), "bad"));
  assert(!sqlite3_prepare_v2(db, "select :id,?, ?,?,?;next", -1, &s, &tail));
  assert(!strcmp(tail, "next"));
  assert(sqlite3_close(db) == SQLITE_BUSY);
  assert(sqlite3_bind_parameter_index(s, ":id") == 1);
  assert(sqlite3_bind_int(s, 6, 123) == SQLITE_RANGE);
  assert(!sqlite3_bind_int64(s, 1, 9223372036854775807LL));
  assert(!sqlite3_bind_text(s, 2, "a\0b!", 3, SQLITE_STATIC));
  assert(!sqlite3_bind_blob(s, 3, "\377\0x", 3, SQLITE_TRANSIENT));
  assert(!sqlite3_bind_double(s, 4, 2.25));
  assert(!sqlite3_bind_text(s, 5, "", 0, SQLITE_STATIC));
  assert(sqlite3_step(s) == SQLITE_ROW);
  assert(sqlite3_column_int64(s, 0) == 9223372036854775807LL);
  assert(sqlite3_column_bytes(s, 1) == 3 &&
         !memcmp(sqlite3_column_text(s, 1), "a\0b", 4));
  assert(!memcmp(sqlite3_column_blob(s, 2), "\377\0x", 3));
  assert(sqlite3_column_double(s, 3) == 2.25);
  assert(sqlite3_column_text(s, 4) && !*sqlite3_column_text(s, 4));
  assert(sqlite3_step(s) == SQLITE_DONE);
  assert(!sqlite3_reset(s));
  assert(!sqlite3_bind_int64(s, 1, -9223372036854775807LL - 1));
  assert(sqlite3_step(s) == SQLITE_ROW);
  assert(sqlite3_column_int64(s, 0) == -9223372036854775807LL - 1 &&
         sqlite3_column_bytes(s, 1) == 3);
  assert(!sqlite3_reset(s));
  assert(!sqlite3_bind_int64(s, 1, 9007199254740993LL));
  assert(sqlite3_step(s) == SQLITE_ROW &&
         sqlite3_column_int64(s, 0) == 9007199254740993LL);
  assert(!sqlite3_reset(s));
  assert(!sqlite3_clear_bindings(s));
  assert(sqlite3_step(s) == SQLITE_ROW && !sqlite3_column_text(s, 1));
  assert(!sqlite3_finalize(s));
  assert(!sqlite3_prepare_v2(db, "select 7xxx", 8, &s, NULL));
  assert(sqlite3_step(s) == SQLITE_ROW && sqlite3_column_int(s, 0) == 7);
  sqlite3_finalize(s);
#ifndef NATIVE_REFERENCE
  assert(!sqlite3_prepare_v2(db,
                             "select 'café' regexp '^caf.$', soundex('Robert'), "
                             "NULL regexp 'x', 'ab' regexp NULL",
                             -1, &s, NULL));
  assert(sqlite3_step(s) == SQLITE_ROW && sqlite3_column_int(s, 0) == 1);
  assert(!strcmp((const char *)sqlite3_column_text(s, 1), "R163"));
  assert(sqlite3_column_type(s, 2) == SQLITE_NULL &&
         sqlite3_column_type(s, 3) == SQLITE_NULL);
  assert(!sqlite3_finalize(s));
  assert(sqlite3_exec(db, "select 'abc' regexp '[x'", NULL, NULL, &msg) ==
         SQLITE_ERROR);
  assert(msg && strstr(msg, "REGEXP"));
  sqlite3_free(msg);
  assert(sqlite3_exec(db, "attach 'escape.db' as other", NULL, NULL, NULL) ==
         SQLITE_AUTH);
#endif
  assert(!sqlite3_close(db));
  puts("PASS SQLite statements");
  return 0;
}
