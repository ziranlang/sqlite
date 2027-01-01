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
  /* For snprintf, count the entire field for alignment even if only a
   * prefix fits. The caller's storage is never reallocated or freed. */
  int fixed, characters;
  long long field_width;
} sqlite3_str;

static inline sqlite3_str *sqlite3_str_new(struct sqlite3 *db) {
  static sqlite3_str oom = {0, 0, 0, -1, SQLITE_NOMEM, 0, 0, 0};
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
  if (n <= 0) {
    return;
  }
  s->field_width += n;
  if (s->characters) {
    for (int i = 0; i < n; i++) {
      if ((text[i] & 192) == 128) {
        s->field_width--;
      }
    }
  }
  if (s->fixed && n >= s->capacity - s->used) {
    n = s->capacity - s->used - 1;
  }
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
  if (n <= 0) {
    return;
  }
  s->field_width += n;
  if (s->fixed && n >= s->capacity - s->used) {
    n = s->capacity - s->used - 1;
  }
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
  unsigned int n = 0;
  while (**p >= '0' && **p <= '9') {
    n = n * 10 + **p - '0';
    (*p)++;
  }
  return (int)(n & 0x7fffffffU);
}

/* SQLite 3.50.4 util.c, dekkerMul2 and sqlite3FpDecode (public domain).
 * Preserve the low part while scaling into the 18-19 decimal digit range. */
static inline double zsql_high(double x) {
  unsigned long long bits;
  memcpy(&bits, &x, 8);
  bits &= 0xfffffffffc000000ULL;
  memcpy(&x, &bits, 8);
  return x;
}

static inline void zsql_scale(double *x, double y, double low) {
  double hx = zsql_high(x[0]), hy = zsql_high(y);
  volatile double tx = x[0] - hx, ty = y - hy;
  volatile double p = hx * hy, q = hx * ty + tx * hy;
  volatile double sum = p + q, error = p - sum + q + tx * ty;
  error = x[0] * low + x[1] * y + error;
  x[0] = sum + error;
  x[1] = sum - x[0] + error;
}

static inline int zsql_printed_digits(double value, char *digits, int *point,
                                      int rounding, int maximum) {
  double x[2] = {value, 0.0};
  int exp = 0;
  if (value == 0) {
    *point = 1;
    digits[0] = '0';
    return 1;
  }
  if (value > 9.223372036854774784e18) {
    while (x[0] > 9.223372036854774784e118) {
      zsql_scale(x, 1e-100, -1.99918998026028836196e-117);
      exp += 100;
    }
    while (x[0] > 9.223372036854774784e28) {
      zsql_scale(x, 1e-10, -3.6432197315497741579e-27);
      exp += 10;
    }
    while (x[0] > 9.223372036854774784e18) {
      zsql_scale(x, 0.1, -5.5511151231257827021e-18);
      exp++;
    }
  } else {
    while (x[0] < 9.223372036854774784e-83) {
      zsql_scale(x, 1e100, -1.5902891109759918046e83);
      exp -= 100;
    }
    while (x[0] < 9.223372036854774784e7) {
      zsql_scale(x, 1e10, 0);
      exp -= 10;
    }
    while (x[0] < 9.223372036854774784e17) {
      zsql_scale(x, 10, 0);
      exp--;
    }
  }
  long long v = (long long)x[0] + (long long)x[1];
  char reverse[20];
  int n = 0;
  do {
    reverse[n++] = '0' + v % 10;
    v /= 10;
  } while (v);
  for (int i = 0; i < n; i++) {
    digits[i] = reverse[n - i - 1];
  }
  *point = n + exp;
  if (rounding <= 0) {
    rounding = *point - rounding;
  }
  if (rounding > maximum) {
    rounding = maximum;
  }
  if (rounding >= 0 && rounding < n) {
    n = rounding;
    if (digits[n] >= '5') {
      int i = n;
      while (i && digits[i - 1] == '9') {
        i--;
      }
      if (i) {
        digits[i - 1]++;
        n = i;
      } else {
        digits[0] = '1';
        n = 1;
        (*point)++;
      }
    }
  }
  while (n && digits[n - 1] == '0') {
    n--;
  }
  return n;
}

