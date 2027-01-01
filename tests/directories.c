/* Folders for temporary files and databases, which SQLite can set only on Windows. */
#include <assert.h>
#include <sqlite3.h>
#include <stdint.h>
#include <stdio.h>

static int row(void *when, int count, char **values, char **names) {
  for (int i = 0; i < count; i++) {
    printf("%s, %s: %s\n", (const char *)when, names[i],
           values[i] ? values[i] : "NULL");
  }
  return 0;
}

static void show(sqlite3 *db, const char *when) {
  printf("%s\n", when);
  assert(!sqlite3_exec(db, "PRAGMA temp_store_directory; PRAGMA data_store_directory",
                       row, (void *)(uintptr_t)when, NULL));
}

int main(void) {
  static const uint16_t wide[] = {'C', ':', '/', 0xe9, 0xd83d, 0xde00, 0};
  sqlite3 *db = NULL;
  const int temp = SQLITE_WIN32_TEMP_DIRECTORY_TYPE;
  const int data = SQLITE_WIN32_DATA_DIRECTORY_TYPE;
  assert(!sqlite3_open(":memory:", &db));
  show(db, "at first");
  printf("set %d", sqlite3_win32_set_directory8(temp, "C:/windows"));
  printf(" %d\n", sqlite3_win32_set_directory16(data, wide));
  show(db, "after the calls");
  printf("set %d", sqlite3_win32_set_directory(temp, (void *)(uintptr_t)wide));
  printf(" %d\n", sqlite3_win32_set_directory8(data, NULL));
  show(db, "after other calls");
  printf("unknown %d\n", sqlite3_win32_set_directory8(9, "C:/windows"));
  printf("removed %d\n", sqlite3_win32_set_directory(temp, NULL));
  show(db, "after removing");
  return sqlite3_close(db);
}
