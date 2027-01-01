# SQLite

Import `open` from `ziran/sqlite/sqlite` to keep a local SQLite database. The
module is C: `database.c` binds the SQLite API as natives, `posix.c` stores
databases on Linux and `web.c` keeps them in browser storage. The TypeScript
entry only declares the natives.

```ts
import { open } from "ziran/sqlite/sqlite";

const database = open("catalog");
// On the web, poll database.ready() on later frames before the first query.
database.exec("CREATE TABLE IF NOT EXISTS item (name TEXT PRIMARY KEY, size INTEGER)");
database.run("INSERT OR REPLACE INTO item VALUES (?, ?)", ["mesh", 42]);
const rows = database.query("SELECT name, size FROM item WHERE size > ?", [10]);
```

`open(name)` takes a name of letters, digits, `_`, `-` and `.` (at most 128
bytes) and returns a `Database`:

- `ready()` is true once the database can be used. `error()` returns the reason
  when it failed to open, or an empty string.
- `exec(sql)` runs one or more statements without parameters.
- `run(sql, parameters)` runs one statement and returns the changed row count.
- `query(sql, parameters)` returns each row as a record of column names.
- `close()` releases the connection. Unreachable databases close when they are
  collected.

`openReadOnly(root, name)` opens a regular database snapshot previously copied
into the caller's private directory, such as an imported backup. `root` is an
absolute directory without `.` or `..` components; `name` follows the same
basename rules as `open`. The connection uses `SQLITE_OPEN_READONLY` and
`immutable=1`, never creates a missing database or writes journal/WAL sidecars,
and rejects symbolic links. Keep the imported snapshot unchanged until
`close()` on Linux and Android. Browsers read a regular snapshot from the runtime's
memory filesystem into a private SQLite buffer, without opening IndexedDB or
saving it there. Browser snapshots must use rollback journal format and contain
at most 64 MiB; WAL-mode images are rejected. The temporary source can be removed
after the browser connection opens. It provides the same `Database` methods;
attempted writes fail with SQLite's read-only error.
Opening a corrupt database can succeed before the first query; an
importer should check `PRAGMA quick_check` before reading its expected schema.

`openAt(root, name, options?)` opens an independent live file connection in a
caller-owned private directory. It uses the same safe absolute-root and basename
rules as `openReadOnly`, with no added `.db` suffix. Keep the directory and its
entries stable during open. Symlinks and nonregular entries are rejected.
Defaults are existing-only read/write, without creation or truncation. Set
`create: true` to permit creation, or `readOnly: true` for a live read-only
connection that participates in SQLite locking (rather than an immutable
snapshot). `readOnly` and `create` cannot both be true. `busyTimeoutMs` is an
integer from 0 to 2147483647, default 0, passed to SQLite's busy handler. It may
block the calling thread while SQLite waits for locks; SQLite can return BUSY
earlier to avoid deadlock. Ready/error reporting matches `open`. On browsers
this API opens the runtime's memory filesystem directly, with no IndexedDB
load or save; persistence and process locking depend on the host filesystem.

`database.autocommit()` reports SQLite's actual transaction state: false inside
an explicit transaction, true after commit or rollback. It raises on a closed,
failed or loading database, as query/run do.

Parameters support strings, numbers, booleans, `null`, `Uint8Array` and
`SqlInt64`. Safe whole numbers bind as integers; other numbers bind as doubles.
Booleans bind as 0 or 1. BLOB binds copy the selected Uint8Array view immediately,
including its offset and length. Query BLOBs are independent owned Uint8Arrays
that remain valid after later queries or closing the database. Empty BLOBs
remain distinct from SQL NULL.

Use `int64("9223372036854775807")` to bind exact 64-bit integers. It returns
`SqlInt64`, an object with a readonly `int64` decimal-string field. The signed
range is -9223372036854775808 through 9223372036854775807. Input must be canonical
decimal: no whitespace, plus, leading zeroes, negative zero or embedded NUL.
Equivalent `{ int64: decimal }` parameters are validated on binding. Query
INTEGERs within ±9007199254740991 remain numbers; larger INTEGERs return
SqlInt64 objects with exact decimal strings. Use doubles only when approximate
numeric transfer is intended. SQL/binding errors raise an error naming the
method; invalid int64 binds do not commit or roll back the caller's transaction.

