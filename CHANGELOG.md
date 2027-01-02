# Changelog

## Unreleased

- Read integers from REAL and UTF-8 text columns and SQL function arguments directly on ZX.
- Reuse named parameter positions across SQLite statement resets so repeated inserts can send their binds together.
- Speed up SQLite callbacks and binds on ZX, process discarded rows inside SQLite and read NULLs and column counts locally.
- Run statements several times faster on ZX. Parameters go to SQLite with the next step, and a row comes back with all its columns in one call. SQL functions get their arguments the same way.
- Use the shared SQL core for the calls between an app and the native library.
- Set the folders of SQLite on Windows with `sqlite3_win32_set_directory`, and ask who holds a mutex with a debugging library.
- Load native SQLite extensions from C99, SQL and TypeScript in apps that set `native_extensions = "sqlite"` in their `ziran.toml`. Without it, loading stays off, now also with system libraries that start with it on.
- Start with system SQLite libraries older than 3.50, which lack `sqlite3_setlk_timeout`.
- Write file systems, virtual tables and R*Tree queries in C99 on ZX.
- Record, apply, invert, join and rebase changesets with the session extension from C99 on ZX.
- Use snapshots, mutexes, file controls, engine settings and automatic extensions from C99 on ZX.
- Write SQL functions, aggregates, window functions, collations and connection hooks in C99 on ZX.
- Open files for writing and shared in-memory databases with `sqlite3_open_v2` from C99 on ZX.
- Run every statement in `sqlite3_exec` text after an empty one, and return its real error code.
- Configure per-connection SQLite switches such as foreign key enforcement from C99 on ZX.
- Open UTF-16 in-memory databases with `sqlite3_open16` from C99 on ZX.
- Run SQLite WAL checkpoints, read frame counts and configure automatic checkpoints from C99 on ZX.
- Read SQLite table column types, collations and constraints from C99 on ZX.
- Attach named C99 client data to SQLite connections and release it on replacement, removal or close.
- Inspect SQLite query plans, measure scans and reset statement counters from C99 on ZX.
- Read source database, table and column names in UTF-8 and UTF-16 from SQLite queries on ZX.
- Inspect SQLite engine memory usage, reset peak counters and request memory release from C99 on ZX.
- Select rows for UPDATE and DELETE with ORDER BY, LIMIT and OFFSET in the extended Linux build.
- Save and restore in-memory SQLite database images from portable C99 on ZX. Deny ATTACH safely when the authorizer has no connection context.
- Create SQLite filename handles and inspect journal, WAL and URI metadata in C99 and ZX.
- Format allocated strings and bounded buffers with the SQLite printf family in C99 and ZX.
- Inspect SQLite versions, build options, schema names and system errors, and read UTF-16 diagnostics on ZX.
- Build a verified SQLite 3.50.4 Linux library with full-text search, spatial indexes and read-only page inspection.
- Match text with UTF-8 REGEXP patterns and compare names with soundex() in SQL.
- Inspect SQLite connection statistics, interrupt queries and bind values and 64-bit BLOB sizes on ZX.
- Collect SQLite results as owned text tables and resize SQLite buffers from C99 on ZX.
- Prepare UTF-16 SQL, bind native or explicit byte orders and read UTF-16 columns from C99 on ZX.
- Copy SQLite databases incrementally with online backup and page progress from C99 on ZX.
- Inspect, convert and duplicate SQLite column values from C99 on ZX.
- Read and write SQLite BLOBs incrementally from C99 on ZX.
- Inspect SQLite transactions, exact row IDs, change counts and prepared statements from C99 on ZX.
- Support SQLite string comparisons, LIKE, GLOB, SQL completion and keyword lookup in portable C99.
- Open named databases, independent files and immutable imports on Windows.
- Open databases below linked parent directories, as Android's `/data/user/0`, and create
  new `openAt` files with mode 0600 under any umask.
- Add a crash-safe native journal for pending document edits.
- Add owned Uint8Array BLOB parameters/results and exact signed int64 decimal transfers.
- Expose autocommit state and independent openAt connections with explicit create,
  live readOnly and busyTimeoutMs options; default to existing-only read/write.
- Preserve open and immutable openReadOnly APIs; add focused real SQLite/ZX and
  compiled TypeScript tests for lifetime, integer boundaries and contention.
