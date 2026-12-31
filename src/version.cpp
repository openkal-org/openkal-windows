#include "win.h"
#include "internal.h"
#include "interface.h"
#include "confine.h"

// What this implementation says about itself before it is used. Both answers are
// constants; openkal/version.h states why they belong to no interface.
namespace okw { kal_uintptr event_props(); }   // event.cpp (openkal 0.27.1)

extern "C" {

kal_u64 kal_version(void) { return KAL_VERSION; }

kal_u64 kal_interfaces(void) {
    // `openkal.space' IS ABSENT AND THE WORD SAYS SO. This system starts a
    // NAMED PROGRAM and has no primitive that copies an address space, so the
    // interface is not provided at all --- a consumer that is linked learns that
    // from the linker, and one bound otherwise learns it here.
    return KAL_IFACE_ABORT  | KAL_IFACE_STREAM   | KAL_IFACE_MEMORY
         | KAL_IFACE_ENV    | KAL_IFACE_TIME     | KAL_IFACE_RANDOM
         | KAL_IFACE_FS     | KAL_IFACE_PROCESS  | KAL_IFACE_TASK
         | KAL_IFACE_EXEC   | KAL_IFACE_TERMINAL | KAL_IFACE_CONN
         | KAL_IFACE_DATAGRAM | KAL_IFACE_TIMEOUT  | KAL_IFACE_MAP
         | KAL_IFACE_REGION
         // openkal.prof and openkal.debug for a program of this environment
         // (0.23): samples and a fault's report (observe.cpp).
         | KAL_IFACE_PROF     | KAL_IFACE_DEBUG
         // 0.23.3 (openkal 0.26.2): Credential Manager (secret.cpp).
         | KAL_IFACE_SECRET
         // openkal.event (0.24.1, openkal 0.27.1): many sources in one wait,
         // over a completion port (event.cpp).
         | KAL_IFACE_EVENT;
}

// Each interface's properties, from the unit that implements it (openkal 0.27).
kal_uintptr kal_props(kal_u64 iface) {
    if (iface == KAL_IFACE_RANDOM)   return okw_random_props();
    if (iface == KAL_IFACE_TIME)     return okw_time_props();
    if (iface == KAL_IFACE_PROCESS)  return okw_process_props();
    if (iface == KAL_IFACE_TASK)     return okw_task_props();
    if (iface == KAL_IFACE_EXEC)     return okw_exec_props();
    if (iface == KAL_IFACE_REGION)   return okw_region_props();
    if (iface == KAL_IFACE_PROF)     return okw_prof_props();
    if (iface == KAL_IFACE_DEBUG)    return okw_debug_props();
    if (iface == KAL_IFACE_DATAGRAM) return okw_datagram_props();
    if (iface == KAL_IFACE_EVENT)    return okw::event_props();
    // A connection reaches an address. No program of this system carries handles beside a stream's bytes,
    // so KAL_CONN_PROP_STREAM_HANDLES is withheld and that shape is refused (clause 7.22).
    // A directory for a confined program is of use to it where this one can hold a program (0.24.14, confine.h `hand_over').
    if (iface == KAL_IFACE_CONN)     return okw_net_props() | KAL_CONN_PROP_ADDRESS | KAL_CONN_PROP_JOBS
                                          | (okw::confine::available() ? KAL_CONN_PROP_DIRS_CONFINED : 0u);
    return 0;
}

}
