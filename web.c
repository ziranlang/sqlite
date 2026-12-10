#include "database.h"

#include <emscripten.h>
#include <stdlib.h>
#include <string.h>

#define WEB_DATABASES 32

static SqliteDatabase *loading[WEB_DATABASES];
static unsigned next_handle = 1;

EM_JS(void, browser_load, (unsigned handle, const char *name, size_t length), {
  var key = new TextDecoder().decode(HEAPU8.slice(name, name + length));
  function finish(bytes, status) {
    var pointer = 0;
    if (bytes && bytes.length) {
      pointer = _zx_web_alloc(bytes.length);
      HEAPU8.set(bytes, pointer);
    }
    _zx_sqlite_web_loaded(handle, pointer, bytes ? bytes.length : 0, status);
  }
  var request;
  try {
    request = indexedDB.open("ziran-sqlite", 1);
  } catch (error) {
    finish(null, -1);
    return;
  }
  request.onupgradeneeded = function() {
    request.result.createObjectStore("databases");
  };
  request.onerror = function() {
    finish(null, -1);
  };
  request.onsuccess = function() {
    var store =
        request.result.transaction("databases", "readonly").objectStore("databases");
    var read = store.get(key);
    read.onerror = function() {
      finish(null, -1);
    };
    read.onsuccess = function() {
      finish(read.result instanceof Uint8Array ? read.result : null, 0);
    };
  };
});

EM_JS(void, browser_save,
      (const char *name, size_t name_length, const unsigned char *bytes, size_t length),
      {
        var key = new TextDecoder().decode(HEAPU8.slice(name, name + name_length));
        var image = HEAPU8.slice(bytes, bytes + length);
        var request = indexedDB.open("ziran-sqlite", 1);
        request.onupgradeneeded = function() {
          request.result.createObjectStore("databases");
        };
        request.onerror = function() {
          console.error("sqlite: cannot open IndexedDB for " + key);
        };
        request.onsuccess = function() {
          var transaction = request.result.transaction("databases", "readwrite",
                                                       {durability : "strict"});
          transaction.objectStore("databases").put(image, key);
          transaction.onerror = function() {
            console.error("sqlite: cannot save " + key);
          };
        };
      });

static SqliteDatabase **slot_of(unsigned handle) {
  for (size_t index = 0; index < WEB_DATABASES; index++) {
    if (loading[index] && loading[index]->handle == handle) {
      return &loading[index];
    }
  }
  return NULL;
}

static SqliteDatabase **free_slot(void) {
  for (size_t index = 0; index < WEB_DATABASES; index++) {
    if (!loading[index]) {
      return &loading[index];
    }
  }
  return NULL;
}

static void save(SqliteDatabase *database) {
  sqlite3_int64 size = 0;
  unsigned char *image = sqlite3_serialize(database->connection, "main", &size, 0);
  if (!image) {
    return;
  }
  browser_save(database->name, strlen(database->name), image, (size_t)size);
  sqlite3_free(image);
  database->saved_changes = sqlite3_total_changes(database->connection);
}

EMSCRIPTEN_KEEPALIVE void zx_sqlite_web_loaded(unsigned handle, unsigned char *bytes,
                                               size_t length, int status) {
  SqliteDatabase **slot = slot_of(handle);
  if (!slot) {
    free(bytes);
    return;
  }
  SqliteDatabase *database = *slot;
  *slot = NULL;
  if (status != 0) {
    free(bytes);
    sqlite_database_fail(database, "browser storage is unavailable");
    return;
  }
  if (length > 0) {
    unsigned char *image = sqlite3_malloc64(length);
    if (!image) {
      free(bytes);
      sqlite_database_fail(database, "out of memory");
      return;
    }
    memcpy(image, bytes, length);
    unsigned flags = SQLITE_DESERIALIZE_FREEONCLOSE | SQLITE_DESERIALIZE_RESIZEABLE;
    if (sqlite3_deserialize(database->connection, "main", image, (sqlite3_int64)length,
                            (sqlite3_int64)length, flags) != SQLITE_OK) {
      free(bytes);
      sqlite_database_fail(database, sqlite3_errmsg(database->connection));
      return;
    }
  }
  free(bytes);
  database->saved_changes = sqlite3_total_changes(database->connection);
  database->state = SQLITE_DATABASE_READY;
}

void sqlite_host_open(SqliteDatabase *database) {
  SqliteDatabase **slot = free_slot();
  if (!slot) {
    sqlite_database_fail(database, "too many databases are loading");
    return;
  }
  if (sqlite3_open(":memory:", &database->connection) != SQLITE_OK) {
    sqlite_database_fail(database, "cannot open database");
    return;
  }
  database->handle = next_handle++;
  database->state = SQLITE_DATABASE_LOADING;
  *slot = database;
  browser_load(database->handle, database->name, strlen(database->name));
}

void sqlite_host_open_readonly(SqliteDatabase *database, const char *root,
                               const char *name) {
  (void)root;
  (void)name;
  sqlite_database_fail(database,
                       "imported filesystem snapshots are unsupported on the web");
}

void sqlite_host_commit(SqliteDatabase *database) {
  if (database->state != SQLITE_DATABASE_READY ||
      !sqlite3_get_autocommit(database->connection) ||
      sqlite3_total_changes(database->connection) == database->saved_changes) {
    return;
  }
  save(database);
}

void sqlite_host_close(SqliteDatabase *database) {
  SqliteDatabase **slot = slot_of(database->handle);
  if (slot) {
    *slot = NULL;
  }
  sqlite_host_commit(database);
}
