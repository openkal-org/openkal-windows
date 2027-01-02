// WHAT openkal 0.27.5 AND 0.27.6 ADDED THAT THIS IMPLEMENTATION ANSWERS, for a build that holds an earlier one.
//
// Which openkal a build holds is not this package's to say: a build has one, and a platform
// names it for every package in it. A patch version adds and takes nothing away (clause 8), so
// what each added since 0.27.4 is declared here, as it declares it, where the build's header does not,
// and this implementation is one and the same over any of them.
#pragma once
#include <openkal/fs.h>
#include <openkal/process.h>
#include <openkal/conn.h>
#include <openkal/event.h>
#include <openkal/timeout.h>

#if !defined(KAL_LOCK_ASK)
#define KAL_FS_PROP_LOCK_ASK  ((kal_uintptr)1u << 19)
#define KAL_LOCK_ASK          ((kal_uintptr)1u << 3)
#define KAL_PROCESS_PROP_LENT ((kal_uintptr)1u << 30)
extern "C" {
extern const int openkal_process_lent;
extern const int openkal_process_own;
}
#endif

#if !defined(KAL_DIR_NO_RESOLVE)   // 0.27.6
#define KAL_FS_PROP_APART_NAMES        ((kal_uintptr)1u << 20)
#define KAL_FS_PROP_RENAME_KEEP_ACCESS ((kal_uintptr)1u << 21)
#define KAL_FS_PROP_NO_RESOLVE         ((kal_uintptr)1u << 22)
#define KAL_FS_PROP_WRITABLE           ((kal_uintptr)1u << 23)
#define KAL_RENAME_KEEP_ACCESS         ((kal_uintptr)1u << 1)
#define KAL_DIR_NO_RESOLVE             ((kal_uintptr)1u << 3)
#define KAL_APART_WRITTEN  1
#define KAL_APART_REMOVED  2
#define KAL_APART_BENEATH  3
#define KAL_APART_REPLACED 4
#define KAL_EVENT_PROP_WATCH        ((kal_uintptr)1u << 7)
#define KAL_EVENT_PROP_WATCH_WRITES ((kal_uintptr)1u << 8)
extern "C" {
int kal_fs_apart_begin(struct kal_dir kept, const char* at, kal_uintptr len, kal_uintptr* iter);
int kal_fs_apart_next (struct kal_dir kept, kal_uintptr* iter,
                       char* name_out, kal_uintptr name_cap,
                       kal_uintptr* name_len, int* what);
int kal_fs_set_writable_at(struct kal_dir base, const char* name, kal_uintptr len, int writable);
int kal_event_watch(struct kal_event q, struct kal_dir d, kal_u64 tag);
int kal_process_limits(kal_uintptr* grants);
int kal_timeout_conn_open(kal_uintptr shape, const struct kal_place* at, kal_u64 timeout_ns, struct kal_conn* out);
}
#endif

#if !defined(KAL_CONN_PROP_DIRS_CONFINED)   // 0.27.8
#define KAL_CONN_PROP_DIRS_CONFINED ((kal_uintptr)1u << 5)
#endif

#if !defined(KAL_FS_PROP_DURABLE_NAMES)   // 0.27.6, and later in it than what is above
#define KAL_FS_PROP_DURABLE_NAMES ((kal_uintptr)1u << 24)
extern "C" int kal_fs_flush_dir(struct kal_dir);
#endif

#if !defined(KAL_TASK_PROP_INTERRUPT)   // 0.27.12
#define KAL_TASK_PROP_INTERRUPT ((kal_uintptr)1u << 5)
extern "C" int kal_task_interrupt(kal_uintptr task, void (*fn)(void*), void* arg);
#endif

#if !defined(KAL_TASK_PROP_INSTRUCTIONS)   // 0.27.13
#define KAL_TASK_PROP_INSTRUCTIONS ((kal_uintptr)1u << 6)
extern "C" int kal_task_instructions(kal_uintptr word, kal_u64* out);
#endif