```ts
import { openAt, int64 } from "ziran/sqlite/sqlite";
const db = openAt(privateDirectory, "catalog.db", { create: true, busyTimeoutMs: 50 });
db.exec("CREATE TABLE IF NOT EXISTS item (id INTEGER, data BLOB)");
db.run("INSERT INTO item VALUES (?, ?)", [int64("9007199254740993"), new Uint8Array([0, 255])]);
db.close();
```

## Linux engine with optional extensions

Run `python3 -B build-linux.py` in this module to build SQLite 3.50.4 with
FTS3/4/5, R-Tree, Geopoly, dbstat, read-only `sqlite_dbpage` inspection,
statement inspection, scan statistics, column metadata, math and session support. The build enables
SQLite defensive mode by default to block direct page and shadow table writes.
The recipe checks the archive digest and SQLite’s
[published source hash](https://www.sqlite.org/releaselog/3_50_4.html), then
runs SQL checks before writing the library and headers to `build/linux/`.
The system SQLite installation is unchanged.

From the SDK root, set `export SQLITE_HOME="$PWD/modules/sqlite/build/linux"`
before building a Linux host and running the SQLite tests. Use the same
setting for compiling and running the host. The pinned Android build has its own
configuration.

## Native extensions

SQLite can load extensions, libraries of native code with functions, collations,
virtual tables or file systems. An app that wants this says so in its `ziran.toml`:

```toml
[app]
native_extensions = "sqlite"
```

The `.zx` image keeps the setting. Without it nothing can load an extension, and
`sqlite3_enable_load_extension`, `sqlite3_load_extension`,
`SQLITE_DBCONFIG_ENABLE_LOAD_EXTENSION` and the SQL function `load_extension()` fail
with `SQLITE_AUTH` and a message that names the setting.

An extension is native code for one operating system and processor, so an app has to
bring one for each. It runs in the process of the app with all of its rights and
outside the memory safety of ZX: a mistake in it can crash the app or change its
memory. Load only libraries that you trust, and never one that a user or a server
names. Everything else in the image stays portable.

SQLite's own switch still applies. It starts off for every connection, also where the
SQLite library would start with it on.

```c
sqlite3_enable_load_extension(db, 1);
char *error = NULL;
if (sqlite3_load_extension(db, "/opt/app/spatial.so", NULL, &error)) {
  puts(error);
  sqlite3_free(error);
}
sqlite3_enable_load_extension(db, 0);
```

`sqlite3_enable_load_extension` allows the C function and `SELECT
load_extension('/opt/app/spatial.so')`. `SQLITE_DBCONFIG_ENABLE_LOAD_EXTENSION` allows
only the C function. Both take an entry point as well. SQLite finds the file, its
suffix and its entry point as
[its documentation](https://www.sqlite.org/loadext.html) says. In TypeScript,
`openAt(root, name, { nativeExtensions: true })` lets SQL load extensions.
`sqlite3_open_v2` opens a database with a file system from an extension when it gets
its name. That code decides itself which files it opens.

| Host | Native extensions |
| --- | --- |
| Linux, Windows | Yes |
| Android | No. Its SQLite is built without them |
| Web | No. A browser cannot load native code |

Where a host cannot load them, the same calls fail and say that instead.

`python3 -B tests/extension.py` builds small extensions and compares the C calls
natively and on ZX. `tests/extension-windows.sh` does the same on a private Wine prefix, also for the Windows directory calls.

## Text queries

`SELECT name FROM item WHERE name REGEXP '^item-[0-9]+$'` uses the UTF-8
regular expression engine in `ziran/text`. SQLite can reuse a compiled
pattern while scanning rows. NULL operands produce NULL. Invalid patterns,
invalid UTF-8 and search limits report SQL errors. `soundex(name)` returns a
four-character phonetic key or `?000` for input with no ASCII letters. These
functions are available through the database methods and the C99 provider.

## C99 clients on ZX

Include `<sqlite3.h>` and see `tests/statement.c` for a runnable caller. The
`sqlite.statement` provider reuses the host SQLite engine (public domain,
3.38 or newer for `sqlite3_error_offset`). Only the provider holds native
pointers. `sqlite3_open` and `sqlite3_open_v2` accept `:memory:`, in-memory URI
names such as `file:shared?mode=memory&cache=shared`, or the absolute path of a
regular file. The path rules of `openAt` apply, so `..`, relative names and
symbolic links return `SQLITE_CANTOPEN`. A file system written in the program
accepts its own names. SQL cannot attach databases or redirect temporary storage.

`sqlite3_open16` accepts a nul-terminated UTF-16 `:memory:` name, including
an optional byte-order mark. The provider validates the full name before calling
[SQLite 3.50.4 sqlite3_open16](https://github.com/sqlite/sqlite/blob/version-3.50.4/src/main.c)
so the new database defaults to native-endian UTF-16. File paths return
`SQLITE_CANTOPEN`.

`sqlite3_set_clientdata` attaches a named application pointer to a connection.
Use `sqlite3_get_clientdata` with the same case-sensitive name. Pass NULL as the
value to detach it. Replacement, removal and successful close call the previous
destructor once. A busy close preserves the binding. This adapts the public-domain
[SQLite 3.50.4 connection lifecycle](https://github.com/sqlite/sqlite/blob/version-3.50.4/src/main.c)
to the existing C99 connection wrapper. Names, pointers and callbacks stay in
the ZX image and are never sent to the host or exposed to SQL.

Use `sqlite3_libversion`, `sqlite3_libversion_number`, `sqlite3_sourceid`,
`sqlite3_threadsafe` and `sqlite3_compileoption_get` or `sqlite3_compileoption_used`
to inspect the engine linked to the host. The version and option strings remain
valid for the lifetime of the image. `sqlite3_db_name` requires SQLite 3.39 or
newer and returns a connection-owned schema name. `sqlite3_system_errno` reads
the connection’s last system error. `sqlite3_complete16` tests a terminated
UTF-16 statement and `sqlite3_errmsg16` returns a borrowed UTF-16 diagnostic.
Copy the message before calling SQLite again on the same connection.

`sqlite3_prepare_v3` accepts zero or combinations of `SQLITE_PREPARE_PERSISTENT`,
`SQLITE_PREPARE_NORMALIZE` and `SQLITE_PREPARE_NO_VTAB`. Inspect parameters,
statement activity, execution counters, declared column types and SQL through
the SQLite C calls. Free expanded SQL with `sqlite3_free`. Finalize every
statement, including those still running when `sqlite3_close_v2` returns.
Row IDs and 64-bit change counters cross ZX as eight bytes to preserve precision.

With SQLite 3.43 or newer, call `sqlite3_reset` before `sqlite3_stmt_explain`
to switch between ordinary execution (0), EXPLAIN (1) and EXPLAIN QUERY PLAN
(2). Bindings and the original SQL survive the switch. Read column metadata
again after changing modes.

The extended Linux engine enables `SQLITE_ENABLE_STMT_SCANSTATUS`. Use
`sqlite3_stmt_scanstatus` for loop counters and `sqlite3_stmt_scanstatus_v2`
with `SQLITE_SCANSTAT_COMPLEX` for other plan elements such as sorts. Returned
names and explanations belong to the statement until finalization. An invalid
index leaves the output unchanged. `sqlite3_stmt_scanstatus_reset` clears the
measurements. Hosts without the scan API raise a ZX error on these calls.

The provider forwards `sqlite3_memory_used`, `sqlite3_memory_highwater`,
`sqlite3_release_memory`, `sqlite3_status` and `sqlite3_status64` to the linked
SQLite engine. Counters and peak resets apply to the whole engine, including
other connections. They exclude ZX allocations. Builds with memory tracking
disabled can report zero. The 64-bit results reuse the row ID byte encoding.

`sqlite3_table_column_metadata` calls the linked SQLite engine. Pass a null
schema for unqualified lookup or a null column to check table existence.
Each output is optional. Copy the declared type and collation before calling
another SQLite API. The connection frees both copies on the next lookup or
close. Missing columns and views return `SQLITE_ERROR` with diagnostics from
`sqlite3_errmsg`.

The statement provider calls the linked SQLite engine for `sqlite3_wal_checkpoint`,
`sqlite3_wal_checkpoint_v2` and `sqlite3_wal_autocheckpoint`. The v2 call returns
both optional frame counts even on a busy checkpoint. In-memory databases have
no WAL and report -1 for both counts.

Use `sqlite3_txn_state` and `sqlite3_db_readonly` for schema state and
`sqlite3_db_status` for connection counters. `sqlite3_db_cacheflush` and
`sqlite3_db_release_memory` act on that connection. `sqlite3_interrupt` can
cancel a running query between steps. Checking its flag with
`sqlite3_is_interrupted` requires SQLite 3.41 or newer. `sqlite3_bind_value`
copies a value before its source statement advances. The 64-bit BLOB length
interfaces reject oversized values without truncation.

`sqlite3_get_table` returns the first row of column names followed by rows of
text. SQL NULL stays a null pointer. The table survives closing the connection.
Release the whole result with `sqlite3_free_table`, and release error strings
with `sqlite3_free`. The C99 allocator also accepts `sqlite3_malloc` and
`sqlite3_realloc` with their 64-bit size variants.

`sqlite3_mprintf` and `sqlite3_vmprintf` return owned strings, including for
empty output. Release them with `sqlite3_free`. `sqlite3_snprintf` and
`sqlite3_vsnprintf` take the buffer size first and return the supplied buffer.
The shared C99 builder implements SQLite quoting, Unicode `%c`, floating-point
formatting and `%z` ownership. Run `python3 tests/str.py` to compare output
with the reference engine on native C99 and ZX.

`sqlite3_prepare16`, `sqlite3_prepare16_v2` and `sqlite3_prepare16_v3` return
an SQL tail in the caller’s original buffer. Pass byte lengths to these calls,
`sqlite3_bind_text16` and `sqlite3_bind_text64`. Negative lengths on the signed
interfaces scan for a full zero code unit. Explicit lengths preserve embedded
NULs in bound text. The provider uses SQLite for BOM handling, LE/BE conversion
and malformed sequences. ZX copies binding data before returning. Read
`sqlite3_column_text16` with `sqlite3_column_bytes16` before stepping or resetting.
UTF-16 column names and declared types survive until reprepare or finalize.

`sqlite3_column_value` borrows a result from the current row until step, reset,
or finalize. Use `sqlite3_value_dup` for an independent value and release it
with `sqlite3_value_free`. The provider protects borrowed results with SQLite’s
own duplication API. It uses SQLite for numeric conversions, UTF-8 and UTF-16
text, BLOBs, byte counts, type, subtype and binding metadata. Copy returned
buffers before changing representation. `sqlite3_value_encoding` requires
[SQLite 3.40 or newer](https://www.sqlite.org/releaselog/3_40_0.html).
Native pointers stay inside the provider.

`sqlite3_serialize` exports an in-memory database image. Release an owned
result with `sqlite3_free`. `SQLITE_SERIALIZE_NOCOPY` returns a borrowed view
when SQLite has contiguous storage. The view expires on the next write or
close. ZX transfers bytes across the provider boundary to refresh that view
without exposing a native pointer.

`sqlite3_deserialize` replaces `main` on an idle in-memory connection. The
provider limits image size and capacity to 64 MiB and rejects file-backed
connections for both operations. Keep a caller-owned buffer alive through
close. Writable caller buffers synchronize when requesting a borrowed view,
replacing the image or closing the connection. `SQLITE_DESERIALIZE_FREEONCLOSE`
transfers ownership even on failure. Use it with `SQLITE_DESERIALIZE_RESIZEABLE`
for growth beyond the initial capacity. `SQLITE_DESERIALIZE_READONLY` blocks writes.

Use `sqlite3_backup_init(dest, "main", src, "main")` with two independent
connections. The provider uses SQLite’s online backup engine directly. Use an in-memory destination and leave it idle until
`sqlite3_backup_finish`. Call `sqlite3_backup_step` with a page count or -1
for all remaining pages. Check `sqlite3_backup_remaining` and
`sqlite3_backup_pagecount` after stepping. Finish every successful init, even
on error. Finishing before `SQLITE_DONE` rolls back the partial copy. Inspect
destination errors after a failed init or finish. See `online_backup` in
`tests/statement.c` for a retry after a busy source transaction.

Use `sqlite3_blob_open` on the same connection to access a BLOB or TEXT column
by row ID. `sqlite3_blob_bytes` reports its fixed size. `sqlite3_blob_read` and
`sqlite3_blob_write` transfer a byte range at a zero-based offset. Reserve space
with `zeroblob` before writing. `sqlite3_blob_reopen` selects another row in
the same column. Always call `sqlite3_blob_close`, even after a failed reopen,
and check its result for implicit commit errors. The provider uses SQLite’s
incremental I/O directly, preserving transaction and row expiration behavior.

`sqlite3_column_database_name`, `sqlite3_column_table_name`,
`sqlite3_column_origin_name` and their UTF-16 variants report the underlying
column even when a query aliases it. Expressions and invalid indices return
NULL. Names survive stepping and reset. Read them again after automatic
recompilation and release the statement with `sqlite3_finalize`. These calls
require `SQLITE_ENABLE_COLUMN_METADATA`. A host without it raises a ZX error.

`sqlite3_db_config(db, op, value, &current)` calls the provider’s SQLite engine
on the open connection. The C99 binding supports the 21 integer switches in
SQLite 3.50.4 (1002–1022). Positive values enable a switch, zero disables it
and negative values query it. Pass NULL to skip the resulting value. Errors
leave the output untouched. Unknown codes and the pointer-based `MAINDBNAME`
and `LOOKASIDE` operations return `SQLITE_ERROR`.

ZX returns `SQLITE_AUTH` for attempts to disable defensive mode or enable
FTS3 tokenizer registration, and for extension loading unless the app
[allows it](#native-extensions). The SQL authorizer still blocks `ATTACH` and changes to temporary storage settings.

Run `python3 -B build-linux.py` to prepare the extended engine in `build/linux`
or set `SQLITE_HOME` to a build with column metadata and scan statistics. Run `python3 tests/statement.py`
here to exercise the same C caller against
native SQLite and the registered ZX provider, then check permission failures,
invalid requests and stale handles directly on the provider.

### Callbacks written in C99

`sqlite.engine` passes the remaining calls to SQLite and runs the functions of
the program when SQLite asks for them. Pointers in structs and arguments always
belong to ZX memory. Copy borrowed values before the callback returns.

| Interface | Notes |
| --- | --- |
| Functions, aggregates, window functions, collations, auxiliary data | Includes pointer values, subtypes and `sqlite3_collation_needed` |
| Commit, rollback, update, WAL, busy, progress, trace, authorizer and preupdate hooks | The rules of the provider run before an authorizer of the program |
| `sqlite3_vfs` | Version 2 fields and version 1 file methods. Shared memory and mapped pages need host pointers, so use rollback journals or exclusive locking |
| `sqlite3_module` | Version 4 without `xShadowName`, which receives neither a table nor a connection |
| `sqlite3_auto_extension` | Eight entry points per thread. They see connections that the same image opens, and the third argument is NULL |
| Sessions, changesets, changegroups and rebasers | `sqlite3_close` returns `SQLITE_BUSY` while a session exists. SQLite itself leaves the session dangling |
| `sqlite3_config` | Options with plain numbers and `SQLITE_CONFIG_LOG`. Options that install allocators, mutexes or page caches return `SQLITE_ERROR` |
| `sqlite3_vfs_find` | File systems of the host show their name, limits, clock and random source. Their file methods return errors, since the provider checks and opens those files |

`sqlite3_win32_set_directory` and its two variants work on Windows. `sqlite3_mutex_held` and
`sqlite3_mutex_notheld` need a library that is built with `SQLITE_DEBUG`. Elsewhere, calls to them raise a
ZX error. `sqlite3_activate_cerod` belongs to a proprietary extension and is absent.

A SQLite library can lack optional parts or newer functions. The provider still
starts, and a call to a missing one raises a ZX error that names it. Run
`python3 -B tests/library.py` to check the provider against the library of the
Linux distribution. `tests/statement.py` compiles `functions.c`, `hooks.c`,
`engine.c`, `vfs.c`, `vtab.c`, `session.c` and `debug.c` natively and for ZX, runs both and
compares what they print. `debug.c` uses the library of `build-linux.py --debug`.

### Filename metadata

Use `sqlite3_create_filename` to construct database, journal and WAL names with
an ordered list of URI key/value pairs. `sqlite3_filename_database`,
`sqlite3_filename_journal` and `sqlite3_filename_wal` return borrowed names.
Pass any of these names to `sqlite3_uri_key`, `sqlite3_uri_parameter`,
`sqlite3_uri_boolean` or `sqlite3_uri_int64`. Free the original handle once
with `sqlite3_free_filename`. Plain strings are invalid as filename handles.
These helpers perform no file operations and grant no additional access.

The portable implementation follows SQLite 3.50.4’s public-domain `main.c`,
`pragma.c` and `util.c` for the packed filename layout and numeric rules. It
reuses the module’s ASCII comparison and the ZX allocator. Run
`python3 -B tests/portable.py` to compare the C99 and ZX callers with SQLite.

## Focused verification and reuse

Run `python3 tests/run.py` from this module in the SDK checkout. It uses the
existing `build/libzx.a` and `build/ziran-compile` without rebuilding either.
It compiles and runs a TypeScript consumer on ZX, plus real C adapter tests for
BLOB lifetime/partial views/empty values, exact int64 boundaries and rejection,
autocommit and unchanged transaction/temp state on invalid binds, independent
connections, existing-only open, read-only writes, unsafe paths, FIFO rejection,
timed lock contention and a fresh-process lock probe. Fixtures are removed on
success and failure. Linux is exercised; Android and browser execution remain
unverified by this focused suite.

The implementation reuses the existing SQLite engine (public domain) and ZX's
owned numeric-array API (BSD-3-Clause), with no new engine or dependency. It
uses [SQLite transient BLOB bindings](https://sqlite.org/c3ref/bind_blob.html),
copies [column data before finalization](https://sqlite.org/c3ref/column_blob.html),
uses [open flags and checks read/write mode](https://sqlite.org/c3ref/open.html),
and delegates waits to [SQLite busy_timeout](https://sqlite.org/c3ref/busy_timeout.html).

## Hosts

Linux links `libsqlite3` through pkg-config (`sqlite3`; Debian's
`libsqlite3-dev`, or the copy in `SQLITE_HOME` that UI builds already use).
Android builds compile the verified SQLite amalgamation into `libziran.so`,
and the module uses that copy. Both store databases in
`$XDG_DATA_HOME/ziran/sqlite/<name>.db`. Android sets `XDG_DATA_HOME` to the
application's private data directory, and Linux falls back to
`~/.local/share`.

Browsers compile SQLite from Emscripten's `sqlite3` port into the
application's WebAssembly module. A database opens in memory and loads its
saved image from the origin's IndexedDB database `ziran-sqlite`
asynchronously, so `ready()` is false until it has loaded. Each committed
change outside an explicit transaction saves the serialized database back to
IndexedDB with strict durability; group related writes in `BEGIN`/`COMMIT`
to save once.

## Native document journal

Linux and Android workers can include `../sqlite/ziran_sqlite_journal.h`
from a sibling module. Use C99 with POSIX.1-2008 declarations enabled and
link the existing public-domain SQLite engine (3.31 or newer for
`SQLITE_OPEN_NOFOLLOW`, tested locally with 3.50.4). The header uses no ZX
runtime or global connection. Give it a dedicated database path in a trusted,
stable private directory without symlinks, including in parent components
and SQLite sidecars. Hold the storage namespace lock across the whole edit
or recovery sequence.

- `zx_journal_stage(path, name, source_version, text, length)` commits one
  insert or replacement per name with `synchronous=FULL`. Names and source
  version tokens are nonempty C strings up to 64 KiB each. The payload is
  a BLOB up to 16 MiB. Embedded NULs are preserved and a null pointer is
  allowed for zero bytes.
- `zx_journal_pending(path, name, &version, &text, &length)` returns 1 for
  a row, 0 for a missing database or edit, and -1 on error. On success,
  `free()` both returned strings. Both have trailing NULs. Use `length`
  for the payload. A writable directory allows SQLite to recover after a crash.
- Replay only when the original file version still matches. Once the file
  projection is durable, call `zx_journal_clear(path, name)`. Clearing an
  absent edit succeeds. Both write calls return 1 on success and 0 on failure.
  Leave edits pending on conflicts or failed projections.

`python3 tests/run.py` includes a native process crash during an uncommitted
replacement, binary and empty edits, size limits, contention, malformed data
and symlink checks. It does not simulate a power outage.

Windows uses the SDK’s SQLite library and the same C99 database bindings as
Linux. Named databases live in `%APPDATA%/ziran/sqlite`. Directory arguments
use drive-absolute paths such as `C:/data`. The SDK’s Windows host walks the
path with directory handles and rejects links. Keep the directory stable while
opening files and leave immutable import snapshots unchanged while in use.
`tests/windows.sh` exercises these contracts on a private Wine prefix.

## Ordered updates and deletes on Linux

The extended Linux profile supports `ORDER BY`, `LIMIT` and `OFFSET` on
`UPDATE` and `DELETE`. For example, `DELETE FROM logs ORDER BY created, id
LIMIT 100` selects the oldest 100 rows, using `id` to break ties. Ordering
selects the affected rows and does not specify the sequence of writes.

`build-linux.py` uses GNU Make and the tools bundled in SQLite’s public-domain
3.50.4 source archive. It verifies the archive before extraction and checks the
standard amalgamation against SQLite’s published SHA3-256. It then runs Lemon
again with [`SQLITE_ENABLE_UPDATE_DELETE_LIMIT`](https://www.sqlite.org/compile.html#enable_update_delete_limit),
checks the resulting amalgamation against a separate pinned SHA3-256 and
compiles with the same option. `tests/linux.c` checks the affected rows,
defensive mode and rejection of SQL extension loading before publication.
