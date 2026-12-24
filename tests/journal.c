#define _POSIX_C_SOURCE 200809L
#include "../../sqlite/ziran_sqlite_journal.h"
#include <assert.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

static void expect(const char *path, const char *key, int result, const char *token,
                   const char *data, size_t size) {
  char *v, *t;
  size_t n;
  assert(zx_journal_pending(path, key, &v, &t, &n) == result);
  assert(n == size);
  if (result == 1) {
    assert(!strcmp(v, token) && !memcmp(t, data, n) && t[n] == 0);
    free(v);
    free(t);
  } else {
    assert(!v && !t);
  }
}

int main(int argc, char **argv) {
  assert(argc == 2 && chdir(argv[1]) == 0);
  const char *path = "edits.db";
  expect(path, "a", 0, NULL, NULL, 0);
  assert(zx_journal_clear(path, "a") && access(path, F_OK) != 0);
  assert(!zx_journal_stage(path, "a", "", "", 0));
  assert(!zx_journal_stage(path, "a", "v", NULL, 1));
  assert(!zx_journal_stage(path, "a", "v", "x", (size_t)-1));
  assert(zx_journal_stage(path, "a", "before", "old", 3));
  assert(zx_journal_stage(path, "b", "empty", NULL, 0));
  pid_t child = fork();
  assert(child >= 0);
  if (!child) {
    assert(zx_journal_stage(path, "a", "next", "x\0y", 3));
    sqlite3 *db = NULL;
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    assert(sqlite3_exec(db,
                        "PRAGMA cache_size=2; BEGIN IMMEDIATE; UPDATE pending "
                        "SET payload=zeroblob(100000) WHERE name='a'",
                        NULL, NULL, NULL) == SQLITE_OK);
    assert(sqlite3_db_cacheflush(db) == SQLITE_OK);
    _exit(0); /* Leave dirty pages and a hot rollback journal. */
  }
  int status;
  assert(waitpid(child, &status, 0) == child && WIFEXITED(status) &&
         WEXITSTATUS(status) == 0);
  assert(access("edits.db-journal", F_OK) == 0);
  expect(path, "a", 1, "next", "x\0y", 3);
  expect(path, "b", 1, "empty", "", 0);
  assert(zx_journal_clear(path, "b") && zx_journal_clear(path, "b"));
  expect(path, "b", 0, NULL, NULL, 0);
  const char *links[] = {"link", "edits.db-journal", "edits.db-wal", "edits.db-shm",
                         "dir"};
  for (size_t i = 0; i < 5; i++) {
    assert(symlink(i == 4 ? "." : path, links[i]) == 0);
    const char *p = i == 4 ? "dir/edits.db" : i ? path : "link";
    expect(p, "a", -1, NULL, NULL, 0);
    assert(!zx_journal_stage(p, "a", "bad", "", 0) && !zx_journal_clear(p, "a"));
    assert(unlink(links[i]) == 0);
  }
  expect(path, "a", 1, "next", "x\0y", 3);
  sqlite3 *db = NULL;
  assert(sqlite3_open(path, &db) == SQLITE_OK);
  assert(sqlite3_exec(db, "BEGIN EXCLUSIVE", NULL, NULL, NULL) == SQLITE_OK);
  assert(!zx_journal_clear(path, "a"));
  expect(path, "a", -1, NULL, NULL, 0);
  assert(sqlite3_exec(db, "ROLLBACK; UPDATE pending SET version=char(65,0,66)", NULL,
                      NULL, NULL) == SQLITE_OK);
  assert(sqlite3_close(db) == SQLITE_OK);
  expect(path, "a", -1, NULL, NULL, 0);
  char *large = calloc(1, 16 * 1024 * 1024);
  assert(large && zx_journal_stage(path, "a", "v", large, 16 * 1024 * 1024));
  expect(path, "a", 1, "v", large, 16 * 1024 * 1024);
  memset(large, 'x', 65537);
  assert(!zx_journal_stage(path, large, "v", "", 0));
  assert(!zx_journal_stage(path, "a", large, "", 0));
  free(large);
  FILE *file = fopen(path, "wb");
  assert(file && fputs("broken database", file) >= 0 && fclose(file) == 0);
  expect(path, "a", -1, NULL, NULL, 0);
  assert(!zx_journal_stage(path, "a", "v", "", 0) && !zx_journal_clear(path, "a"));
  puts("SQLite journal checks passed");
  return 0;
}
