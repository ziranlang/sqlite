#ifndef ZIRAN_SQLITE_ENGINE_OPTIONAL_H
#define ZIRAN_SQLITE_ENGINE_OPTIONAL_H

/* Interfaces that a SQLite library can be built without. Where the linker supports
 * weak references, the provider finds out at run time. Other hosts define these
 * options in their build when their library has them. Include this before sqlite3.h. */
#if defined(__GNUC__) && (defined(__ELF__) || defined(__wasm__))
#define ENGINE_WEAK 1
#ifndef SQLITE_ENABLE_SESSION
#define SQLITE_ENABLE_SESSION 1
#endif
#ifndef SQLITE_ENABLE_PREUPDATE_HOOK
#define SQLITE_ENABLE_PREUPDATE_HOOK 1
#endif
#ifndef SQLITE_ENABLE_SNAPSHOT
#define SQLITE_ENABLE_SNAPSHOT 1
#endif
#ifndef SQLITE_ENABLE_NORMALIZE
#define SQLITE_ENABLE_NORMALIZE 1
#endif
#ifndef SQLITE_ENABLE_UNLOCK_NOTIFY
#define SQLITE_ENABLE_UNLOCK_NOTIFY 1
#endif
#ifndef SQLITE_ENABLE_RTREE
#define SQLITE_ENABLE_RTREE 1
#endif
/* Added in 3.50. A packaged app can meet an older system library. */
#pragma weak sqlite3_setlk_timeout
#pragma weak sqlite3_load_extension
#pragma weak sqlite3_enable_load_extension
#pragma weak sqlite3_aggregate_count
#pragma weak sqlite3_expired
#pragma weak sqlite3_transfer_bindings
#pragma weak sqlite3_trace
#pragma weak sqlite3_profile
#pragma weak sqlite3_soft_heap_limit
#pragma weak sqlite3_enable_shared_cache
#pragma weak sqlite3_os_init
#pragma weak sqlite3_os_end
#pragma weak sqlite3_mutex_alloc
#pragma weak sqlite3_mutex_free
#pragma weak sqlite3_mutex_enter
#pragma weak sqlite3_mutex_try
#pragma weak sqlite3_mutex_leave
/* Only in libraries for debugging. */
#pragma weak sqlite3_mutex_held
#pragma weak sqlite3_mutex_notheld
#pragma weak sqlite3_normalized_sql
#pragma weak sqlite3_unlock_notify
#pragma weak sqlite3_preupdate_hook
#pragma weak sqlite3_preupdate_old
#pragma weak sqlite3_preupdate_new
#pragma weak sqlite3_preupdate_count
#pragma weak sqlite3_preupdate_depth
#pragma weak sqlite3_preupdate_blobwrite
#pragma weak sqlite3_snapshot_get
#pragma weak sqlite3_snapshot_open
#pragma weak sqlite3_snapshot_free
#pragma weak sqlite3_snapshot_cmp
#pragma weak sqlite3_snapshot_recover
#pragma weak sqlite3_rtree_geometry_callback
#pragma weak sqlite3_rtree_query_callback
#pragma weak sqlite3session_create
#pragma weak sqlite3session_delete
#pragma weak sqlite3session_object_config
#pragma weak sqlite3session_enable
#pragma weak sqlite3session_indirect
#pragma weak sqlite3session_attach
#pragma weak sqlite3session_table_filter
#pragma weak sqlite3session_changeset
#pragma weak sqlite3session_changeset_size
#pragma weak sqlite3session_diff
#pragma weak sqlite3session_patchset
#pragma weak sqlite3session_isempty
#pragma weak sqlite3session_memory_used
#pragma weak sqlite3changeset_start
#pragma weak sqlite3changeset_start_v2
#pragma weak sqlite3changeset_next
#pragma weak sqlite3changeset_op
#pragma weak sqlite3changeset_pk
#pragma weak sqlite3changeset_old
#pragma weak sqlite3changeset_new
#pragma weak sqlite3changeset_conflict
#pragma weak sqlite3changeset_fk_conflicts
#pragma weak sqlite3changeset_finalize
#pragma weak sqlite3changeset_invert
#pragma weak sqlite3changeset_concat
#pragma weak sqlite3changegroup_new
#pragma weak sqlite3changegroup_schema
#pragma weak sqlite3changegroup_add
#pragma weak sqlite3changegroup_add_change
#pragma weak sqlite3changegroup_output
#pragma weak sqlite3changegroup_delete
#pragma weak sqlite3changeset_apply
#pragma weak sqlite3changeset_apply_v2
#pragma weak sqlite3rebaser_create
#pragma weak sqlite3rebaser_configure
#pragma weak sqlite3rebaser_rebase
#pragma weak sqlite3rebaser_delete
#pragma weak sqlite3changeset_apply_strm
#pragma weak sqlite3changeset_apply_v2_strm
#pragma weak sqlite3changeset_concat_strm
#pragma weak sqlite3changeset_invert_strm
#pragma weak sqlite3changeset_start_strm
#pragma weak sqlite3changeset_start_v2_strm
#pragma weak sqlite3session_changeset_strm
#pragma weak sqlite3session_patchset_strm
#pragma weak sqlite3changegroup_add_strm
#pragma weak sqlite3changegroup_output_strm
#pragma weak sqlite3rebaser_rebase_strm
#pragma weak sqlite3session_config
#endif
#endif
