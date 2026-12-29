#ifdef TEST_SQLITE_REFERENCE
#include <sqlite3.h>
#else
#include "../ziran_sqlite_str.h"
#endif
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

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

static char *allocated(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  char *p = sqlite3_vmprintf(fmt, args);
  va_end(args);
  return p;
}

static char *bounded(int size, char *p, const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  char *result = sqlite3_vsnprintf(size, p, fmt, args);
  va_end(args);
  return result;
}

static void release(char *p) {
#ifdef TEST_SQLITE_REFERENCE
  sqlite3_free(p);
#else
  free(p);
#endif
}

static void owned(char *p) {
  printf("[%s]\n", p ? p : "<null>");
  release(p);
}

static void formats(void) {
  owned(sqlite3_mprintf(""));
  owned(allocated("%s", (char *)0));
  owned(
      sqlite3_mprintf("%z %q %w %#Q", allocated("%Q", "O'Brien"), "''", "a\"b", "\n'"));
  owned(allocated("%+06d|%#08x|%,lld|%r|%!6.2s", -21, 42u, 9007199254740993LL, 23,
                  "é界X"));
  owned(sqlite3_mprintf("%#06o|%5.3c|%c|%c", 9u, 0xe9, 0x754c, 0x1f600));
  double examples[] = {
      0.0,         -0.0,   -1.5,    0.125,       0.005,     0.004, 0.0000999999,
      0.000012345, 12.375, 999.999, 1234567.875, 1.0 / 3.0, 0.1,   1.2345678901234567,
      1e-125,      -1e125, 1e300,   1e-300};
  for (int i = 0; i < (int)(sizeof(examples) / sizeof(examples[0])); i++) {
    double x = examples[i];
    owned(sqlite3_mprintf("%f|%,.2f|%+010.2f|%!.3f|%#.0f", x, x, x, x, x));
    owned(allocated("%e|%!.5E|%g|%.0G|%#.4g|%!.26g", x, x, x, x, x, x));
  }
  unsigned long long patterns[] = {0x7ff0000000000000ULL, 0xfff0000000000000ULL,
                                   0x7ff8000000000000ULL, 1ULL, 0x7fefffffffffffffULL};
  for (int i = 0; i < 5; i++) {
    double x;
    memcpy(&x, &patterns[i], 8);
    owned(allocated("%+g|%0g|%!.16e|%.6G", x, x, x, x));
  }
  char buf[32];
  for (int n = -1; n < 30; n++) {
    memset(buf, '~', sizeof(buf));
    int count = -1;
    char *result =
        sqlite3_snprintf(n, buf + 1, "x%8Q/%-6s/%03d%n", "a'b", "xy", 5, &count);
    printf("%d %d %d %d [%s]\n", n, result == buf + 1, count, buf[0],
           n > 0 ? result : "");
    printf("%d %d\n", buf[n > 0 ? n + 1 : 1], buf[31]);
    memset(buf, '~', sizeof(buf));
    result = bounded(n, buf, "%!6.2s/%04d/%z", "é界x", -3,
                     n > 0 ? sqlite3_mprintf("owned") : NULL);
    printf("%d %d [%s]\n", result == buf, buf[n > 0 ? n : 0], n > 0 ? result : "");
  }
  printf("[%s]\n", bounded(9, buf, "%+012.3f", 1234.5));
  printf("[%s]\n", bounded(7, buf, "%2147483651s", "x"));
  printf("[%s]\n", sqlite3_snprintf(6, buf, "%10000000s", "abc"));
  sqlite3_snprintf(5, buf, "a%cb", 0);
  printf("%d %d %d %d\n", buf[0], buf[1], buf[2], buf[3]);
}

int main(void) {
#ifdef TEST_SQLITE_REFERENCE
  if (sqlite3_libversion_number() != 3050004) {
    return 1;
  }
#endif
  formats();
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
  release(p);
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
