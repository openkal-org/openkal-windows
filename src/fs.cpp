#include "win.h"
#include "internal.h"
#include "endpoint.h"   // whether the local family exists (0.17)
#include "etc.h"
#include "handle.h"
#include "rights.h"
#include "lent.h"
#include "locks.h"
#include "names.h"
#include "confine.h"
#include <openkal/env.h>
#include <openkal/fs.h>
#include <openkal/memory.h>
#include <openkal/time.h>

// Directories and open files.
//
// Every operation here is relative to a directory the program holds, which is
// what openkal declares and what Win32 does not offer. The object manager
// beneath Win32 does: NtCreateFile takes a root directory in its object
// attributes and a name relative to it, and refuses a name that leaves it.
//
// That is the whole reason this file is written one layer below the interface
// most programs on this system use. An implementation written on Win32 would
// have to recover each directory's path with GetFinalPathNameByHandleW and
// concatenate --- a name resolver inside an implementation, which clause 7.1
// excludes. There is nothing to resolve here.
//
// It is also the strongest evidence available that openkal's decomposition is
// not a Unix shape wearing a different name. This environment has no common
// ancestry with the systems the interface was drawn against, and the operation
// it offers is the same operation.

namespace {


constexpr okw_u64 kEpochDifference = 116444736000000000ull;

// THE RIGHTS OF A DIRECTORY HANDLE (0.23, rights.h): an operation that would
// change something beneath a read-only handle is refused before it is asked of
// the system; one that did change something is recorded, and what a handle that
// states nothing changes has listed no longer holds.
inline bool refused_write(void* b) { return (okw::rights::of(b) & okw::rights::read_only) != 0; }
inline void wrote(void* b, const char* n, kal_uintptr l) {
    if (!okw::rights::g_any) return;
    okw::rights::changed(b);
    okw::rights::note(b, 'w', n, l);
}
inline void asked(void* b, bool present, const char* n, kal_uintptr l) {
    if (okw::rights::g_any) okw::rights::note(b, present ? 's' : 'a', n, l);
}

kal_duration to_nanoseconds(okw_i64 ticks) {
    const okw_u64 t = static_cast<okw_u64>(ticks);
    return t < kEpochDifference ? 0u : (t - kEpochDifference) * 100ull;
}

// The supplied directories.
//
// A hosted system does not confine an ordinary program, so it is supplied the
// directory it was started in and every volume the system has. Each is reported
// under the name the environment knows it by, spelled the way openkal spells a
// name, because a C library above openkal must both resolve an absolute name
// and report one.
//
// Every volume, and not only the one the working directory is on. This system
// has no single root: a name on one volume is not beneath a name on another,
// and a program supplied only its own volume cannot reach a program installed
// elsewhere --- which is not a confinement anybody chose, and which the other
// two systems, having one root, do not impose. What made it visible was a
// program on one volume failing to start a program on another, reported four
// operations later as "no such file".
struct preopen { char name[okw::kMaxName]; okw_uptr len; okw_uptr handle; };

// The working directory, 26 volumes, the root of the network's names and
// `/etc' (0.23.4); or the grants of a start, as many as one may carry (0.24.6).
constexpr kal_uintptr kMaxPreopens = okw::kMaxGrants;

// A directory of the object manager, by its own name.
void* open_nt_directory(const wchar_t* nt, unsigned short bytes) {
    okw::unicode_string u{ bytes, bytes, const_cast<wchar_t*>(nt) };
    okw::object_attributes attrs{};
    attrs.length = sizeof attrs;
    attrs.object_name = &u;
    attrs.attributes = okw::obj_case_insensitive;
    okw::io_status_block status{};
    void* h = nullptr;
    const long r = okw::NtCreateFile(&h, FILE_LIST_DIRECTORY | SYNCHRONIZE, &attrs, &status, nullptr,
                                     FILE_ATTRIBUTE_NORMAL,
                                     FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                     okw::file_open,
                                     okw::file_directory_file | okw::file_synchronous_io_nonalert,
                                     nullptr, 0);
    return okw::ok(r) ? h : nullptr;
}

SRWLOCK_ g_table_lock{};
DWORD    g_drives_seen = 0;
bool     g_granted = false;

// THE DIRECTORIES A STARTER GRANTED, WHEN THE PROGRAM WAS STARTED WITH GRANTS
// (0.23).
//
// They arrive as handles this system placed in the program at the values they
// had in the starter's duplicates, and their names in the variable
// `kal_process_spawn' writes (process.cpp):
//
//     KAL_PREOPENS=<pid>{;<handle>,<len>,<name>}
//
// read only when `<pid>' is the program that started this one, so that a value
// inherited through a program that does not read it --- a shell --- names no one
// one generation further down. A handle that is not a directory is reported as
// a preopen this program may not use. Each is made uninheritable as it is
// taken over, so that a grant reaches the program it was made to and not that
// program's own children (SPEC.md clause 7.13).
//
// WHAT A GRANT CARRIES travels beside it, read under the same condition:
//
//     KAL_GRANT_RIGHTS=<pid>{;<index>,<flags>,<record handle or -1>,<len>,<path>}
//
// Answers false when there is no such value, which leaves the directories this
// implementation supplies by default.
okw_uptr parent_id() {
    okw_uptr basic[6] = {};
    if (!okw::ok(::NtQueryInformationProcess(GetCurrentProcess(), 0 /* ProcessBasicInformation */,
                                                basic, sizeof basic, nullptr)))
        return 0;
    return basic[5];   // InheritedFromUniqueProcessId
}

// The value of a variable this program was started with, in storage of its own.
struct variable {
    char* v = nullptr; okw_uptr n = 0;
    explicit variable(const char* name) {
        const kal_intptr len = kal_env_var(name, okw::length(name), nullptr, 0);
        if (len < 0) return;
        n = static_cast<okw_uptr>(len);
        v = static_cast<char*>(kal_alloc(n + 1, 1));
        if (!v) { n = 0; return; }
        kal_env_var(name, okw::length(name), v, n);
        v[n] = '\0';
    }
    ~variable() { if (v) kal_free(v, n + 1, 1); }
};

bool number(const char*& v, long long& out) {
    bool neg = false;
    if (*v == '-') { neg = true; ++v; }
    if (*v < '0' || *v > '9') return false;
    out = 0;
    while (*v >= '0' && *v <= '9') out = out * 10 + (*v++ - '0');
    if (neg) out = -out;
    return true;
}

bool for_this_program(const char*& v) {
    long long pid = 0;
    return number(v, pid) && pid != 0 && static_cast<okw_uptr>(pid) == parent_id();
}

void adopt_rights(const preopen* t, kal_uintptr count) {
    variable var("KAL_GRANT_RIGHTS");
    const char* v = var.v;
    if (v == nullptr || !for_this_program(v)) return;
    while (*v == ';') {
        ++v;
        long long index = 0, flags = 0, record = -1, len = 0;
        if (!number(v, index) || *v++ != ',' || !number(v, flags) || *v++ != ',' || !number(v, record)
            || *v++ != ',' || !number(v, len) || *v++ != ',' || len < 0)
            return;
        for (long long i = 0; i < len; ++i) if (v[i] == '\0') return;
        if (index >= 0 && static_cast<kal_uintptr>(index) < count && t[index].handle != 0)
            okw::rights::adopt(okw::unpack(t[index].handle), static_cast<okw_u32>(flags),
                               record < 0 ? nullptr : reinterpret_cast<void*>(static_cast<okw_uptr>(record)),
                               v, static_cast<okw_uptr>(len));
        v += len;
    }
}

bool granted(preopen* t, kal_uintptr* n) {
    variable var("KAL_PREOPENS");
    const char* v = var.v;
    if (okw::confine::inside_a_container()) {   // TEMPORARY
        okw::confine::trace("granted var", static_cast<unsigned long>(var.n));
        okw::confine::trace("parent", static_cast<unsigned long>(parent_id()));
        const char* w = v; long long pid = 0; if (w && number(w, pid)) okw::confine::trace("var pid", static_cast<unsigned long>(pid));
    }
    if (v == nullptr || !for_this_program(v)) return false;
    kal_uintptr k = 0;
    while (*v == ';' && k < kMaxPreopens) {
        ++v;
        long long value = 0, len = 0;
        if (!number(v, value) || *v++ != ',' || !number(v, len) || *v++ != ',' || len < 0
            || static_cast<okw_uptr>(len) >= okw::kMaxName)
            return false;
        for (long long i = 0; i < len; ++i) if (v[i] == '\0') return false;
        void* h = reinterpret_cast<void*>(static_cast<okw_uptr>(value));
        okw::io_status_block s{};
        okw::file_standard_information standard{};
        const bool dir = value > 0
            && okw::ok(okw::NtQueryInformationFile(h, &s, &standard, sizeof standard,
                                                   okw::file_standard_information_class))
            && standard.directory;
        if (dir) SetHandleInformation(h, HANDLE_FLAG_INHERIT, 0);
        for (long long i = 0; i < len; ++i) t[k].name[i] = v[i];
        t[k].name[len] = '\0';
        t[k].len = static_cast<okw_uptr>(len);
        t[k].handle = dir ? okw::pack(h) : 0u;
        ++k;
        v += len;
    }
    if (okw::confine::inside_a_container()) okw::confine::trace("parsed", static_cast<unsigned long>(k));
    if (*v != '\0') return false;
    *n = k;
    adopt_rights(t, k);
    return true;
}

// `\??\UNC', the object manager's name for the root of the network's names.
constexpr wchar_t kNetwork[] = { L'\\', L'?', L'?', L'\\', L'U', L'N', L'C', L'\\', 0 };

// What the table gives for a directory it opened: the handle, or, in another's process, the
// word that names the directory, which is not held there (0.24.8, lent.h). That it could be
// opened says that it is there to be given.
okw_uptr supplied(void* h, okw_uptr which) {
    if (!okw::lent()) return okw::pack(h);
    CloseHandle(h);
    return okw::named_word(which);
}

preopen* table(kal_uintptr* count) {
    static preopen t[kMaxPreopens];
    static kal_uintptr used = 0;
    static bool opened = false;
    // A VOLUME MOUNTED SINCE INCEPTION IS APPENDED (K9, openkal 0.17: a
    // position once given keeps its directory). The system's map of drive
    // letters is one word, so asking whether one appeared costs one call. A
    // program started with grants has those and nothing else.
    if (opened && !g_granted && GetLogicalDrives() != g_drives_seen) {
        AcquireSRWLockExclusive(&g_table_lock);
        const DWORD now = GetLogicalDrives();
        for (int d = 0; d < 26 && used < kMaxPreopens; ++d) {
            const DWORD bit = 1u << d;
            if ((now & bit) == 0 || (g_drives_seen & bit) != 0) continue;
            const wchar_t root[4] = { static_cast<wchar_t>(L'A' + d), L':', L'\\', 0 };
            void* h = CreateFileW(root, FILE_LIST_DIRECTORY | GENERIC_READ,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
            if (h == INVALID_HANDLE_VALUE) continue;
            preopen& slot = t[used];
            slot.len = okw::narrow(root, 2, slot.name, sizeof slot.name);
            slot.handle = supplied(h, okw::kVolumeA + static_cast<okw_uptr>(d));
            ++used;
        }
        g_drives_seen = now;
        ReleaseSRWLockExclusive(&g_table_lock);
    }
    if (!opened && okw::confine::inside_a_container()) okw::confine::trace("table lent", okw::lent() ? 1 : 0);   // TEMPORARY
    if (!opened) {
        AcquireSRWLockExclusive(&g_table_lock);
        // What a starter granted another's process is that program's, which does not know of it.
        if (!opened && !okw::lent() && granted(t, &used)) { g_granted = true; opened = true; }
        ReleaseSRWLockExclusive(&g_table_lock);
    }
    if (!opened) {
        opened = true;
        g_drives_seen = GetLogicalDrives();

        // Opened by the whole name this environment uses, and reported by as
        // much of it as openkal's naming wants: a volume is opened as "X:\\"
        // and reported as "X:", so that the remainder of an absolute name
        // beneath it does not begin with a separator.
        const auto add = [](preopen& slot, const wchar_t* open_by, DWORD report, okw_uptr which) {
            void* h = CreateFileW(open_by, FILE_LIST_DIRECTORY | GENERIC_READ,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  nullptr, OPEN_EXISTING,
                                  FILE_FLAG_BACKUP_SEMANTICS, nullptr);
            if (h == INVALID_HANDLE_VALUE) return false;
            slot.len = okw::narrow(open_by, report, slot.name, sizeof slot.name);
            slot.handle = supplied(h, which);
            return true;
        };

        wchar_t cwd[okw::kMaxName];
        const DWORD n = okw::lent() ? 0 : GetCurrentDirectoryW(okw::kMaxName, cwd);
        // The first of another's process is there whatever the program works in, and is given
        // its name when it is asked for (`kal_fs_preopen').
        if (okw::lent()) t[used++].handle = okw::named_word(okw::kWorkingDirectory);
        if (n > 0 && n < okw::kMaxName && add(t[used], cwd, n, okw::kWorkingDirectory)) ++used;

        // The volumes, in the form this environment reports them: a run of
        // strings, each terminated, the run terminated again.
        wchar_t volumes[512];
        const DWORD v = GetLogicalDriveStringsW(512, volumes);
        if (v > 0 && v < 512) {
            for (const wchar_t* p = volumes; *p && used < kMaxPreopens; ) {
                DWORD length = 0;
                while (p[length]) ++length;
                // Reported as "X:\" and named here without the separator, so
                // that a program resolving an absolute name finds the longest
                // supplied name that is a prefix of it and the remainder does
                // not begin with one.
                const DWORD keep = (length >= 3 && p[length - 1] == L'\\') ? length - 1 : length;
                const wchar_t letter = static_cast<wchar_t>(p[0] & ~0x20);
                if (letter >= L'A' && letter <= L'Z' && add(t[used], p, keep, okw::kVolumeA + (letter - L'A'))) ++used;
                p += length + 1;
            }
        }

        // THE ROOT OF THE NETWORK'S NAMES (K9). A name `\\server\share\…' is
        // beneath no volume, and a program supplied only volumes could not
        // reach it. The object manager names the redirector's root `\??\UNC',
        // and a name beneath it is opened relative to it like any other; it is
        // reported as `//', which is how such a name begins.
        if (used < kMaxPreopens) {
            if (void* h = open_nt_directory(kNetwork, 7 * sizeof(wchar_t))) {
                t[used].name[0] = '/'; t[used].name[1] = '/'; t[used].name[2] = 0;
                t[used].len = 2;
                t[used].handle = supplied(h, okw::kNetworkNames);
                ++used;
            }
        }

        // `/etc' (0.23.4): what a C library above openkal reads of the network
        // --- the name servers, the hosts, the trust roots --- which this system
        // keeps in stores of its own, written into a directory of the user's
        // from them (etc.cpp). Last, so that no position given before moves.
        if (used < kMaxPreopens) {
            if (void* h = okw::etc::open()) {
                const char name[] = "/etc";
                for (int i = 0; i < 5; ++i) t[used].name[i] = name[i];
                t[used].len = 4;
                t[used].handle = supplied(h, okw::kEtc);
                ++used;
            }
        }
    }
    if (count) {
        AcquireSRWLockExclusive(&g_table_lock);
        *count = used;
        ReleaseSRWLockExclusive(&g_table_lock);
    }
    return t;
}

void* file_handle(kal_file f) { return okw::unpack(f.h); }

// The second handle of a file, for transfers at an offset (openkal 0.20, see
// kal_fs_read_at).
void* volatile* positional_handles() {
    static void* volatile slots[okw::kSlots];
    return slots;
}
// Held to install a second handle in its slot or to take it out; a transfer
// reads the slot without it (one aligned word).
SRWLOCK_ g_positional_lock{};

// One opening operation, with what the handle of the directory carries (names.h).
long open_relative(void* root, const char* name, kal_uintptr len,
                   unsigned long access, unsigned long disposition,
                   unsigned long options, void** out) {
    const bool led = (okw::rights::of(root) & okw::rights::unled) == 0;
    return okw::open_at(root, name, len, access, disposition, options, okw::share_all, led, out);
}

// The caller must state how much of the structure exists on its side.
bool info_ok(const kal_node_info* out) {
    return out != nullptr && out->self_size >= sizeof(kal_u32) * 2;
}

void put_bytes(void* dst, const void* src, kal_uintptr n) {
    auto* d = static_cast<unsigned char*>(dst);
    const auto* s = static_cast<const unsigned char*>(src);
    for (kal_uintptr i = 0; i < n; ++i) d[i] = s[i];
}

// Copies a name into a caller's buffer and reports the length it HAS.
kal_uintptr put_name(const char* src, kal_uintptr n,
                     char* out, kal_uintptr cap, kal_uintptr* len) {
    if (out != nullptr && cap != 0) put_bytes(out, src, n < cap ? n : cap);
    if (len) *len = n;
    return n;
}

// THE RECORDS OF A NODE THIS SYSTEM GIVES IN ONE REQUEST (Windows 10 1709;
// the second, with the volume, 11 24H2): by handle, and by name without one
// (`info_by_name' below).
struct file_stat_information {
    okw_i64 file_id, creation_time, last_access_time, last_write_time, change_time, allocation_size, end_of_file;
    unsigned long attributes, reparse_tag, number_of_links, effective_access;
};
struct file_stat_basic_information {
    okw_i64 file_id, creation_time, last_access_time, last_write_time, change_time, allocation_size, end_of_file;
    unsigned long attributes, reparse_tag, number_of_links, device_type, device_characteristics, reserved;
    okw_i64 volume_serial_number;
    unsigned char file_id_128[16];
};
static_assert(sizeof(file_stat_information) == 72, "FILE_STAT_INFORMATION");
static_assert(sizeof(file_stat_basic_information) == 104, "FILE_STAT_BASIC_INFORMATION");
constexpr int file_stat_information_class = 68;
constexpr int file_stat_basic_information_class = 77;
bool class_refused(long r) {
    return r == static_cast<long>(0xC0000003) /* INVALID_INFO_CLASS */ || r == static_cast<long>(0xC000000D)
        || r == static_cast<long>(0xC00000BB) /* NOT_SUPPORTED */ || r == okw::status_not_implemented;
}
volatile long long g_stat_by_handle = 1;   // cleared where the system has not the record

// WHAT A REPARSE POINT IS (0.24.6). A link is a node whose content is a name this system goes
// on to: a symbolic link, a junction, the two `kal_fs_link_read' reads. Another belongs to a
// filter --- a file a cloud service keeps, one stored compressed, a program's alias --- and is the
// file or the directory its attributes say. One that no open reaches is neither: a local socket's
// name, the nodes of the Linux subsystem.
int kind_of(unsigned long attributes, unsigned long tag) {
    if (attributes & FILE_ATTRIBUTE_REPARSE_POINT)
        switch (tag) {
            case IO_REPARSE_TAG_SYMLINK:
            case IO_REPARSE_TAG_MOUNT_POINT: return kal_node_link;
            case 0x80000023u:                                       // a local socket
            case 0x80000024u: case 0x80000025u: case 0x80000026u:   // the subsystem's pipe and devices
            case 0xA000001Du: return kal_node_other;                // and its link
            default: break;
        }
    return (attributes & FILE_ATTRIBUTE_DIRECTORY) ? kal_node_directory : kal_node_file;
}

// The words of a reparse point as a link has them; the two records differ by the second's flags.
struct reparse_mount_point {
    DWORD tag; unsigned short length; unsigned short reserved;
    unsigned short substitute_offset, substitute_length, print_offset, print_length;
    wchar_t buffer[1];
};
struct reparse_symlink {
    DWORD tag; unsigned short length; unsigned short reserved;
    unsigned short substitute_offset, substitute_length, print_offset, print_length;
    unsigned long flags;
    wchar_t buffer[1];
};
struct link_words {
    alignas(8) unsigned char bytes[16384];
    const wchar_t* text;
    okw_uptr n;
};

bool begins(const wchar_t* text, okw_uptr n, const wchar_t* with) {
    for (okw_uptr i = 0; with[i]; ++i) if (i >= n || text[i] != with[i]) return false;
    return true;
}

// What the node opened as itself goes on to. `kal_err_invalid' where it is no link. A VOLUME MOUNTED
// AT A DIRECTORY (0.24.8) is none: it has a junction's reparse point, and what that says is the volume,
// which is no name; the node is a directory, as it is on every other system.
int words_of(void* h, link_words& w) {
    DWORD got = 0;
    if (!DeviceIoControl(h, FSCTL_GET_REPARSE_POINT, nullptr, 0, w.bytes, sizeof w.bytes, &got, nullptr)) {
        const DWORD why = GetLastError();
        return why == 4390 /* ERROR_NOT_A_REPARSE_POINT */ ? kal_err_invalid : okw::translate_win32(why);
    }
    const DWORD tag = *reinterpret_cast<const DWORD*>(w.bytes);
    bool strip = false;
    if (tag == IO_REPARSE_TAG_SYMLINK) {
        const auto* s = reinterpret_cast<const reparse_symlink*>(w.bytes);
        if (s->print_length) { w.text = s->buffer + s->print_offset / 2; w.n = s->print_length / 2; }
        else { w.text = s->buffer + s->substitute_offset / 2; w.n = s->substitute_length / 2; strip = (s->flags & 1u) == 0; }
    } else if (tag == IO_REPARSE_TAG_MOUNT_POINT) {
        const auto* m = reinterpret_cast<const reparse_mount_point*>(w.bytes);
        if (begins(m->buffer + m->substitute_offset / 2, m->substitute_length / 2, L"\\??\\Volume{")) return kal_err_invalid;
        if (m->print_length) { w.text = m->buffer + m->print_offset / 2; w.n = m->print_length / 2; }
        else { w.text = m->buffer + m->substitute_offset / 2; w.n = m->substitute_length / 2; strip = true; }
    } else {
        return kal_err_invalid;
    }
    if (strip && begins(w.text, w.n, L"\\??\\")) { w.text += 4; w.n -= 4; }
    return kal_ok;
}

// Whether a node with a junction's reparse point is a volume's directory. In no caller's frame: the
// words of a link are long, and every enquiry about a node passes by its callers.
#if defined(_MSC_VER) && !defined(__clang__)
__declspec(noinline)
#else
[[gnu::noinline]]
#endif
bool mounted(void* h) {
    link_words w;
    return words_of(h, w) == kal_err_invalid;
}

unsigned long tag_of(void* h) {
    struct { unsigned long attributes, tag; } about{};
    okw::io_status_block s{};
    return okw::ok(okw::NtQueryInformationFile(h, &s, &about, sizeof about, okw::file_attribute_tag_information_class))
         ? about.tag : static_cast<unsigned long>(IO_REPARSE_TAG_SYMLINK);
}

// When the system changed the node (openkal 0.27.4), for a caller that knows the
// position; a volume that keeps no such time has zero there.
void changed(kal_node_info& v, okw_i64 change_time, kal_u32 wanted) {
    if ((wanted & KAL_INFO_CHANGED) == 0 || v.self_size < sizeof v || change_time <= 0) return;
    v.changed_ns = to_nanoseconds(change_time);
    v.present |= KAL_INFO_CHANGED;
}

// Writes no more of the structure than the caller says exists on its side, and
// reports which fields it filled. The node's record in one request where the
// system gives it, and the basic and standard records otherwise.
int fill(void* h, kal_u32 wanted, kal_node_info* out) {
    okw::io_status_block s{};
    okw::file_basic_information basic{};
    okw::file_standard_information standard{};
    okw_i64 file_id = 0;
    unsigned long tag = 0;
    bool stat = false;
    if (okw::atomic::load(&g_stat_by_handle)) {
        file_stat_information st{};
        const long q = okw::NtQueryInformationFile(h, &s, &st, sizeof st, file_stat_information_class);
        if (okw::ok(q)) {
            basic.last_write_time = st.last_write_time;
            basic.change_time = st.change_time;
            basic.attributes = st.attributes;
            standard.end_of_file = st.end_of_file;
            file_id = st.file_id;
            tag = st.reparse_tag;
            stat = true;
        } else if (q == static_cast<long>(0xC0000003) || q == okw::status_not_implemented) {
            okw::atomic::store(&g_stat_by_handle, 0);
        }
    }
    if (!stat) {
        long r = okw::NtQueryInformationFile(h, &s, &basic, sizeof basic,
                                             okw::file_basic_information_class);
        if (!okw::ok(r)) return okw::translate_nt(r);
        r = okw::NtQueryInformationFile(h, &s, &standard, sizeof standard,
                                        okw::file_standard_information_class);
        if (!okw::ok(r)) return okw::translate_nt(r);
        if (basic.attributes & FILE_ATTRIBUTE_REPARSE_POINT) tag = tag_of(h);
    }

    const kal_u32 self = out->self_size;
    kal_node_info v{};
    v.self_size   = self;
    v.present     = KAL_INFO_KIND | KAL_INFO_SIZE | KAL_INFO_MODIFIED
                  | KAL_INFO_WRITABLE;
    v.size        = static_cast<kal_u64>(standard.end_of_file);
    v.modified_ns = to_nanoseconds(basic.last_write_time);
    v.kind = kind_of(basic.attributes, tag);
    if (v.kind == kal_node_link && tag == IO_REPARSE_TAG_MOUNT_POINT && mounted(h)) v.kind = kal_node_directory;
    v.writable = (basic.attributes & FILE_ATTRIBUTE_READONLY) ? 0 : 1;

    // THE IDENTITY IS TWO WORDS BECAUSE ONE IS NOT ENOUGH, AND THIS
    // ENVIRONMENT SAYS SO ITSELF: the index it keeps for a file is unique
    // WITHIN A VOLUME, so two files on two volumes can share one. The volume's
    // serial number is the other word. Where either enquiry is refused --- a
    // handle to something that is not on a volume --- the position is left
    // clear and a caller is told that this is not known, rather than being told
    // that two different nodes are the same.
    // THE VOLUME ENQUIRY REPORTS AN OVERFLOW AND ANSWERS ANYWAY, AND
    // TREATING THE OVERFLOW AS A FAILURE THREW THE ANSWER AWAY.
    //
    // FILE_FS_VOLUME_INFORMATION ends in the volume's LABEL, which is as long
    // as the label is. A buffer holding the fixed part and one character of it
    // is enough for every field this reads --- the serial number precedes the
    // label --- and the object manager still reports STATUS_BUFFER_OVERFLOW,
    // because the label did not fit. That value is 0x80000005: negative, so
    // `okw::ok' said no, so the position was left clear.
    //
    // WHICH IS A CORRECT REPORT OF SOMETHING THAT WAS NOT TRUE. The
    // implementation was saying "this node's identity is not known here", a
    // caller was believing it, and the identity was sitting in the buffer. It
    // surfaced two packages away, in openkal-musl's probe: `two different files
    // have different identities' did not hold on Windows, because both had been
    // given the zero this branch leaves behind.
    //
    // Room for a label is given so the ordinary case SUCCEEDS, and the overflow
    // is accepted so the extraordinary one still answers. Both are checked
    // rather than one, because a label longer than this is a volume nobody
    // tests with and the buffer would be back to reporting an overflow.
    struct {
        okw::file_fs_volume_information info;
        wchar_t label_tail[128];
    } volume{};
    okw::file_internal_information index{ file_id };
    const long ri = stat ? 0 : okw::NtQueryInformationFile(h, &s, &index, sizeof index,
                                                           okw::file_internal_information_class);
    const long rv = okw::NtQueryVolumeInformationFile(h, &s, &volume, sizeof volume,
                                                      okw::fs_volume_information_class);
    if (okw::ok(ri) && (okw::ok(rv) || rv == okw::status_buffer_overflow)) {
        v.identity[0] = static_cast<kal_u64>(volume.info.serial_number);
        v.identity[1] = static_cast<kal_u64>(index.index_number);
        v.present |= KAL_INFO_IDENTITY;
    }
    changed(v, basic.change_time, wanted);

    const kal_u32 n = self < sizeof v ? self : (kal_u32)sizeof v;
    put_bytes(out, &v, n);
    return kal_ok;
}

void fill_absent(kal_node_info* out) {
    const kal_u32 self = out->self_size;
    kal_node_info v{};
    v.self_size = self;
    v.present   = KAL_INFO_KIND;
    v.kind      = kal_node_absent;
    const kal_u32 n = self < sizeof v ? self : (kal_u32)sizeof v;
    put_bytes(out, &v, n);
}

// Enumeration holds a buffer and a handle of its own, obtained by opening the
// directory through itself: an enumeration that shared the caller's handle
// would share its position, and two enumerations of one directory would consume
// each other's entries.
struct listing {
    void*    handle;
    okw_uptr dir;      // the handle of the directory it was begun upon
    listing* next;
    int      busy;     // a context is inside kal_fs_list_next with it
    int      doomed;   // its directory was closed while it was busy
    okw_uptr used;
    okw_uptr at;
    bool     first;
    // THE CLASS OF THE LISTING (0.23): FileIdFullDirectoryInformation, whose
    // records carry the entry's size, times, attributes and identity, so that a
    // listing that asks for them asks nothing more; FileDirectoryInformation on
    // a volume that refuses the first, which carries all but the identity. The
    // volume's serial number is the identity's other word (`fill').
    int      cls;
    bool     have_volume;
    okw_u64  volume;
    // Aligned deliberately. The records this environment writes here begin with
    // fields it reads as machine words, and it requires the buffer they are
    // written into to be aligned for them. Placed after three words and a
    // boolean, an array of bytes lands one past a word boundary, and the
    // enumeration then reports nothing at all --- while an implementation of
    // this environment's interfaces that does not check accepts it and returns
    // the entries, which is the harder way to find this.
    alignas(16) unsigned char buffer[8192];
    // The name reported to the caller. It belongs to the enumeration rather
    // than to the context performing it: two contexts enumerating two
    // directories would otherwise share one buffer, and openkal requires that
    // concurrent operations upon distinct handles be permitted.
    char     reported[512];
};

// THE ENUMERATIONS NOT YET READ TO THE END, BECAUSE CLOSING THE DIRECTORY MUST
// END THEM. fs.h releases an iterator "by reading past the end or by closing
// the directory that produced it", and the handle a listing holds is its own,
// so closing the directory's handle does not reach it. Measured on the Linux
// implementation, which had the same shape (mcpplibs/openkal-linux#34): a C
// library above that stopped reading a directory early kept a handle for every
// directory it closed.
//
// A slim lock, because it is one pointer, all-zero is unlocked, and it needs
// nothing from openkal.task.
listing* g_listings = nullptr;
SRWLOCK_ g_listings_lock{};

void listing_release(listing* s) {
    okw::NtClose(s->handle);
    kal_free(s, sizeof(listing), alignof(listing));
}

// Ends every listing begun upon `dir'. A listing another context is reading is
// marked rather than released, and that context releases it on its way out:
// clause 6.6 requires that concurrent operations upon one handle not damage
// this implementation's state, and freeing a buffer the system is writing into
// would.
void listings_end(okw_uptr dir) {
    listing* done = nullptr;
    AcquireSRWLockExclusive(&g_listings_lock);
    for (listing** p = &g_listings; *p != nullptr;) {
        listing* s = *p;
        if (s->dir != dir || s->doomed) { p = &s->next; continue; }
        if (s->busy) { s->doomed = 1; p = &s->next; continue; }
        *p = s->next; s->next = done; done = s;
    }
    ReleaseSRWLockExclusive(&g_listings_lock);
    while (done != nullptr) { listing* s = done; done = s->next; listing_release(s); }
}

// Takes `s' for the calling context, or reports that it is not an open listing
// of `dir'. The word is found among the open listings rather than read through,
// so a stale iterator is refused rather than followed.
bool listing_take(listing* s, okw_uptr dir) {
    for (;;) {
        AcquireSRWLockExclusive(&g_listings_lock);
        listing* p = g_listings;
        while (p != nullptr && p != s) p = p->next;
        if (p == nullptr || p->dir != dir || p->doomed) {
            ReleaseSRWLockExclusive(&g_listings_lock);
            return false;
        }
        if (!p->busy) { p->busy = 1; ReleaseSRWLockExclusive(&g_listings_lock); return true; }
        ReleaseSRWLockExclusive(&g_listings_lock);
        SwitchToThread();
    }
}

void listing_give(listing* s, bool ended) {
    AcquireSRWLockExclusive(&g_listings_lock);
    s->busy = 0;
    const bool release = ended || s->doomed;
    if (release) {
        for (listing** p = &g_listings; *p != nullptr; p = &(*p)->next)
            if (*p == s) { *p = s->next; break; }
    }
    ReleaseSRWLockExclusive(&g_listings_lock);
    if (release) listing_release(s);
}

}  // namespace

namespace okw {
// THE DIRECTORIES OF ANOTHER'S PROCESS (0.24.8, lent.h), opened as the table opens its own.
void* open_named(okw_uptr w) {
    const okw_uptr which = w >> 2;
    if (which == kNetworkNames) return open_nt_directory(kNetwork, 7 * sizeof(wchar_t));
    if (which == kEtc) {
        void* h = etc::open();
        if (h != nullptr) etc::bring_up_to_date(h);
        return h;
    }
    wchar_t name[kMaxName] = { static_cast<wchar_t>(L'A' + (which - kVolumeA)), L':', L'\\', 0 };
    if (which == kWorkingDirectory) {
        const DWORD n = GetCurrentDirectoryW(kMaxName, name);
        if (n == 0 || n >= kMaxName) return nullptr;
    }
    void* h = CreateFileW(name, FILE_LIST_DIRECTORY | GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                          nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    return h == INVALID_HANDLE_VALUE ? nullptr : h;
}

// What an open node is, as an enquiry about it says.
int kind_of_open_node(void* h, kal_node_info* out) { return fill(h, KAL_INFO_KIND, out); }

// The two words of a node's identity (the volume's serial number and the file's
// index on it), by the enquiry `fill' makes: what a start compares to know that
// a name it gives opens the directory a handle is (process.cpp, `given_name').
bool node_identity(void* h, kal_u64 out[2]) {
    kal_node_info info{};
    info.self_size = sizeof info;
    if (fill(h, KAL_INFO_IDENTITY, &info) != kal_ok || !(info.present & KAL_INFO_IDENTITY)) return false;
    out[0] = info.identity[0];
    out[1] = info.identity[1];
    return true;
}
}  // namespace okw

namespace {
// A FILE WITH NO NAME (openkal 0.27, clause 7.23): a temporary file this system removes when its last
// handle --- and so its last section --- is closed, opened sharing nothing, so no other program opens it
// by its name; a handle duplicated into another program reaches it. A section the paging file backs
// would need its length when it is made, before kal_fs_truncate gives one. The name is this program's,
// a count and random bytes, so no two opens make the same one.
int anonymous_file(kal_uintptr len, kal_file* out) {
    if (out == nullptr || len != 0) return kal_err_invalid;
    wchar_t path[300];
    const DWORD n = GetTempPathW(260, path);
    if (n == 0 || n > 260) return kal_err_not_supported;
    static long made = 0;
    unsigned char random[8];
    if (const int rc = kal_random_fill(random, sizeof random); rc != kal_ok) return rc;
    DWORD at = n;
    const wchar_t prefix[] = L"openkal-";
    for (const wchar_t* p = prefix; *p; ++p) path[at++] = *p;
    auto put = [&](unsigned long v) {
        wchar_t d[16]; int k = 0;
        do { d[k++] = static_cast<wchar_t>(L'0' + v % 10); v /= 10; } while (v);
        while (k) path[at++] = d[--k];
    };
    put(GetCurrentProcessId());
    path[at++] = L'-';
    put(static_cast<unsigned long>(okw::atomic::increment(&made)));
    path[at++] = L'-';
    for (unsigned char b : random) {
        path[at++] = L"0123456789abcdef"[b >> 4];
        path[at++] = L"0123456789abcdef"[b & 15];
    }
    path[at] = 0;
    HANDLE h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
                           FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (h == INVALID_HANDLE_VALUE) return okw::translate_win32(GetLastError());
    out->h = okw::pack(h);
    if (out->h == 0) { CloseHandle(h); return kal_err_no_memory; }
    return kal_ok;
}
}  // namespace

extern "C" {

kal_uintptr kal_fs_preopen_count(void) { kal_uintptr n = 0; table(&n); return n; }

int kal_fs_preopen(kal_uintptr index, kal_dir* out,
                   char* name_out, kal_uintptr name_cap, kal_uintptr* name_len) {
    kal_uintptr n = 0;
    preopen* t = table(&n);
    if (index == 0 && okw::confine::inside_a_container()) {   // TEMPORARY
        okw::confine::trace("preopens", n);
        for (kal_uintptr i = 0; i < n && i < 6; ++i) { char b[60]; kal_uintptr l = t[i].len < 40 ? t[i].len : 40; for (kal_uintptr c = 0; c < l; ++c) b[c] = t[i].name[c]; b[l] = 0; okw::confine::trace(b, t[i].handle != 0); }
    }
    if (index >= n || out == nullptr) return kal_err_invalid;
    if (t[index].handle == 0) return kal_err_permission;
    *out = kal_dir{ t[index].handle };
    if (t[index].handle == okw::named_word(okw::kWorkingDirectory)) {
        // Another's process: the directory the program works in now, by its name.
        wchar_t cwd[okw::kMaxName];
        char name[okw::kMaxName];
        const DWORD k = GetCurrentDirectoryW(okw::kMaxName, cwd);
        const okw_uptr named = k == 0 || k >= okw::kMaxName ? 0 : okw::narrow(cwd, k, name, sizeof name);
        put_name(named == 0 ? "." : name, named == 0 ? 1 : named, name_out, name_cap, name_len);
        return kal_ok;
    }
    put_name(t[index].name, t[index].len, name_out, name_cap, name_len);
    return kal_ok;
}

int kal_fs_open_dir(kal_dir base, const char* name, kal_uintptr len, kal_dir* out) {
    const okw::directory root(base.h);
    if (!root || out == nullptr || !okw::acceptable(name, len)) return kal_err_invalid;
    okw::etc::before(root);
    const okw_u32 rights = okw::rights::of(root);
    if ((rights & okw::rights::unchanging) && okw::rights::known_absent(root, name, len)) {
        asked(root, false, name, len);
        return kal_err_not_found;
    }
    void* h = nullptr;
    const long r = open_relative(root, name, len, FILE_LIST_DIRECTORY | GENERIC_READ,
                                 okw::file_open, okw::file_directory_file, &h);
    if (!okw::ok(r)) {
        const int e = okw::refused(r, root);
        if (rights && (e == kal_err_not_found || e == kal_err_not_directory)) asked(root, false, name, len);
        return e;
    }
    // A directory opened beneath a handle with rights has them; where the table
    // has no room the directory is not handed out with more than its base.
    if (rights && !okw::rights::derive(root, h, name, len)) {
        okw::NtClose(h);
        return kal_err_no_memory;
    }
    if (rights) asked(root, true, name, len);
    *out = kal_dir{ okw::pack(h) };
    return kal_ok;
}

int kal_fs_open(kal_dir base, const char* name, kal_uintptr len,
                kal_uintptr flags, kal_file* out) {
    if (flags & KAL_OPEN_ANONYMOUS) return anonymous_file(len, out);
    const okw::directory root(base.h);
    if (okw::confine::inside_a_container() && !root) {   // TEMPORARY
        okw::confine::trace("no directory", GetLastError());
        wchar_t cwd[600]; const DWORD k = GetCurrentDirectoryW(600, cwd); char b[80]; DWORD from = k > 60 ? k - 60 : 0, at = 0;
        for (DWORD c = from; c < k && at < 70; ++c) b[at++] = static_cast<char>(cwd[c]);
        b[at] = 0; okw::confine::trace(b, k);
        HANDLE h = CreateFileW(cwd, FILE_READ_ATTRIBUTES, 7, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        okw::confine::trace("attributes only", h == INVALID_HANDLE_VALUE ? GetLastError() : 0);
    }
    if (!root || out == nullptr || !okw::acceptable(name, len)) return kal_err_invalid;
    okw::etc::before(root);

    // FILE_READ_ATTRIBUTES ALWAYS, BECAUSE ASKING A FILE ABOUT ITSELF IS NOT
    // READING IT.
    //
    // `FILE_GENERIC_WRITE` carries FILE_WRITE_ATTRIBUTES and not its
    // counterpart (winnt.h: STANDARD_RIGHTS_WRITE | FILE_WRITE_DATA |
    // FILE_WRITE_ATTRIBUTES | FILE_WRITE_EA | FILE_APPEND_DATA | SYNCHRONIZE),
    // while `kal_fs_file_info` answers through
    // `NtQueryInformationFile(FileBasicInformation)`, which requires
    // FILE_READ_ATTRIBUTES. A file opened for writing alone could therefore be
    // written and not described:
    //
    //     open(..., O_WRONLY|O_CREAT|O_TRUNC)  ->  fd=3
    //     fstat(3)                             ->  -1, EACCES
    //
    // measured on a Windows runner through musl's `do_fstat`, where the
    // descriptor is valid by construction and there is nothing to refuse.
    // libarchive does exactly that pair when opening an archive for output
    // (archive_write_open_filename.c:178 and :189) and reports
    // `Couldn't stat '<path>'`, which names the verb and interpolates the
    // argument --- and sent four investigations to the argument.
    //
    // The right is the minimal one for the question: it grants metadata and no
    // data. `kal_fs_info_by_name` below already asks for it by itself, so this
    // file knew the requirement in one place and not the other.
    //
    // Wine does not enforce the check, so it answers `rc=0` either way. That
    // is why it is not a second opinion about this.
    unsigned long access = FILE_READ_ATTRIBUTES;
    if (flags & KAL_OPEN_READ)  access |= FILE_GENERIC_READ;
    if (flags & KAL_OPEN_WRITE) access |= FILE_GENERIC_WRITE;
    if (flags & KAL_OPEN_APPEND) {
        // Appending is granted rather than arranged. A caller that positioned
        // itself and then wrote would otherwise overwrite, and a caller that
        // shared the file with another writer would overwrite that one's work;
        // the object manager appends every transfer when this is the access
        // granted, which is the property the flag names.
        access &= ~static_cast<unsigned long>(FILE_WRITE_DATA);
        access |= FILE_APPEND_DATA;
    }
    // Neither READ nor WRITE asked for: the caller wants the node, not its
    // contents. FILE_READ_ATTRIBUTES above is already the whole of that, and
    // widening it to FILE_GENERIC_READ would grant data nobody requested.
    if (access == FILE_READ_ATTRIBUTES) access |= FILE_GENERIC_READ;

    // The whole of the intent, expressed once. Clause 7.8: an open followed by
    // a truncation is two operations, and a program that stopped between them
    // would leave the tail of a longer previous contents behind.
    unsigned long disposition;
    const bool create   = (flags & KAL_OPEN_CREATE)    != 0;
    const bool exclusive= (flags & KAL_OPEN_EXCLUSIVE) != 0;
    const bool truncate = (flags & KAL_OPEN_TRUNCATE)  != 0;
    if (create && exclusive)  disposition = okw::file_create;
    else if (create && truncate) disposition = okw::file_overwrite_if;
    else if (create)          disposition = okw::file_open_if;
    else if (truncate)        disposition = okw::file_overwrite;
    else                      disposition = okw::file_open;

    const okw_u32 rights = okw::rights::of(root);
    const bool changes = (flags & (KAL_OPEN_WRITE | KAL_OPEN_CREATE | KAL_OPEN_TRUNCATE | KAL_OPEN_APPEND)) != 0;
    if (changes && (rights & okw::rights::read_only)) return kal_err_permission;
    if (!create && (rights & okw::rights::unchanging) && okw::rights::known_absent(root, name, len)) {
        asked(root, false, name, len);
        return kal_err_not_found;
    }
    void* h = nullptr;
    const long r = open_relative(root, name, len, access, disposition,
                                 okw::file_non_directory_file, &h);
    if (!okw::ok(r)) {
        if (okw::confine::inside_a_container()) okw::confine::trace("open status", static_cast<unsigned long>(r));   // TEMPORARY
        const int e = okw::refused(r, root);
        if (rights && (e == kal_err_not_found || e == kal_err_not_directory)) asked(root, false, name, len);
        return e;
    }
    if (rights) {
        if (changes) wrote(root, name, len);
        else okw::rights::note(root, 'r', name, len);
    }
    *out = kal_file{ okw::pack(h) };
    return kal_ok;
}

void okw_fs_close_dir(kal_dir d) {
    void* h = okw::unpack(d.h);
    if (!h) return;
    listings_end(d.h);
    okw::rights::forget(h);
    okw::retire(d.h); okw::NtClose(h);
}

void okw_fs_close_file(kal_file f) {
    void* h = file_handle(f);
    if (!h) return;
    if (okw::within_bound(h)) {
        AcquireSRWLockExclusive(&g_positional_lock);
        void* second = positional_handles()[okw::slot_of(h)];
        positional_handles()[okw::slot_of(h)] = nullptr;
        ReleaseSRWLockExclusive(&g_positional_lock);
        if (second) okw::NtClose(second);
    }
    okw::locks::forget(h);
    okw::retire(f.h); okw::NtClose(h);
}

// A file's stream is the file. The environment's handle is what openkal.stream
// holds here, so no conversion is required and none is performed --- which is a
// property of this implementation rather than of the specification.
kal_stream okw_fs_stream(kal_file f) {
    void* h = file_handle(f);
    return kal_stream{ h ? reinterpret_cast<kal_uintptr>(h) : 0u };
}

// The greatest length of a name this implementation accepts.
kal_uintptr kal_fs_max_name(void) { return okw::kMaxName - 1; }

int kal_fs_seek(kal_file f, kal_i64 offset, int whence, kal_u64* result) {
    void* h = file_handle(f);
    if (!h) return kal_err_invalid;
    LARGE_INTEGER distance{}; distance.QuadPart = offset;
    LARGE_INTEGER arrived{};
    DWORD method = FILE_BEGIN;
    if (whence == KAL_SEEK_CURRENT) method = FILE_CURRENT;
    else if (whence == KAL_SEEK_END) method = FILE_END;
    if (!SetFilePointerEx(h, distance, &arrived, method))
        return okw::translate_win32(GetLastError());
    if (result) *result = static_cast<kal_u64>(arrived.QuadPart);
    return kal_ok;
}

// TRANSFERS AT AN OFFSET (openkal 0.20), THROUGH A SECOND HANDLE.
//
// A transfer given an offset on a handle opened for sequential transfer --- which
// every file here is --- moves that handle's position to the end of the
// transfer, and the specification says the position is neither used nor moved.
// Keeping a position of this implementation's own instead would part it from
// the environment's, which the programs this one gives the file to share: a
// file given to a started program as its output is written there at the
// environment's position. So the file is opened a second time, relative to the
// first handle and with exactly its access (FileAccessInformation), when the
// first transfer at an offset needs it, and every transfer at an offset goes
// through that handle, whose position nothing observes. It is kept beside the
// first in a slot indexed as the generations are (src/handle.h), installed by
// one exchange, and closed with the file. A handle beyond the bound the slots
// cover is given a second handle for the one transfer.
//
// A FILE THAT NOBODY MAY OPEN AGAIN has no second handle: a file with no name is one (it has a name here, and shares
// it with nobody, `anonymous_file'). Its transfers at an offset are the first handle's, whose position is put back.
namespace {
void* open_second(void* h) {
    okw::io_status_block s{};
    unsigned long access = 0;
    const long q = okw::NtQueryInformationFile(h, &s, &access, sizeof access,
                                               okw::file_access_information_class);
    if (!okw::ok(q)) return nullptr;
    void* second = nullptr;
    const long r = open_relative(h, "", 0, access & ~static_cast<unsigned long>(SYNCHRONIZE),
                                 okw::file_open, okw::file_non_directory_file, &second);
    return okw::ok(r) ? second : nullptr;
}

struct positional {
    void* h = nullptr;
    bool  borrowed = false;     // a slot's, released with the file
    ~positional() { if (h && !borrowed) okw::NtClose(h); }
};

void positional_for(void* h, positional& p) {
    if (!okw::within_bound(h)) { p.h = open_second(h); return; }
    void* volatile* slot = &positional_handles()[okw::slot_of(h)];
    void* have = *slot;
    if (!have) {
        void* made = open_second(h);
        if (!made) return;
        AcquireSRWLockExclusive(&g_positional_lock);
        have = *slot;
        if (!have) { *slot = made; have = made; made = nullptr; }
        ReleaseSRWLockExclusive(&g_positional_lock);
        if (made) okw::NtClose(made);
    }
    p.h = have; p.borrowed = true;
}

// A range the first handle has locked is refused to the second, which is another holder to the system.
// The transfer is then the first's, and its position put back. A transfer without an offset that another
// context makes upon the file meanwhile would begin elsewhere; it holds the lock, and is one program. So it is
// with a file that has no second handle.
SRWLOCK_ g_own_position{};
struct first_handle {
    void* h;
    LARGE_INTEGER at{};
    explicit first_handle(void* file) : h(file) {
        AcquireSRWLockExclusive(&g_own_position);
        SetFilePointerEx(h, LARGE_INTEGER{}, &at, FILE_CURRENT);
    }
    ~first_handle() {
        SetFilePointerEx(h, at, nullptr, FILE_BEGIN);
        ReleaseSRWLockExclusive(&g_own_position);
    }
};
}  // namespace

kal_intptr kal_fs_read_at(kal_file f, void* buf, kal_uintptr len, kal_u64 offset) {
    void* h = file_handle(f);
    if (!h) return -kal_err_invalid;
    positional p;
    positional_for(h, p);
    OVERLAPPED ov{};
    ov.u.Offset = static_cast<DWORD>(offset);
    ov.u.OffsetHigh = static_cast<DWORD>(offset >> 32);
    const DWORD want = len > 0x7fffffffu ? 0x7fffffffu : static_cast<DWORD>(len);
    DWORD got = 0;
    if (!p.h || !ReadFile(p.h, buf, want, &got, &ov)) {
        DWORD err = p.h ? GetLastError() : 0;
        if (!p.h || (err == ERROR_LOCK_VIOLATION && okw::locks::held(h, offset, offset + want))) {
            const first_handle own(h);
            err = ReadFile(h, buf, want, &got, &ov) ? 0 : GetLastError();
        }
        if (err == ERROR_HANDLE_EOF) return 0;
        if (err != 0) return -okw::translate_win32(err);
    }
    return static_cast<kal_intptr>(got);
}

kal_intptr kal_fs_write_at(kal_file f, const void* buf, kal_uintptr len, kal_u64 offset) {
    void* h = file_handle(f);
    if (!h) return -kal_err_invalid;
    positional p;
    positional_for(h, p);
    const auto* b = static_cast<const unsigned char*>(buf);
    kal_uintptr done = 0;
    while (done < len) {
        const kal_u64 at = offset + done;
        OVERLAPPED ov{};
        ov.u.Offset = static_cast<DWORD>(at);
        ov.u.OffsetHigh = static_cast<DWORD>(at >> 32);
        const kal_uintptr want = len - done;
        const DWORD chunk = want > 0x7fffffffu ? 0x7fffffffu : static_cast<DWORD>(want);
        DWORD wrote = 0;
        if (!p.h || !WriteFile(p.h, b + done, chunk, &wrote, &ov)) {
            DWORD err = p.h ? GetLastError() : 0;
            if (!p.h || (err == ERROR_LOCK_VIOLATION && okw::locks::held(h, at, at + chunk))) {
                const first_handle own(h);
                err = WriteFile(h, b + done, chunk, &wrote, &ov) ? 0 : GetLastError();
            }
            if (err != 0) return done != 0 ? static_cast<kal_intptr>(done) : -okw::translate_win32(err);
        }
        if (wrote == 0) break;
        done += wrote;
    }
    return static_cast<kal_intptr>(done);
}

int kal_fs_truncate(kal_file f, kal_u64 size) {
    void* h = file_handle(f);
    if (!h) return kal_err_invalid;
    okw::io_status_block s{};
    okw::file_end_of_file_information info{ static_cast<okw_i64>(size) };
    // Through the object manager rather than through SetEndOfFile, which sets
    // the length to wherever the caller last positioned itself and would
    // therefore move a position the caller did not ask to move.
    const long r = okw::NtSetInformationFile(h, &s, &info, sizeof info,
                                             okw::file_end_of_file_information_class);
    return okw::ok(r) ? kal_ok : okw::translate_nt(r);
}

// AN ENQUIRY BY NAME IS ONE REQUEST WHERE THIS SYSTEM HAS ONE (0.19.0).
//
// Answered by opening the node, it is six: the open, four enquiries of the
// handle --- the basic and standard records, the index, the volume --- and the
// close. NtQueryInformationByName (Windows 10 1709) answers the record of all
// but the volume for a name, without a handle; Windows 11 24H2 adds a record
// that holds the volume's serial number as well. So:
//
//   FileStatBasicInformation   one request, everything;
//   FileStatInformation        one request where the identity is not wanted;
//                              two, with the base directory's volume, where the
//                              name is one component and so cannot lie on
//                              another volume; and otherwise the open below,
//                              because a name of several components may pass
//                              through a directory where another volume is
//                              mounted, whose serial is not the base's.
//
// Either record describes the node the name ends at and does not follow it: a
// node whose content is another name, asked about by a caller who wants it
// resolved, is asked about by opening. A volume that refuses the record is
// asked by opening; a system without the class is not asked again.
namespace {

volatile long long g_by_name = -1;   // -1 not asked; 0 none; 1 the stat record; 2 the basic one too
pfn_NtQueryInformationByName_ g_query_by_name = nullptr;

// ONE IDENTITY FOR A NODE, HOWEVER IT WAS REACHED (0.22.0).
//
// The identity's first word is the volume's serial number, and this system
// states that number twice. A handle is asked FileFsVolumeInformation, whose
// serial number is 32 bits; the record of Windows 11 24H2 (`volume_serial_number'
// above) is the 64 bits the file system keeps. Written into the identity as
// each came, the two differed for every file on such a system: a file opened
// and the same file asked about by name were two nodes. A caller that keys a
// table by identity --- a compiler's table of the files it has entered --- then
// held one file twice, and a lookup by name of a file it had opened missed
// (mcpp-language-server issue 86: clangd ended in its include analysis, on
// builds 26100 and 26200 and on no earlier one, which has not the record).
//
// The word a handle gives is the identity's, because it is what every system
// before 24H2 gave for a name too, and what a listing gives. How the 64 bits
// relate to the 32 is the file system's own affair and is not assumed here: a
// volume's two numbers are learned together, once, by opening a node of it ---
// the enquiry that was to be answered by name is answered by opening instead,
// as it is wherever the record is refused --- and every later enquiry of that
// volume is one request again.
struct volume_words { okw_u64 by_name; okw_u64 by_handle; };
constexpr int kVolumes = 32;
volume_words g_volumes[kVolumes];
int g_volume_count = 0;
SRWLOCK_ g_volume_lock{};

bool volume_of(okw_u64 by_name, okw_u64& by_handle) {
    bool found = false;
    AcquireSRWLockExclusive(&g_volume_lock);
    for (int i = 0; i < g_volume_count; ++i)
        if (g_volumes[i].by_name == by_name) { by_handle = g_volumes[i].by_handle; found = true; break; }
    ReleaseSRWLockExclusive(&g_volume_lock);
    return found;
}

// A node of the volume was opened: its handle's word is the one the record's
// stands for. A table that is full learns nothing more, and the volumes beyond
// it are answered by opening every time, which is correct and slower.
void learn_volume(okw_u64 by_name, void* h) {
    struct { okw::file_fs_volume_information info; wchar_t label_tail[128]; } volume{};
    okw::io_status_block s{};
    const long rv = okw::NtQueryVolumeInformationFile(h, &s, &volume, sizeof volume,
                                                      okw::fs_volume_information_class);
    if (!(okw::ok(rv) || rv == okw::status_buffer_overflow)) return;
    AcquireSRWLockExclusive(&g_volume_lock);
    bool known = false;
    for (int i = 0; i < g_volume_count; ++i) if (g_volumes[i].by_name == by_name) known = true;
    if (!known && g_volume_count < kVolumes)
        g_volumes[g_volume_count++] = { by_name, static_cast<okw_u64>(volume.info.serial_number) };
    ReleaseSRWLockExclusive(&g_volume_lock);
}


// kal_ok or a kal_err when answered; 1 when the node is to be opened instead.
// `learn' is set, with the record's word for the volume, when the node is to
// be opened because that word's counterpart is not yet known.
int info_by_name(void* root, const char* name, kal_uintptr len, kal_uintptr flags, kal_u32 wanted,
                 kal_node_info* out, bool& absent, bool& learn, okw_u64& volume_by_name) {
    long long have = okw::atomic::load(&g_by_name);
    if (have < 0) {
        g_query_by_name = reinterpret_cast<pfn_NtQueryInformationByName_>(
            okw::system_function(L"ntdll.dll", "NtQueryInformationByName"));
        have = g_query_by_name ? 2 : 0;
        okw::atomic::store(&g_by_name, have);
    }
    if (have == 0) return 1;
    okw::wide_name w(name, len);
    if (!w.ok) return 1;
    okw::object_attributes attrs{};
    attrs.length = sizeof attrs;
    attrs.root_directory = root;
    attrs.object_name = &w.string;
    attrs.attributes = okw::obj_case_insensitive;
    okw::io_status_block status{};
    file_stat_basic_information b{};
    bool basic = false;
    long r = 0;
    if (have == 2) {
        r = g_query_by_name(&attrs, &status, &b, sizeof b, file_stat_basic_information_class);
        if (r == static_cast<long>(0xC0000003) || r == okw::status_not_implemented) {
            okw::atomic::store(&g_by_name, 1);    // this system has not the class
        } else if (okw::ok(r)) {
            basic = true;
        } else if (!class_refused(r)) {
            const int e = okw::translate_nt(r);
            if (e == kal_err_not_found || e == kal_err_not_directory) { absent = true; return kal_ok; }
            return 1;
        }
    }
    if (!basic) {
        file_stat_information st{};
        r = g_query_by_name(&attrs, &status, &st, sizeof st, file_stat_information_class);
        if (!okw::ok(r)) {
            if (class_refused(r)) return 1;
            const int e = okw::translate_nt(r);
            if (e == kal_err_not_found || e == kal_err_not_directory) { absent = true; return kal_ok; }
            return 1;
        }
        b.file_id = st.file_id; b.last_write_time = st.last_write_time; b.change_time = st.change_time; b.end_of_file = st.end_of_file;
        b.attributes = st.attributes; b.reparse_tag = st.reparse_tag;
    }
    const int kind = kind_of(b.attributes, b.reparse_tag);
    if (kind == kal_node_link && (!(flags & KAL_FS_NO_RESOLVE) || b.reparse_tag == IO_REPARSE_TAG_MOUNT_POINT)) return 1;
    // The volume's serial number, where the record did not give it.
    bool one_component = true;
    for (kal_uintptr i = 0; i < len; ++i) if (name[i] == '/' || name[i] == '\\') one_component = false;
    okw_u64 serial = 0;
    bool have_serial = false;
    if (basic && (wanted & KAL_INFO_IDENTITY)) {
        volume_by_name = static_cast<okw_u64>(b.volume_serial_number);
        if (!volume_of(volume_by_name, serial)) { learn = true; return 1; }
        have_serial = true;
    }
    if (!basic && (wanted & KAL_INFO_IDENTITY)) {
        if (!one_component) return 1;
        struct { okw::file_fs_volume_information info; wchar_t label_tail[128]; } volume{};
        okw::io_status_block vs{};
        const long rv = okw::NtQueryVolumeInformationFile(root, &vs, &volume, sizeof volume,
                                                          okw::fs_volume_information_class);
        have_serial = okw::ok(rv) || rv == okw::status_buffer_overflow;
        serial = volume.info.serial_number;
    }
    const kal_u32 self = out->self_size;
    kal_node_info v{};
    v.self_size   = self;
    v.present     = KAL_INFO_KIND | KAL_INFO_SIZE | KAL_INFO_MODIFIED | KAL_INFO_WRITABLE;
    v.size        = static_cast<kal_u64>(b.end_of_file);
    v.modified_ns = to_nanoseconds(b.last_write_time);
    v.kind = kind;
    v.writable = (b.attributes & FILE_ATTRIBUTE_READONLY) ? 0 : 1;
    if (have_serial && b.file_id != 0 && (wanted & KAL_INFO_IDENTITY)) {
        v.identity[0] = serial;
        v.identity[1] = static_cast<kal_u64>(b.file_id);
        v.present |= KAL_INFO_IDENTITY;
    }
    changed(v, b.change_time, wanted);
    put_bytes(out, &v, self < sizeof v ? self : static_cast<kal_u32>(sizeof v));
    return kal_ok;
}
}  // namespace

int kal_fs_info(kal_dir base, const char* name, kal_uintptr len,
                kal_uintptr flags, kal_u32 wanted, kal_node_info* out) {
    const okw::directory root(base.h);
    if (!root || !info_ok(out) || !okw::acceptable(name, len)) return kal_err_invalid;
    okw::etc::before(root);
    const okw_u32 rights = okw::rights::of(root);
    if ((rights & okw::rights::unchanging) && okw::rights::known_absent(root, name, len)) {
        asked(root, false, name, len);
        fill_absent(out);
        return kal_ok;
    }
    bool learn = false;
    okw_u64 volume_by_name = 0;
    {
        bool absent = false;
        // Without a handle this system follows what leads to the last part.
        const int e = rights & okw::rights::unled ? 1 : info_by_name(root, name, len, flags, wanted, out, absent, learn, volume_by_name);
        if (e != 1) {
            if (absent) fill_absent(out);
            if (e == kal_ok && rights) asked(root, !absent, name, len);
            return e;
        }
    }
    void* h = nullptr;
    // RESOLVES BY DEFAULT, SO THAT ASKING AND OPENING ANSWER THE SAME QUESTION.
    // Without FILE_OPEN_REPARSE_POINT this environment follows the node to what
    // it finally refers to, which is what `kal_fs_open' does; with it, the node
    // itself is opened and reported.
    const unsigned long options = okw::file_open_for_backup_intent
        | ((flags & KAL_FS_NO_RESOLVE) ? okw::file_open_reparse_point : 0u);
    long r = open_relative(root, name, len, FILE_READ_ATTRIBUTES,
                           okw::file_open, options, &h);
    // One that no open reaches is described all the same, opened as itself; where a link led to it
    // that is the link, and what the name refers to is neither a file nor a directory.
    // Beneath a handle whose names lead nowhere the same is found of a link, whose target is not told (0.24.12).
    const bool unled = (rights & okw::rights::unled) != 0;
    const bool unreached = r == okw::status_reparse_tag_not_handled || (unled && r == okw::status_reparse_point_encountered && !(flags & KAL_FS_NO_RESOLVE));
    if (unreached) r = open_relative(root, name, len, FILE_READ_ATTRIBUTES, okw::file_open, options | okw::file_open_reparse_point, &h);
    if (!okw::ok(r)) {
        // Clause 7.7: a name that does not exist is an answer, not a failure. A
        // caller that asks what a name refers to has been answered when told
        // that it refers to nothing --- and so is a node whose content names
        // something absent, when the enquiry resolves.
        const int e = okw::refused(r, root);
        if (e == kal_err_not_found || e == kal_err_not_directory) {
            if (rights) asked(root, false, name, len);
            fill_absent(out);
            return kal_ok;
        }
        return e;
    }
    if (rights) asked(root, true, name, len);
    // The node the name ends at, opened as the record described it (a link was
    // sent here before its volume was looked at): its volume is the record's.
    if (learn) learn_volume(volume_by_name, h);
    int e = fill(h, wanted, out);
    // What is described of a mounted volume is the directory it holds, however it is asked for.
    if (e == kal_ok && (flags & KAL_FS_NO_RESOLVE) && !unreached && out->kind == kal_node_directory && tag_of(h) == IO_REPARSE_TAG_MOUNT_POINT) {
        void* held = nullptr;
        if (okw::ok(open_relative(root, name, len, FILE_READ_ATTRIBUTES, okw::file_open, okw::file_open_for_backup_intent, &held))) {
            e = fill(held, wanted, out);
            okw::NtClose(held);
        }
    }
    okw::NtClose(h);
    if (e == kal_ok && unreached && out->kind == kal_node_link) {
        if (unled) { fill_absent(out); return kal_err_permission; }
        out->kind = kal_node_other;
    }
    return e;
}

int kal_fs_file_info(kal_file f, kal_u32 wanted, kal_node_info* out) {
    void* h = file_handle(f);
    if (!h || !info_ok(out)) return kal_err_invalid;
    return fill(h, wanted, out);
}

int kal_fs_set_modified(kal_file f, kal_u64 modified_ns) {
    void* h = file_handle(f);
    if (!h) return kal_err_invalid;
    okw::file_basic_information basic{};
    // Every field of this record is a time, and this environment reads a zero
    // as "leave that one alone". So one field is written and the record says
    // nothing about the other three, which is what the interface asked for.
    basic.last_write_time =
        static_cast<okw_i64>(modified_ns / 100ull + kEpochDifference);
    okw::io_status_block iosb{};
    const long r = okw::NtSetInformationFile(h, &iosb, &basic, sizeof basic,
                                             okw::file_basic_information_class);
    return okw::ok(r) ? kal_ok : okw::translate_nt(r);
}

// The modification time of a NAME, including a directory. Version 0.10.
//
// AND THE OPEN IS NOT `kal_fs_open''S. That one names `FILE_NON_DIRECTORY_FILE'
// --- correctly, since it opens a FILE --- and a directory is exactly what this
// declaration exists to reach. Opening for the attribute alone also means a
// caller need not be able to write the contents to stamp them, which is what
// `utimensat' means everywhere else.
int kal_fs_set_modified_at(kal_dir base, const char* name, kal_uintptr len,
                           kal_u64 modified_ns) {
    const okw::directory root(base.h);
    if (!root || !okw::acceptable(name, len)) return kal_err_invalid;
    if (refused_write(root)) return kal_err_permission;

    void* h = nullptr;
    const long r = open_relative(root, name, len, FILE_WRITE_ATTRIBUTES,
                                 okw::file_open,
                                 okw::file_open_for_backup_intent, &h);
    if (!okw::ok(r)) return okw::refused(r, root);

    okw::file_basic_information basic{};
    basic.last_write_time =
        static_cast<okw_i64>(modified_ns / 100ull + kEpochDifference);
    okw::io_status_block iosb{};
    const long w = okw::NtSetInformationFile(h, &iosb, &basic, sizeof basic,
                                             okw::file_basic_information_class);
    okw::NtClose(h);
    if (!okw::ok(w)) return okw::translate_nt(w);
    wrote(root, name, len);
    return kal_ok;
}

// Whether a NAME's node may be started, version 0.13.
//
// Not claimed here. This system decides whether an image may be started from
// its form at the moment it is started (kal_process_spawn, through
// CreateProcessW) rather than from a property a volume records; NTFS and the
// FAT family have no such record, and inventing one here would be a
// simulation clause 3.1 forbids rather than an answer this environment gives.
// KAL_FS_PROP_EXECUTABLE is therefore never in kal_fs_props, and every valid
// request is refused with kal_err_not_supported, which is what the header
// states for an implementation that does not claim the position.
//
// The arguments are still validated: an invalid directory or an unacceptable
// name is kal_err_invalid, exactly as the operations beside this one refuse
// them, before the volume is asked whether it could perform the rest.
int kal_fs_set_executable_at(kal_dir base, const char* name, kal_uintptr len,
                             int) {
    const okw::directory root(base.h);
    if (!root || !okw::acceptable(name, len)) return kal_err_invalid;
    return kal_err_not_supported;
}

// WHETHER A NODE MAY BE WRITTEN is one of its attributes on every volume of this system. `was' is whether it might be. An
// emulator of this system records it of files alone and says nothing of it, so what came of it is looked at.
static long record_writable(void* h, bool writable, bool& was) {
    constexpr auto only_read = static_cast<unsigned long>(FILE_ATTRIBUTE_READONLY);
    okw::file_basic_information basic{};
    okw::io_status_block s{};
    const auto ask = [&] { return okw::NtQueryInformationFile(h, &s, &basic, sizeof basic, okw::file_basic_information_class); };
    long r = ask();
    if (!okw::ok(r)) return r;
    was = (basic.attributes & only_read) == 0;
    if (was == writable) return r;
    okw::file_basic_information next{};    // a time of zero is left as it is
    next.attributes = writable ? basic.attributes & ~only_read : basic.attributes | only_read;
    if (next.attributes == 0) next.attributes = FILE_ATTRIBUTE_NORMAL;    // the word for none
    r = okw::NtSetInformationFile(h, &s, &next, sizeof next, okw::file_basic_information_class);
    if (okw::ok(r)) r = ask();
    return okw::ok(r) && ((basic.attributes & only_read) == 0) != writable ? okw::status_not_supported : r;
}

// A node opened to have its attributes changed. The emulator opens the file itself to be written for that right, which is
// what the attribute refuses, and changes them through a handle without it; this system then refuses the change.
static long open_to_record(void* root, const char* name, kal_uintptr len, unsigned long options, void** h) {
    const long r = open_relative(root, name, len, FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES | SYNCHRONIZE, okw::file_open, options, h);
    return r != okw::status_access_denied ? r : open_relative(root, name, len, FILE_READ_ATTRIBUTES | SYNCHRONIZE, okw::file_open, options, h);
}

// The same of a NAME's node, version 0.27.6 of openkal. A directory is recorded as a file is, and its names are made and
// removed whatever is recorded: this system does not heed it there. Resolves, as the enquiry does.
int kal_fs_set_writable_at(kal_dir base, const char* name, kal_uintptr len, int writable) {
    const okw::directory root(base.h);
    if (!root || !okw::acceptable(name, len)) return kal_err_invalid;
    if ((kal_fs_props(base) & KAL_FS_PROP_WRITABLE) == 0) return kal_err_not_supported;
    if (refused_write(root)) return kal_err_permission;

    void* h = nullptr;
    const long r = open_to_record(root, name, len, okw::file_open_for_backup_intent, &h);
    if (!okw::ok(r)) return okw::refused(r, root);
    bool was = false;
    const long w = record_writable(h, writable != 0, was);
    okw::NtClose(h);
    if (!okw::ok(w)) return okw::translate_nt(w);
    wrote(root, name, len);
    return kal_ok;
}

// --- exclusion upon a range of a file ---------------------------------------
//
// THIS SYSTEM EXCLUDES PER HANDLE, WHICH IS WHAT openkal STATES. The other
// two kernels carry an older form held by the PROCESS and have to reach past it;
// here there is nothing to reach past. What it does not have is that a later lock
// takes the place of an earlier one; src/locks.h keeps that.
//
// AND THIS SYSTEM'S EXCLUSION IS MANDATORY RATHER THAN ADVISORY: a write that
// crosses a locked range is refused by the system, where elsewhere it is refused
// only to a program that asked. That is a difference a caller can observe, and
// it is the environment's own; nothing here can or should simulate the weaker
// one. A transfer at an offset is made through a second handle (above), which
// the system refuses in a range that the first has locked; it is then made
// through the first (`kal_fs_read_at').
//
// openkal spells "to the end, however far that comes to be" as zero; this system
// takes a count, so the greatest offset a file has stands for it.
static okw_u64 end_of(kal_u64 start, kal_u64 len) {
    constexpr okw_u64 last = 0x7fffffffffffffffull;
    return len == 0 || start > last || len > last - start ? last : start + len;
}

int kal_fs_lock(kal_file f, kal_u64 start, kal_u64 len, kal_uintptr mode) {
    const bool shared    = (mode & KAL_LOCK_SHARED)    != 0;
    const bool exclusive = (mode & KAL_LOCK_EXCLUSIVE) != 0;
    const bool wait      = (mode & KAL_LOCK_WAIT)      != 0;
    const bool asks      = (mode & KAL_LOCK_ASK)       != 0;
    void* h = file_handle(f);
    const okw_u64 to = end_of(start, len);
    if (!h || start >= to || shared == exclusive || (asks && wait)) return kal_err_invalid;
    return asks ? okw::locks::ask(h, start, to, exclusive) : okw::locks::take(h, start, to, exclusive, wait);
}

int kal_fs_unlock(kal_file f, kal_u64 start, kal_u64 len) {
    void* h = file_handle(f);
    const okw_u64 to = end_of(start, len);
    if (!h || start >= to) return kal_err_invalid;
    return okw::locks::give_back(h, start, to);
}

// The names a directory holds, committed, is not offered (openkal 0.27.6, clause 7.30). This
// system writes a directory's changes into its log when it will. `FlushFileBuffers' is
// documented for a file and for a volume, the second for an administrator; upon a directory
// opened to be written it succeeds, and nothing says what that promises. The rename that
// returns when it is on the disk (MOVEFILE_WRITE_THROUGH) says nothing of a name that was
// made. KAL_FS_PROP_DURABLE_NAMES is not claimed.
int kal_fs_flush_dir(kal_dir d) {
    const okw::directory h(d.h);
    return h ? kal_err_not_supported : kal_err_invalid;
}

// How much the volume holds, in bytes.
//
// `available' AND NOT `total free'. This system reports the units this
// CALLER may use, which is the question openkal asks; a quota makes the two
// differ and the larger of them is not an answer a program can act upon.
int kal_fs_capacity(kal_dir d, kal_u64* total, kal_u64* available) {
    const okw::directory h(d.h);
    if (!h) return kal_err_invalid;

    okw::io_status_block s{};
    okw::file_fs_size_information info{};
    const long r = okw::NtQueryVolumeInformationFile(h, &s, &info, sizeof info,
                                                     okw::fs_size_information_class);
    if (!okw::ok(r)) return okw::translate_nt(r);

    const kal_u64 unit = static_cast<kal_u64>(info.sectors_per_unit)
                       * static_cast<kal_u64>(info.bytes_per_sector);
    if (total)     *total     = static_cast<kal_u64>(info.total_allocation_units) * unit;
    if (available) *available = static_cast<kal_u64>(info.available_allocation_units) * unit;
    return kal_ok;
}

int kal_fs_mkdir(kal_dir base, const char* name, kal_uintptr len) {
    const okw::directory root(base.h);
    if (!root || !okw::acceptable(name, len)) return kal_err_invalid;
    if (refused_write(root)) return kal_err_permission;
    void* h = nullptr;
    const long r = open_relative(root, name, len, FILE_LIST_DIRECTORY,
                                 okw::file_create, okw::file_directory_file, &h);
    if (!okw::ok(r)) return okw::refused(r, root);
    okw::NtClose(h);
    wrote(root, name, len);
    return kal_ok;
}

// WHETHER A FILE MAY BE WRITTEN IS NO PART OF WHETHER ITS NAME IS REMOVED OR
// GIVEN TO ANOTHER (0.24.6): the name is the directory's, as on the other two
// systems. This one refuses both for a file recorded as only to be read, unless
// it is told to pass over that; a volume or a system that does not know the
// flag refuses it, and the record is then taken back first. Measured: git writes
// its objects so, and no program above this one could remove a repository.
enum class record { taken_back, none, kept };   // the record is gone now; there was none; it could not be taken back
static record made_writable(void* root, const char* name, kal_uintptr len) {
    void* h = nullptr;
    if (!okw::ok(open_to_record(root, name, len, okw::file_open_reparse_point | okw::file_open_for_backup_intent, &h))) return record::kept;
    bool was = false;
    const long r = record_writable(h, true, was);
    okw::NtClose(h);
    return !okw::ok(r) ? record::kept : was ? record::none : record::taken_back;
}

// WHETHER A FILE CANNOT BE REPLACED BECAUSE IT IS HELD (0.24.12). A rename that meets such a file answers
// STATUS_ACCESS_DENIED, as for one this user may not replace; asked for itself, the first is a violation of
// its sharing. One that runs is shared for a removal and not for writing.
static bool held_by_another(void* root, const char* name, kal_uintptr len) {
    static constexpr unsigned long asked_for[] = { DELETE, FILE_WRITE_DATA };
    for (const unsigned long access : asked_for) {
        void* h = nullptr;
        const long r = open_relative(root, name, len, access, okw::file_open, okw::file_open_reparse_point | okw::file_open_for_backup_intent, &h);
        if (okw::ok(r)) okw::NtClose(h);
        if (r == okw::status_sharing_violation || r == okw::status_delete_pending) return true;
    }
    return false;
}

int kal_fs_remove(kal_dir base, const char* name, kal_uintptr len) {
    const okw::directory root(base.h);
    if (!root || !okw::acceptable(name, len)) return kal_err_invalid;
    if (refused_write(root)) return kal_err_permission;
    void* h = nullptr;
    // One operation removes a name, and this environment distinguishes two
    // kinds of name where the interface does not, so neither kind is asked for.
    //
    // THE NAME, NOT WHAT IT LEADS TO. Opened without `file_open_reparse_point'
    // a link is followed, so removing a link to a file removed the FILE and
    // left the link, and a link to a directory could not be removed at all ---
    // measured since links are made (0.13): a C++ program's `remove_all' of a
    // directory holding one failed on Windows alone.
    const long r = open_relative(root, name, len, DELETE, okw::file_open,
                                 okw::file_open_reparse_point | okw::file_open_for_backup_intent, &h);
    if (!okw::ok(r)) return okw::refused(r, root);
    // AT ONCE, ALTHOUGH ANOTHER HANDLE HOLDS THE FILE (clause 7.14). The
    // disposition this system sets by default defers the removal to the last
    // close, and until then the name stays and refuses every open: measured, a
    // C++ program in an ok image could not `remove_all' a directory holding
    // its own lock file, and the same program built for this system could,
    // because its standard library asks for POSIX semantics. The extended
    // record asks for them here; a volume or a system without the class answers
    // with a refusal of the class, and the default disposition is then set,
    // which is what `kal_fs_props' reports for that volume.
    const auto dispose = [&] {
        okw::io_status_block s{};
        okw::file_disposition_information_ex ex{ okw::file_disposition_delete | okw::file_disposition_posix_semantics
                                                 | okw::file_disposition_ignore_readonly };
        long d = okw::NtSetInformationFile(h, &s, &ex, sizeof ex, okw::file_disposition_information_ex_class);
        if (class_refused(d)) {
            ex.flags &= ~okw::file_disposition_ignore_readonly;
            d = okw::NtSetInformationFile(h, &s, &ex, sizeof ex, okw::file_disposition_information_ex_class);
        }
        if (class_refused(d)) {
            okw::file_disposition_information info{ 1 };
            d = okw::NtSetInformationFile(h, &s, &info, sizeof info, okw::file_disposition_information_class);
        }
        return d;
    };
    long d = dispose();
    // Refused for that record, or, where there is none, for a program that runs from the file: held (0.24.12).
    bool runs = false;
    if (d == okw::status_cannot_delete) {
        const record was = made_writable(root, name, len);
        if (was == record::taken_back) d = dispose();
        runs = was == record::none;
    }
    okw::NtClose(h);
    if (runs) return kal_err_again;
    if (!okw::ok(d)) return okw::translate_nt(d);
    wrote(root, name, len);
    return kal_ok;
}

// WHO MAY USE THE FILE THAT TAKES ANOTHER'S NAME (0.24.12, KAL_RENAME_KEEP_ACCESS) is in its security descriptor: its
// owner and the list of who may do what. The list goes to the new file whole, with whether the directory's own may
// be added to it; the owner only where it is another, since an ordinary user gives a file to nobody else and is
// then refused. `h' is the new file, opened to have its list changed; `was' the one that has the name.
static long carry_access(void* h, void* was) {
    constexpr unsigned long both = okw::owner_security_information | okw::dacl_security_information;
    struct descriptor {
        unsigned char* at = nullptr;
        unsigned long  size = 0;
        long read(void* of) {
            unsigned long needed = 0;
            long r = okw::NtQuerySecurityObject(of, both, nullptr, 0, &needed);
            if (okw::ok(r) || needed == 0) return okw::ok(r) ? static_cast<long>(0xC0000079) /* INVALID_SECURITY_DESCR */ : r;
            at = static_cast<unsigned char*>(kal_alloc(needed, 8));
            if (at == nullptr) return static_cast<long>(0xC0000017);   // STATUS_NO_MEMORY
            size = needed;
            return okw::NtQuerySecurityObject(of, both, at, size, &needed);
        }
        ~descriptor() { if (at) kal_free(at, size, 8); }
        // The descriptor is one block: a revision, two bytes, the control word's two, and the places of its parts.
        unsigned short& control() { return *reinterpret_cast<unsigned short*>(at + 2); }
        const unsigned char* owner() const {
            const unsigned long place = *reinterpret_cast<const unsigned long*>(at + 4);
            return place == 0 || place + 8 > size ? nullptr : at + place;
        }
    } had, has;
    if (const long r = had.read(was); !okw::ok(r)) return r;
    if (const long r = has.read(h); !okw::ok(r)) return r;
    const unsigned char* const theirs = had.owner();
    const unsigned char* const ours = has.owner();
    bool same = theirs != nullptr && ours != nullptr && theirs[1] == ours[1];   // how many parts the name has
    for (int i = 0; same && i < 8 + 4 * theirs[1]; ++i) same = theirs[i] == ours[i];
    constexpr unsigned short inherits_asked = 0x0100, inherited = 0x0400, alone = 0x1000;   // SE_DACL_*
    const unsigned long about = okw::dacl_security_information | (same ? 0u : okw::owner_security_information)
                              | ((had.control() & alone) ? okw::protected_dacl_security_information : okw::unprotected_dacl_security_information);
    if (had.control() & inherited) had.control() = static_cast<unsigned short>(had.control() | inherits_asked);
    return okw::NtSetSecurityObject(h, about, had.at);
}

// `h' is asked to be as the file is that has the name `b', where a file has it.
static long keep_access(void* h, void* root, const char* b, kal_uintptr blen) {
    void* was = nullptr;
    const long r = open_relative(root, b, blen, READ_CONTROL_ | FILE_READ_ATTRIBUTES, okw::file_open,
                                 okw::file_open_reparse_point | okw::file_open_for_backup_intent, &was);
    if (r == static_cast<long>(0xC0000034) /* OBJECT_NAME_NOT_FOUND */) return 0;
    if (!okw::ok(r)) return r;
    kal_node_info one{}, other{};
    one.self_size = other.self_size = sizeof one;
    const bool files = fill(was, KAL_INFO_KIND, &one) == kal_ok && fill(h, KAL_INFO_KIND, &other) == kal_ok
                    && one.kind == kal_node_file && other.kind == kal_node_file;
    const long done = files ? carry_access(h, was) : 0;
    okw::NtClose(was);
    return done;
}

static int rename_with(kal_dir from, const char* a, kal_uintptr alen,
                       kal_dir to, const char* b, kal_uintptr blen, bool replace, bool keep = false) {
    const okw::directory source_root(from.h), target_root(to.h);
    if (!source_root || !target_root) return kal_err_invalid;
    if (!okw::acceptable(a, alen) || !okw::acceptable(b, blen)) return kal_err_invalid;
    if (refused_write(source_root) || refused_write(target_root)) return kal_err_permission;

    // The system goes through the parts of the new name by itself.
    const okw::held_parts parts(target_root, b, blen);
    if (!okw::ok(parts.status())) return okw::refused(parts.status(), target_root);

    void* h = nullptr;
    // The name is renamed, a link included, never what it leads to.
    constexpr unsigned long options = okw::file_open_reparse_point | okw::file_open_for_backup_intent;
    const unsigned long access = DELETE | SYNCHRONIZE | (keep ? READ_CONTROL_ | WRITE_DAC_ | FILE_READ_ATTRIBUTES : 0u);
    long r = open_relative(source_root, a, alen, access | (keep ? WRITE_OWNER_ : 0u), okw::file_open, options, &h);
    // The owner is changed only where it is another's; a user who may not is refused then.
    if (keep && r == okw::status_access_denied) r = open_relative(source_root, a, alen, access, okw::file_open, options, &h);
    if (!okw::ok(r)) return okw::refused(r, source_root);
    if (keep) {
        const long k = keep_access(h, target_root, b, blen);
        if (!okw::ok(k)) {
            okw::NtClose(h);
            // An owner this user may not name is the same refusal as any other.
            return k == static_cast<long>(0xC000005A) /* INVALID_OWNER */ || k == static_cast<long>(0xC0000061) /* PRIVILEGE_NOT_HELD */
                 ? static_cast<int>(kal_err_permission) : okw::refused(k, target_root);
        }
    }

    okw::wide_name w(b, blen);
    if (!w.ok) { okw::NtClose(h); return kal_err_invalid; }

    // The renaming record carries the name inline. It is obtained rather than
    // kept in static storage, because static storage shared between execution
    // contexts would make two concurrent renames one.
    const kal_uintptr storage_bytes = sizeof(okw::file_rename_information)
                                    + okw::kMaxName * sizeof(wchar_t);
    auto* info = static_cast<okw::file_rename_information*>(
        kal_alloc(storage_bytes, alignof(okw::file_rename_information)));
    if (!info) { okw::NtClose(h); return kal_err_no_memory; }
    // A RENAME THAT DOES NOT REPLACE (0.17) is the same record with this one
    // field clear: the object manager refuses with a name collision and changes
    // nothing, on every format that renames at all.
    //
    // THE FILE REPLACED MAY BE OPEN (0.24.6, clause 7.14): the extended class
    // asks for the semantics a removal asks for above, and the plain one
    // refuses such a file. A volume without the class is given the plain one.
    info->flags = okw::file_rename_posix_semantics
                | (replace ? okw::file_rename_replace_if_exists | okw::file_rename_ignore_readonly : 0u);
    info->root_directory = target_root;
    info->file_name_length = w.string.length;
    for (unsigned i = 0; i < w.string.length / 2; ++i) info->file_name[i] = w.buffer[i];

    okw::io_status_block s{};
    const auto bytes = static_cast<unsigned long>(sizeof(okw::file_rename_information) + w.string.length);
    const auto rename = [&](unsigned long flags) {
        info->flags = flags;
        long r = okw::NtSetInformationFile(h, &s, info, bytes, okw::file_rename_information_ex_class);
        if (class_refused(r) && (flags & okw::file_rename_ignore_readonly) != 0) {
            info->flags = flags & ~static_cast<unsigned long>(okw::file_rename_ignore_readonly);
            r = okw::NtSetInformationFile(h, &s, info, bytes, okw::file_rename_information_ex_class);
        }
        if (class_refused(r)) {
            info->flags = 0;
            info->replace_if_exists = replace ? 1 : 0;
            r = okw::NtSetInformationFile(h, &s, info, bytes, okw::file_rename_information_class);
        }
        return r;
    };
    const unsigned long flags = info->flags;
    long n = rename(flags);
    if (replace && n == okw::status_access_denied && made_writable(target_root, b, blen) == record::taken_back) n = rename(flags);
    if (replace && n == okw::status_access_denied && held_by_another(target_root, b, blen)) n = okw::status_sharing_violation;
    okw::NtClose(h);
    kal_free(info, storage_bytes, alignof(okw::file_rename_information));
    if (!replace && n == static_cast<long>(0xC0000035) /* STATUS_OBJECT_NAME_COLLISION */)
        return kal_err_exists;
    if (!okw::ok(n)) return okw::translate_nt(n);
    wrote(source_root, a, alen);
    wrote(target_root, b, blen);
    return kal_ok;
}

int kal_fs_rename(kal_dir from, const char* a, kal_uintptr alen,
                  kal_dir to, const char* b, kal_uintptr blen) {
    return rename_with(from, a, alen, to, b, blen, true);
}

// A SECOND NAME FOR A FILE (0.25) is the link record, which has the rename
// record's layout: the file is opened by its name without following a final
// link, as `CreateHardLinkW' opens it, and given `b' beside `to'. A directory is
// answered before the call, because the object manager's refusal names a
// different condition; a name on another volume is STATUS_NOT_SAME_DEVICE,
// which this interface states as an operation the pair cannot perform.
int kal_fs_hard_link(kal_dir from, const char* a, kal_uintptr alen,
                     kal_dir to, const char* b, kal_uintptr blen) {
    const okw::directory source_root(from.h), target_root(to.h);
    if (!source_root || !target_root) return kal_err_invalid;
    if (!okw::acceptable(a, alen) || !okw::acceptable(b, blen)) return kal_err_invalid;
    if ((kal_fs_props(to) & KAL_FS_PROP_HARD_LINKS) == 0) return kal_err_not_supported;
    if (refused_write(target_root)) return kal_err_permission;
    const okw::held_parts parts(target_root, b, blen);
    if (!okw::ok(parts.status())) return okw::refused(parts.status(), target_root);

    void* h = nullptr;
    const long r = open_relative(source_root, a, alen, FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES | SYNCHRONIZE,
                                 okw::file_open, okw::file_open_reparse_point | okw::file_open_for_backup_intent, &h);
    if (!okw::ok(r)) return okw::refused(r, source_root);
    {
        okw::file_basic_information basic{};
        okw::io_status_block s{};
        if (okw::ok(okw::NtQueryInformationFile(h, &s, &basic, sizeof basic, okw::file_basic_information_class))
            && (basic.attributes & FILE_ATTRIBUTE_DIRECTORY) != 0
            && (basic.attributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0) {
            okw::NtClose(h);
            return kal_err_is_directory;
        }
    }

    okw::wide_name w(b, blen);
    if (!w.ok) { okw::NtClose(h); return kal_err_invalid; }
    const kal_uintptr storage_bytes = sizeof(okw::file_rename_information)
                                    + okw::kMaxName * sizeof(wchar_t);
    auto* info = static_cast<okw::file_rename_information*>(
        kal_alloc(storage_bytes, alignof(okw::file_rename_information)));
    if (!info) { okw::NtClose(h); return kal_err_no_memory; }
    info->flags = 0;
    info->root_directory = target_root;
    info->file_name_length = w.string.length;
    for (unsigned i = 0; i < w.string.length / 2; ++i) info->file_name[i] = w.buffer[i];

    okw::io_status_block s{};
    const long n = okw::NtSetInformationFile(
        h, &s, info, static_cast<unsigned long>(sizeof(okw::file_rename_information)
                                                + w.string.length),
        okw::file_link_information_class);
    okw::NtClose(h);
    kal_free(info, storage_bytes, alignof(okw::file_rename_information));
    if (n == static_cast<long>(0xC0000035) /* STATUS_OBJECT_NAME_COLLISION */) return kal_err_exists;
    if (!okw::ok(n)) return okw::translate_nt(n);
    wrote(target_root, b, blen);
    return kal_ok;
}

int kal_fs_rename_flags(kal_dir from, const char* a, kal_uintptr alen,
                        kal_dir to, const char* b, kal_uintptr blen, kal_uintptr flags) {
    if (flags != 0 && flags != KAL_RENAME_NO_REPLACE && flags != KAL_RENAME_KEEP_ACCESS) return kal_err_invalid;
    const bool keep = flags == KAL_RENAME_KEEP_ACCESS;
    if (keep && okw::is_open_directory(to.h) && (kal_fs_props(to) & KAL_FS_PROP_RENAME_KEEP_ACCESS) == 0) return kal_err_not_supported;
    return rename_with(from, a, alen, to, b, blen, flags != KAL_RENAME_NO_REPLACE, keep);
}

int kal_fs_list_begin(kal_dir d, kal_uintptr* iter) {
    const okw::directory root(d.h);
    if (!root || iter == nullptr) return kal_err_invalid;
    okw::etc::before(root);
    void* own = nullptr;
    okw::wide_name empty("", 0);
    okw::object_attributes attrs{};
    attrs.length = sizeof attrs;
    attrs.root_directory = root;
    attrs.object_name = &empty.string;
    attrs.attributes = okw::obj_case_insensitive;
    okw::io_status_block status{};
    const long r = okw::NtCreateFile(&own, FILE_LIST_DIRECTORY | SYNCHRONIZE, &attrs, &status,
                                     nullptr, FILE_ATTRIBUTE_NORMAL,
                                     FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                     okw::file_open,
                                     okw::file_directory_file | okw::file_synchronous_io_nonalert,
                                     nullptr, 0);
    if (!okw::ok(r)) return okw::translate_nt(r);

    auto* s = static_cast<listing*>(kal_alloc(sizeof(listing), alignof(listing)));
    if (!s) { okw::NtClose(own); return kal_err_no_memory; }
    s->handle = own; s->dir = d.h; s->busy = 0; s->doomed = 0;
    s->used = 0; s->at = 0; s->first = true;
    s->cls = okw::file_id_full_directory_information_class;
    {
        struct { okw::file_fs_volume_information info; wchar_t label_tail[128]; } volume{};
        okw::io_status_block vs{};
        const long rv = okw::NtQueryVolumeInformationFile(own, &vs, &volume, sizeof volume,
                                                          okw::fs_volume_information_class);
        s->have_volume = okw::ok(rv) || rv == okw::status_buffer_overflow;
        s->volume = s->have_volume ? static_cast<okw_u64>(volume.info.serial_number) : 0;
    }
    AcquireSRWLockExclusive(&g_listings_lock);
    s->next = g_listings; g_listings = s;
    ReleaseSRWLockExclusive(&g_listings_lock);
    *iter = reinterpret_cast<kal_uintptr>(s);
    if (okw::rights::g_any) okw::rights::note(root, 'l', "", 0);
    return kal_ok;
}

namespace {
// One entry of a listing, and what the record of it told (`info', where given).
int list_step(kal_dir d, kal_uintptr* iter, char* name_out, kal_uintptr name_cap,
              kal_uintptr* name_len, int* kind, kal_u32 wanted, kal_node_info* info) {
    // A closed directory is a released handle (clause 6.7), and closing it
    // released the iterator too, which fs.h states.
    if (!okw::is_open_directory(d.h) || iter == nullptr || *iter == 0) return kal_err_invalid;
    auto* s = reinterpret_cast<listing*>(*iter);
    if (!listing_take(s, d.h)) return kal_err_invalid;

    for (;;) {
        if (s->at >= s->used) {
            okw::io_status_block status{};
            long r = okw::NtQueryDirectoryFile(
                s->handle, nullptr, nullptr, nullptr, &status,
                s->buffer, static_cast<unsigned long>(sizeof s->buffer),
                s->cls, 0, nullptr, s->first ? 1 : 0);
            // A volume that does not give an entry's identity in its listing
            // refuses the class, and is listed by the one before it.
            if (s->first && s->cls == okw::file_id_full_directory_information_class
                && (r == static_cast<long>(0xC0000003) || r == static_cast<long>(0xC000000D)
                    || r == static_cast<long>(0xC00000BB) || r == okw::status_not_implemented)) {
                s->cls = okw::file_directory_information_class;
                r = okw::NtQueryDirectoryFile(s->handle, nullptr, nullptr, nullptr, &status,
                                              s->buffer, static_cast<unsigned long>(sizeof s->buffer),
                                              s->cls, 0, nullptr, 1);
            }
            s->first = false;
            if (!okw::ok(r)) {
                listing_give(s, true);
                *iter = 0;
                if (name_len) *name_len = 0;
                if (info) fill_absent(info);
                // The end of a directory is reported here as a distinct status
                // and is the ordinary outcome, not a failure.
                return (static_cast<unsigned long>(r) == 0x80000006u) ? kal_ok
                                                                      : okw::translate_nt(r);
            }
            s->used = status.information ? status.information : sizeof s->buffer;
            s->at = 0;
        }

        // The two classes agree up to the length of the name; the name follows
        // the identity in the second.
        auto* e = reinterpret_cast<okw::file_directory_information*>(s->buffer + s->at);
        const bool full = s->cls == okw::file_id_full_directory_information_class;
        const auto* x = reinterpret_cast<const okw::file_id_full_dir_information*>(e);
        const wchar_t* wname = full ? x->file_name : e->file_name;
        const okw_uptr step = e->next_entry_offset ? e->next_entry_offset
                                                   : (s->used - s->at);
        s->at += step;
        if (e->next_entry_offset == 0) s->used = s->at;   // the batch is spent

        const okw_uptr chars = e->file_name_length / 2;
        // The two entries that name the directory and its parent are omitted.
        // They exist to support ascent, which this interface does not offer.
        if (chars == 1 && wname[0] == L'.') continue;
        if (chars == 2 && wname[0] == L'.' && wname[1] == L'.') continue;

        const okw_uptr n = okw::narrow(wname, chars, s->reported, sizeof s->reported);
        put_name(s->reported, n, name_out, name_cap, name_len);
        // A reparse point's record has its tag where another's has the size of its extended attributes.
        int k = kind_of(e->file_attributes, full ? x->ea_size : static_cast<unsigned long>(IO_REPARSE_TAG_SYMLINK));
        if (k == kal_node_link && full && x->ea_size == IO_REPARSE_TAG_MOUNT_POINT) {
            void* itself = nullptr;
            if (okw::ok(open_relative(s->handle, s->reported, n, FILE_READ_ATTRIBUTES, okw::file_open,
                                      okw::file_open_reparse_point | okw::file_open_for_backup_intent, &itself))) {
                if (mounted(itself)) k = kal_node_directory;
                okw::NtClose(itself);
            }
        }
        if (kind) *kind = k;
        if (info) {
            // What the record carries, of the entry itself: a link is described
            // as the link, as the listing found it.
            kal_node_info v{};
            v.self_size = info->self_size;
            v.kind = k;
            v.present = KAL_INFO_KIND;
            if (wanted & KAL_INFO_SIZE) { v.size = static_cast<kal_u64>(e->end_of_file); v.present |= KAL_INFO_SIZE; }
            if (wanted & KAL_INFO_MODIFIED) {
                v.modified_ns = to_nanoseconds(e->last_write_time);
                v.present |= KAL_INFO_MODIFIED;
            }
            if (wanted & KAL_INFO_WRITABLE) {
                v.writable = (e->file_attributes & FILE_ATTRIBUTE_READONLY) ? 0 : 1;
                v.present |= KAL_INFO_WRITABLE;
            }
            if ((wanted & KAL_INFO_IDENTITY) && full && s->have_volume && x->file_id != 0) {
                v.identity[0] = s->volume;
                v.identity[1] = static_cast<kal_u64>(x->file_id);
                v.present |= KAL_INFO_IDENTITY;
            }
            changed(v, e->change_time, wanted);
            const kal_u32 self = info->self_size;
            put_bytes(info, &v, self < sizeof v ? self : static_cast<kal_u32>(sizeof v));
        }
        listing_give(s, false);
        return kal_ok;
    }
}
}  // namespace

int kal_fs_list_next(kal_dir d, kal_uintptr* iter,
                     char* name_out, kal_uintptr name_cap,
                     kal_uintptr* name_len, int* kind) {
    return list_step(d, iter, name_out, name_cap, name_len, kind, 0, nullptr);
}

// THE LISTING WITH WHAT IT TOLD OF THE ENTRY (0.23): one request returns a
// batch of records, each with the entry's size, times, attributes and identity.
int kal_fs_list_next_info(kal_dir d, kal_uintptr* iter, char* name_out, kal_uintptr name_cap,
                          kal_uintptr* name_len, kal_u32 wanted, kal_node_info* info) {
    if (!info_ok(info)) return kal_err_invalid;
    return list_step(d, iter, name_out, name_cap, name_len, nullptr, wanted, info);
}

// A HANDLE WITH LESS (0.23, rights.h).
int kal_fs_dir_attenuate(kal_dir d, const kal_dir_rights* rights, kal_dir* out) {
    const okw::directory h(d.h);
    if (!h || rights == nullptr || out == nullptr) return kal_err_invalid;
    // The fields before `record': two words of thirty-two bits and a flags word.
    if (rights->self_size < sizeof(kal_u32) * 2 + sizeof(kal_uintptr)) return kal_err_invalid;
    constexpr kal_uintptr known = KAL_DIR_READ_ONLY | KAL_DIR_UNCHANGING | KAL_DIR_RECORDED | KAL_DIR_NO_RESOLVE;
    if ((rights->flags & ~known) != 0) return kal_err_invalid;
    if ((rights->flags & KAL_DIR_NO_RESOLVE) != 0 && !okw::can_open_unled()) return kal_err_not_supported;
    void* record = nullptr;
    if (rights->flags & KAL_DIR_RECORDED) {
        if (rights->self_size < sizeof(kal_dir_rights)) return kal_err_invalid;
        record = file_handle(rights->record);
        if (!record) return kal_err_invalid;
        // Opened for writing: the record is appended to, not read.
        okw::io_status_block st{};
        unsigned long access = 0;
        if (!okw::ok(okw::NtQueryInformationFile(record, &st, &access, sizeof access,
                                                 okw::file_access_information_class))
            || (access & (FILE_WRITE_DATA | FILE_APPEND_DATA)) == 0)
            return kal_err_invalid;
    }
    void* nh = nullptr;
    const int e = okw::rights::attenuate(h, static_cast<okw_u32>(rights->flags), record, &nh);
    if (e != kal_ok) return e;
    *out = kal_dir{ okw::pack(nh) };
    return kal_ok;
}

// The properties of the volume a directory is on.
//
// AN ENQUIRY TAKING THE RESOURCE, BECAUSE EVERY POSITION IS A PROPERTY OF THE
// FORMAT. This environment reports the volume's abilities itself, so nothing is
// guessed: names on the volume this system is ordinarily installed on are
// compared without regard to case, and a volume attached to the same machine
// may be otherwise --- and a word per implementation could state neither.
// Whether the environment beneath actually performs a lock.
//
// ASKED ON A DIRECTORY, WHICH IS NOT A THING THIS SYSTEM LOCKS --- and that is
// what makes the question answerable without disturbing anything. A system that
// implements the operation refuses a directory as a wrong request; one that has
// not implemented it says so with a different value, and that difference is the
// whole of the enquiry. Nothing is locked either way.
//
// Answered once. It is a property of what is beneath this program rather than of
// a volume, so it does not vary between the directories one program holds.
static bool locking_available() {
    static int cached = -1;
    if (cached >= 0) return cached != 0;
    const kal_uintptr count = kal_fs_preopen_count();
    cached = 1;
    if (count > 0) {
        kal_dir probe{};
        char name[8]; kal_uintptr len = 0;
        if (kal_fs_preopen(0, &probe, name, sizeof name, &len) == kal_ok) {
            const okw::directory h(probe.h);
            if (h) {
                if (!okw::locks::available(h)) cached = 0;
            }
        }
    }
    return cached != 0;
}

kal_uintptr kal_fs_props(kal_dir d) {
    const okw::directory h(d.h);
    // LOCKING IS ASKED ABOUT RATHER THAN ASSUMED, AND THE REASON IS NOT
    // THE VOLUME.
    //
    // This system locks a byte range, and the three continuous-integration rows
    // that run on it measure that it does. A FOURTH row cross-builds and runs
    // the result under an emulator of this system --- which EXPORTS the call and
    // answered `STATUS_NOT_IMPLEMENTED' to it as this system takes it
    // (locks.cpp makes it as that one does, since 0.24.8).
    //
    // So the property is not a property of the volume here, nor of the
    // format: it is a property of what is beneath the program at the moment it
    // asks. A word that claimed the position regardless would be describing the
    // INTERFACE rather than the environment --- and the whole purpose of a
    // capability word is that a caller may ask before it calls and be told the
    // truth about where it is.
    const kal_uintptr lockable = locking_available() ? KAL_FS_PROP_LOCKS | KAL_FS_PROP_LOCK_ASK : 0;
    const kal_uintptr conservative =
        KAL_FS_PROP_MODIFIED_TIME | KAL_FS_PROP_ATOMIC_RENAME
        | lockable | KAL_FS_PROP_CAPACITY;
    if (!h) return 0;

    okw::io_status_block s{};
    struct { okw::file_fs_attribute_information info; wchar_t rest[64]; } a{};
    const long r = okw::NtQueryVolumeInformationFile(h, &s, &a, sizeof a,
                                                     okw::fs_attribute_information_class);
    if (!okw::ok(r)) {
        const okw_u32 rights = okw::rights::of(h);
        return conservative | KAL_FS_PROP_RESOLVED_NAME | KAL_FS_PROP_ATTENUATE
             | ((rights & okw::rights::read_only) ? KAL_FS_PROP_READ_ONLY : 0u)
             | ((rights & okw::rights::unchanging) ? KAL_FS_PROP_UNCHANGING : 0u)
             | ((rights & okw::rights::unled) ? KAL_FS_PROP_NO_RESOLVE : 0u);
    }

    kal_uintptr p = conservative;
    // WHETHER NAMES THAT DIFFER ONLY IN CASE ARE TWO is asked of the directory (Windows 10 1803), which is one a person or
    // the Linux subsystem marked so, and of no other. What the volume says of itself (FILE_CASE_SENSITIVE_SEARCH) is
    // that it could keep them apart, and NTFS says it everywhere: until 0.24.12 that was taken for the answer.
    unsigned long sensitive = 0;
    if (okw::ok(okw::NtQueryInformationFile(h, &s, &sensitive, sizeof sensitive, okw::file_case_sensitive_information_class)) && (sensitive & 1u) != 0)
        p |= KAL_FS_PROP_CASE_SENSITIVE;
    // Who may use a file goes to the one that replaces it (0.24.12) where the volume records it.
    if (a.info.attributes & okw::fs_persistent_acls) p |= KAL_FS_PROP_RENAME_KEEP_ACCESS;
    if ((a.info.attributes & okw::fs_read_only_volume) == 0) p |= KAL_FS_PROP_WRITABLE;

    // LINKS ARE REPORTED AND ARE NOT MADE, AND THE ASYMMETRY IS THIS
    // IMPLEMENTATION'S RATHER THAN THE SPECIFICATION'S.
    //
    // A volume that supports reparse points holds nodes whose content is
    // another name, and `kal_fs_info' reports one when it meets it --- so the
    // position for meeting them is claimed. Creating one on this system
    // requires a privilege an ordinary program does not hold, or the developer
    // mode of the system; and reading one requires a control code this
    // implementation does not yet issue. Neither is claimed, so a caller asks
    // and is told before it tries, which is what the enquiry is for.
    //
    // MADE AND READ SINCE 0.13 (K4): a directory's link is a junction, which
    // needs no privilege; a file's is a symbolic link, which needs the
    // system's developer mode or a privilege, and is refused with
    // kal_err_permission where neither is held. Reading is the reparse point's
    // own control code.
    if (a.info.attributes & okw::fs_supports_reparse_points)
        p |= KAL_FS_PROP_LINKS | KAL_FS_PROP_MAKE_LINKS;
    // A second name for a file (0.25) where the volume reports that it stores
    // several names for one file.
    if (a.info.attributes & okw::fs_supports_hard_links)
        p |= KAL_FS_PROP_HARD_LINKS;
    // A rename that does not replace is a field of the rename record (0.17).
    p |= KAL_FS_PROP_RENAME_NO_REPLACE;
    // A name held open is removed at once (0.17, clause 7.14) where the volume
    // takes the extended disposition's POSIX semantics, which it reports.
    if (a.info.attributes & okw::fs_supports_posix_unlink_rename)
        p |= KAL_FS_PROP_REMOVE_OPEN;
    // A socket bound to a name (0.17) is stored as a reparse point of its own
    // kind, on a volume that has them, by a system whose network interface
    // offers the local family.
    if ((a.info.attributes & okw::fs_supports_reparse_points) && okw::local_family_available())
        p |= KAL_FS_PROP_LOCAL_ENDPOINT;
    // A name with every link followed (0.23) is what this system answers for
    // any handle it has opened (GetFinalPathNameByHandleW).
    p |= KAL_FS_PROP_RESOLVED_NAME;
    // A handle with less, and what this one carries (0.23, rights.h).
    const okw_u32 rights = okw::rights::of(h);
    p |= KAL_FS_PROP_ATTENUATE;
    if (rights & okw::rights::read_only)  p |= KAL_FS_PROP_READ_ONLY;
    if (rights & okw::rights::unchanging) p |= KAL_FS_PROP_UNCHANGING;
    if (rights & okw::rights::unled)      p |= KAL_FS_PROP_NO_RESOLVE;
    // A listing gives size, time and identity where the volume keeps an
    // identity for each file that it can be opened by --- the one its listing
    // reports (0.23).
    if (a.info.attributes & okw::fs_supports_open_by_file_id) p |= KAL_FS_PROP_LIST_INFO;
    // WHAT A FLUSH PROMISES (openkal 0.27.4): `FlushFileBuffers' writes the file and has
    // the device empty its own memory. Stated for the system's formats by name; what
    // another driver makes of a flush is not known.
    static constexpr const wchar_t* lasting[] = { L"NTFS", L"ReFS", L"FAT32", L"exFAT", L"FAT" };
    for (const wchar_t* f : lasting) {
        unsigned long n = 0;
        while (f[n] && n * 2 < a.info.file_system_name_length && a.info.file_system_name[n] == f[n]) ++n;
        if (f[n] == 0 && n * 2 == a.info.file_system_name_length) p |= KAL_FS_PROP_DURABLE_FLUSH;
    }
    return p;
}

// A DIRECTORY WHOSE CHANGES ARE KEPT APART (openkal 0.27.4, clause 7.30) is not offered:
// this system has no union of two directories, and shares the contents of a copy only
// on one of its formats and file by file. KAL_FS_PROP_APART is not claimed.
int kal_fs_dir_apart(kal_dir base, kal_dir kept, kal_dir* out) {
    if (!okw::is_open_directory(base.h) || !okw::is_open_directory(kept.h) || out == nullptr) return kal_err_invalid;
    return kal_err_not_supported;
}
// Nor is what was changed in one told, then (KAL_FS_PROP_APART_NAMES is not claimed).
int kal_fs_apart_begin(kal_dir kept, const char* at, kal_uintptr len, kal_uintptr* iter) {
    if (!okw::is_open_directory(kept.h) || iter == nullptr || (len != 0 && !okw::acceptable(at, len))) return kal_err_invalid;
    return kal_err_not_supported;
}
int kal_fs_apart_next(kal_dir, kal_uintptr*, char*, kal_uintptr, kal_uintptr*, int*) { return kal_err_invalid; }

// Nodes whose content is another name (K4, 0.13).
//
// A FILE'S LINK IS A SYMBOLIC LINK, made with the flag that asks for one without
// the privilege: the system grants it in developer mode, and otherwise refuses
// with ERROR_PRIVILEGE_NOT_HELD, which is reported as kal_err_permission --- a
// condition of the caller and not of the volume.
//
// A DIRECTORY'S LINK IS A SYMBOLIC LINK WHERE ONE CAN BE MADE, AND A JUNCTION
// WHERE IT CANNOT. A junction needs no privilege and is what this system's own
// tools make for a directory; it differs in one respect the header states the
// interface does not have: its content is an absolute name, so a relative
// target is resolved against the link's directory when the junction is made,
// and `kal_fs_link_read' then reports the absolute name. Measured: a junction
// to a directory that does not exist yet is made, and reached once it exists.
namespace {
// The directory's own name, as this system resolves it, without the prefix
// that marks a name the system must not parse (`\\?\').
okw_uptr final_name(void* h, wchar_t* out, okw_uptr cap) {
    const okw_uptr n = okw::final_dos_name(h, out, cap);
    if (n == 0 || n >= cap) return 0;
    okw_uptr skip = (n >= 4 && out[0] == L'\\' && out[1] == L'\\' && out[2] == L'?' && out[3] == L'\\') ? 4 : 0;
    if (skip && n >= 8 && out[4] == L'U' && out[5] == L'N' && out[6] == L'C' && out[7] == L'\\') {
        // \\?\UNC\server\share  ->  \\server\share
        for (okw_uptr i = 8; i <= n; ++i) out[i - 6] = out[i];
        out[0] = L'\\'; out[1] = L'\\';
        return n - 6;
    }
    for (okw_uptr i = skip; i <= n; ++i) out[i - skip] = out[i];
    return n - skip;
}

// The same name with that prefix, for a call that reads its name as this system's shell does and
// so takes no more than 259 characters of it (CreateSymbolicLinkW, unless the program's manifest
// says `longPathAware', which is not this library's to say).
okw_uptr unparsed_name(const wchar_t* w, okw_uptr n, wchar_t* out, okw_uptr cap) {
    const bool share = n >= 2 && w[0] == L'\\' && w[1] == L'\\';
    const wchar_t* prefix = share ? L"\\\\?\\UNC\\" : L"\\\\?\\";
    okw_uptr at = 0;
    for (; prefix[at] != 0; ++at) if (at < cap) out[at] = prefix[at];
    if (at + n + 1 >= cap) return 0;
    for (okw_uptr i = share ? 2 : 0; i < n; ++i) out[at++] = w[i];
    out[at] = 0;
    return at;
}

bool absolute_wide(const wchar_t* w, okw_uptr n) {
    return (n >= 2 && w[1] == L':') || (n >= 2 && w[0] == L'\\' && w[1] == L'\\');
}

// `base\target', with `.' and `..' taken out lexically, for a junction.
okw_uptr resolve_beside(const wchar_t* dir, okw_uptr dn, const wchar_t* t, okw_uptr tn,
                        wchar_t* out, okw_uptr cap) {
    okw_uptr at = 0;
    auto put = [&](wchar_t c) { if (at + 1 < cap) out[at++] = c; };
    if (absolute_wide(t, tn)) { for (okw_uptr i = 0; i < tn; ++i) put(t[i] == L'/' ? L'\\' : t[i]); }
    else {
        for (okw_uptr i = 0; i < dn; ++i) put(dir[i]);
        for (okw_uptr i = 0; i < tn; ) {
            okw_uptr j = i; while (j < tn && t[j] != L'/' && t[j] != L'\\') ++j;
            const okw_uptr len = j - i;
            if (len == 1 && t[i] == L'.') {}
            else if (len == 2 && t[i] == L'.' && t[i + 1] == L'.') {
                while (at > 3 && out[at - 1] != L'\\') --at;
                if (at > 3) --at;
            } else if (len > 0) {
                if (at == 0 || out[at - 1] != L'\\') put(L'\\');
                for (okw_uptr k = i; k < j; ++k) put(t[k]);
            }
            i = j + 1;
        }
    }
    out[at] = 0;
    return at;
}

}  // namespace

int kal_fs_link_create(kal_dir base, const char* name, kal_uintptr len,
                       const char* target, kal_uintptr target_len, kal_uintptr flags) {
    const okw::directory root(base.h);
    if (!root || !okw::acceptable(name, len) || target == nullptr || target_len == 0)
        return kal_err_invalid;
    if ((flags & ~static_cast<kal_uintptr>(KAL_FS_LINK_DIRECTORY)) != 0) return kal_err_invalid;
    if ((kal_fs_props(base) & KAL_FS_PROP_MAKE_LINKS) == 0) return kal_err_not_supported;
    if (refused_write(root)) return kal_err_permission;
    // The system makes a link by a whole name.
    const okw::held_parts parts(root, name, len);
    if (!okw::ok(parts.status())) return okw::refused(parts.status(), root);

    struct scratch { wchar_t dir[okw::kMaxName]; wchar_t link[okw::kMaxName];
                     wchar_t target[okw::kMaxName]; wchar_t resolved[okw::kMaxName];
                     wchar_t unparsed[okw::kMaxName + 8];
                     unsigned char reparse[16384]; };
    auto* w = static_cast<scratch*>(kal_alloc(sizeof(scratch), alignof(scratch)));
    if (!w) return kal_err_no_memory;
    struct releaser { scratch* p; ~releaser() { kal_free(p, sizeof(scratch), alignof(scratch)); } } guard{ w };

    const okw_uptr dn = final_name(root, w->dir, okw::kMaxName);
    if (dn == 0) return okw::translate_win32(GetLastError());
    okw::wide_name wn(name, len), wt(target, target_len, false);
    if (!wn.ok || !wt.ok) return kal_err_invalid;
    const okw_uptr nn = wn.string.length / 2, tn = wt.string.length / 2;
    if (dn + 1 + nn + 1 >= okw::kMaxName || tn + 1 >= okw::kMaxName) return kal_err_invalid;
    okw_uptr at = 0;
    for (okw_uptr i = 0; i < dn; ++i) w->link[at++] = w->dir[i];
    w->link[at++] = L'\\';
    for (okw_uptr i = 0; i < nn; ++i) w->link[at++] = wn.buffer[i] == L'/' ? L'\\' : wn.buffer[i];
    w->link[at] = 0;
    for (okw_uptr i = 0; i < tn; ++i) w->target[i] = wt.buffer[i] == L'/' ? L'\\' : wt.buffer[i];
    w->target[tn] = 0;

    const bool directory = (flags & KAL_FS_LINK_DIRECTORY) != 0;
    const DWORD sym_flags = SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE
                          | (directory ? SYMBOLIC_LINK_FLAG_DIRECTORY : 0u);
    if (unparsed_name(w->link, at, w->unparsed, okw::kMaxName + 8) == 0) return kal_err_invalid;
    enum class node { none, link, other };
    const auto node_at_the_name = [&] {
        void* probe = nullptr;
        if (!okw::ok(open_relative(root, name, len, FILE_READ_ATTRIBUTES | SYNCHRONIZE, okw::file_open,
                                   okw::file_open_reparse_point | okw::file_open_for_backup_intent, &probe)))
            return node::none;
        okw::file_basic_information basic{};
        okw::io_status_block s{};
        const bool link = okw::ok(okw::NtQueryInformationFile(probe, &s, &basic, sizeof basic,
                                                              okw::file_basic_information_class))
                          && (basic.attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        okw::NtClose(probe);
        return link ? node::link : node::other;
    };
    // A name that exists is not made again (0.24.8). It has to be known before the call,
    // since what decides after it is the node: a link that was there before was taken for
    // the one asked for, which then led where the earlier one did.
    if (node_at_the_name() != node::none) return kal_err_exists;
    const bool made = CreateSymbolicLinkW(w->unparsed, w->target, sym_flags) != 0;
    const DWORD why = made ? 0 : GetLastError();
    // THE NODE IS ASKED FOR, AND NOT ONLY THE RESULT. Measured on the
    // continuous-integration runners: the call reported failure and the link
    // was there, reading back what was asked for. What a caller acts upon is
    // the node, so the node is what decides.
    if (node_at_the_name() == node::link) { wrote(root, name, len); return kal_ok; }
    if (made) return kal_err_io;
    if (why != ERROR_PRIVILEGE_NOT_HELD) return okw::translate_win32(why);
    if (!directory) return kal_err_permission;

    // A junction. The directory the name leads to (`name' may have components
    // of its own) is what a relative target is beside.
    okw_uptr parent = at;
    while (parent > dn && w->link[parent - 1] != L'\\') --parent;
    const okw_uptr rn = resolve_beside(w->link, parent ? parent - 1 : 0, w->target, tn,
                                       w->resolved, okw::kMaxName);
    if (rn == 0) return kal_err_invalid;

    void* h = nullptr;
    long r = open_relative(root, name, len, FILE_WRITE_ATTRIBUTES | DELETE | SYNCHRONIZE,
                           okw::file_create,
                           okw::file_directory_file | okw::file_open_reparse_point
                           | okw::file_open_for_backup_intent, &h);
    if (!okw::ok(r)) return okw::translate_nt(r);
    auto* rp = reinterpret_cast<reparse_mount_point*>(w->reparse);
    const okw_uptr sub = 4 + rn, print = rn;                 // "\??\" + name
    const okw_uptr bytes = (sub + 1 + print + 1) * sizeof(wchar_t);
    if (16 + bytes > sizeof w->reparse) { okw::NtClose(h); return kal_err_invalid; }
    rp->tag = IO_REPARSE_TAG_MOUNT_POINT;
    rp->length = static_cast<unsigned short>(8 + bytes);
    rp->reserved = 0;
    rp->substitute_offset = 0;
    rp->substitute_length = static_cast<unsigned short>(sub * sizeof(wchar_t));
    rp->print_offset = static_cast<unsigned short>((sub + 1) * sizeof(wchar_t));
    rp->print_length = static_cast<unsigned short>(print * sizeof(wchar_t));
    const wchar_t prefix[4] = { L'\\', L'?', L'?', L'\\' };
    okw_uptr k = 0;
    for (wchar_t c : prefix) rp->buffer[k++] = c;
    for (okw_uptr i = 0; i < rn; ++i) rp->buffer[k++] = w->resolved[i];
    rp->buffer[k++] = 0;
    for (okw_uptr i = 0; i < rn; ++i) rp->buffer[k++] = w->resolved[i];
    rp->buffer[k++] = 0;
    DWORD returned = 0;
    if (!DeviceIoControl(h, FSCTL_SET_REPARSE_POINT, rp, static_cast<DWORD>(8 + rp->length),
                         nullptr, 0, &returned, nullptr)) {
        const DWORD e = GetLastError();
        okw::file_disposition_information gone{ 1 };
        okw::io_status_block s{};
        okw::NtSetInformationFile(h, &s, &gone, sizeof gone, okw::file_disposition_information_class);
        okw::NtClose(h);
        return okw::translate_win32(e);
    }
    okw::NtClose(h);
    wrote(root, name, len);
    return kal_ok;
}

// THE NAME WITH EVERY LINK FOLLOWED (0.23): the node opened for its attributes,
// following every reparse point, and the name this system resolved for the
// handle, in a drive's or a share's form (final_name).
kal_intptr kal_fs_resolved_name(kal_dir base, const char* name, kal_uintptr len,
                                char* out, kal_uintptr cap) {
    const okw::directory root(base.h);
    if (!root || !okw::acceptable(name, len)) return -kal_err_invalid;
    const okw_u32 rights = okw::rights::of(root);
    if ((rights & okw::rights::unchanging) && okw::rights::known_absent(root, name, len)) {
        asked(root, false, name, len);
        return -kal_err_not_found;
    }
    void* h = nullptr;
    const long r = open_relative(root, name, len, FILE_READ_ATTRIBUTES | SYNCHRONIZE, okw::file_open,
                                 okw::file_open_for_backup_intent, &h);
    if (!okw::ok(r)) {
        const int e = okw::refused(r, root);
        if (rights && (e == kal_err_not_found || e == kal_err_not_directory)) asked(root, false, name, len);
        return -e;
    }
    if (rights) asked(root, true, name, len);
    wchar_t wide[okw::kMaxName];
    const okw_uptr wn = final_name(h, wide, okw::kMaxName);
    okw::NtClose(h);
    if (wn == 0) return -kal_err_io;
    char narrow[3 * okw::kMaxName];
    const okw_uptr n = okw::narrow(wide, wn, narrow, sizeof narrow, false);
    if (out != nullptr)
        for (okw_uptr i = 0; i < n && i < cap; ++i) out[i] = narrow[i];
    return static_cast<kal_intptr>(n);
}

kal_intptr kal_fs_link_read(kal_dir base, const char* name, kal_uintptr len,
                            char* out, kal_uintptr cap) {
    const okw::directory root(base.h);
    if (!root || !okw::acceptable(name, len)) return -kal_err_invalid;
    void* h = nullptr;
    const long r = open_relative(root, name, len, FILE_READ_ATTRIBUTES | SYNCHRONIZE, okw::file_open,
                                 okw::file_open_reparse_point | okw::file_open_for_backup_intent, &h);
    if (!okw::ok(r)) return -okw::refused(r, root);
    link_words w;
    const int e = words_of(h, w);
    okw::NtClose(h);
    if (e != kal_ok) return -e;
    char narrow[3 * okw::kMaxName];
    const okw_uptr m = okw::narrow(w.text, w.n, narrow, sizeof narrow);
    if (out != nullptr && cap != 0) put_bytes(out, narrow, m < cap ? m : cap);
    return static_cast<kal_intptr>(m);
}

}
