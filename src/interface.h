// WHAT openkal 0.27.5 ADDED THAT THIS IMPLEMENTATION ANSWERS, for a build that holds 0.27.4.
//
// Which openkal a build holds is not this package's to say: a build has one, and a platform
// names it for every package in it. A patch version adds and takes nothing away (clause 8), so
// what 0.27.5 added is declared here, as it declares it, where the build's header does not, and
// this implementation is one and the same over either.
#pragma once
#include <openkal/fs.h>
#include <openkal/process.h>

#if !defined(KAL_LOCK_ASK)
#define KAL_FS_PROP_LOCK_ASK  ((kal_uintptr)1u << 19)
#define KAL_LOCK_ASK          ((kal_uintptr)1u << 3)
#define KAL_PROCESS_PROP_LENT ((kal_uintptr)1u << 30)
extern "C" {
extern const int openkal_process_lent;
extern const int openkal_process_own;
}
#endif
