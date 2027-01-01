// A started program held in an AppContainer of its own (openkal 0.27.8, clauses 7.27 and 7.28). See confine.cpp for
// what it is given and how, and docs/design.md for what was measured.
#pragma once
#include "win.h"
#include <openkal/types.h>
#include <openkal/process.h>

namespace okw::confine {

// Whether this program is itself in a container: it then makes its pipes where a container may (channel.cpp), and
// holds nothing it starts in one of its own, since a program it starts is in its container already.
bool inside_a_container();

// Whether this program can hold one that it starts.
bool available();

// What of the network a confined program has: the caller's, but for the caller's loopback (KAL_SPAWN_CONFINE
// alone); one of its own (KAL_SPAWN_OWN_NETWORK); none, its own loopback included (KAL_SPAWN_NO_NETWORK).
enum class network { callers, own, none };

// What one start is given: taken back by `~held' unless the program was handed over.
struct start;
class held {
public:
    held() = default;
    held(const held&) = delete;
    held& operator=(const held&) = delete;
    ~held();

    // Before the program is made. `image' and `work' are the program's file and the directory it runs in, as they are
    // given to CreateProcessW; `grants' the directories it has, with their rights. Returns a kal_err value; on any
    // other than kal_ok nothing is left changed.
    int prepare(const wchar_t* image, kal_dir work, const kal_preopen* grants, kal_uintptr count, network net);

    // Whether the program is made in a container that does not have what every container has
    // (PROC_THREAD_ATTRIBUTE_ALL_APPLICATION_PACKAGES_POLICY).
    bool less_privileged();

    // The window station and desktop the program is made on ("station\\desktop"), which `prepare' made for it; null
    // where this system has no windows.
    wchar_t* desktop();

    // What UpdateProcThreadAttribute takes for PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES.
    void* capabilities();
    unsigned long long capabilities_size();

    // The program, made suspended, put into the unit this start is watched by. Called after the caller's unit, which
    // that one is then within. Returns a kal_err value.
    int enter(HANDLE process);

    // The program runs: what it was given is taken back when its unit has ended.
    void release();

private:
    start* s_ = nullptr;
};

// A DIRECTORY FOR A CONFINED PROGRAM THAT RUNS ALREADY (openkal 0.27.8, clause 7.22, `KAL_CONN_PROP_DIRS_CONFINED'). A handle is
// not enough in a container: the system asks at each name beneath whether the container may reach it. The container
// `process' is in is given the directory as it would have been at its start, and that is taken back with the rest of what it has, or
// where another program started it, when `process' has ended. Returns a kal_err value; on any other than kal_ok the
// program has the handle and finds nothing beneath it.
int hand_over(HANDLE process, HANDLE dir, bool writable);

// A program that was waited for: what its start was given is taken back now where nothing of its unit runs.
void ended(HANDLE process);

// The name of the container `process' is in, as its identifier is written ("S-1-15-2-..."); false where it is in none.
bool container_of(HANDLE process, wchar_t (&sid)[192]);
// The same of whoever a token is of.
bool container_in(HANDLE token, wchar_t (&sid)[192]);

// The access list a rendezvous pipe is made with, so that a program this user holds in a container reaches it
// (openkal 0.27.4, clause 7.28: a connection at a name in a directory it was given). Null attributes where this
// program is itself in a container, or the list cannot be made: the system's own list is then the pipe's.
// What a program in one may do at such a pipe, and what whoever reaches it asks for: read, write and set its mode. The right to
// append is not among them, for at a pipe that is the right to be one more listener there.
inline constexpr unsigned long kReachesAListener = 0x0012019Bu;
class rendezvous_security {
public:
    rendezvous_security();
    SECURITY_ATTRIBUTES* attributes() { return ok_ ? &sa_ : nullptr; }

private:
    SECURITY_ATTRIBUTES sa_{};
    alignas(8) unsigned char sd_[512]{};
    bool ok_ = false;
};

}  // namespace okw::confine

namespace okw {

// GetFinalPathNameByHandleW(h, out, cap, 0), answered also in a container that may not ask the mount manager which
// drive a volume is (measured: Windows Server 2022 and 2025 refuse it): the path on the volume is then tried beneath
// each drive letter until one opens the same object.
okw_uptr final_dos_name(void* h, wchar_t* out, okw_uptr cap);

}  // namespace okw
