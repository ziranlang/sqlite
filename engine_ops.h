#ifndef ZIRAN_SQLITE_ENGINE_OPS_H
#define ZIRAN_SQLITE_ENGINE_OPS_H

/* sqlite.engine(operation, address) reads ZSQL_SLOTS 64-bit slots at ADDRESS in
 * the image's C memory and writes them back with the result in the first one.
 * Handles travel as the address of the ZX value that holds them, and text and
 * buffers as addresses. The provider checks every range and handle, and no host
 * pointer enters the image. */
#include "../sql/rows.h"

enum { ZSQL_SLOTS = 12 };

#define ZSQL_ENGINE_OPERATIONS(X)                                                      \
  X(OPEN, open)                                                                        \
  X(CREATE_FUNCTION, create_function)                                                  \
  X(CREATE_COLLATION, create_collation)                                                \
  X(OVERLOAD_FUNCTION, overload_function)                                              \
  X(USER_DATA, user_data)                                                              \
  X(AGGREGATE_CONTEXT, aggregate_context)                                              \
  X(AGGREGATE_COUNT, aggregate_count)                                                  \
  X(GET_AUXDATA, get_auxdata)                                                          \
  X(SET_AUXDATA, set_auxdata)                                                          \
  X(RESULT, result)                                                                    \
  X(BIND_POINTER, bind_pointer)                                                        \
  X(VALUE_POINTER, value_pointer)                                                      \
  X(HOOK, hook)                                                                        \
  X(TRACED_STATEMENT, traced_statement)                                                \
  X(AUTOVACUUM_PAGES, autovacuum_pages)                                                \
  X(PREUPDATE_VALUE, preupdate_value)                                                  \
  X(PREUPDATE_INFO, preupdate_info)                                                    \
  X(CONNECTION, connection)                                                            \
  X(STATEMENT, statement)                                                              \
  X(DB_FILENAME, db_filename)                                                          \
  X(FILE_CONTROL, file_control)                                                        \
  X(GLOBAL, global)                                                                    \
  X(CONFIG, config)                                                                    \
  X(LOG, log)                                                                          \
  X(RANDOMNESS, randomness)                                                            \
  X(TEST_CONTROL, test_control)                                                        \
  X(MUTEX, mutex)                                                                      \
  X(AUTO_EXTENSION, auto_extension)                                                    \
  X(SNAPSHOT, snapshot)                                                                \
  X(VFS_FIND, vfs_find)                                                                \
  X(VFS_REGISTER, vfs_register)                                                        \
  X(VFS_UNREGISTER, vfs_unregister)                                                    \
  X(VFS_METHOD, vfs_method)                                                            \
  X(FILE_OBJECT, file_object)                                                          \
  X(CREATE_MODULE, create_module)                                                      \
  X(DROP_MODULES, drop_modules)                                                        \
  X(DECLARE_VTAB, declare_vtab)                                                        \
  X(VTAB_CONFIG, vtab_config)                                                          \
  X(VTAB_ON_CONFLICT, vtab_on_conflict)                                                \
  X(VTAB_NOCHANGE, vtab_nochange)                                                      \
  X(VTAB_INDEX, vtab_index)                                                            \
  X(VTAB_IN_VALUE, vtab_in_value)                                                      \
  X(RTREE_CALLBACK, rtree_callback)                                                    \
  X(SESSION_CREATE, session_create)                                                    \
  X(SESSION, session)                                                                  \
  X(SESSION_FILTER, session_filter)                                                    \
  X(SESSION_OUTPUT, session_output)                                                    \
  X(SESSION_CONFIG, session_config)                                                    \
  X(OBJECT_FREE, object_free)                                                          \
  X(CHANGESET_START, changeset_start)                                                  \
  X(CHANGESET_NEXT, changeset_next)                                                    \
  X(CHANGESET_OP, changeset_op)                                                        \
  X(CHANGESET_PK, changeset_pk)                                                        \
  X(CHANGESET_VALUE, changeset_value)                                                  \
  X(CHANGESET_FINALIZE, changeset_finalize)                                            \
  X(CHANGESET_TRANSFORM, changeset_transform)                                          \
  X(CHANGESET_APPLY, changeset_apply)                                                  \
  X(CHANGEGROUP_NEW, changegroup_new)                                                  \
  X(CHANGEGROUP_SCHEMA, changegroup_schema)                                            \
  X(CHANGEGROUP_ADD, changegroup_add)                                                  \
  X(CHANGEGROUP_OUTPUT, changegroup_output)                                            \
  X(REBASER_CREATE, rebaser_create)                                                    \
  X(REBASER_CONFIGURE, rebaser_configure)                                              \
  X(REBASER_REBASE, rebaser_rebase)                                                    \
  X(LOAD_EXTENSION, load_extension)                                                    \
  X(INT64, int64)                                                                      \
  X(COPY, copy)                                                                        \
  X(LEND_ARGUMENT, lend_argument)                                                      \
  X(PREPARE, prepare)

