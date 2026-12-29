#ifdef TEST_SQLITE_REFERENCE
#include <sqlite3.h>
#else
#include "../ziran_sqlite_str.h"
#endif
#include <stdarg.h>
#include <stdio.h>

static void append(sqlite3_str *s, const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  sqlite3_str_vappendf(s, fmt, args);
  va_end(args);
}

static void show(sqlite3_str *s) {
  char *p = sqlite3_str_value(s);
  printf("%d %d [%s]\n", sqlite3_str_errcode(s), sqlite3_str_length(s),
         p ? p : "<null>");
}

int main(void) {
#ifdef TEST_SQLITE_REFERENCE
  if (sqlite3_libversion_number() != 3050004) {
    return 1;
  }
#endif
  sqlite3_str *s = sqlite3_str_new(NULL);
  show(s);
  sqlite3_str_appendall(s, "SELECT * FROM logs WHERE ");
  const char *predicate = "module_path LIKE '%%' || ?%d || '%%'";
  sqlite3_str_appendf(s, predicate, 12);
  sqlite3_str_appendall(s, " AND UPPER(level) IN (");
  sqlite3_str_appendf(s, "%s%Q", "", "INFO");
  sqlite3_str_appendf(s, "%s%Q", ",", "O'Brien");
  sqlite3_str_appendchar(s, 1, ')');
  show(s);
  sqlite3_str_reset(s);
  show(s);
  sqlite3_str_append(s, "a\0bc", 3);
  char *p = sqlite3_str_value(s);
  printf("%d %d %d %d\n", sqlite3_str_length(s), p[1], p[2], p[3]);
  sqlite3_str_reset(s);
  append(s, "%Q/%q/%w/%s", (char *)0, (char *)0, (char *)0, (char *)0);
  show(s);
  sqlite3_str_reset(s);
  append(s, "%q %w %#Q %#q %!6.2Q %-*.*s", "a'b", "a\"b", "a\n\\'", "\\b", "é界x", 6, 3,
         "abcdef");
  show(s);
  sqlite3_str_reset(s);
  int count = 0;
  sqlite3_str_appendf(s, "%+06d %d %08x %u %,d %r %.3c%n!", -42, -2147483647 - 1, 12u,
                      73u, 1234567, 21, 'x', &count);
  show(s);
  printf("%d\n", count);
  sqlite3_str_reset(s);
  sqlite3_str_appendf(s, "%lld %llu %#x %o %r %r %r", -9223372036854775807LL - 1,
                      18446744073709551615ULL, 42u, 35u, 11, 22, 103);
  show(s);
  sqlite3_str_reset(s);
  sqlite3_str *part = sqlite3_str_new(NULL);
  sqlite3_str_appendall(part, "owned");
  sqlite3_str_appendf(s, "<%z>/%*d/%.*Q/%%", sqlite3_str_finish(part), -4, 7, 2, "a'b");
  show(s);
  sqlite3_str_reset(s);
  sqlite3_str_appendchar(s, 400, 'a');
  sqlite3_str_value(s)[0] = 'b';
  p = sqlite3_str_finish(s);
  printf("%c%c %d\n", p[0], p[399], p[400]);
#ifdef TEST_SQLITE_REFERENCE
  sqlite3_free(p);
#else
  free(p);
#endif
  s = sqlite3_str_new(NULL);
  sqlite3_str_appendall(s, "partial");
  sqlite3_str_appendchar(s, 2147483647, 'x');
  show(s);
  sqlite3_str_reset(s);
  sqlite3_str_appendall(s, "ignored");
  show(s);
  printf("%d %d\n", sqlite3_str_finish(s) == NULL,
         sqlite3_str_finish(sqlite3_str_new(NULL)) == NULL);
  return 0;
}
