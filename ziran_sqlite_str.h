#ifndef ZIRAN_SQLITE_STR_H
#define ZIRAN_SQLITE_STR_H
/* Shared C99 builder following SQLite 3.50.4 src/printf.c (public domain).
 * Use the SDK allocator and keep SQLite quoting independent of host printf. */
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#ifndef SQLITE_NOMEM
#define SQLITE_NOMEM 7
#endif
#ifndef SQLITE_TOOBIG
#define SQLITE_TOOBIG 18
#endif
#ifndef SQLITE_MAX_LENGTH
#define SQLITE_MAX_LENGTH 1000000000
#endif
struct sqlite3;

typedef struct sqlite3_str {
  char *text;
  int used, capacity, limit, error;
} sqlite3_str;

static inline sqlite3_str *sqlite3_str_new(struct sqlite3 *db) {
  static sqlite3_str oom = {0, 0, 0, -1, SQLITE_NOMEM};
  sqlite3_str *s = (sqlite3_str *)calloc(1, sizeof(sqlite3_str));
  if (!s) {
    return &oom;
  }
  s->limit = SQLITE_MAX_LENGTH;
#ifdef SQLITE_LIMIT_LENGTH
  if (db) {
    s->limit = sqlite3_limit(db, SQLITE_LIMIT_LENGTH, -1);
  }
#else
  (void)db;
#endif
  return s;
}

static inline void sqlite3_str_reset(sqlite3_str *s) {
  if (s->text) {
    free(s->text);
    s->text = NULL;
    s->used = 0;
    s->capacity = 0;
  }
}

static inline int sqlite3_str_errcode(sqlite3_str *s) {
  return s ? s->error : SQLITE_NOMEM;
}

static inline int sqlite3_str_length(sqlite3_str *s) {
  return s ? s->used : 0;
}

static inline char *sqlite3_str_value(sqlite3_str *s) {
  if (!s || !s->used) {
    return NULL;
  }
  s->text[s->used] = 0;
  return s->text;
}

static inline char *sqlite3_str_finish(sqlite3_str *s) {
  char *text = sqlite3_str_value(s);
  if (s && s->limit >= 0) {
    free(s);
  }
  return text;
}

static inline char *zsql_extend(sqlite3_str *s, int n) {
  if (s->error || n <= 0) {
    return NULL;
  }
  if (n >= s->limit - s->used) {
    sqlite3_str_reset(s);
    s->error = SQLITE_TOOBIG;
    return NULL;
  }
  int end = s->used + n;
  if (end >= s->capacity) {
    int size = end + 1;
    if (size < s->limit / 2) {
      size *= 2;
    }
    char *next = (char *)realloc(s->text, size);
    if (!next) {
      sqlite3_str_reset(s);
      s->error = SQLITE_NOMEM;
      return NULL;
    }
    s->text = next;
    s->capacity = size;
  }
  s->used = end;
  return s->text + (end - n);
}

static inline void sqlite3_str_append(sqlite3_str *s, const char *text, int n) {
  char *out = zsql_extend(s, n);
  if (out) {
    memcpy(out, text, n);
  }
}

static inline void sqlite3_str_appendall(sqlite3_str *s, const char *text) {
  if (text) {
    sqlite3_str_append(s, text, (int)strlen(text));
  }
}

static inline void sqlite3_str_appendchar(sqlite3_str *s, int n, char c) {
  char *out = zsql_extend(s, n);
  if (out) {
    memset(out, c, n);
  }
}

static inline void zsql_field(sqlite3_str *s, const char *str, char type, int precision,
                              int utf, int alt) {
  int quote = type == 'Q' && str;
  char escape = type == 'w' ? '"' : type == 'q' || type == 'Q' ? '\'' : 0;
  if (!str) {
    str = type == 'Q' ? "NULL" : escape ? "(NULL)" : "";
  }
  int n = 0, control = 0;
  while (precision != 0 && str[n]) {
    unsigned char c = str[n++];
    if (c < 32) {
      control = 1;
    }
    if (utf && c >= 192) {
      while ((str[n] & 192) == 128) {
        n++;
      }
    }
    if (precision > 0) {
      precision--;
    }
  }
  int unicode = alt && (type == 'q' || (type == 'Q' && control));
  if (quote) {
    sqlite3_str_appendall(s, unicode ? "unistr('" : "'");
  }
  int start = 0;
  for (int i = 0; escape && i < n; i++) {
    unsigned char c = str[i];
    if (c == escape || (unicode && c == '\\')) {
      sqlite3_str_append(s, str + start, i + 1 - start);
      start = i;
    } else if (unicode && c < 32) {
      sqlite3_str_append(s, str + start, i - start);
      sqlite3_str_appendall(s, "\\u00");
      sqlite3_str_appendchar(s, 1, '0' + (c >> 4));
      sqlite3_str_appendchar(s, 1, "0123456789abcdef"[c & 15]);
      start = i + 1;
    }
  }
  sqlite3_str_append(s, str + start, n - start);
  if (quote) {
    sqlite3_str_appendall(s, unicode ? "')" : "'");
  }
}

static inline int zsql_decimal(const char **p) {
  int n = 0;
  while (**p >= '0' && **p <= '9') {
    if (n < 100000000) {
      n = n * 10 + **p - '0';
    }
    (*p)++;
  }
  return n;
}