#define ZSQL_ENGINE_ID(name, function) ZSQL_ENGINE_##name,

enum { ZSQL_ENGINE_OPERATIONS(ZSQL_ENGINE_ID) ZSQL_ENGINE_COUNT };

#undef ZSQL_ENGINE_ID

/* The provider calls the ZX function stored first in a registration as
 * run(address). Its slots hold the registration, an event and the arguments,
 * and return the results. Every registration understands ZSQL_RELEASE. */
enum { ZSQL_RELEASE, ZSQL_EVENT };

enum {
  ZSQL_SCALAR = ZSQL_EVENT,
  ZSQL_AGGREGATE_STEP,
  ZSQL_FINAL,
  ZSQL_VALUE,
  ZSQL_INVERSE
};

/* The block of a SQL function in the app's memory, which its registration passes along.
 * The provider calls run(address of the block) with the arguments in ROW. STATE is the
 * memory of an aggregate. The function answers with KIND, which is a ZSQL_RESULT number
 * plus one, and VALUE, which has SIZE bytes for a text or blob. A function that runs
 * inside itself, or comes from an older app, gets handles instead. */
typedef struct ZsqlArguments {
  int64_t call;
  int64_t event;
  int64_t context;
  int64_t count;
  int64_t state;
  int64_t kind;
  int64_t value;
  int64_t size;
  ZsqlRow row;
} ZsqlArguments;

/* Hooks with one owner per connection. */
enum {
  ZSQL_HOOK_COMMIT,
  ZSQL_HOOK_ROLLBACK,
  ZSQL_HOOK_UPDATE,
  ZSQL_HOOK_WAL,
  ZSQL_HOOK_PREUPDATE,
  ZSQL_HOOK_PROGRESS,
  ZSQL_HOOK_BUSY,
  ZSQL_HOOK_AUTHORIZER,
  ZSQL_HOOK_TRACE,
  ZSQL_HOOK_PROFILE,
  ZSQL_HOOK_TRACE_V2,
  ZSQL_HOOK_UNLOCK,
  ZSQL_HOOK_COLLATION_NEEDED,
  ZSQL_HOOK_COLLATION_NEEDED16,
  ZSQL_HOOK_COUNT
};

enum {
  ZSQL_RESULT_NULL,
  ZSQL_RESULT_INT,
  ZSQL_RESULT_INT64,
  ZSQL_RESULT_DOUBLE,
  ZSQL_RESULT_BLOB,
  ZSQL_RESULT_BLOB64,
  ZSQL_RESULT_TEXT,
  ZSQL_RESULT_TEXT16,
  ZSQL_RESULT_TEXT16LE,
  ZSQL_RESULT_TEXT16BE,
  ZSQL_RESULT_TEXT64,
  ZSQL_RESULT_ERROR,
  ZSQL_RESULT_ERROR16,
  ZSQL_RESULT_ERROR_TOOBIG,
  ZSQL_RESULT_ERROR_NOMEM,
  ZSQL_RESULT_ERROR_CODE,
  ZSQL_RESULT_VALUE,
  ZSQL_RESULT_POINTER,
  ZSQL_RESULT_ZEROBLOB,
  ZSQL_RESULT_ZEROBLOB64,
  ZSQL_RESULT_SUBTYPE
};

enum {
  ZSQL_INT64_COLUMN,
  ZSQL_INT64_VALUE,
  ZSQL_INT64_ROWID,
  ZSQL_INT64_CHANGES,
  ZSQL_INT64_TOTAL,
  ZSQL_INT64_CHANGES64,
  ZSQL_INT64_TOTAL64,
  ZSQL_INT64_AUTOCOMMIT
};

enum { ZSQL_PREUPDATE_COUNT, ZSQL_PREUPDATE_DEPTH, ZSQL_PREUPDATE_BLOBWRITE };

/* Operations on one connection or statement that take and return integers. */
enum {
  ZSQL_CONNECTION_SETLK_TIMEOUT,
  ZSQL_CONNECTION_MUTEX,
  ZSQL_CONNECTION_LOAD_EXTENSION
};

enum { ZSQL_STATEMENT_NORMALIZED_SQL, ZSQL_STATEMENT_EXPIRED, ZSQL_STATEMENT_TRANSFER };

enum {
  ZSQL_GLOBAL_INITIALIZE,
  ZSQL_GLOBAL_SHUTDOWN,
  ZSQL_GLOBAL_OS_INIT,
  ZSQL_GLOBAL_OS_END,
  ZSQL_GLOBAL_SHARED_CACHE,
  ZSQL_GLOBAL_SOFT_HEAP_LIMIT,
  ZSQL_GLOBAL_SOFT_HEAP_LIMIT64,
  ZSQL_GLOBAL_HARD_HEAP_LIMIT64,
  ZSQL_GLOBAL_DIRECTORY8,
  ZSQL_GLOBAL_DIRECTORY16
};

