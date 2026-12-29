#ifndef ZIRAN_SQLITE_FILENAME_H
#define ZIRAN_SQLITE_FILENAME_H

/* SQLite 3.50.4, public domain: main.c, pragma.c and util.c. The pager's
 * packed names are owned by this adapter. Never pass a plain path here. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef const char *sqlite3_filename;

static inline char *zsql_copy_name(char *out, const char *name) {
  size_t n = strlen(name) + 1;
  memcpy(out, name, n);
  return out + n;
}

static inline sqlite3_filename sqlite3_create_filename(const char *db,
                                                       const char *journal,
                                                       const char *wal, int n,
                                                       const char **params) {
  if (!db || !journal || !wal || n < 0 || (n && !params)) {
    return NULL;
  }
  /* Four leading zeros, three name terminators, one parameter terminator
   * and two zeros after the WAL name, as in SQLite's VFS layout. */
  size_t size = 10;
  const char *names[] = {db, journal, wal};
  for (int i = 0; i < 3; ++i) {
    size_t len = strlen(names[i]);
    if (len > SIZE_MAX - size) {
      return NULL;
    }
    size += len;
  }
  size_t count = 2 * (size_t)n;
  for (size_t i = 0; i < count; ++i) {
    if (!params[i] || (!(i % 2) && !*params[i])) {
      return NULL;
    }
    size_t len = strlen(params[i]);
    if (len >= SIZE_MAX - size) {
      return NULL;
    }
    size += len + 1;
  }
  char *base = calloc(1, size);
  if (!base) {
    return NULL;
  }
  char *next = zsql_copy_name(base + 4, db);
  for (size_t i = 0; i < count; ++i) {
    next = zsql_copy_name(next, params[i]);
  }
  next = zsql_copy_name(next + 1, journal);
  zsql_copy_name(next, wal);
  return base + 4;
}

static inline void sqlite3_free_filename(sqlite3_filename file) {
  if (file) {
    free((char *)file - 4);
  }
}

static inline const char *sqlite3_filename_database(sqlite3_filename file) {
  if (file) {
    while (file[-1] || file[-2] || file[-3] || file[-4]) {
      --file;
    }
  }
  return file;
}

static inline const char *zsql_next_name(const char *name) {
  return name + strlen(name) + 1;
}

static inline const char *sqlite3_filename_journal(sqlite3_filename file) {
  if (!file) {
    return NULL;
  }
  const char *p = zsql_next_name(sqlite3_filename_database(file));
  while (*p) {
    p = zsql_next_name(zsql_next_name(p));
  }
  return p + 1;
}

static inline const char *sqlite3_filename_wal(sqlite3_filename file) {
  return file ? zsql_next_name(sqlite3_filename_journal(file)) : NULL;
}

static inline const char *sqlite3_uri_key(sqlite3_filename file, int index) {
  if (!file || index < 0) {
    return NULL;
  }
  const char *key = zsql_next_name(sqlite3_filename_database(file));
  while (*key && index-- > 0) {
    key = zsql_next_name(zsql_next_name(key));
  }
  return *key ? key : NULL;
}

static inline const char *sqlite3_uri_parameter(sqlite3_filename file,
                                                const char *name) {
  if (!file || !name) {
    return NULL;
  }
  const char *key = zsql_next_name(sqlite3_filename_database(file));
  while (*key) {
    const char *value = zsql_next_name(key);
    if (!strcmp(key, name)) {
      return value;
    }
    key = zsql_next_name(value);
  }
  return NULL;
}

static inline int zsql_uri_digit(int c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  c = zsql_lower(c);
  return c >= 'a' && c <= 'f' ? c - 'a' + 10 : 16;
}

/* Boolean pragmas use a 32-bit numeric prefix. Integer parameters require
 * the complete value, with two's-complement hexadecimal literals. */
static inline int zsql_uri_number(const char *s, int boolean, long long *out) {
  int hex = s[0] == '0' && (s[1] == 'x' || s[1] == 'X');
  int neg = 0;
  if (hex) {
    s += 2;
  } else if (!boolean) {
    while (*s == ' ' || *s == '\t' || *s == '\n') {
      ++s;
    }
    neg = *s == '-';
    if (neg || *s == '+') {
      ++s;
    }
    if (*s < '0' || *s > '9') {
      return 0;
    }
  }
  unsigned base = hex ? 16 : 10;
  uint64_t max = boolean ? 2147483647 : hex ? UINT64_MAX : (uint64_t)INT64_MAX + neg;
  uint64_t value = 0;
  for (;;) {
    unsigned digit = (unsigned)zsql_uri_digit(*s);
    if (digit >= base) {
      break;
    }
    if (value > (max - digit) / base) {
      return 0;
    }
    value = value * base + digit;
    ++s;
  }
  if (!boolean && !hex) {
    /* SQLite's decimal scanner passes the first byte outside its prefix
     * alphabet to the integer parser. CR, VT and FF terminate that prefix
     * and are treated as trailing whitespace by the parser. */
    while (*s == ' ' || *s == '\t' || *s == '\n') {
      ++s;
    }
    if (*s >= '\v' && *s <= '\r') {
      s += strlen(s);
    }
  }
  if (!boolean && *s) {
    return 0;
  }
  if (value > INT64_MAX) {
    *out = -1 - (long long)(UINT64_MAX - value);
  } else {
    *out = neg ? -(long long)value : (long long)value;
  }
  return 1;
}

static inline int sqlite3_uri_boolean(sqlite3_filename file, const char *name,
                                      int missing) {
  const char *s = sqlite3_uri_parameter(file, name);
  if (s) {
    if (*s >= '0' && *s <= '9') {
      long long value = 0;
      return zsql_uri_number(s, 1, &value) && value != 0;
    }
    if (!sqlite3_stricmp(s, "yes") || !sqlite3_stricmp(s, "on") ||
        !sqlite3_stricmp(s, "true")) {
      return 1;
    }
    if (!sqlite3_stricmp(s, "no") || !sqlite3_stricmp(s, "off") ||
        !sqlite3_stricmp(s, "false")) {
      return 0;
    }
  }
  return missing != 0;
}

static inline long long sqlite3_uri_int64(sqlite3_filename file, const char *name,
                                          long long missing) {
  const char *s = sqlite3_uri_parameter(file, name);
  long long value = 0;
  return s && zsql_uri_number(s, 0, &value) ? value : missing;
}
#endif
