#ifndef ZIRAN_SQLITE_SQL_TEXT_H
#define ZIRAN_SQLITE_SQL_TEXT_H

#include "../text/regex.h"
#include <sqlite3.h>

static void sql_regexp_free(void *p) {
  zx_regex_free(p);
}

static void sql_regexp(sqlite3_context *ctx, int argc, sqlite3_value **args) {
  (void)argc;
  if (sqlite3_value_type(args[0]) == SQLITE_NULL ||
      sqlite3_value_type(args[1]) == SQLITE_NULL) {
    sqlite3_result_null(ctx);
    return;
  }
  const char *text = (const char *)sqlite3_value_text(args[1]);
  if (!text) {
    sqlite3_result_error_nomem(ctx);
    return;
  }
  size_t length = (size_t)sqlite3_value_bytes(args[1]);
  if (!zx_text_utf8_valid((const unsigned char *)text, length)) {
    sqlite3_result_error(ctx, "invalid UTF-8 in REGEXP input", -1);
    return;
  }
  ZxRegex *program = sqlite3_get_auxdata(ctx, 0);
  int compile = !program;
  if (compile) {
    const char *pattern = (const char *)sqlite3_value_text(args[0]);
    if (!pattern) {
      sqlite3_result_error_nomem(ctx);
      return;
    }
    ZxRegexError error;
    program = zx_regex_compile(pattern, (size_t)sqlite3_value_bytes(args[0]),
                               ZX_REGEX_UTF8 | ZX_REGEX_WORD_EDGES, &error);
    if (!program) {
      if (error == ZX_REGEX_NO_MEMORY) sqlite3_result_error_nomem(ctx);
      else sqlite3_result_error(ctx, "invalid REGEXP pattern", -1);
      return;
    }
  }
  ZxRegexMatch match;
  int found = zx_regex_search_options(program, text, length, 0, 0, 0,
                                      ZX_REGEX_STRICT_END, &match);
  /* SQLite can discard a compiled constant as soon as we hand it over. */
  if (compile) sqlite3_set_auxdata(ctx, 0, program, sql_regexp_free);
  if (match.error == ZX_REGEX_NO_MEMORY) sqlite3_result_error_nomem(ctx);
  else if (match.error != ZX_REGEX_OK) sqlite3_result_error(ctx, "REGEXP search limit exceeded", -1);
  else sqlite3_result_int(ctx, found);
}

static void sql_soundex(sqlite3_context *ctx, int argc, sqlite3_value **args) {
  (void)argc;
  const unsigned char *s = sqlite3_value_text(args[0]);
  if (!s && sqlite3_value_type(args[0]) != SQLITE_NULL) {
    sqlite3_result_error_nomem(ctx);
    return;
  }
  static const char classes[] = "01230120022455012623010202";
  char key[4] = {'?', '0', '0', '0'};
  int used = 0;
  char last = '0';
  while (s && *s && used < 4) {
    unsigned c = *s++;
    unsigned letter = (c & 0x5f) - 'A';
    char code = letter < 26 ? classes[letter] : '0';
    if (!used) {
      if (c >= 128 || letter >= 26) continue;
      key[used++] = (char)('A' + letter);
    } else if (code != '0' && code != last) {
      key[used++] = code;
    }
    last = code;
  }
  sqlite3_result_text(ctx, key, sizeof key, SQLITE_TRANSIENT);
}

static int sql_text_register(sqlite3 *db) {
  int flags = SQLITE_UTF8 | SQLITE_DETERMINISTIC | SQLITE_INNOCUOUS;
  int rc = sqlite3_create_function(db, "regexp", 2, flags, NULL, sql_regexp, NULL, NULL);
  if (rc) return rc;
  return sqlite3_create_function(db, "soundex", 1, flags, NULL, sql_soundex, NULL, NULL);
}
#endif