static inline void sqlite3_str_vappendf(sqlite3_str *s, const char *fmt, va_list args) {
  while (*fmt) {
    const char *literal = fmt;
    while (*fmt && *fmt != '%') {
      fmt++;
    }
    sqlite3_str_append(s, literal, (int)(fmt - literal));
    if (!*fmt) {
      break;
    }
    fmt++;
    if (!*fmt) {
      sqlite3_str_appendchar(s, 1, '%');
      break;
    }
    int left = 0, zero = 0, utf = 0, alt = 0, comma = 0;
    char sign = 0;
    while (*fmt && strchr("-+ 0!#,", *fmt)) {
      char flag = *fmt++;
      if (flag == '-') {
        left = 1;
      }
      if (flag == '0') {
        zero = 1;
      }
      if (flag == '!') {
        utf = 1;
      }
      if (flag == '#') {
        alt = 1;
      }
      if (flag == ',') {
        comma = 1;
      }
      if (flag == '+' || (flag == ' ' && !sign)) {
        sign = flag;
      }
    }
    int width = 0, precision = -1;
    if (*fmt == '*') {
      fmt++;
      width = va_arg(args, int);
      if (width < 0) {
        left = 1;
        width = width < -2147483647 ? 0 : -width;
      }
    } else {
      width = zsql_decimal(&fmt);
    }
    if (*fmt == '.') {
      fmt++;
      if (*fmt == '*') {
        fmt++;
        precision = va_arg(args, int);
        if (precision < 0) {
          precision = precision < -2147483647 ? -1 : -precision;
        }
      } else {
        precision = zsql_decimal(&fmt);
      }
    }
    int size = 0;
    while (*fmt == 'l' && size < 2) {
      fmt++;
      size++;
    }
    char type = *fmt++;
    if (!type) {
      return;
    }
    int start = s->used;
    if (strchr("sqQwz", type)) {
      char *str = va_arg(args, char *);
      zsql_field(s, str, type, precision, utf, alt);
      if (type == 'z') {
        free(str);
      }
    } else if (type == '%') {
      sqlite3_str_appendchar(s, 1, '%');
    } else if (type == 'c') {
      int c = va_arg(args, int);
      sqlite3_str_appendchar(s, precision > 0 ? precision : 1, (char)c);
    } else if (type == 'n') {
      int *count = va_arg(args, int *);
      if (count) {
        *count = s->used;
      }
      continue;
    } else if (strchr("diuxXopr", type)) {
      unsigned long long value;
      if (type == 'd' || type == 'i' || type == 'r') {
        long long v;
        if (size == 2) {
          v = va_arg(args, long long);
        } else if (size) {
          v = va_arg(args, long);
        } else {
          v = va_arg(args, int);
        }
        value = (unsigned long long)v;
        if (v < 0) {
          sign = '-';
          value = 0ULL - value;
        }
      } else {
        sign = 0;
        if (type == 'p') {
          value = (unsigned long long)va_arg(args, void *);
        } else if (size == 2) {
          value = va_arg(args, unsigned long long);
        } else if (size) {
          value = va_arg(args, unsigned long);
        } else {
          value = va_arg(args, unsigned int);
        }
      }
      int base = type == 'o' ? 8 : strchr("xXp", type) ? 16 : 10;
      const char *digits = type == 'x' ? "0123456789abcdef" : "0123456789ABCDEF";
      char buf[32];
      int pos = 32;
      if (type == 'r') {
        int last = value % 100;
        const char *suffix = last / 10 == 1   ? "th"
                             : last % 10 == 1 ? "st"
                             : last % 10 == 2 ? "nd"
                             : last % 10 == 3 ? "rd"
                                              : "th";
        buf[--pos] = suffix[1];
        buf[--pos] = suffix[0];
      }
      if (!value) {
        alt = 0;
      }
      do {
        buf[--pos] = digits[value % base];
        value /= base;
      } while (value);
      if (sign) {
        sqlite3_str_appendchar(s, 1, sign);
      }
      if (alt && base == 16) {
        sqlite3_str_appendall(s, type == 'x' ? "0x" : "0X");
      }
      if (zero && width - !!sign > precision) {
        precision = width - !!sign;
      }
      if (alt && base == 8 && precision <= 32 - pos) {
        sqlite3_str_appendchar(s, 1, '0');
      }
      int zeros = precision - (32 - pos);
      if (comma && base == 10 && type != 'r') {
        for (int i = zeros > 0 ? -zeros : 0; i < 32 - pos && !s->error; i++) {
          sqlite3_str_appendchar(s, 1, i < 0 ? '0' : buf[pos + i]);
          if ((31 - pos - i) && (31 - pos - i) % 3 == 0) {
            sqlite3_str_appendchar(s, 1, ',');
          }
        }
      } else {
        sqlite3_str_appendchar(s, zeros, '0');
        sqlite3_str_append(s, buf + pos, 32 - pos);
      }
    } else {
      return;
    }
    if (s->error) {
      continue;
    }
    int length = s->used - start;
    int spaces = width - length;
    if (utf) {
      for (int i = start; i < s->used; i++) {
        if ((s->text[i] & 192) == 128) {
          spaces++;
        }
      }
    }
    if (spaces > 0 && zsql_extend(s, spaces)) {
      char *field = s->text + start;
      if (!left) {
        memmove(field + spaces, field, length);
      }
      memset(field + (left ? length : 0), ' ', spaces);
    }
  }
}

static inline void sqlite3_str_appendf(sqlite3_str *s, const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  sqlite3_str_vappendf(s, fmt, args);
  va_end(args);
}
#endif
