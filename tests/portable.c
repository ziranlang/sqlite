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

int main(void) {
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