enum {
  ZSQL_MUTEX_ALLOC,
  ZSQL_MUTEX_FREE,
  ZSQL_MUTEX_ENTER,
  ZSQL_MUTEX_TRY,
  ZSQL_MUTEX_LEAVE,
  ZSQL_MUTEX_HELD,
  ZSQL_MUTEX_NOT_HELD
};

enum { ZSQL_AUTO_ADD, ZSQL_AUTO_CANCEL, ZSQL_AUTO_RESET };

enum {
  ZSQL_SNAPSHOT_GET,
  ZSQL_SNAPSHOT_OPEN,
  ZSQL_SNAPSHOT_CMP,
  ZSQL_SNAPSHOT_RECOVER
};

/* Calls into a file system written in ZX, and the methods of a built-in one. */
enum {
  ZSQL_VFS_OPEN = ZSQL_EVENT,
  ZSQL_VFS_DELETE,
  ZSQL_VFS_ACCESS,
  ZSQL_VFS_FULL_PATHNAME,
  ZSQL_VFS_RANDOMNESS,
  ZSQL_VFS_SLEEP,
  ZSQL_VFS_CURRENT_TIME,
  ZSQL_VFS_CURRENT_TIME64,
  ZSQL_VFS_LAST_ERROR,
  ZSQL_FILE_CLOSE,
  ZSQL_FILE_READ,
  ZSQL_FILE_WRITE,
  ZSQL_FILE_TRUNCATE,
  ZSQL_FILE_SYNC,
  ZSQL_FILE_SIZE,
  ZSQL_FILE_LOCK,
  ZSQL_FILE_UNLOCK,
  ZSQL_FILE_RESERVED,
  ZSQL_FILE_CONTROL,
  ZSQL_FILE_SECTOR_SIZE,
  ZSQL_FILE_CHARACTERISTICS
};

/* Virtual table methods, also the bits of the methods that a module has. */
enum {
  ZSQL_VTAB_CREATE = ZSQL_EVENT,
  ZSQL_VTAB_CONNECT,
  ZSQL_VTAB_BEST_INDEX,
  ZSQL_VTAB_DISCONNECT,
  ZSQL_VTAB_DESTROY,
  ZSQL_VTAB_OPEN,
  ZSQL_VTAB_CLOSE,
  ZSQL_VTAB_FILTER,
  ZSQL_VTAB_NEXT,
  ZSQL_VTAB_EOF,
  ZSQL_VTAB_COLUMN,
  ZSQL_VTAB_ROWID,
  ZSQL_VTAB_UPDATE,
  ZSQL_VTAB_BEGIN,
  ZSQL_VTAB_SYNC,
  ZSQL_VTAB_COMMIT,
  ZSQL_VTAB_ROLLBACK,
  ZSQL_VTAB_FIND_FUNCTION,
  ZSQL_VTAB_RENAME,
  ZSQL_VTAB_SAVEPOINT,
  ZSQL_VTAB_RELEASE_SAVEPOINT,
  ZSQL_VTAB_ROLLBACK_TO,
  ZSQL_VTAB_INTEGRITY,
  /* xCreate and xConnect are the same function. */
  ZSQL_VTAB_EPONYMOUS
};

enum { ZSQL_INDEX_COLLATION, ZSQL_INDEX_DISTINCT, ZSQL_INDEX_IN, ZSQL_INDEX_RHS_VALUE };

enum { ZSQL_RTREE_GEOMETRY = ZSQL_EVENT, ZSQL_RTREE_QUERY };

enum {
  ZSQL_SESSION_ENABLE,
  ZSQL_SESSION_INDIRECT,
  ZSQL_SESSION_ATTACH,
  ZSQL_SESSION_DIFF,
  ZSQL_SESSION_ISEMPTY,
  ZSQL_SESSION_CHANGESET_SIZE,
  ZSQL_SESSION_MEMORY_USED,
  ZSQL_SESSION_OBJECT_CONFIG
};

enum {
  ZSQL_CHANGESET_OLD,
  ZSQL_CHANGESET_NEW,
  ZSQL_CHANGESET_CONFLICT,
  ZSQL_CHANGESET_FK
};

enum { ZSQL_CHANGESET_INVERT, ZSQL_CHANGESET_CONCAT };

/* Callbacks of a session or changeset call. */
enum {
  ZSQL_STREAM_INPUT = ZSQL_EVENT,
  ZSQL_STREAM_INPUT_B,
  ZSQL_STREAM_OUTPUT,
  ZSQL_CHANGESET_FILTER,
  ZSQL_CHANGESET_RESOLVE
};
#endif
