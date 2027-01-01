#include "win.h"
#include "internal.h"
#include "handle.h"
#include "rights.h"
#include "lent.h"
#include "names.h"
#include "confine.h"
#include <openkal/env.h>
#include <openkal/process.h>
#include <openkal/memory.h>
#include <openkal/random.h>
#include <openkal/fs.h>
#include <openkal/task.h>

namespace okw { bool node_identity(void* h, kal_u64 out[2]); }  // fs.cpp

// A program image that has been started.
//
// openkal names the program relative to a directory the caller holds, and this
// environment's operation for starting one takes a path. The directory's own
// path is therefore asked for. That is not a namespace being reconstructed ---
// it is this environment's name for a directory the caller already holds, and
// asking the environment what it calls something is the opposite of inventing a
// name for it.
//
// Duplication of the calling image does not appear, and this environment is the
// reason the omission is not a Unix preference: it has no such operation at
// all, and an interface that offered one would have obliged this implementation
// to construct it out of nothing.

namespace {
bool observable_units();


constexpr okw_uptr kCommandLine = 32768;   // this environment's own bound

// THE NAMES A STARTED PROGRAM IS GIVEN, IN THE FORM EVERY PROGRAM READS.
//
// GetFinalPathNameByHandleW answers with the `\\?\' prefix, which tells this
// system to take the rest verbatim. CreateProcessW accepts it, and the started
// program inherits it as its current directory --- where the command interpreter
// refuses it ("UNC paths are not supported") and runs in the Windows directory
// instead. A batch file, which is how many tools are installed on this system,
// therefore ran somewhere other than where it was started. So the prefix is
// removed wherever the name means the same without it: a drive path within the
// classic bound, and a network share in its `\\server\share' form. A longer name
// keeps the prefix, because without it the name would not be accepted at all.
okw_uptr plain_name(wchar_t* s, okw_uptr n) {
    // MAX_PATH, less the separator and the terminator a current directory takes.
    constexpr okw_uptr kClassic = 258;
    const bool verbatim = n >= 4 && s[0] == L'\\' && s[1] == L'\\' && s[2] == L'?' && s[3] == L'\\';
    if (!verbatim) return n;
    const bool drive = n >= 7 && ((s[4] >= L'A' && s[4] <= L'Z') || (s[4] >= L'a' && s[4] <= L'z'))
                       && s[5] == L':' && s[6] == L'\\';
    const bool share = n >= 8 && (s[4] == L'U' || s[4] == L'u') && (s[5] == L'N' || s[5] == L'n')
                       && (s[6] == L'C' || s[6] == L'c') && s[7] == L'\\';
    okw_uptr drop = 0;
    if (drive && n - 4 <= kClassic)      drop = 4;   // \\?\C:\dir      -> C:\dir
    else if (share && n - 6 <= kClassic) drop = 6;   // \\?\UNC\host\x  -> \\host\x
    if (drop == 0) return n;
    for (okw_uptr i = drop; i <= n; ++i) s[i - drop] = s[i];   // the terminator too
    if (drop == 6) s[0] = L'\\';
    return n - drop;
}

// THE NAME A DIRECTORY IS GIVEN AT A START (0.23.2, mcpp#1032).
//
// The final path the system reports for a handle is the physical one. Under a
// substituted drive a started program read its own module path and its working
// directory physically, while the same program started directly read them as
// its starter spelled them, and an environment that authorises by spelling ---
// a sandbox that admits one drive letter --- refused the compiler a build tool
// started. A name kept for every handle is the resolver clause 7.1 excludes, so
// a directory is named from what this process was given, in three steps:
//
//   1. a preopen, by the name it was preopened under;
//   2. a directory within this process's working directory (whose final path
//      begins the directory's at a separator), by the working directory's name
//      and the rest of the final path --- the name a program here reaches it by
//      from where it was started;
//   3. otherwise the final path, as before.
//
// A name from the first two is used only when it opens the same object (the
// volume's serial number and the file's index); a directory renamed or moved
// since it was preopened is named by step 3.
okw_uptr utf8_to_wide(const char* s, okw_uptr len, wchar_t* out, okw_uptr cap) {
    if (len == 0) return 0;
    const int produced = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, static_cast<int>(len),
                                             out, static_cast<int>(cap - 1));
    if (produced <= 0) return 0;
    for (int i = 0; i < produced; ++i) if (out[i] == L'/') out[i] = L'\\';
    okw_uptr n = static_cast<okw_uptr>(produced);
    // A volume's preopen is named `X:', which as a path is the drive's current
    // directory; the volume itself is `X:\'.
    if (n == 2 && out[1] == L':' && n + 1 < cap) out[n++] = L'\\';
    out[n] = 0;
    return n;
}

bool same_directory(HANDLE dir, const wchar_t* name) {
    kal_u64 a[2], b[2];
    if (!okw::node_identity(dir, a)) return false;
    HANDLE h = CreateFileW(name, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    const bool same = okw::node_identity(h, b) && a[0] == b[0] && a[1] == b[1];
    CloseHandle(h);
    return same;
}

wchar_t lower(wchar_t c) { return (c >= L'A' && c <= L'Z') ? static_cast<wchar_t>(c + 32) : c; }

// `out' holds kMaxName characters. Returns the length written, 0 on failure.
okw_uptr given_name(kal_dir at_start, HANDLE dir, wchar_t* out) {
    // Step 1: a preopen, by its own name.
    for (kal_uintptr i = 0; i < kal_fs_preopen_count(); ++i) {
        kal_dir d{}; char name[1024]; kal_uintptr len = 0;
        if (kal_fs_preopen(i, &d, name, sizeof name, &len) != kal_ok || len == 0 || len >= sizeof name) continue;
        if (d.h != at_start.h) continue;
        const okw_uptr n = utf8_to_wide(name, len, out, okw::kMaxName);
        if (n && same_directory(dir, out)) return n;
        break;
    }
    // Step 3's name, which step 2 also reads.
    const okw_uptr n = okw::final_dos_name(dir, out, okw::kMaxName - 1);
    if (n == 0 || n >= okw::kMaxName - 1) return 0;
    out[n] = 0;
    okw_uptr final_len = plain_name(out, n);
    // Step 2: within the working directory, by its name and the rest.
    kal_dir work{}; char wname[1024]; kal_uintptr wlen = 0;
    if (kal_fs_preopen(0, &work, wname, sizeof wname, &wlen) == kal_ok && wlen > 0 && wlen < sizeof wname) {
        const okw::directory wh(work.h);
        // On the stack, as every name buffer of this implementation: a
        // thread-local one is emulated TLS under mingw (__emutls_get_address),
        // which the implementation must not reference.
        wchar_t wfinal[okw::kMaxName];
        wchar_t candidate[okw::kMaxName];
        const okw_uptr wn = wh ? okw::final_dos_name(wh, wfinal, okw::kMaxName - 1) : 0;
        if (wn != 0 && wn < okw::kMaxName - 1) {
            wfinal[wn] = 0;
            const okw_uptr wf = plain_name(wfinal, wn);
            bool within = wf > 0 && wf < final_len && (out[wf] == L'\\' || wfinal[wf - 1] == L'\\');
            for (okw_uptr k = 0; within && k < wf; ++k) within = lower(out[k]) == lower(wfinal[k]);
            const okw_uptr base = within ? utf8_to_wide(wname, wlen, candidate, okw::kMaxName) : 0;
            okw_uptr at = base;
            if (at && candidate[at - 1] != L'\\' && out[wf] != L'\\') candidate[at++] = L'\\';
            if (at && candidate[at - 1] == L'\\' && out[wf] == L'\\') --at;
            for (okw_uptr k = wf; at && k < final_len && at + 1 < okw::kMaxName; ++k) candidate[at++] = out[k];
            if (at && at + 1 < okw::kMaxName) {
                candidate[at] = 0;
                if (same_directory(dir, candidate)) {
                    for (okw_uptr k = 0; k <= at; ++k) out[k] = candidate[k];
                    return at;
                }
            }
        }
    }
    return final_len;
}

// A SPAWN INHERITS ONLY THE HANDLES IT PLACED. Version 0.13.
//
// `CreateProcessW' with inheritance enabled gives the started program EVERY
// inheritable handle of this process, not only the three in its start-up
// record --- and that was once the whole of what this implementation relied
// upon: a caller-inheritable handle the caller had not placed here crossed the
// spawn anyway, because bInheritHandles does not discriminate. A detached
// child then kept a starter's own standard output open long after the starter
// had gone, and whoever waited for the end of that pipe waited for the wrong
// program to end. `PROC_THREAD_ATTRIBUTE_HANDLE_LIST' is the position this
// system offers for exactly that: it narrows what `CreateProcessW' inherits to
// the array named there, and a handle outside it is not inherited even when it
// is itself marked inheritable for some reason of the caller's own.
//
// A handle in that array must still be marked inheritable, which is the half
// this file already did: each placed handle is marked, the program is
// started, and each is put back as it was --- a borrowed standard stream is
// the caller's and not this operation's to change --- with a lock around the
// whole of it, because marking is a property of the handle and not of the
// call.
SRWLOCK_ g_starting{};

// The granted directories and the records of recorded ones (0.23).
using okw::kMaxGrants;

struct inheritance {
    HANDLE handle[3]{};
    DWORD  before[3]{};
    bool   marked[3]{};
    bool   held = false;
    // The handles this start actually places, deduplicated: what goes into
    // PROC_THREAD_ATTRIBUTE_HANDLE_LIST. The system refuses a list holding one
    // handle twice, which stdout and stderr placed upon the same pipe would
    // otherwise be. After the streams, the duplicates a start makes for its
    // grants and their records, which are made inheritable when they are made
    // and released after the start (`granting').
    HANDLE list[3 + 2 * kMaxGrants]{};
    DWORD  count = 0;

    void include(HANDLE h) { if (count < sizeof list / sizeof list[0]) list[count++] = h; }

    inheritance(bool active, HANDLE in, HANDLE out, HANDLE err) {
        if (!active) return;
        AcquireSRWLockExclusive(&g_starting);
        held = true;
        const HANDLE given[3] = { in, out, err };
        for (int i = 0; i < 3; ++i) {
            handle[i] = given[i];
            if (given[i] == nullptr || given[i] == INVALID_HANDLE_VALUE) continue;
            // One stream placed twice --- output and error, typically --- is
            // marked and put back once, and named once in the list below.
            bool again = false;
            for (int j = 0; j < i; ++j) again = again || (marked[j] && handle[j] == given[i]);
            if (again) continue;
            DWORD flags = 0;
            if (!GetHandleInformation(given[i], &flags)) continue;
            before[i] = flags & HANDLE_FLAG_INHERIT;
            marked[i] = SetHandleInformation(given[i], HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT) != 0;
            // A handle this system would not make inheritable --- a console
            // pseudo-handle is the ordinary case --- is not named here either:
            // naming an uninheritable handle in the explicit list is refused by
            // the call that builds it, where the old, unrestricted inheritance
            // simply left such a handle uninherited.
            if (marked[i]) list[count++] = given[i];
        }
    }
    ~inheritance() {
        for (int i = 2; i >= 0; --i)
            if (marked[i]) SetHandleInformation(handle[i], HANDLE_FLAG_INHERIT, before[i]);
        if (held) ReleaseSRWLockExclusive(&g_starting);
    }
};

// The attribute list naming `window.list' to `CreateProcessW'. Obtained and
// released around one call, the way `scratch' below is: this system sizes the
// buffer for a caller, so there is a first call that only measures.
struct attribute_list {
    void* buffer = nullptr;
    unsigned long long size = 0;
    LPPROC_THREAD_ATTRIBUTE_LIST list = nullptr;

    // The handles that cross and, for a confined start, the container it is made in.
    bool build(const inheritance& window, void* container, unsigned long long container_size, bool less) {
        // PROCESS_CREATION_ALL_APPLICATION_PACKAGES_OPT_OUT: the container is not given what every container has.
        static constexpr DWORD kOptOut = 1;
        const DWORD n = (window.count != 0 ? 1u : 0u) + (container != nullptr ? 1u : 0u) + (less ? 1u : 0u);
        if (n == 0) return false;
        InitializeProcThreadAttributeList(nullptr, n, 0, &size);
        buffer = kal_alloc(static_cast<kal_uintptr>(size), alignof(void*));
        if (buffer == nullptr) return false;
        list = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(buffer);
        if (!InitializeProcThreadAttributeList(list, n, 0, &size)) { list = nullptr; return false; }
        // `window.list' outlives this call --- it is the caller's local, held
        // until CreateProcessW returns --- so nothing here copies it again.
        if ((window.count != 0
             && !UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                           const_cast<HANDLE*>(window.list),
                                           static_cast<unsigned long long>(window.count) * sizeof(HANDLE),
                                           nullptr, nullptr))
            || (container != nullptr
                && !UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES, container,
                                              container_size, nullptr, nullptr))
            || (less
                && !UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_ALL_APPLICATION_PACKAGES_POLICY,
                                              const_cast<DWORD*>(&kOptOut), sizeof kOptOut, nullptr, nullptr))) {
            DeleteProcThreadAttributeList(list);
            list = nullptr;
            return false;
        }
        return true;
    }
    ~attribute_list() {
        if (list) DeleteProcThreadAttributeList(list);
        if (buffer) kal_free(buffer, static_cast<kal_uintptr>(size), alignof(void*));
    }
};

bool append_wide(wchar_t* out, okw_uptr cap, okw_uptr& at, const wchar_t* s, okw_uptr n) {
    if (at + n + 1 >= cap) return false;
    for (okw_uptr i = 0; i < n; ++i) out[at++] = s[i];
    return true;
}

// One element of the vector, quoted so that the started program recovers
// exactly what the caller supplied.
//
// Clause 7.6 requires the vector to be passed unaltered, and this environment
// passes one string and lets the started program split it. The quoting below is
// the inverse of the splitting this environment defines, so that the two agree;
// getting it wrong would alter the vector while appearing to pass it.
// One string of the caller's encoding, converted straight into the buffer it is
// destined for.
//
// Not through okw::wide_name, which is for names: a name is bounded by what a
// file system accepts and an argument or a named value is not. An environment's
// search path is routinely longer than any name, and converting it through a
// buffer sized for names refused it --- which reached the caller as "the
// argument is not valid", four operations away from the length that caused it.
bool append_utf8(wchar_t* out, okw_uptr cap, okw_uptr& at, const char* s, okw_uptr n) {
    if (n == 0) return true;
    if (at + n + 1 >= cap) return false;
    const int produced = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s,
                                             static_cast<int>(n), out + at,
                                             static_cast<int>(cap - at - 1));
    if (produced <= 0) return false;
    at += static_cast<okw_uptr>(produced);
    return true;
}

