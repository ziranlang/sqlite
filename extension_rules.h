#ifndef ZIRAN_SQLITE_EXTENSION_RULES_H
#define ZIRAN_SQLITE_EXTENSION_RULES_H

#include "zx/runtime.h"
#include <sqlite3.h>
#include <string.h>

/* An extension is native code of the host, outside the memory safety of ZX. An app
 * asks for it in the [app] table of its ziran.toml, and its image keeps the answer. */
#define EXTENSION_SETTING "native_extensions = \"sqlite\""

#if defined(__EMSCRIPTEN__) || defined(__APPLE__)
#define EXTENSION_HOST 0
#else
#define EXTENSION_HOST 1
#endif

/* Why this program cannot load extensions here, or NULL if it can. */
static const char *extension_refusal(const ZxRuntime *r) {
#if EXTENSION_HOST
#ifdef ENGINE_WEAK
  if (!sqlite3_load_extension || !sqlite3_enable_load_extension) {
    return "The SQLite library of this device cannot load native extensions";
  }
#endif
  for (uint32_t i = 0; i < r->program.resource_count; i++) {
    const ZxResource *resource = &r->program.resources[i];
    if (!strcmp(resource->mime, "application/vnd.ziran.native-extensions") &&
        resource->length == 6 && !memcmp(resource->bytes, "sqlite", 6)) {
      return NULL;
    }
  }
  return "Native SQLite extensions are off. Set " EXTENSION_SETTING
         " in the [app] table of ziran.toml";
#else
  (void)r;
  return "This device cannot load native SQLite extensions";
#endif
}

static int extension_enable(sqlite3 *db, int on) {
#if EXTENSION_HOST
#ifdef ENGINE_WEAK
  if (!sqlite3_enable_load_extension) {
    return SQLITE_OK;
  }
#endif
  return sqlite3_enable_load_extension(db, on);
#else
  (void)db;
  (void)on;
  return SQLITE_OK;
#endif
}

static void extension_refuse(sqlite3_context *context, int count,
                             sqlite3_value **values) {
  (void)count;
  (void)values;
  sqlite3_result_error(context, sqlite3_user_data(context), -1);
  sqlite3_result_error_code(context, SQLITE_AUTH);
}

/* Some libraries start with loading on, so every connection sets the switch. The SQL
 * function says why it cannot work. Without it SQLite only says "not authorized". */
static int extension_rules(const ZxRuntime *r, sqlite3 *db, int on) {
  const char *refusal = extension_refusal(r);
  int rc = extension_enable(db, on && !refusal);
  for (int count = 1; refusal && !rc && count <= 2; count++) {
    rc = sqlite3_create_function(db, "load_extension", count,
                                 SQLITE_UTF8 | SQLITE_DIRECTONLY, (void *)refusal,
                                 extension_refuse, NULL, NULL);
  }
  return rc;
}
#endif