static inline void zsql_real(sqlite3_str *s, double value, char type, int precision,
                             int width, char sign, int alt, int bang, int comma,
                             int zero, int left) {
  if (value != value) {
    sqlite3_str_appendall(s, zero ? "null" : "NaN");
    return;
  }
  if (value < 0) {
    value = -value;
    sign = '-';
  }
  int generic = type == 'g' || type == 'G';
  if (precision < 0) {
    precision = 6;
  }
  if (generic && !precision) {
    precision = 1;
  }
  /* Leave room for exponent adjustment without overflowing an int. */
  if (precision > 2147483000) {
    precision = 2147483000;
  }
  int point, n;
  char digits[20];
  if (value > 1.7976931348623157e308) {
    if (!zero) {
      if (sign) {
        sqlite3_str_appendchar(s, 1, sign);
      }
      sqlite3_str_appendall(s, "Inf");
      return;
    }
    digits[0] = '9';
    point = 1000;
    n = 1;
  } else {
    int rounding = type == 'f' ? -precision : generic ? precision : precision + 1;
    n = zsql_printed_digits(value, digits, &point, rounding, bang ? 26 : 16);
  }
  int exp = point - 1;
  int scientific = generic ? exp < -4 || exp >= precision : type != 'f';
  if (scientific) {
    point = 1;
  }
  if (generic) {
    precision -= point;
  }
  int decimal = precision || alt || bang;
  if (generic ? !alt : bang) {
    if (precision > n - point) {
      precision = n - point;
    }
    if (precision <= 0 || !n || point + precision <= 0) {
      decimal = bang;
      precision = bang ? 1 : 0;
    }
  }
  int whole = point > 0 ? point : 1;
  int exponent = exp < 0 ? -exp : exp;
  long long length = (long long)whole + !!sign + decimal + precision;
  if (comma) {
    length += (whole - 1) / 3;
  }
  if (scientific) {
    length += exponent >= 100 ? 5 : 4;
  }
  if (sign) {
    sqlite3_str_appendchar(s, 1, sign);
  }
  if (zero && !left && length < width) {
    sqlite3_str_appendchar(s, width - (int)length, '0');
  }
  for (int i = 0; i < whole; i++) {
    sqlite3_str_appendchar(s, 1, point > 0 && i < n ? digits[i] : '0');
    if (comma && i + 1 < whole && (whole - i - 1) % 3 == 0) {
      sqlite3_str_appendchar(s, 1, ',');
    }
  }
  if (decimal) {
    sqlite3_str_appendchar(s, 1, '.');
  }
  int i = 0;
  while (i < precision && point + i < n) {
    sqlite3_str_appendchar(s, 1, point + i < 0 ? '0' : digits[point + i]);
    i++;
  }
  sqlite3_str_appendchar(s, precision - i, '0');
  if (scientific) {
    sqlite3_str_appendchar(s, 1, type == 'G' || type == 'E' ? 'E' : 'e');
    sqlite3_str_appendchar(s, 1, exp < 0 ? '-' : '+');
    if (exponent >= 100) {
      sqlite3_str_appendchar(s, 1, '0' + exponent / 100);
    }
    sqlite3_str_appendchar(s, 1, '0' + exponent / 10 % 10);
    sqlite3_str_appendchar(s, 1, '0' + exponent % 10);
  }
}

static inline void zsql_character(sqlite3_str *s, unsigned int c, int repeat) {
  if (c < 128) {
    sqlite3_str_appendchar(s, repeat, (char)c);
    return;
  }
  char bytes[4];
  int n = c < 2048 ? 2 : c < 65536 ? 3 : 4;
  for (int i = n - 1; i > 0; i--) {
    bytes[i] = (char)(128 | (c & 63));
    c >>= 6;
  }
  bytes[0] = (char)(n == 2 ? 192 | c : n == 3 ? 224 | c : 240 | (c & 7));
  for (int i = 0; i < repeat && !s->error; i++) {
    if (s->fixed && s->used == s->capacity - 1) {
      break;
    }
    sqlite3_str_append(s, bytes, n);
  }
  s->field_width = repeat;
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
    s->field_width = 0;
    s->characters = utf && width && strchr("sqQwz", type);
    if (strchr("sqQwz", type)) {
      char *str = va_arg(args, char *);
      zsql_field(s, str, type, precision, utf, alt);
      if (type == 'z') {
        free(str);
      }
    } else if (type == '%') {
      sqlite3_str_appendchar(s, 1, '%');
    } else if (type == 'c') {
      zsql_character(s, va_arg(args, unsigned int), precision > 0 ? precision : 1);
    } else if (strchr("feEgG", type)) {
      zsql_real(s, va_arg(args, double), type, precision, width, sign, alt, utf, comma,
                zero, left);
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
      if (alt && base == 8) {
        sqlite3_str_appendchar(s, 1, '0');
      }
      int zeros = precision - (32 - pos);
      if (comma && base == 10 && type != 'r') {
        for (int i = zeros > 0 ? -zeros : 0; i < 32 - pos && !s->error; i++) {
          if (s->fixed && s->used == s->capacity - 1) {
            int remaining = 32 - pos - i;
            s->field_width += (long long)remaining + (remaining - 1) / 3;
            break;
          }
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
    s->characters = 0;
    if (width > s->field_width) {
      int spaces = width - (int)s->field_width;
      if (left) {
        sqlite3_str_appendchar(s, spaces, ' ');
      } else {
        /* The field may already fill a bounded output buffer. Insert the
         * leading padding and keep only the prefix that still fits. */
        if (s->fixed && spaces >= s->capacity - start) {
          spaces = s->capacity - start - 1;
        }
        sqlite3_str_appendchar(s, spaces, ' ');
        if (!s->error && spaces) {
          char *field = s->text + start;
          int length = s->used - start - spaces;
          memmove(field + spaces, field, length);
          memset(field, ' ', spaces);
        }
      }
    }
  }
}

static inline void sqlite3_str_appendf(sqlite3_str *s, const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  sqlite3_str_vappendf(s, fmt, args);
  va_end(args);
}

static inline char *sqlite3_vmprintf(const char *fmt, va_list args) {
  if (!fmt) {
    return NULL;
  }
  sqlite3_str s = {0};
  s.limit = SQLITE_MAX_LENGTH;
  sqlite3_str_vappendf(&s, fmt, args);
  if (s.error) {
    return NULL;
  }
  /* Unlike sqlite3_str_finish, an empty result is an owned string. */
  if (!s.text) {
    return (char *)calloc(1, 1);
  }
  s.text[s.used] = 0;
  return s.text;
}

static inline char *sqlite3_mprintf(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  char *result = sqlite3_vmprintf(fmt, args);
  va_end(args);
  return result;
}

static inline char *sqlite3_vsnprintf(int n, char *out, const char *fmt, va_list args) {
  if (n > 0 && out) {
    sqlite3_str s = {0};
    s.text = out;
    s.capacity = s.limit = n;
    s.fixed = 1;
    if (fmt) {
      sqlite3_str_vappendf(&s, fmt, args);
    }
    out[s.used] = 0;
  }
  return out;
}

static inline char *sqlite3_snprintf(int n, char *out, const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  char *result = sqlite3_vsnprintf(n, out, fmt, args);
  va_end(args);
  return result;
}
#endif