// UNTIL 0.7.3 EVERY SEPARATOR WAS DROPPED, AND EVERY ELEMENT WAS QUOTED.
//
// A run of backslashes was counted and never written, so `C:\dir\file' arrived as
// `C:dirfile' and a trailing one ended the quoting early and joined the elements
// after it. And an element that needs no quoting was quoted anyway, which the
// splitting accepts and the command interpreter does not: it reads `"/c"' as a
// command rather than as its switch, and a batch file --- run through the
// interpreter --- received a line it called incorrect. Now an element is written
// as it is unless the splitting would alter it, and otherwise quoted by the rule
// the splitting inverts: backslashes before a quote are doubled and the quote
// escaped, backslashes before the closing quote are doubled, and every other
// backslash is literal.
bool append_quoted(wchar_t* out, okw_uptr cap, okw_uptr& at, const wchar_t* s, okw_uptr n) {
    bool needs = n == 0;
    for (okw_uptr i = 0; i < n && !needs; ++i)
        needs = s[i] == L' ' || s[i] == L'\t' || s[i] == L'\n' || s[i] == L'\v' || s[i] == L'"';
    if (!needs) return append_wide(out, cap, at, s, n);

    if (!append_wide(out, cap, at, L"\"", 1)) return false;
    okw_uptr backslashes = 0;
    for (okw_uptr i = 0; i < n; ++i) {
        if (s[i] == L'\\') { ++backslashes; continue; }
        const okw_uptr written = s[i] == L'"' ? 2 * backslashes + 1 : backslashes;
        for (okw_uptr k = 0; k < written; ++k)
            if (!append_wide(out, cap, at, L"\\", 1)) return false;
        backslashes = 0;
        if (!append_wide(out, cap, at, s + i, 1)) return false;
    }
    for (okw_uptr k = 0; k < 2 * backslashes; ++k)
        if (!append_wide(out, cap, at, L"\\", 1)) return false;
    return append_wide(out, cap, at, L"\"", 1);
}

// --- the handles of this interface (0.17) ------------------------------------
//
// The top byte of a process word says which of four things it names; handle.h
// leaves that byte free. A started program is its process handle, as it always
// was. A started program whose lifetime is bound to this one carries a record
// beside it (below). This program itself names no handle at all. A program
// found by its identifier is the handle `OpenProcess' gave, which keeps the
// identifier from being given to another program while it is held.
constexpr okw_uptr kind_child = 0, kind_self = 1, kind_opened = 2, kind_bound = 3;
inline okw_uptr kind_of(kal_process p) { return p.h >> 56; }
inline okw_uptr with_kind(okw_uptr w, okw_uptr kind) {
    return (w & 0x00ffffffffffffffull) | (kind << 56);
}

// A STARTED PROGRAM WHOSE LIFETIME IS BOUND TO THIS ONE (K5).
//
// The primitive is a job that ends its members when its last handle closes
// (JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE): this program holds the only handle, and
// however this program ends, the system closes it. One job per started
// program, and not one for all of them, because a program that is also placed
// in a unit of the caller's (`kal_spawn.job') is already in that job, and this
// system nests a second job beneath the first only while the second is empty.
//
// The job's handle must outlive every caller-visible operation on the program,
// so the word names a record of the two handles --- a pointer to a structure of
// this implementation's own, which clause 7.2 lists among what a handle may be.
// The record is released with the process handle; the job's handle is released
// only once the program has ended, since releasing it earlier would end the
// program. A record is never reused, so a released word is refused (`gone').
struct bound_record {
    void* process;
    void* job;
    int   gone;
};
inline bound_record* bound_of(kal_process p) {
    return reinterpret_cast<bound_record*>(p.h & 0x00ffffffffffffffull);
}

// The process handle a word names, whatever its kind; null for none.
inline void* process_of(kal_process p) {
    switch (kind_of(p)) {
        case kind_child:  return okw::unpack(p.h);
        case kind_self:   return GetCurrentProcess();
        case kind_opened: return okw::unpack(with_kind(p.h, 0));
        case kind_bound: {
            bound_record* r = bound_of(p);
            return (r && !r->gone) ? r->process : nullptr;
        }
        default: return nullptr;
    }
}


// --- what a program and a unit use, and a limit on a unit (openkal 0.20) ----
//
// A PROGRAM'S MEMORY is its commit charge (`K32GetProcessMemoryInfo':
// `PagefileUsage' now, `PeakPagefileUsage' at most), which is what a job counts
// and limits. A process object keeps its counters after the program ends, for as
// long as a handle to it is held.
//
// A UNIT IS A JOB OBJECT, which counts its own members (`ActiveProcesses') and
// its own commit (`JobMemory').
//
// A LIMIT IS HELD BY THE JOB (HARD): JOB_OBJECT_LIMIT_JOB_MEMORY refuses an
// allocation that would take the job over its limit. What the specification
// states is that the WHOLE unit ends, and the job alone would only refuse: so
// each limited job reports to one completion port, a context started with the
// first limit waits on it, and on the job's report that it reached its limit it
// ends the job. A program of a limited job that ended because an allocation was
// refused, before that context ended the rest, is told apart by the job's own
// record, its peak.
// A JOB REPORTS TO ONE PORT, and whoever holds a unit places its limit: the one
// that placed the first is told, and ends it. Any other (a program the unit was
// handed to, or another handle in this one) finds the port taken. Its limit is
// placed all the same, and the context looks at the job's own record every
// 100 ms, so that the unit is ended also where the program that is told has gone
// (0.24.7). THE RECORD IS THE PEAK, which counts a refused allocation too
// (measured by the CI of this repository); `ViolationLimitFlags' is of
// notification limits alone. A peak never falls, so it says something only where
// it moved: an allocation refused below what the unit once used is not seen here.
// WINE KEEPS NO MEMORY FOR A JOB AND HOLDS NO LIMIT ON ONE, and answers the
// queries as though it did (a job's memory reads zero, a limit is accepted and
// never reached). Measured under the wine of this repository's CI. Where the
// environment is wine --- it exports `wine_get_version' from ntdll --- neither
// position is claimed and both operations report kal_err_not_supported, so
// that what is claimed is what the environment does.
bool keeps_job_memory() {
    static int answer = -1;   // -1 not asked
    if (answer < 0) {
        static const wchar_t ntdll[] = L"ntdll.dll";
        HANDLE n = LoadLibraryW(ntdll);
        answer = (n && GetProcAddress(n, "wine_get_version")) ? 0 : 1;
    }
    return answer == 1;
}

struct limited {
    HANDLE   job;
    int      ended;
    kal_u64  processor;   // 0.27.2: nanoseconds of the job's user and kernel time; 0 for none
    int      looked_at;   // the job reports to another's port, and is looked at from here
    kal_u64  peak;        // of the job's memory, as it was last read
};
// The number a job ended for its limit gives its programs: one with the
// customer bit set, which no status of this system's own has.
constexpr UINT kLimitCode = 0xE0DA1001u;
constexpr int kLimited = 4096;    // a row that was never used is memory nobody touched
limited g_limited[kLimited];
int g_limited_top = 0;            // one more than the highest row that was ever used: none beyond it is looked at
// Those that were ever used, with the lock held.
struct limited_rows {
    limited* begin() const { return g_limited; }
    limited* end() const   { return g_limited + g_limited_top; }
};
SRWLOCK_ g_limited_lock{};
HANDLE g_port = nullptr;
int g_watching = 0;

// A job's user and kernel time, of every program it has held (the job's
// accounting keeps the ended ones), in nanoseconds.
bool job_time(HANDLE job, kal_u64& ns) {
    JOB_ACCOUNTING_ a{};
    if (!QueryInformationJobObject(job, JobObjectBasicAccountingInformation_, &a, sizeof a, nullptr)) return false;
    ns = static_cast<kal_u64>(a.TotalUserTime + a.TotalKernelTime) * 100u;
    return true;
}

// Ended for its limit: marked before it is ended, so that a wait that returns
// because of the end already finds why. Called with the lock held.
void end_for_limit(limited& r) {
    r.ended = 1;
    TerminateJobObject(r.job, kLimitCode);
}

// Whether the job refused what would have passed its memory limit since its peak was read last: the peak moved, and
// past the limit. Called with the lock held.
bool refused_since(limited& r) {
    JOB_LIMITS l{};
    if (!QueryInformationJobObject(r.job, JobObjectExtendedLimitInformation_, &l, sizeof l, nullptr)) return false;
    const bool refused = (l.LimitFlags & JOB_OBJECT_LIMIT_JOB_MEMORY_) && l.PeakJobMemoryUsed > l.JobMemoryLimit
                         && l.PeakJobMemoryUsed > r.peak;
    r.peak = l.PeakJobMemoryUsed;
    return refused;
}

// A PROCESSOR LIMIT IS HELD BY THE JOB AND MADE EXACT BY THIS CONTEXT (0.27.2).
// The job's own limit counts user time alone, so it is set to the time left
// when the limit is placed and reports when the unit's user time has used it
// (the unit's whole time is then past the limit); the kernel time a unit spends
// is seen here, by reading the job's accounting again after the time left over
// twice the processors (10 to 500 ms). A job that reports elsewhere is looked at
// every 100 ms (0.24.7). The answer is how long this context may wait.
DWORD look_at_limits() {
    kal_uintptr processors = kal_task_parallelism();
    if (processors == 0) processors = 1;
    kal_u64 wait_ns = 0;
    bool timed = false, looked_at = false;
    AcquireSRWLockExclusive(&g_limited_lock);
    for (auto& r : limited_rows{}) {
        if (!r.job || r.ended) continue;
        if (r.looked_at && refused_since(r)) { end_for_limit(r); continue; }
        looked_at = looked_at || r.looked_at;
        kal_u64 used = 0;
        if (!r.processor || !job_time(r.job, used)) continue;
        if (used >= r.processor) { end_for_limit(r); continue; }
        const kal_u64 within = (r.processor - used) / (2 * processors);
        if (!timed || within < wait_ns) wait_ns = within;
        timed = true;
    }
    ReleaseSRWLockExclusive(&g_limited_lock);
    DWORD ms = 0xFFFFFFFFu;   // INFINITE
    if (timed) ms = static_cast<DWORD>(wait_ns / 1000000u < 10 ? 10 : wait_ns / 1000000u > 500 ? 500 : wait_ns / 1000000u);
    return looked_at && ms > 100 ? 100 : ms;
}

DWORD OKW_API watch(LPVOID) {
    for (;;) {
        const DWORD wait = look_at_limits();
        DWORD message = 0; unsigned long long key = 0; OVERLAPPED* detail = nullptr;
        if (!GetQueuedCompletionStatus(g_port, &message, &key, &detail, wait)) continue;
        if (message != JOB_OBJECT_MSG_JOB_MEMORY_LIMIT_ && message != JOB_OBJECT_MSG_END_OF_JOB_TIME_) continue;
        AcquireSRWLockExclusive(&g_limited_lock);
        for (auto& r : limited_rows{})
            if (r.job && reinterpret_cast<unsigned long long>(r.job) == key) end_for_limit(r);
        ReleaseSRWLockExclusive(&g_limited_lock);
    }
}

// A UNIT IS A NAMED JOB (0.24.6, openkal 0.27.4), so that whoever holds it can make the
// reference by which another program observes it (clause 7.18): the name is in the
// session's own namespace, `Local\openkal-unit-' and thirty-two random digits.
constexpr char kUnitPrefix[] = "Local\\openkal-unit-";
constexpr okw_uptr kUnitDigits = 32;

// Writes the name both ways, and answers a kal_err value.
int name_a_unit(char (&narrow)[96], wchar_t (&wide)[96]) {
    unsigned char random[kUnitDigits / 2]{};
    if (const int rc = kal_random_fill(random, sizeof random); rc != kal_ok) return rc;
    okw_uptr at = 0;
    for (; kUnitPrefix[at]; ++at) narrow[at] = kUnitPrefix[at];
    for (const unsigned char byte : random) {
        narrow[at++] = "0123456789abcdef"[byte >> 4];
        narrow[at++] = "0123456789abcdef"[byte & 15];
    }
    narrow[at] = 0;
    for (okw_uptr i = 0; i <= at; ++i) wide[i] = static_cast<unsigned char>(narrow[i]);
    return kal_ok;
}
int make_unit(HANDLE& job, char (&narrow)[96]) {
    wchar_t wide[96];
    if (const int rc = name_a_unit(narrow, wide); rc != kal_ok) return rc;
    SetLastError(0);
    job = CreateJobObjectW(nullptr, wide);
    if (!job) return okw::translate_win32(GetLastError());
    if (GetLastError() != 183 /* ERROR_ALREADY_EXISTS */) return kal_ok;
    CloseHandle(job);
    job = nullptr;
    return kal_err_again;
}
// The system's handle of a unit's word, or null.
inline HANDLE unit_of(kal_job j) { return static_cast<HANDLE>(okw::unpack(okw::unit_word(j.h))); }

// EACH REQUEST IS COUNTED (openkal 0.25), and the count skips zero when it
// wraps, so the word is never zero again once a request has arrived. The
// routine runs on a context of the system's for each event, and events may
// overlap, so the addition is atomic.
kal_u32 g_stop_word = 0;
long    g_taken_over = 0;    // the requests to end this program are counted, and do not end it
void request_arrived() {
    volatile long* word = reinterpret_cast<volatile long*>(&g_stop_word);
    if (okw::atomic::increment(word) == 0) (void)okw::atomic::increment(word);
    WakeByAddressAll(&g_stop_word);
}

// WHAT IS TYPED TO INTERRUPT IS FOR THE UNIT THAT HAS THE FOREGROUND (0.24.7, clause 7.20). A console has no foreground
// group, and says Ctrl+C to every program at it. One that gave the foreground to a unit --- it runs a command for the
// person, or is one that no image replaces --- took it for a request to end itself, and ended a program that does with
// an interrupt what it does then: stops its command, and goes on. It is not such a request while the unit has a
// program, which is read from the unit when the key comes; so nothing has to be taken back. Ctrl+Break, a console that
// closes and what another program asks (clause 7.31) are requests as before.
SRWLOCK_ g_given_lock{};
HANDLE   g_given = nullptr;    // the unit's job, by a handle of this file's own

