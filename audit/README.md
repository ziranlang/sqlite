# SQLite source review

Reviewed the seven listed source and provider files at `0d1c6d616a32a56466462a099632b3d83f679b16`. The provider supports persistent Linux and Android files, browser IndexedDB images, and read-only Linux/Android import snapshots. This review covers the wrapper and provider boundaries. SQLite engine code, Android system policy, browser internals, and consumers' schemas are outside the review scope.

- The snapshot entry checks two strings, bounds the basename and absolute directory, rejects traversal components, and opens the final entries without following symbolic links. It checks that the selected inode is regular before passing it to SQLite read-only. The source contract expects a caller-owned private directory with immutable contents for the lifetime of the connection. Directory path ancestors rely on the caller's authority and the application must construct that path itself.
- The snapshot connection exposes the common connection methods. The wrapper forwards SQL to SQLite and does not set an authorizer, disable unused imported schema features, or provide per-call CPU, memory, or returned-row budgets. Habits should use application-owned statements, run the documented integrity check first, validate schema and data size, and bound imported rows and bytes. Treat any stronger restrictions for generic consumers as follow-up scope.
- The regular storage path names database files under the application's writable data directory. SQLite encryption at rest is not configured by the module. Android app data isolation and browser origin isolation protect access within their respective host models.
- Browser persistence queues full serialized SQLite images into IndexedDB with strict transaction durability. Completion and failure stay in the browser callback and the C connection marks its change count as saved when dispatching. Application code receives no durable commit receipt, and two connections to the same IndexedDB key have no version check before replacing the image. Keep one writer and add explicit delivery/revision semantics before using this API for storage that requires confirmed or concurrent commits.

Local source, ZX and native fixtures proved a checked Unicode row, preserved ID and database bytes, missing snapshot rejection and failed updates. Those fixtures do not cover browser durability, memory limits, hostile schemas, storage encryption, or device file selection.

- [SQLite guidelines for untrusted database files](https://sqlite.org/security.html)
- [SQLite immutable URI semantics](https://sqlite.org/uri.html)
- [NIST SP 800-218 final](https://csrc.nist.gov/pubs/sp/800/218/final)
