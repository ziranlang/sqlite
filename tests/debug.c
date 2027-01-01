/* What only a SQLite library for debugging has. Build it with build-linux.py --debug.
 */
#include <assert.h>
#include <sqlite3.h>
#include <stdio.h>

static void show(const char *when, sqlite3_mutex *m) {
  printf("%s: held %d, not held %d\n", when, sqlite3_mutex_held(m),
         sqlite3_mutex_notheld(m));
}

int main(void) {
  sqlite3 *db = NULL;
  sqlite3_mutex *fast = sqlite3_mutex_alloc(SQLITE_MUTEX_FAST);
  sqlite3_mutex *again = sqlite3_mutex_alloc(SQLITE_MUTEX_RECURSIVE);
  assert(fast && again && sqlite3_compileoption_used("DEBUG"));
  show("new", fast);
  sqlite3_mutex_enter(fast);
  show("entered", fast);
  show("other", again);
  sqlite3_mutex_leave(fast);
  show("left", fast);
  sqlite3_mutex_enter(again);
  sqlite3_mutex_enter(again);
  sqlite3_mutex_leave(again);
  show("entered twice, left once", again);
  sqlite3_mutex_leave(again);
  show("left twice", again);
  show("no mutex", NULL);
  assert(!sqlite3_open(":memory:", &db));
  show("connection", sqlite3_db_mutex(db));
  sqlite3_mutex_enter(sqlite3_db_mutex(db));
  show("locked connection", sqlite3_db_mutex(db));
  sqlite3_mutex_leave(sqlite3_db_mutex(db));
  sqlite3_mutex_free(fast);
  sqlite3_mutex_free(again);
  return sqlite3_close(db);
}