bool foreground_is_given() {
    JOB_ACCOUNTING_ a{};
    AcquireSRWLockExclusive(&g_given_lock);
    const bool given = g_given && QueryInformationJobObject(g_given, JobObjectBasicAccountingInformation_, &a, sizeof a, nullptr)
                    && a.ActiveProcesses != 0;
    ReleaseSRWLockExclusive(&g_given_lock);
    return given;
}
// HANDLED, AND THE PROGRAM CONTINUES (K3). Returning false passed the event to
// the next routine, whose default is to end the program at once --- so the
// word was set and the program was gone before anything could read it.
// Measured: a console interrupt ended the program the word was armed in.
//
// Ctrl+C and Ctrl+Break are handled and the program continues. A console that
// is closing, a user logging off and a system shutting down are recorded the
// same way; for those this system ends the program shortly after the routine
// returns, whatever it returns, which process.h states as a request that is
// not a veto.
//
// THE TAKE-OVER RULE (0.17) HOLDS WITHOUT ANYTHING HERE: a program started
// with Ctrl+C disabled (CREATE_NEW_PROCESS_GROUP) keeps that flag, which
// installing a routine does not clear, so a request its starter declined
// stays declined.
BOOL OKW_API console_says(DWORD what) {
    if (what == CTRL_C_EVENT_ && foreground_is_given()) return TRUE;
    if (okw::atomic::load(&g_taken_over) == 0) return FALSE;
    request_arrived();
    return TRUE;
}
void hear_the_console() {
    static long heard = 0;
    if (okw::atomic::increment(&heard) == 1) SetConsoleCtrlHandler(console_says, TRUE);
}
void give_foreground(HANDLE unit) {
    BOOL   mine = FALSE;    // the unit this program is in: it hears what that hears
    HANDLE own  = nullptr;
    if (IsProcessInJob(GetCurrentProcess(), unit, &mine) && mine) return;
    if (!DuplicateHandle(GetCurrentProcess(), unit, GetCurrentProcess(), &own, 0, FALSE, DUPLICATE_SAME_ACCESS)) return;
    AcquireSRWLockExclusive(&g_given_lock);
    const HANDLE before = g_given;
    g_given = own;
    ReleaseSRWLockExclusive(&g_given_lock);
    if (before) CloseHandle(before);
    hear_the_console();
}

// Whether `process' ended because a limited job it belongs to reached its limit. One that ended at a refusal may be
// asked after before the context was told of it or looked: its unit ends then as it would have.
bool ended_by_limit(HANDLE process) {
    bool limit = false;
    AcquireSRWLockExclusive(&g_limited_lock);
    for (auto& r : limited_rows{}) {
        BOOL in = FALSE;
        if (!r.job || !IsProcessInJob(process, r.job, &in) || !in) continue;
        if (!r.ended && refused_since(r)) end_for_limit(r);
        limit = limit || r.ended;
    }
    ReleaseSRWLockExclusive(&g_limited_lock);
    return limit;
}

// --- the programs of a unit, listed and frozen (0.24.6, openkal 0.27.4) ----------

// The identifiers the job lists, asked again with more room while there are more.
struct member_list {
    alignas(8) unsigned char own[sizeof(JOB_PROCESS_LIST_) + 63 * 8];
    unsigned char* at = own;
    kal_uintptr    bytes = sizeof own;

    member_list() = default;
    member_list(const member_list&) = delete;
    ~member_list() { if (at != own) kal_free(at, bytes, 8); }
    const JOB_PROCESS_LIST_& head() const { return *reinterpret_cast<const JOB_PROCESS_LIST_*>(at); }
    kal_uintptr count() const { return head().NumberOfProcessIdsInList; }
    kal_u64     id(kal_uintptr i) const { return reinterpret_cast<const unsigned long long*>(at + 8)[i]; }

    int read(HANDLE job) {
        for (;;) {
            if (QueryInformationJobObject(job, JobObjectBasicProcessIdList_, at, static_cast<DWORD>(bytes), nullptr)) return kal_ok;
            const DWORD e = GetLastError();
            if (e != ERROR_MORE_DATA_) return okw::translate_win32(e);
            const kal_uintptr more = 8 + 8 * (static_cast<kal_uintptr>(head().NumberOfAssignedProcesses) + 64);
            const kal_uintptr next = more > bytes ? more : 2 * bytes;
            void* m = kal_alloc(next, 8);
            if (!m) return kal_err_no_memory;
            if (at != own) kal_free(at, bytes, 8);
            at = static_cast<unsigned char*>(m);
            bytes = next;
        }
    }
};

// JOBOBJECT_FREEZE_INFORMATION, a class the system's headers reserve (18): the first word
// says which of its fields is meant.
struct JOB_FREEZE_ { DWORD Operations; unsigned char Freeze, Swap, Reserved[2]; DWORD HighEdgeFilter, LowEdgeFilter; };
static_assert(sizeof(JOB_FREEZE_) == 16, "JOBOBJECT_FREEZE_INFORMATION");
bool set_frozen(HANDLE job, bool on) {
    JOB_FREEZE_ f{ 1u, static_cast<unsigned char>(on ? 1 : 0), 0, {}, 0, 0 }, now{};
    if (SetInformationJobObject(job, 18, &f, sizeof f)) return true;
    // The system refuses what is so already, whoever made it so (measured: ERROR_INVALID_PARAMETER).
    const DWORD why = GetLastError();
    const bool so = QueryInformationJobObject(job, 18, &now, sizeof now, nullptr) && (now.Freeze != 0) == on;
    SetLastError(why);
    return so;
}
// Whether the environment does it, asked of a job without a program.
bool freezes() {
    static volatile long long answer = -1;   // -1 not asked
    long long k = okw::atomic::load(&answer);
    if (k < 0) {
        HANDLE job = CreateJobObjectW(nullptr, nullptr);
        k = job && set_frozen(job, true) && set_frozen(job, false) ? 1 : 0;
        if (job) CloseHandle(job);
        okw::atomic::store(&answer, k);
    }
    return k == 1;
}

// The system's record of its programs and their threads (NtQuerySystemInformation,
// SystemProcessInformation), as far as it is read here: a program's threads follow its
// record.
struct SYSTEM_PROCESS_ {
    DWORD NextEntryOffset, NumberOfThreads;
    unsigned char before[0x50 - 8];
    unsigned long long UniqueProcessId;
    unsigned char after[0x100 - 0x58];
};
struct SYSTEM_THREAD_ { unsigned char before[0x44]; DWORD ThreadState, WaitReason, pad; };
static_assert(sizeof(SYSTEM_PROCESS_) == 0x100 && sizeof(SYSTEM_THREAD_) == 0x50, "SYSTEM_PROCESS_INFORMATION");
using query_system_fn = long (OKW_API*)(int, void*, unsigned long, unsigned long*);

// Whether every thread of every program of the job waits. A frozen one that waits for
// something else than to be thawed is stopped before it takes a step.
bool none_runs(HANDLE job) {
    const auto query = reinterpret_cast<query_system_fn>(okw::system_function(L"ntdll.dll", "NtQuerySystemInformation"));
    member_list members;
    if (!query || members.read(job) != kal_ok) return true;
    if (members.count() == 0) return true;
    unsigned long bytes = 512 * 1024, needed = 0;
    unsigned char* all = nullptr;
    long r = static_cast<long>(0xC0000004);   // STATUS_INFO_LENGTH_MISMATCH
    for (int i = 0; i < 8 && r == static_cast<long>(0xC0000004); ++i) {
        if (all) kal_free(all, bytes, 8);
        if (needed + 65536 > bytes) bytes = needed + 65536;
        all = static_cast<unsigned char*>(kal_alloc(bytes, 8));
        if (!all) return true;
        r = query(5, all, bytes, &needed);
    }
    bool runs = false;
    if (okw::ok(r)) for (const unsigned char* at = all;;) {
        const auto& p = *reinterpret_cast<const SYSTEM_PROCESS_*>(at);
        bool member = false;
        for (kal_uintptr i = 0; i < members.count() && !member; ++i) member = members.id(i) == p.UniqueProcessId;
        const auto* t = reinterpret_cast<const SYSTEM_THREAD_*>(at + sizeof p);
        for (DWORD i = 0; member && i < p.NumberOfThreads; ++i)
            // Waiting, or ended.
            if (t[i].ThreadState != 5 && t[i].ThreadState != 4) runs = true;
        if (p.NextEntryOffset == 0) break;
        at += p.NextEntryOffset;
    }
    kal_free(all, bytes, 8);
    return !runs;
}

}  // namespace

namespace okw {
// The process handle a word names, for the operations outside this file that
// wait on a started program (timeout.cpp): a word of a program started with a
// bound lifetime names its record, not its handle (0.13.2).
void* process_handle(kal_process p) { return process_of(p); }
}  // namespace okw

namespace {

// EVERY ENVIRONMENT ENTRY IS `NAME=value' (0.17, process.h).
bool entries_well_formed(const char** envp, const kal_uintptr* lens, kal_uintptr n) {
    for (kal_uintptr i = 0; i < n; ++i) {
        if (envp[i] == nullptr) return false;
        kal_uintptr eq = 0;
        while (eq < lens[i] && envp[i][eq] != '=') ++eq;
        if (eq == 0 || eq == lens[i]) return false;
    }
    return true;
}

// --- what a start conveys beside its arguments (0.23) -------------------------
//
// THE GRANTS. This system has no numbering a preopen could arrive under, and
// needs none: a handle a program inherits has the value it had in the program
// that started it. So each grant is a duplicate of the caller's handle, made
// inheritable for this start and named in its explicit list, and the started
// program learns the values and the names from one variable,
//
//     KAL_PREOPENS=<pid>{;<handle>,<len>,<name>}
//
// and what each carries (rights.h) from a second,
//
//     KAL_GRANT_RIGHTS=<pid>{;<index>,<flags>,<record handle or -1>,<len>,<path>}
//
// where `<pid>' is this program: the started program reads them only when the
// program that started it is that one (fs.cpp), so a value that reaches a
// program through one that did not read it --- a shell --- names no one. The
// arrangement is the other two systems', with the starter's number in place of
// the started program's, which this system gives only once the program exists.
// THE PREFERENCE travels as KAL_RESOURCES, read by env.cpp.
bool named(const char* s, okw_uptr n, const char* key) {
    okw_uptr k = 0;
    for (; key[k]; ++k) {
        if (k >= n) return false;
        char a = s[k];
        if (a >= 'a' && a <= 'z') a = static_cast<char>(a - 32);
        if (a != key[k]) return false;
    }
    return k < n && s[k] == '=';
}
bool named(const wchar_t* s, okw_uptr n, const char* key) {
    okw_uptr k = 0;
    for (; key[k]; ++k) {
        if (k >= n) return false;
        wchar_t a = s[k];
        if (a >= L'a' && a <= L'z') a = static_cast<wchar_t>(a - 32);
        if (a != static_cast<wchar_t>(key[k])) return false;
    }
    return k < n && s[k] == L'=';
}
// The preference of a start that states none: the one the environment it is
// given carries (openkal 0.26.1, clause 7.17) --- the caller's own where the
// caller passes its environment on, else what the composed one names, the
// default where it names none. Read as env.cpp reads KAL_RESOURCES.
int carried_preference(const char** envp, const kal_uintptr* lens, kal_uintptr envc) {
    if (envc == 0) return kal_env_resources();
    constexpr okw_uptr kName = sizeof "KAL_RESOURCES=" - 1;
    auto is = [](const char* v, kal_uintptr n, const char* word) {
        kal_uintptr k = 0;
        for (; word[k]; ++k) if (k >= n || v[k] != word[k]) return false;
        return k == n;
    };
    for (kal_uintptr i = 0; i < envc; ++i) {
        if (!named(envp[i], lens[i], "KAL_RESOURCES")) continue;
        const char* v = envp[i] + kName;
        const kal_uintptr n = lens[i] - kName;
        return is(v, n, "performance") ? KAL_RESOURCES_PERFORMANCE
             : is(v, n, "economy")     ? KAL_RESOURCES_ECONOMY
                                       : KAL_RESOURCES_BALANCED;
    }
    return KAL_RESOURCES_BALANCED;
}
// KAL_RESOURCES is this start's only where the start states a preference; one
// that states none leaves the caller's variable where it is, so the preference
// is inherited through the environment the caller gives (openkal 0.26.1, clause
// 7.17) and a program that is not an openkal program receives that environment.
template <class C>
bool conveyed_here(const C* s, okw_uptr n, bool resources) {
    return named(s, n, "KAL_PREOPENS") || named(s, n, "KAL_GRANT_RIGHTS")
        || (resources && named(s, n, "KAL_RESOURCES"));
}

char* put_decimal(char* o, unsigned long long v) {
    char b[24]; int i = 0;
    do { b[i++] = static_cast<char>('0' + v % 10); v /= 10; } while (v);
    while (i) *o++ = b[--i];
    return o;
}

struct granting {
    HANDLE   dup[kMaxGrants]{};
    HANDLE   rec[kMaxGrants]{};
    kal_uintptr count = 0;
    const kal_preopen* grants = nullptr;
    char     rights[8192];
    okw_uptr rights_len = 0;

    int make(const kal_preopen* g, kal_uintptr n, inheritance& window) {
        grants = g;
        const HANDLE self = GetCurrentProcess();
        for (kal_uintptr i = 0; i < n; ++i) {
            const okw::directory src(g[i].dir.h);
            if (!DuplicateHandle(self, src, self, &dup[i], 0, TRUE, DUPLICATE_SAME_ACCESS))
                return okw::translate_win32(GetLastError());
            count = i + 1;
            window.include(dup[i]);
            okw_u32 flags = 0; void* record = nullptr; const char* prefix = ""; okw_uptr plen = 0;
            if (!okw::rights::conveyed(src, &flags, &record, &prefix, &plen)) continue;
            if (record != nullptr) {
                if (!DuplicateHandle(self, record, self, &rec[i], 0, TRUE, DUPLICATE_SAME_ACCESS))
                    return okw::translate_win32(GetLastError());
                window.include(rec[i]);
            }
            char head[96];
            char* o = head;
            *o++ = ';'; o = put_decimal(o, i);
            *o++ = ','; o = put_decimal(o, flags);
            *o++ = ',';
            if (rec[i] == nullptr) { *o++ = '-'; *o++ = '1'; }
            else o = put_decimal(o, reinterpret_cast<okw_uptr>(rec[i]));
            *o++ = ','; o = put_decimal(o, plen);
            *o++ = ',';
            const okw_uptr hn = static_cast<okw_uptr>(o - head);
            if (rights_len + hn + plen >= sizeof rights) return kal_err_invalid;
            for (okw_uptr k = 0; k < hn; ++k) rights[rights_len++] = head[k];
            for (okw_uptr k = 0; k < plen; ++k) rights[rights_len++] = prefix[k];
        }
        return kal_ok;
    }
    ~granting() {
        for (kal_uintptr i = 0; i < count; ++i) {
            if (dup[i]) CloseHandle(dup[i]);
            if (rec[i]) CloseHandle(rec[i]);
        }
    }
};

// The block of named values a start passes, made of the caller's entries ---
// or this program's own where the caller gave none --- less any of the names
// a start conveys, and this start's.
struct environment {
    wchar_t* w = nullptr;
    okw_uptr cap = 0, at = 0;
    char*    extra = nullptr;
    okw_uptr extra_cap = 0, extra_len = 0;

    ~environment() {
        if (w) kal_free(w, cap * sizeof(wchar_t), alignof(wchar_t));
        if (extra) kal_free(extra, extra_cap, 1);
    }

    bool put_utf8(const char* s, okw_uptr n) {
        if (n == 0) return true;
        const int produced = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, static_cast<int>(n),
                                                 w + at, static_cast<int>(cap - at - 2));
        if (produced <= 0) return false;
        at += static_cast<okw_uptr>(produced);
        w[at++] = 0;
        return true;
    }

