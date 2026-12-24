# Changelog

## Unreleased

- Add a crash-safe native journal for pending document edits.
- Add owned Uint8Array BLOB parameters/results and exact signed int64 decimal transfers.
- Expose autocommit state and independent openAt connections with explicit create,
  live readOnly and busyTimeoutMs options; default to existing-only read/write.
- Preserve open and immutable openReadOnly APIs; add focused real SQLite/ZX and
  compiled TypeScript tests for lifetime, integer boundaries and contention.
