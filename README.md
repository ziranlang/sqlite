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

Parameters and results are strings, numbers and `null`. Whole numbers bind as
64-bit integers and other numbers as doubles; booleans bind as 0 or 1. Blob
columns are rejected. Errors in SQL, bindings or a database that is not ready
raise an error naming the method.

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