    // WHAT THIS SYSTEM GIVES NOTHING WITHOUT. A caller that states its program's values states what they mean to say, and nothing of this
    // system: what it leaves out of these is taken from this program's (0.24.14). Without SystemRoot a program has no socket, and so no
    // name to listen or connect at; a start in a container is refused without LOCALAPPDATA, which is the start's own folder there, TEMP
    // and TMP with it.
    static bool wanted(const wchar_t* entry, okw_uptr n, const char** envp, const kal_uintptr* lens, kal_uintptr envc, bool contained) {
        static constexpr const char* kNames[] = { "SYSTEMROOT", "LOCALAPPDATA", "TEMP", "TMP" };
        for (const char* name : kNames) {
            if (!named(entry, n, name)) continue;
            for (kal_uintptr i = 0; i < envc; ++i)
                if (named(envp[i], lens[i], name)) return false;
            return contained || name == kNames[0];
        }
        return false;
    }

    int build(const char** envp, const kal_uintptr* lens, kal_uintptr envc, const granting* g,
              const char* resources, bool contained) {
        // This start's own, first, as text of the caller's encoding.
        okw_uptr need = 64;
        if (g) {
            need += 32;
            for (kal_uintptr i = 0; i < g->count; ++i) need += 48 + g->grants[i].len;
            need += 48 + g->rights_len;
        }
        extra_cap = need;
        extra = static_cast<char*>(kal_alloc(extra_cap, 1));
        if (!extra) return kal_err_no_memory;
        const unsigned long long pid = GetCurrentProcessId();
        char* o = extra;
        auto text = [&](const char* t) { while (*t) *o++ = *t++; };
        if (g) {
            text("KAL_PREOPENS="); o = put_decimal(o, pid);
            for (kal_uintptr i = 0; i < g->count; ++i) {
                *o++ = ';'; o = put_decimal(o, reinterpret_cast<okw_uptr>(g->dup[i]));
                *o++ = ','; o = put_decimal(o, g->grants[i].len);
                *o++ = ',';
                for (kal_uintptr k = 0; k < g->grants[i].len; ++k) *o++ = g->grants[i].name[k];
            }
            *o++ = '\0';
            if (g->rights_len) {
                text("KAL_GRANT_RIGHTS="); o = put_decimal(o, pid);
                for (okw_uptr k = 0; k < g->rights_len; ++k) *o++ = g->rights[k];
                *o++ = '\0';
            }
        }
        if (resources) { text("KAL_RESOURCES="); text(resources); *o++ = '\0'; }
        extra_len = static_cast<okw_uptr>(o - extra);

        // The rest, measured: no unit of this system's encoding is made of
        // fewer than one byte of the caller's.
        wchar_t* own = GetEnvironmentStringsW();
        okw_uptr total = extra_len + 2;
        if (envc > 0) for (kal_uintptr i = 0; i < envc; ++i) total += lens[i] + 1;
        if (own) { const wchar_t* p = own; while (*p) { while (*p) { ++p; ++total; } ++p; ++total; } }
        cap = total;
        w = static_cast<wchar_t*>(kal_alloc(cap * sizeof(wchar_t), alignof(wchar_t)));
        if (!w) { if (own) FreeEnvironmentStringsW(own); return kal_err_no_memory; }
        bool ok = true;
        if (envc > 0) {
            for (kal_uintptr i = 0; i < envc && ok; ++i)
                if (!conveyed_here(envp[i], lens[i], resources != nullptr)) ok = put_utf8(envp[i], lens[i]);
            for (const wchar_t* p = own; p && *p;) {
                okw_uptr n = 0;
                while (p[n]) ++n;
                if (wanted(p, n, envp, lens, envc, contained)) { for (okw_uptr k = 0; k <= n; ++k) w[at++] = p[k]; }
                p += n + 1;
            }
            if (own) FreeEnvironmentStringsW(own);
        } else if (own) {
            for (const wchar_t* p = own; *p;) {
                okw_uptr n = 0;
                while (p[n]) ++n;
                if (!conveyed_here(p, n, resources != nullptr)) { for (okw_uptr k = 0; k <= n; ++k) w[at++] = p[k]; }
                p += n + 1;
            }
            FreeEnvironmentStringsW(own);
        }
        for (const char* e = extra; ok && e < extra + extra_len;) {
            const okw_uptr n = okw::length(e);
            ok = put_utf8(e, n);
            e += n + 1;
        }
        if (!ok) return kal_err_invalid;
        // An empty block is one terminator before the last.
        if (at == 0) w[at++] = 0;
        w[at++] = 0;
        return kal_ok;
    }
};

}  // namespace

