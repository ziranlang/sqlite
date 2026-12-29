#ifdef TEST_PORTABLE_CORE
#include "../ziran_sqlite.h"
#else
#include <sqlite3.h>
#endif
#include <stdio.h>
#ifdef TEST_SQLITE_REFERENCE
#if SQLITE_VERSION_NUMBER != 3050004
#error Expected SQLite 3.50.4
#endif
#endif

static int filenames(void) {
  char db[] = "倉庫.db";
  char first[] = "first";
  const char *params[] = {"key", first, "key", "second", "KEY", "upper", "empty", ""};
  sqlite3_filename file = sqlite3_create_filename(db, "journal", "wal", 4, params);
  if (!file) {
    return 1;
  }
  db[0] = first[0] = 'x';
  const char *names[] = {file, sqlite3_filename_journal(file),
                         sqlite3_filename_wal(file)};
  for (int i = 0; i < 3; ++i) {
    const char *f = names[i];
    printf("%s %s %s %s %s %s\n", sqlite3_filename_database(f),
           sqlite3_filename_journal(f), sqlite3_filename_wal(f),
           sqlite3_uri_parameter(f, "key"), sqlite3_uri_parameter(f, "KEY"),
           sqlite3_uri_parameter(f, "empty"));
    for (int j = -1; j <= 4; ++j) {
      const char *key = sqlite3_uri_key(f, j);
      puts(key ? key : "absent");
    }
  }
  sqlite3_free_filename(file);
  sqlite3_free_filename(NULL);
  file = sqlite3_create_filename("", "", "", 0, NULL);
  if (!file || sqlite3_uri_key(file, 0) || sqlite3_uri_parameter(file, "key") ||
      sqlite3_filename_wal(NULL) || sqlite3_filename_journal(NULL) ||
      sqlite3_filename_database(NULL) || sqlite3_uri_key(NULL, 0)) {
    return 2;
  }
  sqlite3_free_filename(file);
  const char *cases[] = {"",
                         "no",
                         "YES",
                         "OfF",
                         "on",
                         "TRUE",
                         "false",
                         "normal",
                         "1x",
                         "-1",
                         "+1",
                         "0",
                         "000",
                         "  +97 ",
                         " 0x10",
                         "0x",
                         "0x10",
                         "0xZ",
                         "0x7fffffff",
                         "2147483648",
                         "0x80000000",
                         "0xFFFFFFFFFFFFFFFF",
                         "0x10000000000000000",
                         "0X00000000000000000000000000001",
                         "9223372036854775807",
                         "9223372036854775808",
                         "-9223372036854775808",
                         "-9223372036854775809",
                         "123.4",
                         "5e9",
                         "1 2",
                         "\r21",
                         "21\r4",
                         "21\f",
                         "0012abc",
                         "10_1",
                         "2147483647z",
                         "0x00000000001z",
                         "0xf000000000000001",
                         "\t-42\n"};
  for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
    const char *args[] = {"value", cases[i]};
    file = sqlite3_create_filename("data", "j", "w", 1, args);
    if (!file) {
      return 3;
    }
    printf("%d %d %lld %lld\n", sqlite3_uri_boolean(file, "value", 0),
           sqlite3_uri_boolean(file, "value", -1),
           sqlite3_uri_int64(file, "value", -79),
           sqlite3_uri_int64(file, "other", 123));
    sqlite3_free_filename(file);
  }
  return 0;
}

int main(void) {
  if (filenames()) {
    return 1;
  }
#ifdef TEST_SQLITE_REFERENCE
  if (sqlite3_libversion_number() != 3050004) {
    return 1;
  }
#endif
  printf("%d %d %d %d %d %d %d\n", sqlite3_stricmp("abc", "AZ"),
         sqlite3_strnicmp("ABC", "abc!", 3), sqlite3_strlike("%_a", "éA", 0),
         sqlite3_strglob("*[a-z]", "Hi"),
         sqlite3_complete("CREATE TEMP TRIGGER x BEGIN SELECT ';'; END;"),
         sqlite3_complete("create trigger x begin select 1;"), sqlite3_keyword_count());
  for (int i = -1; i <= sqlite3_keyword_count(); i++) {
    const char *word = 0;
    int length = 0;
    int rc = sqlite3_keyword_name(i, &word, &length);
    printf("%d %d ", rc, length);
    if (rc == SQLITE_OK) {
      for (int j = 0; j < length; j++) {
        putchar(word[j]);
      }
      printf(" %d", sqlite3_keyword_check(word, length));
    }
    putchar('\n');
  }
  const char *patterns[] = {
      0,      "",      "A",    "abc",    "a?",       "*",     "*[x-z]",      "[]]",
      "[^]]", "[a-z]", "[a-]", "[é-龍]", "[",        "**??a", "*a*b*",       "_*",
      "%_",   "%a%b",  "%_a",  "a!_",    "%!!",      "%!",    "!%",          "é%",
      "%é",   "龍_",   "%龍%", "_",      "\xc0\x80", "\x80",  "\xed\xa0\x80"};
  const char *texts[] = {0,    "",    "A",    "abc",  "a_",   "a!",          "%",
                         "!",  "_",   "]",    "y",    "-",    "é",           "É",
                         "龍", "猫é", "a龍b", "\x80", "\xff", "\xef\xbf\xbd"};
  for (int i = 0; i < (int)(sizeof(patterns) / sizeof(patterns[0])); i++) {
    for (int j = 0; j < (int)(sizeof(texts) / sizeof(texts[0])); j++) {
      const char *p = patterns[i], *s = texts[j];
      printf("%d %d %d %d %d %d %d %d %d\n", sqlite3_stricmp(p, s),
             sqlite3_strnicmp(p, s, -1), sqlite3_strnicmp(p, s, 0),
             sqlite3_strnicmp(p, s, 1), sqlite3_strglob(p, s), sqlite3_strlike(p, s, 0),
             sqlite3_strlike(p, s, '!'), sqlite3_strlike(p, s, '_'),
             sqlite3_strlike(p, s, 0x9f8d));
    }
  }
  const char *sql[] = {"",
                       ";",
                       "-- ;",
                       "select 1; -- hi",
                       "/*;*/",
                       "; /*",
                       "select ';'",
                       "select [;];",
                       "select `;`",
                       "select \";\";",
                       "explain query plan create temp trigger x begin x;",
                       "CREATE TEMPORARY TRIGGER x begin x;/* hi */end;",
                       "create trigger x begin x;end;select",
                       ";\v",
                       "create$ trigger x;",
                       "create triggeré x;",
                       "create trigger x; end --x\n;"};
  for (int i = 0; i < (int)(sizeof(sql) / sizeof(sql[0])); i++) {
    printf("%d\n", sqlite3_complete(sql[i]));
  }
  printf("%d %d %d\n", sqlite3_keyword_check("SeLeCtX", 6),
         sqlite3_keyword_check("SeLeCtX", 7), sqlite3_keyword_check("", 0));
  return 0;
}
