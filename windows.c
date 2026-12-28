#include "database.h"
#include "platform/windows/host.h"
#include <stdlib.h>
#include <string.h>

/* Walk components using directory handles. The caller keeps this directory
 * stable during open, just as on POSIX. Do not traverse reparse points. */
static HANDLE directory_at(const char *root, int create) {
  if (!root || strlen(root) < 3 || root[1] != ':' || root[2] != '/') {
    return INVALID_HANDLE_VALUE;
  }
  char drive[] = {root[0], ':', '/', 0};
  HANDLE directory = zx_windows_open_directory(drive);
  const char *part = root + 3;
  while (directory != INVALID_HANDLE_VALUE && *part) {
    const char *end = strchr(part, '/');
    size_t length = end ? (size_t)(end - part) : strlen(part);
    char component[1024];
    if (!length || length >= sizeof component) {
      CloseHandle(directory);
      return INVALID_HANDLE_VALUE;
    }
    memcpy(component, part, length);
    component[length] = 0;
    HANDLE next = zx_windows_open_child(directory, component, 1,
                                        FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES,
                                        create ? OPEN_ALWAYS : OPEN_EXISTING);
    CloseHandle(directory);
    directory = next;
    if (!end) {
      break;
    }
    part = end + 1;
  }
  return directory;
}

/* Escape path bytes so a literal '?' or '#' cannot inject URI options. */
static char *snapshot_uri(const char *path) {
  static const char hex[] = "0123456789ABCDEF";
  char *uri = malloc(strlen(path) * 3 + 32);
  if (!uri) {
    return NULL;
  }
  strcpy(uri, "file:/");
  char *out = uri + 6;
  for (const unsigned char *p = (const unsigned char *)path; *p; p++) {
    if (*p == '%' || *p == '?' || *p == '#') {
      *out++ = '%';
      *out++ = hex[*p >> 4];
      *out++ = hex[*p & 15];
    } else {
      *out++ = *p == '\\' ? '/' : *p;
    }
  }
  strcpy(out, "?immutable=1");
  return uri;
}

static void connect_file(SqliteDatabase *db, HANDLE directory, const char *name,
                         int readonly, int create, int timeout, int immutable) {
  if (directory == INVALID_HANDLE_VALUE) {
    sqlite_database_fail(db, "cannot open database directory");
    return;
  }
  HANDLE file = zx_windows_open_child(directory, name, 0,
                                      GENERIC_READ | (readonly ? 0 : GENERIC_WRITE),
                                      create ? OPEN_ALWAYS : OPEN_EXISTING);
  char *path = file == INVALID_HANDLE_VALUE ? NULL : zx_windows_handle_path(file);
  char *uri = path && immutable ? snapshot_uri(path) : NULL;
  const char *target = immutable ? uri : path;
  int flags = SQLITE_OPEN_NOMUTEX |
              (readonly ? SQLITE_OPEN_READONLY : SQLITE_OPEN_READWRITE) |
              (immutable ? SQLITE_OPEN_URI : 0);
  int ok = target && sqlite3_open_v2(target, &db->connection, flags, NULL) == SQLITE_OK;
  if (ok) {
    HANDLE current =
        zx_windows_open_child(directory, name, 0, FILE_READ_ATTRIBUTES, OPEN_EXISTING);
    BY_HANDLE_FILE_INFORMATION a, b;
    ok = current != INVALID_HANDLE_VALUE && GetFileInformationByHandle(file, &a) &&
         GetFileInformationByHandle(current, &b) &&
         a.dwVolumeSerialNumber == b.dwVolumeSerialNumber &&
         a.nFileIndexHigh == b.nFileIndexHigh && a.nFileIndexLow == b.nFileIndexLow &&
         sqlite3_db_readonly(db->connection, "main") == readonly &&
         sqlite3_busy_timeout(db->connection, timeout) == SQLITE_OK;
    if (current != INVALID_HANDLE_VALUE) {
      CloseHandle(current);
    }
  }
  free(uri);
  free(path);
  if (file != INVALID_HANDLE_VALUE) {
    CloseHandle(file);
  }
  CloseHandle(directory);
  if (ok) {
    db->state = SQLITE_DATABASE_READY;
  } else {
    sqlite_database_fail(db, "cannot open verified database file");
  }
}

void sqlite_host_open_at(SqliteDatabase *db, const char *root, const char *name,
                         int readonly, int create, int timeout) {
  connect_file(db, directory_at(root, 0), name, readonly, create, timeout, 0);
}

void sqlite_host_open_readonly(SqliteDatabase *db, const char *root, const char *name) {
  connect_file(db, directory_at(root, 0), name, 1, 0, 0, 1);
}

void sqlite_host_open(SqliteDatabase *db) {
  char *base = zx_windows_appdata();
  char *root = base ? sqlite3_mprintf("%s/ziran/sqlite", base) : NULL;
  char *name = sqlite3_mprintf("%s.db", db->name);
  if (root && name) {
    connect_file(db, directory_at(root, 1), name, 0, 1, 0, 0);
  } else {
    sqlite_database_fail(db, "no writable data directory");
  }
  sqlite3_free(root);
  sqlite3_free(name);
  free(base);
}

void sqlite_host_close(SqliteDatabase *db) {
  (void)db;
}

void sqlite_host_commit(SqliteDatabase *db) {
  (void)db;
}