extern "C" {

// Starting a program. One function since openkal 0.11.
//
// `grants' WAS REFUSED HERE UNTIL 0.19.0 (openkal 0.23), on the ground that this
// environment has no numbering a preopen could arrive under. It needs none: an
// inherited handle keeps its value, and the value travels with the name
// (`granting' above). A count of zero starts a program with no preopens.
//
// `KAL_SPAWN_BOUND_LIFETIME' WAS REFUSED HERE UNTIL 0.13, on the ground that no
// primitive arms it from inside the started image. None needs to: a job that
// ends its members when its last handle closes is armed from OUTSIDE, by the
// caller, and the system closes the caller's handle however the caller ends.
// See `bound_record'.
//
// AND THE UNIT IS IMPLEMENTED HERE, WHICH AN EARLIER SHAPE OF IT WAS NOT.
//
// 0.11 first spelled this as a flag: make the started program a unit, and let
// `kal_process_terminate' reach the unit afterwards. That shape could not be
// satisfied here. This system can FORM the unit --- a job object is exactly it ---
// but it cannot RECOVER one from a process handle, and `kal_process' is one word
// already holding the process. The other two implementations needed no storage
// because `getpgid(pid) == pid' recovers it from the kernel; this one would have
// needed a registry.
//
// Clause 7.1 states mechanically what needing a registry means: the
// specification "has taken a shape borrowed from one environment, and THE SHAPE
// IS AT FAULT rather than the implementation". handle.h says the same one level
// down --- its array "holds generations and nothing else", and a lookup deciding
// what a word referred to "would be a defect here".
//
// ⇒ So the shape changed rather than this file acquiring a table. The unit is now
// a handle the CALLER holds, whose identity is established at the first start, and
// both kinds of system perform that without remembering anything: here a job
// object is created and its handle reported; where the unit is a process group
// the first member's identifier is reported instead.
//
// JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE IS DELIBERATELY NOT SET. It would make
// `okw_job_close' end every member --- and closing means only releasing
// where the unit is a number, so one operation would mean two things. Ending is
// `kal_process_job_terminate' and nothing else is.
int kal_process_spawn(const kal_spawn* how,
                      const char* path, kal_uintptr path_len,
                      const char** argv, const kal_uintptr* argv_lens, kal_uintptr argc,
                      const char** envp, const kal_uintptr* envp_lens, kal_uintptr envc,
                      const kal_spawn_streams* streams,
                      kal_process* out) {
    if (how == nullptr || out == nullptr) return kal_err_invalid;
    const okw::directory dir(how->base.h), run(how->work.h);
    if (!dir || !run) return kal_err_invalid;
    if (!okw::acceptable(path, path_len)) return kal_err_invalid;
    constexpr kal_uintptr nulls = KAL_SPAWN_NULL_IN | KAL_SPAWN_NULL_OUT | KAL_SPAWN_NULL_ERR;
    constexpr kal_uintptr preferences = KAL_SPAWN_RESOURCES_BALANCED | KAL_SPAWN_RESOURCES_PERFORMANCE
                                      | KAL_SPAWN_RESOURCES_ECONOMY;
    // A NETWORK OF ITS OWN AND NONE AT ALL exclude each other (clause 7.28).
    if ((how->flags & KAL_SPAWN_OWN_NETWORK) && (how->flags & KAL_SPAWN_NO_NETWORK)) return kal_err_invalid;
    if ((how->flags & ~(KAL_SPAWN_BOUND_LIFETIME | KAL_SPAWN_ONE_STRING | nulls | preferences
                        | KAL_SPAWN_FOREGROUND | KAL_SPAWN_NO_TERMINAL | KAL_SPAWN_KEEP_UNIT
                        | KAL_SPAWN_CONFINE | KAL_SPAWN_OWN_NETWORK | KAL_SPAWN_NO_NETWORK)) != 0)
        return kal_err_not_supported;
    // HELD TO ITS GRANTS BY A CONTAINER (confine.cpp). A network of its own, and none, are the container's too:
    // without one there is nothing here that holds a program off a network, so either is given only with
    // confinement, and a program is not confined unasked.
    const bool confined = (how->flags & KAL_SPAWN_CONFINE) != 0;
    const bool own_network = (how->flags & KAL_SPAWN_OWN_NETWORK) != 0;
    const bool no_network = (how->flags & KAL_SPAWN_NO_NETWORK) != 0;
    if (((own_network || no_network) && !confined) || (confined && !okw::confine::available())) return kal_err_not_supported;
    // A UNIT THAT KEEPS ITS PROGRAMS (0.27.4, clause 7.26) is every unit here: a job is left
    // by none of its members. The flag forms one, and what it adds is that a message may
    // carry it.
    const bool keep = (how->flags & KAL_SPAWN_KEEP_UNIT) != 0;
    if (keep && (how->job == nullptr || how->job->h != 0)) return kal_err_invalid;
    // THE TERMINAL'S FOREGROUND AND NONE AT ALL (0.26.3, clauses 7.20 and 7.21).
    // A console has no foreground group: a unit given the foreground may use it
    // already, so what the flag gives is what is typed to interrupt
    // (`console_says'). Without a
    // controlling terminal is a start detached from the console; a console
    // handle among its streams could not be used by such a program, and is
    // refused, as the other refusals are, on every system alike.
    // The foreground is given by hearing the console in this program's place, which is a
    // treatment of the process: not in another's (0.24.8), where it is not claimed.
    const bool no_terminal = (how->flags & KAL_SPAWN_NO_TERMINAL) != 0;
    if (how->flags & KAL_SPAWN_FOREGROUND) {
        if (no_terminal) return kal_err_invalid;
        if (okw::lent()) return kal_err_not_supported;
        if (how->job == nullptr) return kal_err_invalid;
    }
    if (no_terminal) {
        if (how->job != nullptr && how->job->h != 0) return kal_err_invalid;
        const kal_uintptr null_at[3] = { KAL_SPAWN_NULL_IN, KAL_SPAWN_NULL_OUT, KAL_SPAWN_NULL_ERR };
        const kal_uintptr given[3] = { streams ? streams->in.h : 0, streams ? streams->out.h : 0,
                                       streams ? streams->err.h : 0 };
        const DWORD standard[3] = { STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE };
        for (int i = 0; i < 3; ++i) {
            if (how->flags & null_at[i]) continue;
            void* h = given[i] ? reinterpret_cast<void*>(given[i]) : GetStdHandle(standard[i]);
            DWORD mode = 0;
            if (h != nullptr && GetConsoleMode(h, &mode)) return kal_err_invalid;
        }
    }
    const kal_uintptr preference = how->flags & preferences;
    if (preference & (preference - 1)) return kal_err_invalid;
    // THE GRANTS (0.23): each a directory this program holds, and a name that
    // travels in a variable, which cannot carry a zero.
    if (how->grants == nullptr && how->grant_count != 0) return kal_err_invalid;
    if (how->grant_count > kMaxGrants) return kal_err_invalid;
    for (kal_uintptr i = 0; i < how->grant_count; ++i) {
        const kal_preopen& g = how->grants[i];
        if (!okw::is_open_directory(g.dir.h)) return kal_err_invalid;
        if (g.len >= okw::kMaxName || (g.len > 0 && g.name == nullptr)) return kal_err_invalid;
        for (kal_uintptr c = 0; c < g.len; ++c) if (g.name[c] == '\0') return kal_err_invalid;
    }
    // THE NULL DEVICE BESIDE A STREAM AT ONE POSITION is two answers to one
    // question (openkal 0.22, clause 7.15).
    if (streams != nullptr
        && (((how->flags & KAL_SPAWN_NULL_IN) && streams->in.h != 0)
            || ((how->flags & KAL_SPAWN_NULL_OUT) && streams->out.h != 0)
            || ((how->flags & KAL_SPAWN_NULL_ERR) && streams->err.h != 0)))
        return kal_err_invalid;
    // Clause 7.6, 0.17.1: the elements after the first joined as they are.
    const bool one_string = (how->flags & KAL_SPAWN_ONE_STRING) != 0;
    if (envc > 0 && (envp == nullptr || envp_lens == nullptr)) return kal_err_invalid;
    if (!entries_well_formed(envp, envp_lens, envc)) return kal_err_invalid;
    const bool bound = (how->flags & KAL_SPAWN_BOUND_LIFETIME) != 0;

    // The unit, created before its first member and reported to the caller. A
    // later member is assigned to the one the caller already holds.
    HANDLE unit = nullptr;
    bool   unit_is_new = false;
    if (how->job) {
        if (how->job->h != 0) {
            unit = unit_of(*how->job);
            if (!unit) return kal_err_invalid;
        } else {
            char named[96];
            if (const int rc = make_unit(unit, named); rc != kal_ok) return rc;
            unit_is_new = true;
        }
    }
    struct unit_guard {
        HANDLE h; bool own;
        ~unit_guard() { if (own && h) CloseHandle(h); }
    } ug{ unit, unit_is_new };

    // The directory's own name, and the program's beneath it.
    // Obtained rather than kept in static storage: static storage shared
    // between execution contexts would make two concurrent spawns one.
    struct scratch {
        wchar_t image[okw::kMaxName];
        // THE DIRECTORY THE PROGRAM RUNS IN, WHICH IS NOT THE ONE IT IS NAMED
        // FROM. `CreateProcessW' has taken a current directory all along; what
        // was missing until 0.11 was a caller able to say which.
        wchar_t cwd[okw::kMaxName];
        wchar_t line[kCommandLine];
        // One element, converted before it is quoted into `line'. Its own
        // buffer: quoting lengthens an element, so converting it in place just
        // beyond what `line' holds had the quoting overwrite what it had not
        // yet read.
        wchar_t one[kCommandLine];
    };
    auto* work = static_cast<scratch*>(kal_alloc(sizeof(scratch), alignof(scratch)));
    if (!work) return kal_err_no_memory;
    struct releaser {
        scratch* p;
        ~releaser() { if (p) kal_free(p, sizeof(scratch), alignof(scratch)); }
    } guard{ work };
    wchar_t* image = work->image;
    const okw_uptr n = given_name(how->base, dir, image);
    if (n == 0 || n >= okw::kMaxName - 2) return n == 0 ? okw::translate_win32(GetLastError()) : kal_err_invalid;
    okw_uptr at = n;
    if (image[at - 1] != L'\\') image[at++] = L'\\';
    okw::wide_name relative(path, path_len);
    if (!relative.ok) return kal_err_invalid;
    for (okw_uptr i = 0; i < relative.string.length / 2u; ++i) {
        if (at + 2 >= okw::kMaxName) return kal_err_invalid;
        image[at++] = relative.buffer[i];
    }
    image[at] = 0;

    // A PROGRAM IS STARTED BY ITS WHOLE NAME. Where the base's names lead nowhere else (0.24.12), its parts
    // and the program itself are held until it is started, so that the name reaches what was looked at. A command file is
    // not: the interpreter this system starts for one opens it by its name later.
    const okw::held_parts parts(dir, path, path_len, okw::held_parts::last::itself);
    if (!okw::ok(parts.status())) return okw::refused(parts.status(), dir);
    if (void* program = parts.itself(); program != nullptr) {
        kal_node_info node{};
        node.self_size = sizeof node;
        const int e = okw::kind_of_open_node(program, &node);
        if (e != kal_ok) return e;
        if (node.kind == kal_node_link || node.kind == kal_node_other) return kal_err_permission;
        const auto ends = [&](const wchar_t* with) {
            for (okw_uptr i = 0; i < 4; ++i) if (at < 4 || lower(image[at - 4 + i]) != with[i]) return false;
            return true;
        };
        if (ends(L".bat") || ends(L".cmd")) return kal_err_not_supported;
    }

    // The same naming the image's directory has, upon the other directory.
    wchar_t* cwd = work->cwd;
    if (given_name(how->work, run, cwd) == 0) return okw::translate_win32(GetLastError());

    // The vector, unaltered, including its first element.
    wchar_t* line = work->line;
    okw_uptr used = 0;
    for (kal_uintptr i = 0; i < argc; ++i) {
        if (i && !append_wide(line, kCommandLine, used, L" ", 1)) return kal_err_no_space;
        // Converted into a scratch of its own so that it can be quoted, and
        // quoted because this environment passes one string and lets the
        // started program split it. Clause 7.6 requires the vector to arrive
        // unaltered, and the quoting is the inverse of that splitting.
        okw_uptr produced = 0;
        wchar_t* one = work->one;
        const okw_uptr room = kCommandLine - 1;
        if (!append_utf8(one, room, produced, argv[i], argv_lens[i]))
            return argv_lens[i] >= room ? kal_err_no_space : kal_err_invalid;
        if (one_string && i > 0) {
            // KAL_SPAWN_ONE_STRING: the program parses this string by rules of
            // its own (the command interpreter's /c), so it is passed as it is.
            if (!append_wide(line, kCommandLine, used, one, produced)) return kal_err_no_space;
        } else if (!append_quoted(line, kCommandLine, used, one, produced)) {
            return kal_err_no_space;
        }
    }
    line[used] = 0;
    if (argc == 0) line[0] = 0;

    // THE NAMED VALUES. An empty set means the started program receives the
    // caller's, which is what this environment does when none is supplied ---
    // unless this start conveys something of its own (0.23: the grants, what
    // they carry, the preference), and then the block is the caller's, less
    // any value of those names, and this start's. Made inside the start's
    // window below, because the grants' handles are made there.
    const int asked_preference = preference == KAL_SPAWN_RESOURCES_PERFORMANCE ? KAL_RESOURCES_PERFORMANCE
                               : preference == KAL_SPAWN_RESOURCES_ECONOMY     ? KAL_RESOURCES_ECONOMY
                               : preference == KAL_SPAWN_RESOURCES_BALANCED    ? KAL_RESOURCES_BALANCED
                                                                               : carried_preference(envp, envp_lens, envc);
    const char* resources = preference == KAL_SPAWN_RESOURCES_PERFORMANCE ? "performance"
                          : preference == KAL_SPAWN_RESOURCES_ECONOMY     ? "economy"
                          : preference == KAL_SPAWN_RESOURCES_BALANCED    ? "balanced" : nullptr;

    // THE NULL DEVICE (openkal 0.22): this system's `NUL', opened for this
    // start and released after it; the started program holds its own handle.
    // It is placed and made inheritable as a caller's stream is, through
    // `inheritance' below.
    struct device_guard {
        HANDLE h = INVALID_HANDLE_VALUE;
        ~device_guard() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
    } device;
    const kal_uintptr null_at = how->flags & nulls;
    if (null_at != 0) {
        device.h = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr, OPEN_EXISTING, 0, nullptr);
        if (device.h == INVALID_HANDLE_VALUE) return okw::translate_win32(GetLastError());
    }

    const kal_uintptr its_streams[3] = { streams ? streams->in.h : 0, streams ? streams->out.h : 0, streams ? streams->err.h : 0 };
    for (const kal_uintptr end : its_streams)
        if (end != 0 && !okw_channel_goes_with(reinterpret_cast<void*>(end), confined)) return kal_err_not_supported;

    // WHAT IT IS GIVEN, BEFORE IT IS MADE, and taken back by `held' on every way out below but the one that
    // hands the program over.
    okw::confine::held held;
    if (confined) {
        const okw::confine::network net = no_network  ? okw::confine::network::none
                                        : own_network ? okw::confine::network::own
                                                      : okw::confine::network::callers;
        if (const int rc = held.prepare(image, how->work, how->grants, how->grant_count, net); rc != kal_ok)
            return rc;
    }

    STARTUPINFOEXW ex{};
    STARTUPINFOW& startup = ex.startup;
    startup.cb = sizeof(STARTUPINFOW);
    // A CONFINED PROGRAM IS MADE ON A DESKTOP OF ITS OWN (confine.cpp), and what it starts is there with it. One that
    // is not confined is on its starter's, which is this system's way.
    if (confined) startup.lpDesktop = held.desktop();
    bool inherit = false;
    // A PROGRAM STARTED FROM WITHIN A CONTAINER WITHOUT GRANTS OF ITS OWN IS IN THAT CONTAINER, AND HAS WHAT ITS
    // STARTER HAS, AT THE SAME NAMES (0.24.14). The volumes it would otherwise be given are ones it cannot open:
    // each was refused it, where a name it was not granted is one it does not find.
    const kal_preopen* conveyed = how->grants;
    kal_uintptr conveyed_count = how->grant_count;
    kal_preopen inherited[kMaxGrants];
    if (conveyed == nullptr && okw::confine::inside_a_container() && okw::granted_to_this(inherited, kMaxGrants, &conveyed_count))
        conveyed = inherited;
    const bool grants = conveyed != nullptr;
    // A PROGRAM WITHOUT A CONSOLE OPENS NO WINDOW BY STARTING ONE (0.24.7). The system gives a console program its
    // starter's console, and where that has none, one of its own with a window: a service started without a terminal
    // (clause 7.21) put a window on the person's desktop with each program it started. What it starts has a console
    // without a window instead, which the programs started from there have as well, by whatever means.
    const bool windowless = !no_terminal && GetConsoleCP() == 0;
    // ITS STREAMS ARE STATED THEN (0.24.11). To a program that shares its starter's console the system hands the
    // standard handles on by itself, and to one that has a console of its own, or none, it does not: what such a
    // program wrote to the streams it was to have of its starter was shown nowhere.
    DWORD unused = 0;
    const auto has = [&](DWORD standard) {
        const HANDLE h = GetStdHandle(standard);
        return h != nullptr && h != INVALID_HANDLE_VALUE && GetHandleInformation(h, &unused);
    };
    const bool apart = (windowless || no_terminal) && (has(STD_INPUT_HANDLE) || has(STD_OUTPUT_HANDLE) || has(STD_ERROR_HANDLE));
    // A start that grants places the streams as one that is given them does:
    // what it places is named in the list, and nothing else crosses.
    if (grants || apart || null_at != 0 || (streams && (streams->in.h || streams->out.h || streams->err.h))) {
        auto placed = [&](kal_uintptr flag, kal_uintptr stream, DWORD standard) -> HANDLE {
            if (null_at & flag) return device.h;
            return stream ? reinterpret_cast<void*>(stream) : GetStdHandle(standard);
        };
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdInput  = placed(KAL_SPAWN_NULL_IN,  streams ? streams->in.h  : 0, STD_INPUT_HANDLE);
        startup.hStdOutput = placed(KAL_SPAWN_NULL_OUT, streams ? streams->out.h : 0, STD_OUTPUT_HANDLE);
        startup.hStdError  = placed(KAL_SPAWN_NULL_ERR, streams ? streams->err.h : 0, STD_ERROR_HANDLE);
        inherit = true;
    }

    PROCESS_INFORMATION info{};
    BOOL  started = FALSE;
    DWORD refusal = 0;
    int   failed = kal_ok;
    {
        inheritance window(inherit, startup.hStdInput, startup.hStdOutput, startup.hStdError);

        // THE GRANTS AND THEIR RECORDS, as duplicates made inheritable for this
        // start: the started program receives each at the value it has here,
        // and its name and what it carries in the variables below.
        granting given;
        environment block;
        if (grants || resources != nullptr) {
            failed = given.make(conveyed, conveyed_count, window);
            if (failed == kal_ok) failed = block.build(envp, envp_lens, envc, grants ? &given : nullptr, resources, confined);
        } else if (envc > 0) {
            failed = block.build(envp, envp_lens, envc, nullptr, nullptr, confined);
        }

        // ONLY THE HANDLES `window' NAMED ARE ASKED TO CROSS. Without an
        // explicit list, bInheritHandles=TRUE would still hand the started
        // program every inheritable handle of this process, so it is set only
        // together with the list that narrows what that means; a request with
        // nothing markable inherits nothing rather than everything.
        attribute_list attrs;
        // SUSPENDED WHEN IT IS TO BE PLACED, so that nothing it starts can
        // escape the job before the job holds it.
        DWORD creation = CREATE_UNICODE_ENVIRONMENT | (bound || unit || confined ? 0x4u /* CREATE_SUSPENDED */ : 0u)
                       | (no_terminal ? 0x8u /* DETACHED_PROCESS */ : 0u) | (windowless ? CREATE_NO_WINDOW : 0u);
        BOOL  inherit_handles = FALSE;
        const bool less = confined && held.less_privileged();
        if (attrs.build(window, confined ? held.capabilities() : nullptr, confined ? held.capabilities_size() : 0, less)) {
            startup.cb = sizeof(STARTUPINFOEXW);
            ex.lpAttributeList = attrs.list;
            creation |= EXTENDED_STARTUPINFO_PRESENT;
            inherit_handles = window.count > 0;
        } else if (confined && failed == kal_ok) {
            failed = less ? kal_err_not_supported : kal_err_no_memory;    // never outside its container
        }

        if (failed == kal_ok) {
            started = CreateProcessW(image, argc ? line : nullptr, nullptr, nullptr,
                                     inherit_handles, creation,
                                     block.w, cwd, &startup, &info);
            // Read before the handles are put back, which may set it again.
            if (!started) refusal = GetLastError();
        }
    }
    if (failed != kal_ok) return failed;
    if (!started) return okw::translate_win32(refusal);

    // ECONOMY (0.23): the started program's pages are the first this system
    // takes back when memory is short. Set by the starter, so that a program
    // of this system's own --- one that does not read the preference --- is
    // held to it as well; a program of this implementation also sets it on
    // itself where it was started otherwise (env.cpp).
    if (asked_preference == KAL_RESOURCES_ECONOMY) okw::lower_memory_priority(info.hProcess);

    // ASSIGNED BEFORE THE CALLER IS TOLD ANYTHING. A program that could not be
    // put into the unit is not the program that was asked for --- it would outlive
    // a termination of the unit --- so it is ended rather than handed back.
    if (unit && !AssignProcessToJobObject(unit, info.hProcess)) {
        const DWORD why = GetLastError();
        TerminateProcess(info.hProcess, 127);
        CloseHandle(info.hThread);
        CloseHandle(info.hProcess);
        return okw::translate_win32(why);
    }

    // THE UNIT ITS CONTAINER IS WATCHED BY, within the caller's: what it was given is taken back when that has no
    // program left.
    if (confined) {
        if (const int rc = held.enter(info.hProcess); rc != kal_ok) {
            TerminateProcess(info.hProcess, 127);
            CloseHandle(info.hThread);
            CloseHandle(info.hProcess);
            return rc;
        }
        // It opens no program outside, so what it is sent over a pair's end it was given is put into it (channel.cpp).
        for (const kal_uintptr end : its_streams)
            if (end != 0) okw_channel_held_by(reinterpret_cast<void*>(end), static_cast<okw_u32>(info.dwProcessId));
    }

    // THE BOUND LIFETIME (K5), nested beneath the unit where there is one.
    bound_record* record = nullptr;
    if (bound) {
        void* job = CreateJobObjectW(nullptr, nullptr);
        JOB_LIMITS limits{};
        limits.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE_;
        record = static_cast<bound_record*>(kal_alloc(sizeof(bound_record), alignof(bound_record)));
        if (!job || !record
            || !SetInformationJobObject(job, JobObjectExtendedLimitInformation_, &limits, sizeof limits)
            || !AssignProcessToJobObject(job, info.hProcess)) {
            const DWORD why = GetLastError();
            TerminateProcess(info.hProcess, 127);
            CloseHandle(info.hThread);
            CloseHandle(info.hProcess);
            if (job) CloseHandle(job);
            if (record) kal_free(record, sizeof(bound_record), alignof(bound_record));
            return record ? okw::translate_win32(why) : kal_err_no_memory;
        }
        record->process = info.hProcess;
        record->job = job;
        record->gone = 0;
    }
    // Given before it runs, where the terminal is what it reads, as on a system whose terminal has a foreground.
    if (how->flags & KAL_SPAWN_FOREGROUND) {
        const HANDLE input = (how->flags & KAL_SPAWN_NULL_IN) ? nullptr
                           : streams && streams->in.h ? reinterpret_cast<HANDLE>(streams->in.h) : GetStdHandle(STD_INPUT_HANDLE);
        DWORD mode = 0;
        if (input && GetConsoleMode(input, &mode)) give_foreground(unit);
    }
    if (confined) held.release();
    if (bound || unit || confined) ResumeThread(info.hThread);
    CloseHandle(info.hThread);

    // The caller's word, written only now, and only for a unit this start made.
    if (unit_is_new) { how->job->h = okw::pack(unit) | (keep ? okw::kKeptUnit : 0u); ug.own = false; }

    *out = record ? kal_process{ with_kind(reinterpret_cast<okw_uptr>(record), kind_bound) }
                  : kal_process{ okw::pack(info.hProcess) };
    return kal_ok;
}

int kal_process_self(kal_process* out) {
    if (out == nullptr) return kal_err_invalid;
    *out = kal_process{ with_kind(GetCurrentProcessId(), kind_self) };
    return kal_ok;
}

