#include "database.h"

#include <emscripten.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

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
  int directory = open(root, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
  if (directory < 0) {
    sqlite_database_fail(database, "cannot open import directory");
    return;
  }
  int descriptor = openat(directory, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
  close(directory);
  struct stat information;
  if (descriptor < 0 || fstat(descriptor, &information) != 0 ||
      !S_ISREG(information.st_mode) || information.st_size < 16 ||
      information.st_size > 64 * 1024 * 1024) {
    if (descriptor >= 0) {
      close(descriptor);
    }
    sqlite_database_fail(database,
                         "import must be a regular snapshot of at most 64 MiB");
    return;
  }
  size_t length = (size_t)information.st_size;
  /* SQLite recommends padding untrusted images by 20 bytes. The private copy
     also lets the caller remove its temporary file after opening it. */
  unsigned char *image = sqlite3_malloc64(length + 20);
  if (!image) {
    close(descriptor);
    sqlite_database_fail(database, "out of memory");
    return;
  }
  size_t offset = 0;
  while (offset < length) {
    ssize_t count = read(descriptor, image + offset, length - offset);
    if (count < 0 && errno == EINTR) {
      continue;
    }
    if (count <= 0) {
      break;
    }
    offset += (size_t)count;
  }
  close(descriptor);
  memset(image + length, 0, 20);
  if (offset != length || memcmp(image, "SQLite format 3\0", 16) != 0 ||
      image[18] != 1 || image[19] != 1) {
    sqlite3_free(image);
    sqlite_database_fail(database,
                         "import must be a complete rollback-mode SQLite snapshot");
    return;
  }
  if (sqlite3_open(":memory:", &database->connection) != SQLITE_OK) {
    sqlite3_free(image);
    sqlite_database_fail(database, "cannot open imported database");
    return;
  }
  unsigned flags = SQLITE_DESERIALIZE_FREEONCLOSE | SQLITE_DESERIALIZE_READONLY;
  /* FREEONCLOSE transfers ownership even when deserialization fails. */
  if (sqlite3_deserialize(database->connection, "main", image, (sqlite3_int64)length,
                          (sqlite3_int64)length + 20, flags) != SQLITE_OK) {
    sqlite_database_fail(database, sqlite3_errmsg(database->connection));
    return;
  }
  database->state = SQLITE_DATABASE_READY;
}

void sqlite_host_commit(SqliteDatabase *database) {
  if (database->handle == 0 || database->state != SQLITE_DATABASE_READY ||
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
