#ifndef ZIRAN_SQLITE_H
#define ZIRAN_SQLITE_H
/* Portable string and SQL utilities adapted from SQLite 3.50.4 (public domain),
 * util.c, utf.c, func.c and complete.c. No connection or host library needed. */
#include "keywords.h"
#define SQLITE_OK 0
#define SQLITE_ERROR 1

static inline int zsql_lower(int c) {
  return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static inline int zsql_compare(const char *a, const char *b, int n) {
  if (!a) {
    return b ? -1 : 0;
  }
  if (!b) {
    return 1;
  }
  while (n != 0) {
    int diff = zsql_lower((unsigned char)*a) - zsql_lower((unsigned char)*b);
    if (diff || !*a) {
      return diff;
    }
    a++;
    b++;
    if (n > 0) {
      n--;
    }
  }
  return 0;
}

static inline int sqlite3_stricmp(const char *a, const char *b) {
  return zsql_compare(a, b, -1);
}

static inline int sqlite3_strnicmp(const char *a, const char *b, int n) {
  return zsql_compare(a, b, n < 0 ? 0 : n);
}

/* SQLite consumes all continuation bytes following a lead byte, including
 * malformed sequences. A standalone continuation byte represents itself. */
static inline unsigned zsql_read(const char **cursor) {
  const char *p = *cursor;
  unsigned c = (unsigned char)*p;
  if (!c) {
    return 0;
  }
  p++;
  if (c >= 192) {
    c &= c < 224 ? 31 : c < 240 ? 15 : c < 248 ? 7 : c < 252 ? 3 : c < 254 ? 1 : 0;
    while ((*p & 192) == 128) {
      c = (c << 6) + (*p & 63);
      p++;
    }
    if (c < 128 || (c & 0xfffff800u) == 0xd800 || (c & 0xfffffffeu) == 0xfffe) {
      c = 0xfffd;
    }
  }
  *cursor = p;
  return c;
}

static inline int zsql_set(const char **pattern, unsigned value) {
  unsigned c = zsql_read(pattern), prior = 0;
  int inverse = c == '^', seen = 0;
  if (inverse) {
    c = zsql_read(pattern);
  }
  if (c == ']') {
    seen = value == ']';
    c = zsql_read(pattern);
  }
  while (c && c != ']') {
    if (c == '-' && prior && **pattern && **pattern != ']') {
      unsigned end = zsql_read(pattern);
      if (prior <= value && value <= end) {
        seen = 1;
      }
      prior = 0;
    } else {
      if (c == value) {
        seen = 1;
      }
      prior = c;
    }
    c = zsql_read(pattern);
  }
  return c && seen != inverse;
}

/* Only the latest wildcard needs a retry position. Once reached, it can
 * absorb any additional input an earlier wildcard could have consumed. */
static inline int zsql_match(const char *p, const char *s, unsigned escape, int like) {
  if (!p || !s) {
    return p != s;
  }
  unsigned many = like ? '%' : '*', one = like ? '_' : '?';
  const char *retry = 0, *start = 0;
  for (;;) {
    unsigned c = zsql_read(&p);
    if (c == many) {
      while ((unsigned char)*p == many || (unsigned char)*p == one) {
        if ((unsigned char)*p == one && !zsql_read(&s)) {
          return 2;
        }
        p++;
      }
      if (!*p) {
        return 0;
      }
      retry = p;
      start = s;
      continue;
    }
    if (!c && !*s) {
      return 0;
    }
    unsigned v = zsql_read(&s);
    if (c && v) {
      if (!like && c == '[') {
        if (zsql_set(&p, v)) {
          continue;
        }
      } else {
        if (like && c == escape) {
          c = zsql_read(&p);
        } else if (c == one) {
          continue;
        }
        if (c == v || (like && c < 128 && v < 128 && zsql_lower(c) == zsql_lower(v))) {
          continue;
        }
      }
    }
    if (!retry) {
      return 1;
    }
    if (!zsql_read(&start)) {
      return 2;
    }
    p = retry;
    s = start;
  }
}

static inline int sqlite3_strlike(const char *p, const char *s, unsigned escape) {
  return zsql_match(p, s, escape, 1);
}

static inline int sqlite3_strglob(const char *p, const char *s) {
  return zsql_match(p, s, 0, 0);
}

static inline int zsql_id(unsigned char c) {
  return c >= 128 || c == '_' || c == '$' || (c >= '0' && c <= '9') ||
         (zsql_lower(c) >= 'a' && zsql_lower(c) <= 'z');
}

static inline int zsql_token(const char *p, int n) {
  if (n == 7 && !sqlite3_strnicmp(p, "explain", 7)) {
    return 3;
  }
  if (n == 6 && !sqlite3_strnicmp(p, "create", 6)) {
    return 4;
  }
  if ((n == 4 && !sqlite3_strnicmp(p, "temp", 4)) ||
      (n == 9 && !sqlite3_strnicmp(p, "temporary", 9))) {
    return 5;
  }
  if (n == 7 && !sqlite3_strnicmp(p, "trigger", 7)) {
    return 6;
  }
  if (n == 3 && !sqlite3_strnicmp(p, "end", 3)) {
    return 7;
  }
  return 2;
}

static inline int sqlite3_complete(const char *p) {
  /* Columns: semicolon, space, other, EXPLAIN, CREATE, TEMP, TRIGGER, END.
   * Trigger bodies require a final semicolon, END and another semicolon. */
  const char *trans = "10234222"
                      "11234222"
                      "12222222"
                      "13324222"
                      "14222452"
                      "65555555"
                      "66555557"
                      "17555555";
  int state = 0;
  while (*p) {
    int token = 2;
    char c = *p++;
    if (c == ';') {
      token = 0;
    } else if (c == ' ' || c == '\r' || c == '\t' || c == '\n' || c == '\f') {
      continue;
    } else if (c == '/' && *p == '*') {
      p++;
      while (*p && !(p[0] == '*' && p[1] == '/')) {
        p++;
      }
      if (!*p) {
        return 0;
      }
      p += 2;
      continue;
    } else if (c == '-' && *p == '-') {
      while (*p && *p != '\n') {
        p++;
      }
      continue;
    } else if (c == '[' || c == '`' || c == '"' || c == '\'') {
      if (c == '[') {
        c = ']';
      }
      while (*p && *p != c) {
        p++;
      }
      if (!*p) {
        return 0;
      }
      p++;
    } else if (zsql_id(c)) {
      const char *word = p - 1;
      while (zsql_id(*p)) {
        p++;
      }
      token = zsql_token(word, p - word);
    }
    state = trans[state * 8 + token] - '0';
  }
  return state == 1;
}

static inline int sqlite3_keyword_count(void) {
  return sizeof(zsql_words) / sizeof(zsql_words[0]);
}

static inline int sqlite3_keyword_name(int i, const char **name, int *length) {
  if (i < 0 || i >= sqlite3_keyword_count()) {
    return SQLITE_ERROR;
  }
  const char *word = zsql_words[i];
  int n = 0;
  while (word[n]) {
    n++;
  }
  *name = word;
  *length = n;
  return SQLITE_OK;
}

static inline int sqlite3_keyword_check(const char *word, int n) {
  if (n < 2 || n > 17) {
    return 0;
  }
  for (int i = 0; i < sqlite3_keyword_count(); i++) {
    const char *key = zsql_words[i];
    int j = 0;
    while (j < n && key[j] &&
           zsql_lower((unsigned char)word[j]) == zsql_lower(key[j])) {
      j++;
    }
    if (j == n && !key[j]) {
      return 1;
    }
  }
  return 0;
}

#include <stdlib.h>

static inline void sqlite3_free(void *p) {
  free(p);
}
#if !__STDC_HOSTED__ && !defined(__GNUC__) && !defined(__clang__) && !defined(_MSC_VER)
#include "statement.h"
#endif
#include "ziran_sqlite_str.h"
#include "ziran_sqlite_filename.h"
#if !__STDC_HOSTED__ && !defined(__GNUC__) && !defined(__clang__) && !defined(_MSC_VER)
#include "engine.h"
#include "functions.h"
#include "vfs.h"
#include "vtab.h"
#include "session.h"
#endif
#endif