// A program found by its identifier. The handle keeps the identifier from being
// given to another program while it is held, which is what makes `started_ns'
// and `ended' answers about this program and not a later one.
int kal_process_open_id(kal_u64 id, kal_process* out) {
    if (out == nullptr || id == 0) return kal_err_invalid;
    if (id > 0xffffffffull) return kal_err_not_found;
    void* h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE,
                          static_cast<DWORD>(id));
    if (!h) {
        const DWORD e = GetLastError();
        return e == 87 /* ERROR_INVALID_PARAMETER: no such program */ ? kal_err_not_found
                                                                      : okw::translate_win32(e);
    }
    const okw_uptr w = okw::pack(h);
    if (w == 0 || (w >> 56) != 0) { CloseHandle(h); return kal_err_no_memory; }
    *out = kal_process{ with_kind(w, kind_opened) };
    return kal_ok;
}

int kal_process_info(kal_process p, kal_u32 wanted, kal_program_info* out) {
    if (out == nullptr || out->self_size < 8) return kal_err_invalid;
    void* h = process_of(p);
    if (!h) return kal_err_invalid;
    const kal_u32 self = out->self_size;
    kal_program_info v{};
    v.self_size = self;
    v.id = kind_of(p) == kind_self ? GetCurrentProcessId() : GetProcessId(h);
    v.present = KAL_PINFO_ID | KAL_PINFO_ENDED;
    v.ended = kind_of(p) != kind_self && WaitForSingleObject(h, 0) == 0 /* WAIT_OBJECT_0 */;
    FILETIME created{}, exited{}, kernel{}, user{};
    if ((wanted & (KAL_PINFO_STARTED | KAL_PINFO_CPU)) && GetProcessTimes(h, &created, &exited, &kernel, &user)) {
        auto ticks = [](const FILETIME& f) {
            return (static_cast<unsigned long long>(f.dwHighDateTime) << 32) | f.dwLowDateTime;
        };
        if (wanted & KAL_PINFO_STARTED) { v.started_ns = ticks(created) * 100ull; v.present |= KAL_PINFO_STARTED; }
        if (wanted & KAL_PINFO_CPU) { v.cpu_ns = (ticks(kernel) + ticks(user)) * 100ull; v.present |= KAL_PINFO_CPU; }
    }
    // MEMORY (openkal 0.20): the commit charge now and at most; the process
    // object keeps both after the program ends, while the handle is held.
    // PAGE FAULTS (0.23): this system counts them as one number, which is
    // `faults_minor' with KAL_PINFO_MAJOR absent. Each is written where the
    // caller's structure reaches it.
    constexpr kal_u32 memory_end = 56, faults_end = 72;
    PROCESS_MEMORY_COUNTERS_EX_ m{};
    m.cb = sizeof m;
    const bool counted = (wanted & (KAL_PINFO_MEMORY | KAL_PINFO_FAULTS)) && self >= memory_end
        && K32GetProcessMemoryInfo(kind_of(p) == kind_self ? GetCurrentProcess() : h, &m, sizeof m);
    // An ended program whose counters read zero has no record of them left
    // (wine keeps none), which is not a peak of zero: nothing is reported.
    if (counted && (wanted & KAL_PINFO_MEMORY) && (!v.ended || m.PeakPagefileUsage != 0)) {
        v.memory_bytes = v.ended ? 0 : m.PagefileUsage;
        v.memory_peak_bytes = m.PeakPagefileUsage > m.PagefileUsage ? m.PeakPagefileUsage : m.PagefileUsage;
        v.present |= KAL_PINFO_MEMORY;
    }
    // A count of zero is no count: every program has taken a fault by the time
    // it can ask, and an emulator of this system that keeps none answers zero.
    if (counted && (wanted & KAL_PINFO_FAULTS) && self >= faults_end && m.PageFaultCount != 0) {
        v.faults_minor = m.PageFaultCount;
        v.present |= KAL_PINFO_FAULTS;
    }
    const kal_u32 n = self < sizeof v ? self : static_cast<kal_u32>(sizeof v);
    auto* d = reinterpret_cast<unsigned char*>(out);
    const auto* s = reinterpret_cast<const unsigned char*>(&v);
    for (kal_u32 i = 0; i < n; ++i) d[i] = s[i];
    return kal_ok;
}

// A WORD THIS ENVIRONMENT SETS WHEN SOMEBODY HAS ASKED THIS PROGRAM TO END.
//
// AND THIS IS WHY THE INTERFACE IS A WORD RATHER THAN A HANDLER. The
// notification here arrives ON A CONTEXT OF ITS OWN --- the environment starts one
// to run the routine --- which is nothing like a disposition interrupting whatever
// was running. An interface shaped like the other system's signals would have
// had to pretend one was the other; a word both can set needs no pretending.
//
// The routine stores and wakes, which is all `kal_task_wait' needs on the other
// side. Returning false lets the default handling proceed, so a program that
// never reads the word behaves as it always did.
//
// WHAT ANOTHER PROGRAM ASKS ARRIVES THROUGH A NAMED SEMAPHORE (0.24.6, clause
// 7.31). A console event reaches the programs of one console and names no
// program; a program without a window can otherwise only be ended. A program
// that takes requests over makes the semaphore, named by itself, and each count
// of it is one request; `kal_process_terminate' looks for it, and ends a program
// that has none.
namespace {
// In the session's own namespace: the program's number and the moment it
// started, so that a number given to another program later names nothing of it.
bool requests_of(HANDLE program, DWORD number, wchar_t (&name)[64]) {
    FILETIME started{}, ended{}, kernel{}, user{};
    if (!GetProcessTimes(program, &started, &ended, &kernel, &user)) return false;
    static constexpr wchar_t prefix[] = L"Local\\openkal-stop-";
    okw_uptr at = 0;
    for (; prefix[at]; ++at) name[at] = prefix[at];
    const DWORD parts[] = { number, started.dwHighDateTime, started.dwLowDateTime };
    for (const DWORD part : parts)
        for (int shift = 28; shift >= 0; shift -= 4) name[at++] = L"0123456789abcdef"[(part >> shift) & 15];
    name[at] = 0;
    return true;
}

// The semaphore of `program', among this session's names or, for a program in a container, among its container's
// (`Local\AppContainerNamedObjects\S-1-15-2-...\').
HANDLE open_requests(HANDLE program, const wchar_t (&name)[64]) {
    if (HANDLE found = OpenSemaphoreW(SEMAPHORE_MODIFY_STATE_, FALSE, name)) return found;
    wchar_t sid[192];
    if (!okw::confine::container_of(program, sid)) return nullptr;
    wchar_t within[320];
    okw_uptr at = 0;
    for (const wchar_t* p = L"Local\\AppContainerNamedObjects\\"; *p; ++p) within[at++] = *p;
    for (const wchar_t* p = sid; *p; ++p) within[at++] = *p;
    within[at++] = L'\\';
    for (const wchar_t* p = name + 6 /* Local\ */; *p; ++p) within[at++] = *p;
    within[at] = 0;
    return OpenSemaphoreW(SEMAPHORE_MODIFY_STATE_, FALSE, within);
}

void OKW_API stop_asked(LPVOID, unsigned char) { request_arrived(); }

// The semaphore and the wait upon it last as long as the program. Without the
// wait there is no semaphore either: a request nobody hears is not taken.
void hear_requests() {
    wchar_t name[64];
    if (!requests_of(GetCurrentProcess(), GetCurrentProcessId(), name)) return;
    HANDLE requests = CreateSemaphoreW(nullptr, 0, 0x7fffffff, name), wait = nullptr;
    if (requests && !RegisterWaitForSingleObject(&wait, requests, stop_asked, nullptr, INFINITE, WT_EXECUTEINWAITTHREAD_))
        CloseHandle(requests);
}
}  // namespace

// Armed on the first enquiry, so that adding this operation changes nothing
// for a program that does not use it. Never in another's process (0.24.8): how
// a request to end is treated is that program's.
const kal_u32* kal_process_stop_requested(void) {
    if (okw::lent()) return nullptr;
    if (okw::atomic::increment(&g_taken_over) == 1) {
        hear_the_console();
        hear_requests();
    }
    return &g_stop_word;
}

// ENDS AS THE REQUEST WOULD HAVE ENDED THE PROGRAM (0.17): with the status this
// system records for a program a console interrupt ended, which a waiting
// starter reads as `terminated' and a shell as the interrupt.
int kal_process_end_as_requested(void) {
    if (g_stop_word == 0) return kal_err_invalid;
    ExitProcess(STATUS_CONTROL_C_EXIT_);
    return kal_err_invalid;
}

// This program itself joins or forms a unit. NATURAL HERE TOO, and by the
// route this environment already offers: a job object is created before it has
// members, so the caller simply becomes its first one.
// THE TERMINAL'S FOREGROUND (openkal 0.26.3, clause 7.20). A console has no
// foreground group: every program attached to it reads and writes it, so what
// the operation promises --- the unit may use the terminal --- holds without an
// act. What a unit is given is what is typed to interrupt (`console_says'), and
// it has that for as long as it has a program: taking it back changes nothing.
// It still answers only for a terminal.
int kal_process_job_foreground(kal_stream terminal, const kal_job* unit) {
    if (okw::lent()) return kal_err_not_supported;
    DWORD mode = 0;
    if (!GetConsoleMode(reinterpret_cast<void*>(terminal.h), &mode)) return kal_err_invalid;
    if (unit != nullptr) {
        const HANDLE job = unit_of(*unit);
        if (!job) return kal_err_invalid;
        give_foreground(job);
    }
    return kal_ok;
}

int kal_process_job_enter(kal_job* j) {
    if (j == nullptr) return kal_err_invalid;
    HANDLE unit = nullptr;
    bool made = false;
    if (j->h != 0) {
        unit = unit_of(*j);
        if (!unit) return kal_err_invalid;
    } else {
        char named[96];
        if (const int rc = make_unit(unit, named); rc != kal_ok) return rc;
        made = true;
    }
    if (!AssignProcessToJobObject(unit, GetCurrentProcess())) {
        const DWORD why = GetLastError();
        if (made) CloseHandle(unit);
        return okw::translate_win32(why);
    }
    if (made) j->h = okw::pack(unit);
    return kal_ok;
}

// Every program in the unit. A job ends its members as one, which is the whole
// reason this environment's job object is the right thing to build a unit from.
int kal_process_job_terminate(kal_job j) {
    HANDLE h = unit_of(j);
    if (!h) return kal_err_invalid;
    // The number a terminating call supplies here (`kal_process_terminate'
    // uses it too), so that `kal_process_wait' reports the members as ended
    // rather than as having returned 15 (0.16).
    if (!TerminateJobObject(h, 0xFFFFFFFFu)) return okw::translate_win32(GetLastError());
    return kal_ok;
}

// RELEASES AND DOES NOT END. The limit that would have ended the members on
// the last close is deliberately not set --- see the note above kal_process_spawn.
void okw_job_close(kal_job j) {
    HANDLE h = unit_of(j);
    if (!h) return;
    AcquireSRWLockExclusive(&g_limited_lock);
    for (auto& r : limited_rows{}) if (r.job == h) r = limited{};
    ReleaseSRWLockExclusive(&g_limited_lock);
    okw::retire(okw::unit_word(j.h)); CloseHandle(h);
}

// THE PROGRAMS OF A UNIT (0.24.6, openkal 0.27.4, clause 7.26), those of the units its members made
// for themselves among them: a job made by a member is within it.
int kal_process_job_members(kal_job j, kal_u64* ids, kal_uintptr capacity, kal_uintptr* count) {
    HANDLE h = unit_of(j);
    if (!h || count == nullptr || (capacity != 0 && ids == nullptr)) return kal_err_invalid;
    member_list list;
    if (const int rc = list.read(h); rc != kal_ok) return rc;
    for (kal_uintptr i = 0; i < list.count() && i < capacity; ++i) ids[i] = list.id(i);
    *count = list.count();
    return kal_ok;
}

// A UNIT IS PAUSED BY THE SYSTEM (0.24.6): a job is frozen as a whole, what is started into it
// afterwards included, and thawed as a whole. It is the operation by which this system suspends its
// own applications, so it is one act and leaves nothing to count: a job is frozen or it is
// not, whoever asked. The system stops each thread as it leaves the kernel; that all have is
// read from their states.
int kal_process_job_pause(kal_job j) {
    if (!freezes()) return kal_err_not_supported;
    HANDLE h = unit_of(j);
    BOOL own = FALSE;
    if (!h || !IsProcessInJob(GetCurrentProcess(), h, &own) || own) return kal_err_invalid;
    if (!set_frozen(h, true)) return okw::translate_win32(GetLastError());
    for (int round = 0; round < 5000; ++round) {
        if (none_runs(h)) return kal_ok;
        if (round < 20) SwitchToThread(); else Sleep(2);
    }
    // One is held in the kernel, on a device that does not answer: it stops the moment
    // it is let go, and the caller may ask again.
    return kal_err_again;
}
int kal_process_job_resume(kal_job j) {
    if (!freezes()) return kal_err_not_supported;
    HANDLE h = unit_of(j);
    if (!h) return kal_err_invalid;
    return set_frozen(h, false) ? kal_ok : okw::translate_win32(GetLastError());
}

// THE NAME OF A PROGRAM'S FILE, without the directory it is in.
kal_intptr kal_process_name(kal_process p, char* out, kal_uintptr cap) {
    void* h = process_of(p);
    if (!h) return -kal_err_invalid;
    if (kind_of(p) != kind_self && WaitForSingleObject(h, 0) == 0 /* WAIT_OBJECT_0 */) return -kal_err_not_found;
    wchar_t file[1024];
    DWORD n = sizeof file / sizeof file[0];
    if (!QueryFullProcessImageNameW(h, 0, file, &n)) return -okw::translate_win32(GetLastError());
    DWORD last = n;
    while (last > 0 && file[last - 1] != L'\\') --last;
    char name[1024];
    const okw_uptr length = okw::narrow(file + last, n - last, name, sizeof name, false);
    for (okw_uptr i = 0; out != nullptr && i < length && i < cap; ++i) out[i] = name[i];
    return static_cast<kal_intptr>(length);
}

// WHAT A UNIT USES (openkal 0.20): the job's own counts.
int kal_process_job_usage(kal_job j, kal_job_usage* out) {
    if (!keeps_job_memory()) return kal_err_not_supported;
    if (out == nullptr || out->self_size < 8) return kal_err_invalid;
    HANDLE h = unit_of(j);
    if (!h) return kal_err_invalid;
    JOB_ACCOUNTING_ a{};
    JOB_VIOLATION_ v{};
    if (!QueryInformationJobObject(h, JobObjectBasicAccountingInformation_, &a, sizeof a, nullptr))
        return okw::translate_win32(GetLastError());
    if (a.ActiveProcesses == 0) return kal_err_invalid;
    kal_job_usage u{};
    u.self_size = out->self_size;
    u.members = a.ActiveProcesses;
    if (QueryInformationJobObject(h, JobObjectLimitViolationInformation_, &v, sizeof v, nullptr))
        u.memory_bytes = v.JobMemory;
    // 0.27.2: the job's accounting, the ended programs included.
    u.cpu_ns = static_cast<kal_u64>(a.TotalUserTime + a.TotalKernelTime) * 100u;
    const kal_u32 n = out->self_size < sizeof u ? out->self_size : static_cast<kal_u32>(sizeof u);
    auto* d = reinterpret_cast<unsigned char*>(out);
    const auto* s = reinterpret_cast<const unsigned char*>(&u);
    for (kal_u32 i = 0; i < n; ++i) d[i] = s[i];
    return kal_ok;
}

// A LIMIT ON A UNIT (openkal 0.20), held by the job and its end made whole by
// the context that waits on the job's reports.
int kal_process_job_limit(kal_job j, kal_uintptr kind, kal_u64 value) {
    if (kind != KAL_JOB_LIMIT_MEMORY && kind != KAL_JOB_LIMIT_PROCESSOR) return kal_err_invalid;
    if (!keeps_job_memory()) return kal_err_not_supported;
    HANDLE h = unit_of(j);
    if (!h) return kal_err_invalid;
    JOB_LIMITS limits{};
    if (!QueryInformationJobObject(h, JobObjectExtendedLimitInformation_, &limits, sizeof limits, nullptr))
        return okw::translate_win32(GetLastError());
    // A JOB'S TIME LIMIT IS COUNTED FROM WHEN IT IS SET, so setting the other
    // limits again would start it over: a time limit already placed is kept
    // with PRESERVE_JOB_TIME, which the two flags cannot be given together.
    const bool timed = (limits.LimitFlags & JOB_OBJECT_LIMIT_JOB_TIME_) != 0;
    limits.LimitFlags &= ~JOB_OBJECT_LIMIT_JOB_TIME_;
    if (timed) limits.LimitFlags |= JOB_OBJECT_LIMIT_PRESERVE_JOB_TIME_;
    if (kind == KAL_JOB_LIMIT_MEMORY) {
        if (value == 0) limits.LimitFlags &= ~JOB_OBJECT_LIMIT_JOB_MEMORY_;
        else { limits.LimitFlags |= JOB_OBJECT_LIMIT_JOB_MEMORY_; limits.JobMemoryLimit = value; }
    } else {
        limits.LimitFlags &= ~JOB_OBJECT_LIMIT_PRESERVE_JOB_TIME_;
        if (value != 0) {
            // The user time left: the job's whole time so far is taken from the
            // value, so its report comes when the whole time is past it.
            kal_u64 used = 0;
            if (!job_time(h, used)) return okw::translate_win32(GetLastError());
            const kal_u64 left = value > used ? (value - used) / 100u : 1u;
            limits.LimitFlags |= JOB_OBJECT_LIMIT_JOB_TIME_;
            limits.PerJobUserTimeLimit = static_cast<long long>(left == 0 ? 1u : left);
            JOB_END_OF_TIME_ post{ JOB_OBJECT_POST_AT_END_OF_JOB_ };
            if (!SetInformationJobObject(h, JobObjectEndOfJobTimeInformation_, &post, sizeof post))
                return okw::translate_win32(GetLastError());
        }
    }

    AcquireSRWLockExclusive(&g_limited_lock);
    limited* row = nullptr;
    for (auto& r : limited_rows{}) if (r.job == h) row = &r;
    const bool fresh = row == nullptr;
    if (!row) for (auto& r : limited_rows{}) if (!r.job) { row = &r; break; }
    if (!row && value != 0 && g_limited_top < kLimited) row = &g_limited[g_limited_top++];
    if (!row && value != 0) { ReleaseSRWLockExclusive(&g_limited_lock); return kal_err_no_memory; }
    if (fresh && value != 0) {
        if (!g_port) g_port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 1);
        JOB_PORT_ port{ h, g_port };
        const bool told = g_port && SetInformationJobObject(h, JobObjectAssociateCompletionPortInformation_, &port, sizeof port);
        // The job that has a port already answers that the parameter is not valid.
        if (const DWORD why = told ? 0 : GetLastError(); !told && (!g_port || why != ERROR_INVALID_PARAMETER)) {
            ReleaseSRWLockExclusive(&g_limited_lock);
            return okw::translate_win32(why);
        }
        *row = limited{ h, 0, 0, !told, 0 };
    }
    // What the unit used before this limit was placed is not asked for now.
    if (row && kind == KAL_JOB_LIMIT_MEMORY) row->peak = limits.PeakJobMemoryUsed;
    if (row && kind == KAL_JOB_LIMIT_PROCESSOR) row->processor = value;
    ReleaseSRWLockExclusive(&g_limited_lock);
    if (!SetInformationJobObject(h, JobObjectExtendedLimitInformation_, &limits, sizeof limits))
        return okw::translate_win32(GetLastError());
    if (value != 0) {
        AcquireSRWLockExclusive(&g_limited_lock);
        const bool start = g_watching == 0;
        g_watching = 1;
        ReleaseSRWLockExclusive(&g_limited_lock);
        if (start) {
            HANDLE t = CreateThread(nullptr, 64 * 1024, &watch, nullptr, 0, nullptr);
            if (!t) {
                AcquireSRWLockExclusive(&g_limited_lock);
                g_watching = 0;
                ReleaseSRWLockExclusive(&g_limited_lock);
                return okw::translate_win32(GetLastError());
            }
            CloseHandle(t);
        } else {
            // The context may be waiting with no time to look: it looks again.
            PostQueuedCompletionStatus(g_port, 0, 0, nullptr);
        }
    }
    return kal_ok;
}

// A channel: a pair of streams of which one end is meant to cross a spawn.
//
// NEITHER END IS INHERITABLE, AND UNTIL 0.7.2 THE FAR ONE WAS FROM THE MOMENT
// IT WAS CREATED.
//
// This environment decides inheritance per handle, and a start with inheritance
// enabled gives the program every inheritable handle of this process. A far end
// created inheritable therefore reached every program started while it existed:
// the program at the other end of the channel, when the channel carried that
// program's input --- it then held the writing end of its own input and never
// observed the end of it, so a parent that wrote and closed waited for ever for a
// child still reading --- and any program another context started meanwhile,
// which kept the pipe open after the program it belonged to had ended.
//
// The two descriptor implementations create both ends close-on-exec for exactly
// that reason and let the spawn place the far one deliberately, and this one now
// does the same: `kal_process_spawn' marks the handles it places for the length of
// the start (see `inheritance' above).
int kal_process_pipe(kal_stream* mine, kal_stream* theirs) {
    if (mine == nullptr || theirs == nullptr) return kal_err_invalid;

    // BOTH ENDS ARE OVERLAPPED (0.24.1, openkal.event): a named pipe of one instance, its server
    // end reading and its client end writing, so that either end's transfer may be completed by a
    // queue's port. `CreatePipe' opens both ends synchronously, and a synchronous handle's
    // transfer is completed by nothing but the call that waits for it. A transfer this program
    // makes upon either end carries an OVERLAPPED of its own (src/stream.cpp); a started program
    // given an end transfers upon it as upon any handle, the system waiting for each transfer of
    // its own.
    static long counter = 0;
    const unsigned long n = static_cast<unsigned long>(okw::atomic::increment(&counter));
    wchar_t name[64];
    // In a container a pipe has a name only among its container's.
    const wchar_t* const prefix = okw::confine::inside_a_container() ? L"\\\\.\\pipe\\LOCAL\\openkal-pipe-"
                                                                       : L"\\\\.\\pipe\\openkal-pipe-";
    int at = 0;
    for (const wchar_t* c = prefix; *c; ++c) name[at++] = *c;
    auto put = [&](unsigned long v) {
        wchar_t digits[16];
        int k = 0;
        do { digits[k++] = static_cast<wchar_t>(L'0' + v % 10); v /= 10; } while (v);
        while (k) name[at++] = digits[--k];
    };
    put(GetCurrentProcessId());
    name[at++] = L'-';
    put(n);
    name[at] = 0;

    HANDLE reading = CreateNamedPipeW(name, PIPE_ACCESS_INBOUND_ | FILE_FLAG_OVERLAPPED_ | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                      PIPE_REJECT_REMOTE_CLIENTS, 1, 65536, 65536, 0, nullptr);
    if (reading == INVALID_HANDLE_VALUE) return okw::translate_win32(GetLastError());
    HANDLE writing = CreateFileW(name, GENERIC_WRITE | FILE_READ_ATTRIBUTES, 0, nullptr, OPEN_EXISTING,
                                 FILE_FLAG_OVERLAPPED_, nullptr);
    if (writing == INVALID_HANDLE_VALUE) {
        const DWORD e = GetLastError();
        CloseHandle(reading);
        return okw::translate_win32(e);
    }

    // Bare handles rather than packed ones, because openkal.stream's transfer
    // operations take what this environment takes. okw_fs_stream reports a
    // file's stream the same way and for the same reason.
    *mine   = kal_stream{ reinterpret_cast<kal_uintptr>(reading) };
    *theirs = kal_stream{ reinterpret_cast<kal_uintptr>(writing) };
    return kal_ok;
}

void okw_pipe_close(kal_stream s) {
    void* h = reinterpret_cast<void*>(s.h);
    if (h == nullptr || h == INVALID_HANDLE_VALUE) return;
    // The standard streams are borrowed. Closing one through this operation
    // would take a stream away from the whole program.
    if (h == GetStdHandle(STD_INPUT_HANDLE)  ||
        h == GetStdHandle(STD_OUTPUT_HANDLE) ||
        h == GetStdHandle(STD_ERROR_HANDLE)) return;
    CloseHandle(h);
}


// THE NUMBERS THIS SYSTEM GIVES A PROGRAM IT ENDED (0.23): the status of a
// fault no handler took --- an access, an instruction, an exhausted stack, a
// failure the program asked to be ended for --- which is an error of the
// system's own facility (0xC000xxxx), or the two warnings a fault can end a
// program with; the number this implementation gives one it terminates; and
// the console's interrupt. Until 0.19.0 only the fail-fast status was among
// the first, and a program that faulted was reported to have returned a
// number.
namespace {
bool ended_by_the_system(DWORD code) {
    return (code & 0xFFFF0000u) == 0xC0000000u || code == 0x80000002u /* misalignment */
        || code == 0x80000003u /* a breakpoint */ || code == 0xFFFFFFFFu || code == STATUS_CONTROL_C_EXIT_;
}

// As many as a start duplicates into the program it starts, and that one takes over (fs.cpp).
int kal_process_limits(kal_uintptr* grants) {
    if (grants == nullptr) return kal_err_invalid;
    *grants = kMaxGrants;
    return kal_ok;
}
}  // namespace

int kal_process_wait(kal_process p, int* status, int* terminated) {
    if (kind_of(p) == kind_self) return kal_err_invalid;
    if (kind_of(p) == kind_opened) return kal_err_not_supported;
    void* h = process_of(p);
    if (!h) return kal_err_invalid;
    if (WaitForSingleObject(h, INFINITE) != WAIT_OBJECT_0)
        return okw::translate_win32(GetLastError());
    DWORD code = 0;
    if (!GetExitCodeProcess(h, &code)) return okw::translate_win32(GetLastError());
    okw::confine::ended(h);
    // This environment reports one number and does not say whether the program
    // chose it. A program terminated by the environment is given the number the
    // terminating call supplied, and this implementation supplies one that is
    // not an ordinary status --- so the two remain distinguishable, which is
    // what the interface requires and all that it requires.
    // A program ended by a console interrupt, or ending as one asked it to
    // (kal_process_end_as_requested), is reported as ended by its environment.
    // A program of a limited job that ended for the job's limit --- ended with
    // the job, or by a refused allocation first --- is reported as limited.
    if (code == kLimitCode || ended_by_limit(h)) {
        if (status)     *status = static_cast<int>(code & 0x7fffffff);
        if (terminated) *terminated = KAL_TERMINATED_LIMIT;
    } else if (ended_by_the_system(code)) {
        if (status)     *status = static_cast<int>(code & 0x7fffffff);
        if (terminated) *terminated = 1;
    } else {
        if (status)     *status = static_cast<int>(code);
        if (terminated) *terminated = 0;
    }
    return kal_ok;
}

int kal_process_terminate(kal_process p) {
    if (kind_of(p) == kind_self) return kal_err_invalid;
    if (kind_of(p) == kind_opened) return kal_err_not_supported;
    void* h = process_of(p);
    if (!h) return kal_err_invalid;
    // A program that takes requests over is asked and ends as it will; any other is ended.
    wchar_t name[64];
    if (requests_of(h, GetProcessId(h), name))
        if (HANDLE requests = open_requests(h, name)) {
            const BOOL asked = ReleaseSemaphore(requests, 1, nullptr);
            CloseHandle(requests);
            if (asked) return kal_ok;
        }
    return TerminateProcess(h, 0xFFFFFFFFu) ? kal_ok : okw::translate_win32(GetLastError());
}

// Releasing the handle does not affect the program: this environment keeps the
// program alive independently of who holds a handle to it.
void okw_process_close(kal_process p) {
    switch (kind_of(p)) {
        case kind_self: return;
        case kind_bound: {
            bound_record* r = bound_of(p);
            if (!r || r->gone) return;
            r->gone = 1;
            // The job is released only once the program has ended: releasing it
            // earlier would end the program, and releasing a handle does not.
            if (WaitForSingleObject(r->process, 0) == 0) CloseHandle(r->job);
            CloseHandle(r->process);
            return;
        }
        case kind_opened: {
            const okw_uptr w = with_kind(p.h, 0);
            void* h = okw::unpack(w);
            if (h) { okw::retire(w); CloseHandle(h); }
            return;
        }
        default: {
            void* h = okw::unpack(p.h);
            if (h) { okw::retire(p.h); CloseHandle(h); }
        }
    }
}

// SOME POSITIONS ARE DELIBERATELY ABSENT, BECAUSE THE CALL REFUSES THEM. A word
// claiming a facility the operation then declines is the disagreement clause
// 6.2 exists to prevent, so the two are written together and read together:
//
//   GRANT_NAMES     a name means the same to every program here
//
// CONFINE, CONFINE_PROGRAMS, OWN_NETWORK and NO_NETWORK are a container's (confine.cpp), and claimed where this program
// can make one: not from within one. Either network flag is honoured with KAL_SPAWN_CONFINE alone (clause 7.28).
//
// BOUND_LIFETIME and STOP_REQUESTED were absent until 0.13 (K5, K3); GRANT_DIR
// until 0.19.0 (openkal 0.23), which conveys a grant as an inherited handle.
kal_uintptr okw_process_props(void) { return (observable_units() ? KAL_PROCESS_PROP_JOB_OBSERVE : 0u) |
    KAL_PROCESS_PROP_TERMINATE | KAL_PROCESS_PROP_STREAM_PASSING
  | KAL_PROCESS_PROP_EXIT_STATUS
  | KAL_PROCESS_PROP_PIPE
  | KAL_PROCESS_PROP_JOB
  | (keeps_job_memory() ? KAL_PROCESS_PROP_JOB_USAGE | KAL_PROCESS_PROP_JOB_LIMIT_HARD : 0u)   // 0.16
  | (keeps_job_memory() ? KAL_PROCESS_PROP_JOB_CPU : 0u)   // 0.24.3 (openkal 0.27.2)
  | KAL_PROCESS_PROP_BOUND_LIFETIME    // K5: a job that ends with this program
  // 0.24.8 (openkal 0.27.5): another's process, whose treatment of the console is kept
  | (okw::lent() ? KAL_PROCESS_PROP_LENT
                 : KAL_PROCESS_PROP_STOP_REQUESTED    // K3: the routine handles, and the word is read
                 | KAL_PROCESS_PROP_FOREGROUND)       // 0.26.3: a console has no foreground to give
  | KAL_PROCESS_PROP_TERMINATE_ASKS    // 0.24.6 (openkal 0.27.4): through the semaphore a listening program makes
  | KAL_PROCESS_PROP_OPEN_ID
  | KAL_PROCESS_PROP_ONE_STRING     // 0.17.1: a program here receives one string
  | KAL_PROCESS_PROP_NULL_STREAMS    // 0.22: `NUL' at a position
  | KAL_PROCESS_PROP_NO_TERMINAL     // 0.26.3: detached from the console
  | KAL_PROCESS_PROP_UNIT_HELD       // 0.26.3: a job is never left (no breakaway is allowed)
  | (okw::confine::available() ? KAL_PROCESS_PROP_CONFINE | KAL_PROCESS_PROP_CONFINE_PROGRAMS
                                     | KAL_PROCESS_PROP_OWN_NETWORK | KAL_PROCESS_PROP_NO_NETWORK : 0u)   // 0.24.14
  | KAL_PROCESS_PROP_KEEP_UNIT | KAL_PROCESS_PROP_JOB_MEMBERS   // 0.24.6 (openkal 0.27.4)
  | (freezes() ? KAL_PROCESS_PROP_JOB_PAUSE : 0u)
  | KAL_PROCESS_PROP_GRANT_DIR; }    // 0.23: a grant is an inherited handle

}

// Observable units (openkal 0.24): original native job handles, not a registry.
#include "unit_reference.h"
namespace {
using compare_objects_fn = BOOL (OKW_API*)(HANDLE,HANDLE);
compare_objects_fn unit_compare() {
    return reinterpret_cast<compare_objects_fn>(okw::system_function(L"kernelbase.dll","CompareObjectHandles"));
}
// WHAT A REFERENCE NAMES, AND WHAT AN OBSERVATION CAN ESTABLISH (openkal 0.26,
// clause 7.18). A unit is a named job in the session's own namespace
// (`Local\'), so a reference (`W2') names the count of boots and the session
// beside the job's name:
//   another boot           every program of it has ended                 EMPTY
//   another session        its names cannot be opened from here: `open'
//                          refuses, to this caller always
//   this session, no such name
//                          the system drops a job's name with its last
//                          handle, whether or not a member remains, so the
//                          unit can never be opened again: `open' refuses
//   this session, the job  its count of active processes
// A `W1' reference names neither, and is answered by its name alone.
//
// The count of boots is the word the system's loader advances at each boot
// (KUSER_SHARED_DATA.BootId, at one address in every process). A resume from
// hibernation restores the word with the rest of memory, so it changes only
// where every program has ended. Zero where the word is not kept: the
// reference then names no boot, and none is compared.
kal_u64 unit_boot() { return *reinterpret_cast<const volatile unsigned*>(static_cast<okw_uptr>(0x7ffe02c4u)); }
bool unit_session(kal_u64& session) {
    DWORD value = 0;
    if (!ProcessIdToSessionId(GetCurrentProcessId(),&value)) return false;
    session = value; return true;
}
// Claimed where a reference can be made: the session read, the handles compared.
bool observable_units() { kal_u64 session = 0; return unit_compare() != nullptr && unit_session(session); }
struct unit_identity {
    kal_u64 owner = 0, birth = 0, boot = 0, session = 0; char name[96]{};
    bool exact = false;   // a W2 reference, which names its boot and its session
};
bool unit_earlier_boot(const unit_identity& u) {
    const kal_u64 boot = unit_boot();
    return u.exact && u.boot != 0 && boot != 0 && u.boot != boot;
}
bool unit_birth(kal_u64& birth) {
    FILETIME created{}, ended{}, kernel{}, user{};
    if (!GetProcessTimes(GetCurrentProcess(),&created,&ended,&kernel,&user)) return false;
    birth = (static_cast<kal_u64>(created.dwHighDateTime) << 32) | created.dwLowDateTime;
    return birth != 0;
}
bool unit_parse(const char* p, kal_uintptr n, unit_identity& u) {
    if (!p || n == 0 || n > 256) return false;
    unit_reference::reader r{p,n}; char kind[8]{};
    if (!r.token(kind,sizeof kind)) return false;
    u.exact = unit_reference::same(kind,"W2");
    if (!u.exact && !unit_reference::same(kind,"W1")) return false;
    if (!r.number(u.owner) || !u.owner || !r.number(u.birth) || !u.birth
        || !r.token(u.name,sizeof u.name)) return false;
    if (u.exact && !(r.number(u.boot) && r.number(u.session))) return false;
    if (r.at != n) return false;
    static const char prefix[] = "Local\\openkal-unit-";
    for (kal_uintptr i = 0; i < sizeof prefix - 1; ++i) if (u.name[i] != prefix[i]) return false;
    kal_uintptr at = sizeof prefix - 1;
    for (kal_uintptr i = 0; i < 32; ++i) {
        const char c = u.name[at + i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return u.name[at + 32] == 0;
}
void unit_write(unit_reference::writer& w, const unit_identity& u) {
    w.text("W2;"); w.number(u.owner); w.next(); w.number(u.birth); w.next(); w.text(u.name);
    w.next(); w.number(u.boot); w.next(); w.number(u.session);
}
// The name of a job as `make_unit' gave it, from the object itself: the last part of the
// path the object manager keeps (NtQueryObject, ObjectNameInformation).
using query_object_fn = long (OKW_API*)(HANDLE, int, void*, unsigned long, unsigned long*);
bool unit_named(HANDLE job, char (&name)[96]) {
    const auto query = reinterpret_cast<query_object_fn>(okw::system_function(L"ntdll.dll", "NtQueryObject"));
    struct { okw::unicode_string name; wchar_t text[256]; } answer{};
    unsigned long used = 0;
    if (!query || !okw::ok(query(job, 1, &answer, sizeof answer, &used)) || answer.name.buffer == nullptr) return false;
    constexpr okw_uptr skipped = sizeof "Local\\" - 1, prefix = sizeof kUnitPrefix - 1;
    const okw_uptr length = answer.name.length / 2u, wanted = prefix - skipped + kUnitDigits;
    if (length < wanted) return false;
    const wchar_t* last = answer.name.buffer + (length - wanted);
    for (okw_uptr i = 0; i < prefix; ++i) name[i] = kUnitPrefix[i];
    for (okw_uptr i = 0; i < wanted; ++i) {
        if (last[i] > 0x7e || (skipped + i < prefix && last[i] != static_cast<unsigned char>(kUnitPrefix[skipped + i]))) return false;
        name[skipped + i] = static_cast<char>(last[i]);
    }
    name[prefix + kUnitDigits] = 0;
    return true;
}
HANDLE unit_open(const unit_identity& u) {
    wchar_t name[96]{};
    for (kal_uintptr i = 0; u.name[i]; ++i) name[i] = static_cast<unsigned char>(u.name[i]);
    return OpenJobObjectW(4 /* JOB_OBJECT_QUERY */,FALSE,name);
}
bool unit_matches(HANDLE original, const unit_identity& u) {
    const auto compare = unit_compare(); if (!compare) return false;
    HANDLE named = unit_open(u); if (!named) return false;
    const bool same = compare(original,named) != FALSE; CloseHandle(named); return same;
}
}
extern "C" {
int kal_process_job_create(kal_job* out, char* reference, kal_uintptr capacity, kal_uintptr* used) {
    if (!out || !reference || !used) return kal_err_invalid;
    if (capacity < 256) return kal_err_no_space;
    if (!observable_units()) return kal_err_not_supported;
    unit_identity u; u.owner = GetCurrentProcessId();
    if (!unit_birth(u.birth) || !unit_session(u.session)) return kal_err_not_supported;
    u.boot = unit_boot();
    HANDLE job = nullptr;
    if (const int rc = make_unit(job, u.name); rc != kal_ok) return rc;
    unit_reference::writer w; unit_write(w,u);
    if (!w.valid) { CloseHandle(job); return kal_err_no_space; }
    if (!AssignProcessToJobObject(job,GetCurrentProcess())) { const auto error = GetLastError(); CloseHandle(job); return okw::translate_win32(error); }
    const auto packed = okw::pack(job);
    if (!packed) { CloseHandle(job); return kal_err_no_memory; }
    out->h = packed; return unit_reference::copy(w,reference,capacity,used);
}
// THE REFERENCE OF A UNIT HELD FROM OUTSIDE (0.24.6, openkal 0.27.4). It names the holder as its
// maker: only a member that made its own unit retires one (`kal_process_job_retire').
int kal_process_job_reference(kal_job job, char* reference, kal_uintptr capacity, kal_uintptr* used) {
    HANDLE held = unit_of(job);
    if (!reference || !used || !held) return kal_err_invalid;
    unit_identity u; u.owner = GetCurrentProcessId();
    if (!observable_units() || !unit_birth(u.birth) || !unit_session(u.session) || !unit_named(held,u.name)) return kal_err_not_supported;
    u.boot = unit_boot();
    unit_reference::writer w; unit_write(w,u);
    if (!w.valid) return kal_err_not_supported;
    return unit_reference::copy(w,reference,capacity,used);
}
int kal_process_job_open(const char* reference, kal_uintptr length, kal_job* out) {
    if (!out) return kal_err_invalid;
    unit_identity u; if (!unit_parse(reference,length,u)) return kal_err_invalid;
    if (!unit_compare()) return kal_err_not_supported;
    HANDLE job = nullptr;
    if (unit_earlier_boot(u)) {
        // Nothing of that boot is left to open. The handle stands for the
        // reference and is a job of no members; `observe' answers from the
        // reference before it reads a handle.
        job = CreateJobObjectW(nullptr,nullptr);
        if (!job) return okw::translate_win32(GetLastError());
    } else {
        kal_u64 session = 0;
        if (u.exact && (!unit_session(session) || session != u.session)) return kal_err_not_supported;
        job = unit_open(u);
        if (!job) {
            const DWORD why = GetLastError();
            return why == 2 /* ERROR_FILE_NOT_FOUND */ ? kal_err_not_supported : okw::translate_win32(why);
        }
    }
    const auto packed = okw::pack(job);
    if (!packed) { CloseHandle(job); return kal_err_no_memory; }
    out->h = packed; return kal_ok;
}
int kal_process_job_observe(kal_job job, const char* reference, kal_uintptr length, kal_u32* state) {
    if (!state) return kal_err_invalid; *state = KAL_JOB_UNKNOWN;
    unit_identity u; if (!unit_parse(reference,length,u)) return kal_err_invalid;
    HANDLE original = unit_of(job); if (!original) return kal_err_invalid;
    if (unit_earlier_boot(u)) { *state = KAL_JOB_EMPTY; return kal_ok; }
    if (!unit_matches(original,u)) return kal_ok;
    JOB_ACCOUNTING_ usage{};
    if (!QueryInformationJobObject(original,JobObjectBasicAccountingInformation_,&usage,sizeof usage,nullptr)) return kal_ok;
    *state = usage.ActiveProcesses == 0 ? KAL_JOB_EMPTY : KAL_JOB_OCCUPIED;
    return kal_ok;
}
int kal_process_job_retire(kal_job job, const char* reference, kal_uintptr length,
                           const kal_program_identity* continuation, kal_u32* state) {
    if (!state) return kal_err_invalid; *state = KAL_JOB_UNKNOWN;
    unit_identity u; if (!unit_parse(reference,length,u)) return kal_err_invalid;
    kal_u64 birth = 0;
    if (u.owner != GetCurrentProcessId() || !unit_birth(birth) || birth != u.birth) return kal_err_permission;
    HANDLE original = unit_of(job); if (!original) return kal_err_invalid;
    if (!unit_matches(original,u)) return kal_ok;
    if (!continuation || !continuation->id || continuation->id > 0xffffffffu || !continuation->started_ns) return kal_ok;
    DWORD caller_session = 0, destination_session = 0;
    if (!ProcessIdToSessionId(GetCurrentProcessId(),&caller_session)
        || !ProcessIdToSessionId(static_cast<DWORD>(continuation->id),&destination_session)
        || caller_session != destination_session) return kal_ok;
    kal_process anchor{};
    if (kal_process_open_id(continuation->id,&anchor) != kal_ok) return kal_ok;
    kal_program_info info{}; info.self_size = sizeof info;
    const int described = kal_process_info(anchor,KAL_PINFO_ID|KAL_PINFO_STARTED|KAL_PINFO_ENDED,&info);
    if (described != kal_ok || info.ended || info.id != continuation->id
        || (info.present & KAL_PINFO_STARTED) == 0 || info.started_ns != continuation->started_ns) {okw_process_close(anchor);return kal_ok;}
    BOOL member = FALSE;
    if (!IsProcessInJob(GetCurrentProcess(),original,&member) || !member) {okw_process_close(anchor);return kal_ok;}
    JOB_ACCOUNTING_ usage{};
    if (!QueryInformationJobObject(original,JobObjectBasicAccountingInformation_,&usage,sizeof usage,nullptr)) {okw_process_close(anchor);return kal_ok;}
    info={};info.self_size=sizeof info;
    const int final_description=kal_process_info(anchor,KAL_PINFO_ID|KAL_PINFO_STARTED|KAL_PINFO_ENDED,&info);
    okw_process_close(anchor);
    if (final_description != kal_ok || info.ended || info.id != continuation->id
        || (info.present & KAL_PINFO_STARTED) == 0 || info.started_ns != continuation->started_ns) return kal_ok;
    *state = usage.ActiveProcesses == 1 ? KAL_JOB_EMPTY : usage.ActiveProcesses > 1 ? KAL_JOB_OCCUPIED : KAL_JOB_UNKNOWN;
    return kal_ok;
}
}

// THE HANDLE A STARTED PROGRAM'S END IS WAITED UPON WITH (openkal.event, 0.24.1): its process
// handle, which the system signals when it ends. Only a program this one started is waited for
// (kal_process_wait): this program itself is kal_err_invalid, a program found by its identifier
// kal_err_not_supported.
namespace okw {
int process_waitable(kal_process p, void** out) {
    if (kind_of(p) == kind_self) return kal_err_invalid;
    if (kind_of(p) == kind_opened) return kal_err_not_supported;
    void* h = process_of(p);
    if (!h) return kal_err_invalid;
    *out = h;
    return kal_ok;
}
}
