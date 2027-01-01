// A STARTED PROGRAM IS HELD IN AN APPCONTAINER OF ITS OWN (openkal 0.27.8, clauses 7.27 and 7.28).
//
// The system checks every object a program in a container opens twice: once for the user, and once for the container,
// which has only what an access list names for its identifier or for a capability it holds. Each start is given an
// identity nobody else has, and that identity is written into the lists of what the start is given, and taken out
// again when the start's programs have ended. Nothing else is written: no list ever names every container of the
// system's. What it shows is on a desktop of its own (below).
//
//   a grant           each file and directory beneath it, by name, one level at a time and through no link, so that a
//                     link there leads the walk nowhere. A file that was moved in before the start kept the list of
//                     where it came from; the walk gives it the identity like any other. One moved in while the
//                     program runs keeps that list and the program does not reach it.
//   the program's     its file, to be read and executed.
//   above them        that a directory is there, its attributes and the way through it, where the caller may change
//                     its list: what a program asks to resolve a path (measured: git, node).
//   the null device   where the system's own list admits no container (Windows Server) and the caller may change it.
//
// WHAT IS WRITTEN IS RECORDED FIRST, in the user's registry, which no container writes: a start whose starter ended
// is found by the next one, which takes back what it was given once no program of its identity runs.
//
// WHY NOT THE SYSTEM'S OWN PROPAGATION. Setting an inheritable entry on the top of a tree and letting the system carry
// it down recomputes what every file beneath inherits from where it now is: a file moved in from a private directory
// would lose that directory's list and take the grant's, and keep it after the entry is gone. So each file is given
// the entry by itself, and nothing but the entry is added or removed.
#include "confine.h"
#include "internal.h"
#include "handle.h"
#include "lent.h"
#include "rights.h"
#include <openkal/memory.h>
#include <openkal/env.h>
#include <openkal/random.h>

namespace okw { bool node_identity(void* h, kal_u64 out[2]); }  // fs.cpp

namespace {

// --- identifiers -------------------------------------------------------------
// Aligned as this system reads one: a capability's at another address is refused as ERROR_NOACCESS.
struct alignas(4) sid {
    unsigned char b[68];
    DWORD length() const { return 8u + 4u * b[1]; }
};
bool same(const unsigned char* a, const sid& s) {
    for (DWORD i = 0; i < s.length(); ++i) if (a[i] != s.b[i]) return false;
    return true;
}
sid made(unsigned char authority, const DWORD* parts, unsigned char count) {
    sid s{};
    s.b[0] = 1;
    s.b[1] = count;
    s.b[7] = authority;
    for (unsigned char i = 0; i < count; ++i)
        for (int k = 0; k < 4; ++k) s.b[8 + 4 * i + k] = static_cast<unsigned char>(parts[i] >> (8 * k));
    return s;
}
sid copied(const void* from) {
    const auto* p = static_cast<const unsigned char*>(from);
    sid s{};
    if (p == nullptr || p[1] > 15) return s;
    for (DWORD i = 0; i < 8u + 4u * p[1]; ++i) s.b[i] = p[i];
    return s;
}
sid all_application_packages() { const DWORD p[] = { 2, 1 }; return made(15, p, 2); }
sid all_restricted_application_packages() { const DWORD p[] = { 2, 2 }; return made(15, p, 2); }
// `registryRead', which a less privileged container holds to read what an ordinary one reads of the registry: without
// it sockets of every family and `cmd.exe' fail to start (measured on Windows Server 2022 and 2025).
sid registry_read() {
    const DWORD p[] = { 3, 1024, 1065365936u, 1281604716u, 3511738428u, 1654721687u, 432734479u, 3232135806u, 4053264122u, 3456934681u };
    return made(15, p, 10);
}
sid internet_client()          { const DWORD p[] = { 3, 1 }; return made(15, p, 2); }
sid private_networks()         { const DWORD p[] = { 3, 3 }; return made(15, p, 2); }
// A capability of this implementation's own, held by every container it makes: what a rendezvous pipe names.
sid rendezvous_capability() {
    const DWORD p[] = { 3, 1024, 0x6f6b616cu, 0x72656e64u, 0x657a766fu, 0x75730001u, 0x2b9c51e7u, 0x8d04a3f2u, 0x41c6e90bu, 0x57fa1d38u };
    return made(15, p, 10);
}
sid system_account()      { const DWORD p[] = { 18 }; return made(5, p, 1); }
sid administrators()      { const DWORD p[] = { 32, 544 }; return made(5, p, 2); }
sid everyone()            { const DWORD p[] = { 0 }; return made(1, p, 1); }
sid low_integrity_label() { const DWORD p[] = { 4096 }; return made(16, p, 1); }

// --- what this system names, found where it is (System32's own, never a file beside the program) -------------
void* from_system(const wchar_t* library, const char* name) {
    HANDLE lib = LoadLibraryExW(library, nullptr, 0x00000800u /* LOAD_LIBRARY_SEARCH_SYSTEM32 */);
    return lib ? GetProcAddress(lib, name) : nullptr;
}
using HKEY_ = void*;
HKEY_ current_user() { return reinterpret_cast<HKEY_>(static_cast<okw_uptr>(static_cast<long long>(static_cast<int>(0x80000001u)))); }
constexpr DWORD KEY_READ_ = 0x20019u, KEY_WRITE_ = 0x20006u, REG_BINARY_ = 3u;

struct system_calls {
    long (OKW_API* create_key)(HKEY_, LPCWSTR, DWORD, LPWSTR, DWORD, DWORD, SECURITY_ATTRIBUTES*, HKEY_*, DWORD*);
    long (OKW_API* open_key)(HKEY_, LPCWSTR, DWORD, DWORD, HKEY_*);
    long (OKW_API* set_value)(HKEY_, LPCWSTR, DWORD, DWORD, const unsigned char*, DWORD);
    long (OKW_API* query_value)(HKEY_, LPCWSTR, DWORD*, DWORD*, unsigned char*, DWORD*);
    long (OKW_API* next_key)(HKEY_, DWORD, LPWSTR, DWORD*, DWORD*, LPWSTR, DWORD*, FILETIME*);
    long (OKW_API* delete_key)(HKEY_, LPCWSTR);
    long (OKW_API* close_key)(HKEY_);
    long (OKW_API* derive)(LPCWSTR, void**);
    long (OKW_API* create_profile)(LPCWSTR, LPCWSTR, LPCWSTR, void*, DWORD, void**);
    long (OKW_API* delete_profile)(LPCWSTR);
    void* (OKW_API* free_sid)(void*);
    // A wait for one program, whose end is told on a thread of this system's; not asked for in `complete'.
    int (OKW_API* begin_wait)(HANDLE*, HANDLE, void (OKW_API*)(void*, unsigned char), void*, DWORD, DWORD);
    int (OKW_API* end_wait)(HANDLE);
    bool complete() const {
        return create_key && open_key && set_value && query_value && next_key && delete_key && close_key
            && derive && create_profile && delete_profile && free_sid;
    }
};
template <class F> void from_system(F& slot, const wchar_t* library, const char* name) {
    slot = reinterpret_cast<F>(from_system(library, name));
}
const system_calls& calls() {
    static system_calls c;
    static volatile long long found = 0;
    if (okw::atomic::load(&found) == 0) {
        static const wchar_t advapi[] = L"advapi32.dll", userenv[] = L"userenv.dll";
        const auto put = [](auto& slot, const wchar_t* lib, const char* name) { from_system(slot, lib, name); };
        put(c.create_key, advapi, "RegCreateKeyExW");
        put(c.open_key, advapi, "RegOpenKeyExW");
        put(c.set_value, advapi, "RegSetValueExW");
        put(c.query_value, advapi, "RegQueryValueExW");
        put(c.next_key, advapi, "RegEnumKeyExW");
        put(c.delete_key, advapi, "RegDeleteKeyW");
        put(c.close_key, advapi, "RegCloseKey");
        put(c.free_sid, advapi, "FreeSid");
        put(c.derive, userenv, "DeriveAppContainerSidFromAppContainerName");
        put(c.create_profile, userenv, "CreateAppContainerProfile");
        put(c.delete_profile, userenv, "DeleteAppContainerProfile");
        static const wchar_t kernel[] = L"kernel32.dll";
        put(c.begin_wait, kernel, "RegisterWaitForSingleObject");
        put(c.end_wait, kernel, "UnregisterWait");
        okw::atomic::store(&found, 1);
    }
    return c;
}

// --- tokens ------------------------------------------------------------------
constexpr int kTokenUser = 1, kTokenIsAppContainer = 29, kTokenAppContainerSid = 31;

// The identifier a class of a token answers (TokenUser, TokenAppContainerSid): a pointer first, then the SID.
bool identifier_in(HANDLE token, int cls, sid& out) {
    struct { void* at; DWORD attributes; alignas(8) unsigned char room[96]; } q{};
    ULONG got = 0;
    if (!token || NtQueryInformationToken(token, cls, &q, sizeof q, &got) < 0 || q.at == nullptr) return false;
    out = copied(q.at);
    return out.b[1] != 0;
}
struct token_of {
    HANDLE h = nullptr;
    explicit token_of(HANDLE process) { if (NtOpenProcessToken(process, TOKEN_QUERY_, &h) < 0) h = nullptr; }
    ~token_of() { if (h) CloseHandle(h); }
    bool identifier(int cls, sid& out) const { return identifier_in(h, cls, out); }
};

// Whether the program is a less privileged container's, as its token says it.
bool made_less_privileged(HANDLE process) {
    const token_of token(process);
    alignas(8) unsigned char room[4096];
    ULONG got = 0;
    if (!token.h || NtQueryInformationToken(token.h, 39 /* TokenSecurityAttributes */, room, sizeof room, &got) < 0) return false;
    struct attribute { okw::unicode_string name; unsigned short type, reserved; unsigned long flags, count; void* values; };
    struct attributes { unsigned short version, reserved; unsigned long count; const attribute* first; };
    const auto& all = *reinterpret_cast<const attributes*>(room);
    static constexpr wchar_t kLess[] = L"WIN://NOALLAPPPKG";
    constexpr okw_uptr n = sizeof kLess / sizeof(wchar_t) - 1;
    for (unsigned long i = 0; i < all.count; ++i) {
        const okw::unicode_string& name = all.first[i].name;
        if (name.length != n * sizeof(wchar_t)) continue;
        okw_uptr k = 0;
        while (k < n && name.buffer[k] == kLess[k]) ++k;
        if (k == n) return true;
    }
    return false;
}

// --- access lists ------------------------------------------------------------
constexpr DWORD kRead     = 0x001200A9u;   // FILE_GENERIC_READ | FILE_GENERIC_EXECUTE
constexpr DWORD kWrite    = 0x001301FFu;   // and writing, appending, deleting, a directory's entries; never its list or owner
constexpr DWORD kThrough  = 0x001200A8u;   // that it is there: its attributes, and the way through it
constexpr DWORD kDevice   = 0x0012019Fu;   // the null device, read and written
constexpr unsigned char kObjectInherit = 1, kContainerInherit = 2, kInheritOnly = 8, kInherited = 0x10;
constexpr unsigned short kDaclPresent = 0x4, kSaclPresent = 0x10, kDaclAutoInheritReq = 0x100,
                         kDaclAutoInherited = 0x400, kSelfRelative = 0x8000;

unsigned short word(const unsigned char* p) { return static_cast<unsigned short>(p[0] | (p[1] << 8)); }
DWORD dword(const unsigned char* p) {
    return static_cast<DWORD>(p[0]) | (static_cast<DWORD>(p[1]) << 8) | (static_cast<DWORD>(p[2]) << 16) | (static_cast<DWORD>(p[3]) << 24);
}
void put16(unsigned char* p, unsigned v) { p[0] = static_cast<unsigned char>(v); p[1] = static_cast<unsigned char>(v >> 8); }
void put32(unsigned char* p, DWORD v) { put16(p, v & 0xffffu); put16(p + 2, v >> 16); }

// Bytes for one call, released with it.
struct bytes {
    unsigned char* at = nullptr;
    okw_uptr n = 0;
    ~bytes() { if (at) kal_free(at, n, 8); }
    bool room(okw_uptr want) {
        if (want <= n) return true;
        if (at) kal_free(at, n, 8);
        at = static_cast<unsigned char*>(kal_alloc(want, 8));
        n = at ? want : 0;
        return at != nullptr;
    }
};

// An object's list, in the self-relative form the system answers.
struct descriptor {
    alignas(8) unsigned char own[1024];
    bytes more;
    unsigned char* at = own;
    bool read(HANDLE h) {
        unsigned long needed = 0;
        long r = okw::NtQuerySecurityObject(h, okw::dacl_security_information, own, sizeof own, &needed);
        if (okw::ok(r)) { at = own; return true; }
        if (needed <= sizeof own || !more.room(needed)) return false;
        at = more.at;
        return okw::ok(okw::NtQuerySecurityObject(h, okw::dacl_security_information, at, needed, &needed));
    }
    unsigned short control() const { return word(at + 2); }
    // Null where the object has no list, which admits everybody: it is left as it is.
    const unsigned char* acl() const {
        const DWORD offset = dword(at + 16);
        return (control() & kDaclPresent) && offset != 0 ? at + offset : nullptr;
    }
};
bool names_an_identifier(unsigned char type) { return type == 0 || type == 1 || type == 9 || type == 10; }

// Whether the list admits every container to `mask' by itself; `less', every less privileged one.
bool admits(const descriptor& d, DWORD mask, bool less) {
    const unsigned char* acl = d.acl();
    if (acl == nullptr) return true;
    const sid all = less ? all_restricted_application_packages() : all_application_packages();
    DWORD given = 0;
    const unsigned char* ace = acl + 8;
    for (unsigned i = 0; i < word(acl + 4); ++i, ace += word(ace + 2))
        if (ace[0] == 0 && !(ace[1] & kInheritOnly) && same(ace + 8, all)) given |= dword(ace + 4);
    if (given & 0x10000000u) return true;   // GENERIC_ALL
    return (given & mask) == mask;
}

struct entry_of_list { DWORD mask; unsigned char flags; };
// Sets `who''s entries of the list of `h' to `add' (none takes them out), or leaves the list where it has one already
// and `keep' says so. kal_ok, or a kal_err value.
int set_entries(HANDLE h, const sid& who, const entry_of_list* add, unsigned adds, bool keep) {
    descriptor d;
    if (!d.read(h)) return okw::translate_win32(ERROR_ACCESS_DENIED);
    const unsigned char* acl = d.acl();
    if (acl == nullptr) return kal_ok;
    const unsigned count = word(acl + 4);
    unsigned mine = 0, matching = 0;
    const unsigned char* ace = acl + 8;
    for (unsigned i = 0; i < count; ++i, ace += word(ace + 2)) {
        if (!names_an_identifier(ace[0]) || !same(ace + 8, who)) continue;
        ++mine;
        for (unsigned k = 0; k < adds; ++k)
            if (ace[0] == 0 && dword(ace + 4) == add[k].mask && ace[1] == add[k].flags) { ++matching; break; }
    }
    if (mine == 0 && adds == 0) return kal_ok;
    if (keep && mine != 0) return kal_ok;
    if (adds != 0 && mine == adds && matching == adds) return kal_ok;

    const okw_uptr size = word(acl + 2), mine_size = adds * (8u + who.length());
    bytes out;
    if (!out.room(20 + size + mine_size)) return kal_err_no_memory;
    unsigned char* sd = out.at;
    for (int i = 0; i < 20; ++i) sd[i] = 0;
    sd[0] = 1;
    unsigned short control = static_cast<unsigned short>(d.control() | kSelfRelative | kDaclPresent);
    // Without the request the system records the list as one that inherits nothing automatically.
    if (control & kDaclAutoInherited) control = static_cast<unsigned short>(control | kDaclAutoInheritReq);
    control = static_cast<unsigned short>(control & ~kSaclPresent);
    put16(sd + 2, control);
    put32(sd + 16, 20);
    unsigned char* list = sd + 20;
    unsigned char* to = list + 8;
    unsigned written = 0;
    bool placed = adds == 0;
    const auto place = [&] {
        for (unsigned k = 0; k < adds; ++k) {
            to[0] = 0;
            to[1] = add[k].flags;
            put16(to + 2, 8 + who.length());
            put32(to + 4, add[k].mask);
            for (DWORD i = 0; i < who.length(); ++i) to[8 + i] = who.b[i];
            to += 8 + who.length();
            ++written;
        }
        placed = true;
    };
    ace = acl + 8;
    for (unsigned i = 0; i < count; ++i, ace += word(ace + 2)) {
        if (names_an_identifier(ace[0]) && same(ace + 8, who)) continue;
        // An entry of one's own comes before those that are inherited, as the system orders a list.
        if (!placed && (ace[1] & kInherited)) place();
        const unsigned short n = word(ace + 2);
        for (unsigned k = 0; k < n; ++k) *to++ = ace[k];
        ++written;
    }
    if (!placed) place();
    const okw_uptr total = static_cast<okw_uptr>(to - list);
    if (total > 0xffffu) return kal_err_no_space;
    list[0] = acl[0];
    list[1] = 0;
    put16(list + 2, static_cast<unsigned>(total));
    put16(list + 4, written);
    put16(list + 6, 0);
    const long r = okw::NtSetSecurityObject(h, okw::dacl_security_information, sd);
    return okw::ok(r) ? kal_ok : okw::translate_nt(r);
}

// An access control list of `n' entries of one type, written at `at'; its size.
unsigned list_of(unsigned char* at, unsigned char type, const sid* who, const DWORD* mask, unsigned n) {
    unsigned char* to = at + 8;
    for (unsigned i = 0; i < n; ++i) {
        to[0] = type;
        to[1] = 0;
        put16(to + 2, 8 + who[i].length());
        put32(to + 4, mask[i]);
        for (DWORD k = 0; k < who[i].length(); ++k) to[8 + k] = who[i].b[k];
        to += 8 + who[i].length();
    }
    const unsigned size = static_cast<unsigned>(to - at);
    at[0] = 2; at[1] = 0;
    put16(at + 2, size);
    put16(at + 4, n);
    put16(at + 6, 0);
    return size;
}
// A security descriptor, self-relative, that admits these and no others, with the lowest label a program in a
// container writes beneath: one without it is of medium integrity, which such a program does not write.
void low_descriptor(unsigned char* sd, const sid* who, const DWORD* mask, unsigned n) {
    for (int i = 0; i < 20; ++i) sd[i] = 0;
    sd[0] = 1;
    put16(sd + 2, kSelfRelative | kDaclPresent | kSaclPresent);
    const sid label = low_integrity_label();
    const DWORD no_write_up = 1;
    const unsigned sacl = list_of(sd + 20, 0x11 /* SYSTEM_MANDATORY_LABEL_ACE_TYPE */, &label, &no_write_up, 1);
    list_of(sd + 20 + sacl, 0, who, mask, n);
    put32(sd + 12, 20);
    put32(sd + 16, 20 + sacl);
}

// --- objects -----------------------------------------------------------------
constexpr DWORD kShareAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
constexpr DWORD kOpenReparsePoint = 0x00200000u, kSynchronize = 0x00100000u, kTraverse = 0x20u;

HANDLE at_path(const wchar_t* path, DWORD access, DWORD flags = 0) {
    HANDLE h = CreateFileW(path, access, kShareAll, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | flags, nullptr);
    return h == INVALID_HANDLE_VALUE ? nullptr : h;
}

// A name in the directory `parent' holds, or the directory itself for a name of no length: never through a link.
HANDLE at_name(HANDLE parent, const wchar_t* name, okw_uptr bytes_of_name, DWORD access, unsigned long options, long* status) {
    okw::unicode_string u{ static_cast<unsigned short>(bytes_of_name), static_cast<unsigned short>(bytes_of_name), const_cast<wchar_t*>(name) };
    okw::object_attributes attrs{};
    attrs.length = sizeof attrs;
    attrs.root_directory = parent;
    attrs.object_name = &u;
    okw::io_status_block io{};
    void* h = nullptr;
    const long r = okw::NtCreateFile(&h, access | kSynchronize, &attrs, &io, nullptr, 0, kShareAll, okw::file_open,
                                     options | okw::file_synchronous_io_nonalert | okw::file_open_for_backup_intent, nullptr, 0);
    if (status) *status = r;
    return okw::ok(r) ? h : nullptr;
}
constexpr DWORD kChange = READ_CONTROL_ | WRITE_DAC_ | FILE_READ_ATTRIBUTES;
constexpr DWORD kChangeDirectory = kChange | FILE_LIST_DIRECTORY | kTraverse;
HANDLE reopened(HANDLE dir, DWORD access) { return at_name(dir, L"", 0, access, okw::file_directory_file, nullptr); }

// The handles of the directories still to be walked.
struct pending {
    bytes room;
    okw_uptr n = 0;
    ~pending() { while (n) CloseHandle(at(--n)); }
    HANDLE& at(okw_uptr i) { return reinterpret_cast<HANDLE*>(room.at)[i]; }
    bool push(HANDLE h) {
        if ((n + 1) * sizeof(HANDLE) > room.n) {
            bytes wider;
            if (!wider.room(room.n ? room.n * 2 : 64 * sizeof(HANDLE))) return false;
            for (okw_uptr i = 0; i < n; ++i) reinterpret_cast<HANDLE*>(wider.at)[i] = at(i);
            unsigned char* const old = room.at;
            const okw_uptr old_n = room.n;
            room.at = wider.at; room.n = wider.n;
            wider.at = old; wider.n = old_n;
        }
        at(n++) = h;
        return true;
    }
};

// EVERY FILE AND DIRECTORY BENEATH `top', `top' with them, given `who''s entry or relieved of it. A directory's entry
// is inherited by what is made in it while the program runs. A file that this program may not change is left as it is:
// the program then reaches it only where every container does.
// A directory by what it is: the volume's serial number and its index there.
struct identity { kal_u64 at[2]; };
struct left_out { const identity* at; okw_u32 n; };

int walk(HANDLE top, const sid& who, bool give, bool writable, left_out covered) {
    const DWORD mask = writable ? kWrite : kRead;
    const entry_of_list of_directory[] = { { mask, kObjectInherit | kContainerInherit } };
    const entry_of_list of_file[] = { { mask, 0 } };
    // The granted directory itself is not the program's to delete or to move: that changes the one above it.
    const entry_of_list of_writable_top[] = { { mask & ~static_cast<DWORD>(DELETE), 0 },
                                              { mask, kObjectInherit | kContainerInherit | kInheritOnly } };
    const int e = !give    ? set_entries(top, who, nullptr, 0, false)
                : writable ? set_entries(top, who, of_writable_top, 2, false)
                           : set_entries(top, who, of_directory, 1, false);
    if (e != kal_ok && give) return e;

    constexpr okw_uptr kListing = 64 * 1024;
    bytes listing;
    pending dirs;
    HANDLE first = reopened(top, kChangeDirectory);
    if (first == nullptr) return give ? kal_err_permission : kal_ok;
    if (!listing.room(kListing) || !dirs.push(first)) { CloseHandle(first); return kal_err_no_memory; }
    while (dirs.n != 0) {
        const HANDLE dir = dirs.at(--dirs.n);
        for (unsigned char restart = 1;; restart = 0) {
            okw::io_status_block io{};
            const long r = okw::NtQueryDirectoryFile(dir, nullptr, nullptr, nullptr, &io, listing.at, static_cast<unsigned long>(kListing),
                                                     okw::file_directory_information_class, 0, nullptr, restart);
            if (!okw::ok(r)) break;
            for (const unsigned char* at = listing.at;;) {
                const auto& found = *reinterpret_cast<const okw::file_directory_information*>(at);
                const wchar_t* name = found.file_name;
                const okw_uptr n = found.file_name_length / 2;
                const bool dots = (n == 1 && name[0] == L'.') || (n == 2 && name[0] == L'.' && name[1] == L'.');
                const bool link = (found.file_attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
                const bool is_dir = (found.file_attributes & FILE_ATTRIBUTE_DIRECTORY) != 0 && !link;
                if (!dots) {
                    long status = 0;
                    HANDLE h = at_name(dir, name, found.file_name_length, is_dir ? kChangeDirectory : kChange,
                                       okw::file_open_reparse_point, &status);
                    // What a later grant's name covers is not given: the program reaches it by no path.
                    if (h != nullptr && give && is_dir && covered.n != 0) {
                        identity found_as{};
                        bool out = false;
                        if (okw::node_identity(h, found_as.at))
                            for (okw_u32 k = 0; k < covered.n && !out; ++k)
                                out = covered.at[k].at[0] == found_as.at[0] && covered.at[k].at[1] == found_as.at[1];
                        if (out) { CloseHandle(h); h = nullptr; }
                    }
                    if (h != nullptr) {
                        const int made_it = !give ? set_entries(h, who, nullptr, 0, false)
                                                  : set_entries(h, who, is_dir ? of_directory : of_file, 1, false);
                        if (made_it == kal_err_no_memory) { CloseHandle(h); CloseHandle(dir); return made_it; }
                        if (!is_dir) CloseHandle(h);
                        else if (!dirs.push(h)) { CloseHandle(h); CloseHandle(dir); return kal_err_no_memory; }
                    }
                }
                if (found.next_entry_offset == 0) break;
                at += found.next_entry_offset;
            }
        }
        CloseHandle(dir);
    }
    return kal_ok;
}

// --- names -------------------------------------------------------------------
okw_uptr wide_length(const wchar_t* s) { okw_uptr n = 0; while (s[n]) ++n; return n; }
wchar_t small(wchar_t c) { return (c >= L'A' && c <= L'Z') ? static_cast<wchar_t>(c + 32) : c; }
// Whether `b' is `a' or beneath it. Both are names the system answered, whose letters are those of the disk.
bool beneath(const wchar_t* a, okw_uptr an, const wchar_t* b, okw_uptr bn) {
    if (bn < an) return false;
    for (okw_uptr i = 0; i < an; ++i) if (small(a[i]) != small(b[i])) return false;
    return bn == an || a[an - 1] == L'\\' || b[an] == L'\\';
}

// --- volumes -----------------------------------------------------------------
//
// A VOLUME THAT RECORDS NO ACCESS LIST IS OPEN TO EVERY CONTAINER (measured, Windows Server 2022 and 2025: a confined
// program read and wrote a FAT32 volume nobody gave it). So while one has a name a program can use, a letter or a
// directory, nobody is held to anything, and nothing is started. A drive without a medium holds nothing to reach, and
// a volume without a name (a system's boot partition) is not a person's to keep files on.
bool every_volume_records_lists() {
    static const wchar_t kernel[] = L"kernel32.dll";
    const auto first = reinterpret_cast<HANDLE (OKW_API*)(LPWSTR, DWORD)>(from_system(kernel, "FindFirstVolumeW"));
    const auto next = reinterpret_cast<BOOL (OKW_API*)(HANDLE, LPWSTR, DWORD)>(from_system(kernel, "FindNextVolumeW"));
    const auto done = reinterpret_cast<BOOL (OKW_API*)(HANDLE)>(from_system(kernel, "FindVolumeClose"));
    const auto names = reinterpret_cast<BOOL (OKW_API*)(LPCWSTR, LPWSTR, DWORD, DWORD*)>(from_system(kernel, "GetVolumePathNamesForVolumeNameW"));
    const auto about = reinterpret_cast<BOOL (OKW_API*)(LPCWSTR, LPWSTR, DWORD, DWORD*, DWORD*, DWORD*, LPWSTR, DWORD)>(
        from_system(kernel, "GetVolumeInformationW"));
    const auto quiet = reinterpret_cast<BOOL (OKW_API*)(DWORD, DWORD*)>(from_system(kernel, "SetThreadErrorMode"));
    if (!first || !next || !done || !names || !about || !quiet) return false;
    wchar_t volume[64], at[512];
    DWORD before = 0;
    quiet(1u /* SEM_FAILCRITICALERRORS: a drive without a medium asks nobody for one */, &before);
    bool all = true;
    const HANDLE search = first(volume, 64);
    for (BOOL more = search != INVALID_HANDLE_VALUE; more && all; more = next(search, volume, 64)) {
        DWORD length = 0, flags = 0;
        if (names(volume, at, 512, &length) && at[0] == 0) continue;
        if (about(volume, nullptr, 0, nullptr, nullptr, &flags, nullptr, 0))
            all = (flags & okw::fs_persistent_acls) != 0;
    }
    if (search != INVALID_HANDLE_VALUE) done(search);
    quiet(before, nullptr);
    return all && search != INVALID_HANDLE_VALUE;
}

// --- one start ---------------------------------------------------------------
enum : okw_u32 { kNothing = 0, kTreeRead = 1, kTreeWrite = 2, kThroughOnly = 3, kImage = 4, kNullDevice = 5, kDriveTop = 6 };
struct entry {
    okw_u32   kind;
    okw_u32   len;
    wchar_t*  path;     // the form the system answers, `\\?\X:\...'; null for the null device
    HANDLE    top;      // a tree's own directory, kept so that one that is moved is found still
    identity* covered;  // of a tree: the directories within it that later grants cover
    okw_u32   covered_n, covered_room;
};
bool cover(entry& e, const identity& what) {
    if (e.covered_n == e.covered_room) {
        const okw_u32 room = e.covered_room ? e.covered_room * 2 : 4;
        auto* wider = static_cast<identity*>(kal_alloc(room * sizeof(identity), alignof(identity)));
        if (!wider) return false;
        for (okw_u32 i = 0; i < e.covered_n; ++i) wider[i] = e.covered[i];
        if (e.covered) kal_free(e.covered, e.covered_room * sizeof(identity), alignof(identity));
        e.covered = wider;
        e.covered_room = room;
    }
    e.covered[e.covered_n++] = what;
    return true;
}

struct capability_record { void* sid; DWORD attributes; };
struct security_capabilities { void* container; capability_record* capabilities; DWORD count; DWORD reserved; };

}  // namespace

namespace okw::confine {

struct start {
    start*  next;
    sid     who;
    wchar_t name[40];
    HANDLE  job;
    DWORD   pid;
    HANDLE  program, waits;    // of a directory handed to a program another one started (`hand_over'): that program, and no unit
    entry*  entries;
    okw_u32 count, room;
    bool    recorded, profiled;
    bool    less;    // made without what every container has
    sid     capability[3];
    capability_record capability_list[3];
    security_capabilities sc;
    HANDLE  station, desktop;    // its window station and desktop, held while its unit has a program
    wchar_t place[128];          // "<station>\\<desktop>", as a start names it
};

}  // namespace okw::confine

namespace {
using okw::confine::start;

bool add(start& s, okw_u32 kind, const wchar_t* path, okw_uptr len, HANDLE top = nullptr) {
    if (s.count == s.room) {
        const okw_u32 room = s.room ? s.room * 2 : 32;
        auto* wider = static_cast<entry*>(kal_alloc(room * sizeof(entry), alignof(entry)));
        if (!wider) return false;
        for (okw_u32 i = 0; i < s.count; ++i) wider[i] = s.entries[i];
        if (s.entries) kal_free(s.entries, s.room * sizeof(entry), alignof(entry));
        s.entries = wider;
        s.room = room;
    }
    wchar_t* copy = nullptr;
    if (len != 0) {
        copy = static_cast<wchar_t*>(kal_alloc((len + 1) * sizeof(wchar_t), alignof(wchar_t)));
        if (!copy) return false;
        for (okw_uptr i = 0; i < len; ++i) copy[i] = path[i];
        copy[len] = 0;
    }
    s.entries[s.count++] = entry{ kind, static_cast<okw_u32>(len), copy, top, nullptr, 0, 0 };
    return true;
}

bool tree(okw_u32 kind) { return kind == kTreeRead || kind == kTreeWrite; }
bool within_a_tree(const start& s, const wchar_t* path, okw_uptr n) {
    for (okw_u32 i = 0; i < s.count; ++i)
        if (tree(s.entries[i].kind) && beneath(s.entries[i].path, s.entries[i].len, path, n)) return true;
    return false;
}
// `\\?\X:\' is seven units: a drive's top is that, and a name on a drive is longer.
constexpr okw_uptr kTop = 7;
bool on_a_drive(const wchar_t* p, okw_uptr n) {
    return n >= kTop && p[0] == L'\\' && p[1] == L'\\' && p[2] == L'?' && p[3] == L'\\' && p[5] == L':' && p[6] == L'\\';
}
// What a path needs to be resolved through: every directory above it, the drive's top with them.
bool add_above(start& s, const wchar_t* path, okw_uptr n) {
    for (okw_uptr i = kTop - 1; i < n; ++i) {
        if (path[i] != L'\\') continue;
        const okw_uptr len = i == kTop - 1 ? kTop : i;
        if (len >= n || within_a_tree(s, path, len)) continue;
        bool there = false;
        for (okw_u32 k = 0; k < s.count && !there; ++k)
            there = s.entries[k].kind == kThroughOnly && s.entries[k].len == len && beneath(s.entries[k].path, len, path, len);
        if (!there && !add(s, kThroughOnly, path, len)) return false;
    }
    return true;
}

// A directory with all that is beneath it, for `s' to be given; nothing is added where every container has it already.
int add_tree(start& s, HANDLE dir, const wchar_t* path, okw_uptr n, bool writable) {
    okw::io_status_block io{};
    struct { okw::file_fs_attribute_information info; wchar_t rest[32]; } volume{};
    const long q = okw::NtQueryVolumeInformationFile(dir, &io, &volume, sizeof volume, okw::fs_attribute_information_class);
    if (!(okw::ok(q) || q == okw::status_buffer_overflow) || !(volume.info.attributes & okw::fs_persistent_acls))
        return kal_err_not_supported;    // a volume that records no list holds nobody to one
    if (HANDLE top = reopened(dir, kChangeDirectory)) {
        if (add(s, writable ? kTreeWrite : kTreeRead, path, n, top)) return kal_ok;
        CloseHandle(top);
        return kal_err_no_memory;
    }
    // One whose list this program may not change is given where every container has it.
    HANDLE look = reopened(dir, READ_CONTROL_);
    descriptor d;
    const bool is = look && d.read(look) && admits(d, writable ? kWrite : kRead, s.less);
    if (look) CloseHandle(look);
    return is ? kal_ok : kal_err_permission;
}

// The object manager's device of nothing.
HANDLE null_device(DWORD access) {
    HANDLE h = CreateFileW(L"NUL", access, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    return h == INVALID_HANDLE_VALUE ? nullptr : h;
}

// Gives one entry, or takes it back. Only what a program cannot do without is refused: a grant, the program's file.
int apply(const sid& who, entry& e, bool give, bool less) {
    if (e.kind == kNothing) return kal_ok;
    if (tree(e.kind)) {
        const bool writable = e.kind == kTreeWrite;
        HANDLE own = e.top ? nullptr : at_path(e.path, kChangeDirectory | kSynchronize, kOpenReparsePoint);
        const HANDLE top = e.top ? e.top : own;
        int rc = kal_ok;
        if (top != nullptr) rc = walk(top, who, give, writable, left_out{ e.covered, e.covered_n });
        if (own) CloseHandle(own);
        return rc;
    }
    if (e.kind == kNullDevice) {
        HANDLE h = null_device(READ_CONTROL_ | WRITE_DAC_);
        if (h == nullptr) return kal_ok;
        const entry_of_list device[] = { { kDevice, 0 } };
        const int rc = give ? set_entries(h, who, device, 1, false) : set_entries(h, who, nullptr, 0, false);
        CloseHandle(h);
        return rc;
    }
    const DWORD mask = e.kind == kImage || e.kind == kDriveTop ? kRead : kThrough;
    HANDLE h = at_path(e.path, READ_CONTROL_ | WRITE_DAC_, give ? 0 : kOpenReparsePoint);
    if (h == nullptr) {
        if (!give || e.kind != kImage) return kal_ok;
        HANDLE look = at_path(e.path, READ_CONTROL_);
        descriptor d;
        const bool is = look && d.read(look) && admits(d, mask, less);
        if (look) CloseHandle(look);
        return is ? kal_ok : kal_err_permission;
    }
    const entry_of_list one[] = { { mask, 0 } };
    // What is above a grant keeps an entry it has from another part of this start; a drive's top is given its own.
    const int rc = give ? set_entries(h, who, one, 1, e.kind != kDriveTop) : set_entries(h, who, nullptr, 0, false);
    CloseHandle(h);
    return give && e.kind != kImage ? kal_ok : rc;
}

// A READ-ONLY PART OF A WRITABLE GRANT STAYS WHERE IT IS. A directory is renamed by whoever may delete it, or may
// delete what its directory holds: on the way down to such a part neither is given, so the part cannot be moved away
// and another made in its place. What the directories on the way hold is deleted and renamed as before.
void hold_in_place(const sid& who, const wchar_t* part, okw_uptr n, okw_uptr writable_len) {
    wchar_t at[okw::kMaxName];
    constexpr DWORD kDeleteChild = 0x40u;
    const entry_of_list on_the_way[] = { { kWrite & ~static_cast<DWORD>(DELETE) & ~kDeleteChild, 0 },
                                         { kWrite, kObjectInherit | kContainerInherit | kInheritOnly } };
    for (okw_uptr i = writable_len; i < n; ++i) {
        if (part[i] != L'\\' && i != writable_len) continue;
        for (okw_uptr k = 0; k < i; ++k) at[k] = part[k];
        at[i] = 0;
        if (HANDLE h = at_path(at, kChange, kOpenReparsePoint)) {
            set_entries(h, who, on_the_way, 2, false);
            CloseHandle(h);
        }
    }
}

// --- what a later grant's name covers ----------------------------------------
//
// A GRANT WHOSE NAME LIES BENEATH AN EARLIER ONE'S COVERS THAT PART OF IT (openkal 0.27.8, clause 7.27, rule 1): what
// stands at that place in the earlier grant is out of reach, where it is not the later grant's own directory. It is
// left out of what the earlier one gives. Where every container reaches it anyway, the start cannot be held.
struct named_grant {
    wchar_t* name = nullptr;
    okw_uptr n = 0, room = 0;
    HANDLE   dir = nullptr;
    okw_u32  entry_at = ~0u;   // its tree among the start's entries, or none
};
struct grant_names {
    bytes memory;
    named_grant* at = nullptr;
    kal_uintptr n = 0;
    ~grant_names() {
        for (kal_uintptr i = 0; i < n; ++i) {
            if (at[i].name) kal_free(at[i].name, at[i].room * sizeof(wchar_t), alignof(wchar_t));
            if (at[i].dir) CloseHandle(at[i].dir);
        }
    }
    bool room_for(kal_uintptr count) {
        if (count == 0) return true;
        if (!memory.room(count * sizeof(named_grant))) return false;
        at = reinterpret_cast<named_grant*>(memory.at);
        for (kal_uintptr i = 0; i < count; ++i) at[i] = named_grant{};
        n = count;
        return true;
    }
};
// The name in the system's units, with its separators one way and none at its end.
bool read_name(named_grant& g, const char* name, kal_uintptr len) {
    g.room = len + 1;
    g.name = static_cast<wchar_t*>(kal_alloc(g.room * sizeof(wchar_t), alignof(wchar_t)));
    if (!g.name) return false;
    const int made = len == 0 ? 0 : MultiByteToWideChar(CP_UTF8, 0, name, static_cast<int>(len), g.name, static_cast<int>(len));
    g.n = made > 0 ? static_cast<okw_uptr>(made) : 0;
    for (okw_uptr i = 0; i < g.n; ++i) if (g.name[i] == L'/') g.name[i] = L'\\';
    while (g.n > 1 && g.name[g.n - 1] == L'\\') --g.n;
    g.name[g.n] = 0;
    return true;
}
int leave_out_what_is_covered(start& s, grant_names& grants) {
    for (kal_uintptr j = 1; j < grants.n; ++j) {
        named_grant& later = grants.at[j];
        identity its_own{};
        if (!later.dir || !okw::node_identity(later.dir, its_own.at)) continue;
        for (kal_uintptr i = 0; i < j; ++i) {
            named_grant& earlier = grants.at[i];
            if (!earlier.dir || earlier.n == 0 || !beneath(earlier.name, earlier.n, later.name, later.n)) continue;
            okw_uptr from = earlier.n;
            while (from < later.n && later.name[from] == L'\\') ++from;
            HANDLE there = at_name(earlier.dir, later.name + from, (later.n - from) * 2, FILE_READ_ATTRIBUTES | READ_CONTROL_,
                                   okw::file_open_reparse_point, nullptr);
            if (!there) continue;    // nothing stands there
            identity found{};
            const bool told = okw::node_identity(there, found.at);
            if (!told || (found.at[0] == its_own.at[0] && found.at[1] == its_own.at[1])) { CloseHandle(there); continue; }
            descriptor d;
            const bool anyway = d.read(there) && admits(d, kRead, s.less);
            CloseHandle(there);
            if (anyway) return kal_err_not_supported;
            if (earlier.entry_at == ~0u) continue;
            entry& e = s.entries[earlier.entry_at];
            // The grant's own directory, where the two have one name: it gives nothing.
            identity top{};
            if (okw::node_identity(e.top, top.at) && top.at[0] == found.at[0] && top.at[1] == found.at[1]) e.kind = kNothing;
            else if (!cover(e, found)) return kal_err_no_memory;
        }
    }
    return kal_ok;
}

// --- the record of what was given --------------------------------------------
constexpr wchar_t kRecords[] = L"Software\\openkal\\confined";
constexpr okw_u32 kRecordOfThisForm = 0x314b4f4bu;   // "KOK1"

void record_key(const wchar_t* name, wchar_t (&out)[96]) {
    okw_uptr at = 0;
    for (; kRecords[at]; ++at) out[at] = kRecords[at];
    out[at++] = L'\\';
    for (okw_uptr i = 0; name[i] && at < 95; ++i) out[at++] = name[i];
    out[at] = 0;
}
kal_u64 started_at(HANDLE process) {
    FILETIME made_at{}, ended{}, kernel{}, user{};
    if (!GetProcessTimes(process, &made_at, &ended, &kernel, &user)) return 0;
    return (static_cast<kal_u64>(made_at.dwHighDateTime) << 32) | made_at.dwLowDateTime;
}

// The name of a record of what was handed over later has no profile of this system's (`hand_over').
constexpr wchar_t kLent[] = L"openkal-lent.";
bool is_lent(const wchar_t* name) {
    okw_uptr i = 0;
    while (kLent[i] && name[i] == kLent[i]) ++i;
    return kLent[i] == 0;
}
// Such a name, or a start's: a word and twelve bytes nobody else has.
int name_record(start& s, const wchar_t* word) {
    unsigned char random[12];
    if (const int rc = kal_random_fill(random, sizeof random); rc != kal_ok) return rc;
    okw_uptr at = 0;
    for (const wchar_t* p = word; *p; ++p) s.name[at++] = *p;
    for (const unsigned char byte : random) {
        s.name[at++] = L"0123456789abcdef"[byte >> 4];
        s.name[at++] = L"0123456789abcdef"[byte & 15];
    }
    s.name[at] = 0;
    return kal_ok;
}

bool write_record(const start& s, bool with_starter) {
    okw_uptr size = 24 + 68;
    for (okw_u32 i = 0; i < s.count; ++i) size += 8 + ((s.entries[i].len * 2 + 3) & ~okw_uptr{3});
    bytes out;
    if (!out.room(size)) return false;
    unsigned char* p = out.at;
    for (okw_uptr i = 0; i < size; ++i) p[i] = 0;
    const kal_u64 mine = started_at(GetCurrentProcess());
    put32(p, kRecordOfThisForm);
    put32(p + 4, with_starter ? GetCurrentProcessId() : 0);
    put32(p + 8, static_cast<DWORD>(mine));
    put32(p + 12, static_cast<DWORD>(mine >> 32));
    put32(p + 16, s.count);
    for (int i = 0; i < 68; ++i) p[20 + i] = s.who.b[i];
    p += 24 + 68;
    for (okw_u32 i = 0; i < s.count; ++i) {
        put32(p, s.entries[i].kind);
        put32(p + 4, s.entries[i].len);
        const auto* from = reinterpret_cast<const unsigned char*>(s.entries[i].path);
        for (okw_u32 k = 0; k < s.entries[i].len * 2; ++k) p[8 + k] = from[k];
        p += 8 + ((s.entries[i].len * 2 + 3) & ~okw_uptr{3});
    }
    wchar_t key[96];
    record_key(s.name, key);
    HKEY_ k = nullptr;
    if (calls().create_key(current_user(), key, 0, nullptr, 0, KEY_WRITE_, nullptr, &k, nullptr) != 0) return false;
    const long r = calls().set_value(k, L"given", 0, REG_BINARY_, out.at, static_cast<DWORD>(size));
    calls().close_key(k);
    return r == 0;
}
void erase_record(const wchar_t* name) {
    wchar_t key[96];
    record_key(name, key);
    calls().delete_key(current_user(), key);
}

// Whether the folder this system made for the profile `name' is still there.
bool folder_left(const wchar_t* name) {
    char local[1024];
    const kal_intptr n = kal_env_var("LOCALAPPDATA", 12, local, sizeof local);
    if (n <= 0 || n >= static_cast<kal_intptr>(sizeof local)) return false;
    wchar_t at[1200];
    int k = MultiByteToWideChar(CP_UTF8, 0, local, static_cast<int>(n), at, 1100);
    if (k <= 0) return false;
    for (const wchar_t* p = L"\\Packages\\"; *p; ++p) at[k++] = *p;
    for (const wchar_t* p = name; *p && k < 1199; ++p) at[k++] = *p;
    at[k] = 0;
    HANDLE there = at_path(at, FILE_READ_ATTRIBUTES);
    if (there == nullptr) return false;
    CloseHandle(there);
    return true;
}

// --- its desktop -------------------------------------------------------------
//
// WHAT IT SHOWS IS APART FROM THE PERSON'S (0.24.15). A container does not refuse a window: a confined program put its
// windows on the person's desktop and found theirs there by a title. So each start is given a desktop of its own, in a
// window station that is not the one a person is at. Its windows and their titles, the messages between them, its
// hooks, its global atoms and its clipboard are there, and so are those of every program it starts.
//
// THE STATION is the one this system names after the logon session, which any program may make and only an
// administrator may name otherwise. There is one per logon session, shared by every confined start of it; its list
// names the capability that every container of this implementation holds, with what this system gives a container on a
// person's station. THE DESKTOP is the start's alone: it bears the start's name, and its list names the start's
// identifier, so that no other container opens it. Each goes with its last handle and its last program, so nothing is
// recorded.
//
// THE DESKTOP IS MADE BY THE STATION'S HANDLE (`NtUserCreateDesktopEx'), not by `CreateDesktopW', which makes one in
// the station of the calling process: that would have to be changed for the moment, for every context of this program.
//
// NOT A BOUNDARY AGAINST A PROGRAM THAT ASKS FOR THE PERSON'S. The system's own list of a person's station and desktop
// admits every container, and a program that names `WinSta0\Default' for one it starts has it started there, where
// its container and its unit's limits hold it as before. An entry that denies this implementation's containers that
// list does not change it (measured, Windows Server 2025), and taking the system's entry out would take the desktop
// from every program of the person's that runs in a container.
constexpr DWORD kStationOfAContainer = 0x00020327u;   // what this system gives a container on `WinSta0'
constexpr DWORD kStationAll          = 0x000F037Fu;
constexpr DWORD kDesktopOfItsOwn     = 0x000201FFu;   // every right of a desktop's, and to read its list
constexpr DWORD kDesktopAll          = 0x000F01FFu;
// What the starter holds it by, and asks no less: a desktop is not made for a handle that may not create a window on it
// (measured, Windows Server 2025: ERROR_NOT_ENOUGH_MEMORY).
constexpr DWORD kDesktopHeld         = 0x00000003u;   // DESKTOP_READOBJECTS | DESKTOP_CREATEWINDOW

struct window_calls {
    HANDLE (OKW_API* create_station)(LPCWSTR, DWORD, DWORD, SECURITY_ATTRIBUTES*);
    BOOL (OKW_API* close_station)(HANDLE);
    BOOL (OKW_API* object_information)(HANDLE, int, void*, DWORD, DWORD*);
    BOOL (OKW_API* close_desktop)(HANDLE);
    HANDLE (OKW_API* create_desktop)(okw::object_attributes*, okw::unicode_string*, void*, DWORD, DWORD, DWORD);
    bool complete() const { return create_station && close_station && object_information && close_desktop && create_desktop; }
};
const window_calls& windows() {
    static window_calls c;
    static volatile long long found = 0;
    if (okw::atomic::load(&found) == 0) {
        static const wchar_t user[] = L"user32.dll";
        from_system(c.create_station, user, "CreateWindowStationW");
        from_system(c.close_station, user, "CloseWindowStation");
        from_system(c.object_information, user, "GetUserObjectInformationW");
        from_system(c.close_desktop, user, "CloseDesktop");
        from_system(c.create_desktop, L"win32u.dll", "NtUserCreateDesktopEx");
        okw::atomic::store(&found, 1);
    }
    return c;
}

void leave_desktop(start& s) {
    if (s.desktop) windows().close_desktop(s.desktop);
    if (s.station) windows().close_station(s.station);
    s.desktop = s.station = nullptr;
}

// With `one_at_a_time' held: the station's list is read and written. A system that has no windows has nothing to be
// apart from, and the start goes on without; one that has them and makes no desktop refuses the start.
int give_a_desktop(start& s) {
    const window_calls& w = windows();
    if (!w.create_station && !w.create_desktop) return kal_ok;
    if (!w.complete()) return kal_err_not_supported;

    sid user{};
    if (!token_of(GetCurrentProcess()).identifier(kTokenUser, user)) return kal_err_not_supported;

    alignas(8) unsigned char sd[512];
    const sid station_who[] = { user, system_account(), rendezvous_capability() };
    const DWORD station_may[] = { kStationAll, kStationAll, kStationOfAContainer };
    low_descriptor(sd, station_who, station_may, 3);
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof sa;
    sa.lpSecurityDescriptor = sd;
    // No name: the station of this logon session, opened where it is there already.
    s.station = w.create_station(nullptr, 0, 0x0002u /* WINSTA_READATTRIBUTES */ | 0x0008u /* WINSTA_CREATEDESKTOP */
                                                  | READ_CONTROL_ | WRITE_DAC_, &sa);
    if (!s.station) return kal_err_not_supported;
    // One that was there (a service's own, or another program's making) may not name the capability yet.
    const entry_of_list of_the_station[] = { { kStationOfAContainer, 0 } };
    if (const int rc = set_entries(s.station, rendezvous_capability(), of_the_station, 1, false); rc != kal_ok) return rc;

    wchar_t station[64];
    DWORD needed = 0;
    if (!w.object_information(s.station, 2 /* UOI_NAME */, station, sizeof station, &needed)) return kal_err_not_supported;

    const sid desktop_who[] = { user, system_account(), s.who };
    const DWORD desktop_may[] = { kDesktopAll, kDesktopAll, kDesktopOfItsOwn };
    low_descriptor(sd, desktop_who, desktop_may, 3);
    const okw_uptr name_length = wide_length(s.name);
    okw::unicode_string name{ static_cast<unsigned short>(name_length * 2), static_cast<unsigned short>(name_length * 2), s.name };
    okw::object_attributes attributes{};
    attributes.length = sizeof attributes;
    attributes.root_directory = s.station;
    attributes.object_name = &name;
    attributes.attributes = 0x40u;   // OBJ_CASE_INSENSITIVE
    attributes.security_descriptor = sd;
    s.desktop = w.create_desktop(&attributes, nullptr, nullptr, 0, kDesktopHeld, 0);
    if (!s.desktop) return kal_err_not_supported;

    okw_uptr at = 0;
    for (const wchar_t* p = station; *p && at < 63; ++p) s.place[at++] = *p;
    s.place[at++] = L'\\';
    for (const wchar_t* p = s.name; *p && at < 127; ++p) s.place[at++] = *p;
    s.place[at] = 0;
    return kal_ok;
}

// Everything a start was given, taken back, and the start with it.
void release_entries(start& s) {
    for (okw_u32 i = 0; i < s.count; ++i) {
        if (s.entries[i].path) kal_free(s.entries[i].path, (s.entries[i].len + 1) * sizeof(wchar_t), alignof(wchar_t));
        if (s.entries[i].top) CloseHandle(s.entries[i].top);
        if (s.entries[i].covered) kal_free(s.entries[i].covered, s.entries[i].covered_room * sizeof(identity), alignof(identity));
    }
    if (s.entries) kal_free(s.entries, s.room * sizeof(entry), alignof(entry));
    s.entries = nullptr;
    s.count = s.room = 0;
}
void take_back(start& s) {
    for (okw_u32 i = s.count; i-- > 0;) apply(s.who, s.entries[i], false, s.less);
    // A FOLDER THAT COULD NOT BE REMOVED IS A LATER START'S TO REMOVE: another program still holds a file of it, the
    // memory this one's program handed out, and Windows Server removes no file that is held. The record stays, with
    // nothing given and no starter, and the next confined start removes the profile again, as this system's
    // documentation asks of a removal that failed.
    bool left = false;
    if (s.profiled) left = calls().delete_profile(s.name) < 0 || folder_left(s.name);
    release_entries(s);
    leave_desktop(s);
    if (s.recorded && !(left && write_record(s, false))) erase_record(s.name);
    if (s.job) CloseHandle(s.job);
    if (s.program) CloseHandle(s.program);
    s.job = s.program = nullptr;
}

// One program at a time changes lists and records, of those of one session.
struct one_at_a_time {
    HANDLE h;
    one_at_a_time() : h(CreateMutexW(nullptr, FALSE, L"Local\\openkal-confine")) { if (h) WaitForSingleObject(h, INFINITE); }
    ~one_at_a_time() { if (h) { ReleaseMutex(h); CloseHandle(h); } }
};

// Whether any program of the system runs in the container `who'.
bool runs_in(const sid& who) {
    using query_fn = long (OKW_API*)(int, void*, unsigned long, unsigned long*);
    const auto query = reinterpret_cast<query_fn>(okw::system_function(L"ntdll.dll", "NtQuerySystemInformation"));
    if (!query) return true;
    bytes all;
    unsigned long needed = 512 * 1024;
    long r = static_cast<long>(0xC0000004);   // STATUS_INFO_LENGTH_MISMATCH
    for (int i = 0; i < 8 && r == static_cast<long>(0xC0000004); ++i) {
        if (!all.room(needed + 65536)) return true;
        r = query(5 /* SystemProcessInformation */, all.at, static_cast<unsigned long>(all.n), &needed);
    }
    if (!okw::ok(r)) return true;
    for (const unsigned char* at = all.at;;) {
        const auto id = *reinterpret_cast<const unsigned long long*>(at + 0x50);
        if (id != 0)
            if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(id))) {
                sid theirs{};
                const token_of token(p);
                const bool in = token.identifier(kTokenAppContainerSid, theirs) && same(theirs.b, who);
                CloseHandle(p);
                if (in) return true;
            }
        const DWORD next = *reinterpret_cast<const DWORD*>(at);
        if (next == 0) return false;
        at += next;
    }
}

// What an earlier start was given and nobody took back: its starter ended, and no program of its identity runs.
void sweep() {
    HKEY_ records = nullptr;
    if (calls().open_key(current_user(), kRecords, 0, KEY_READ_, &records) != 0) return;
    constexpr DWORD kMany = 256;
    bytes names;
    DWORD n = 0;
    if (!names.room(kMany * 48 * sizeof(wchar_t))) { calls().close_key(records); return; }
    auto* const name = reinterpret_cast<wchar_t(*)[48]>(names.at);
    for (DWORD i = 0; i < 4096 && n < kMany; ++i) {
        DWORD len = 48;
        if (calls().next_key(records, i, name[n], &len, nullptr, nullptr, nullptr, nullptr) != 0) break;
        ++n;
    }
    calls().close_key(records);
    for (DWORD i = 0; i < n; ++i) {
        wchar_t key[96];
        record_key(name[i], key);
        HKEY_ k = nullptr;
        if (calls().open_key(current_user(), key, 0, KEY_READ_, &k) != 0) continue;
        DWORD size = 0, type = 0;
        bytes value;
        const bool read = calls().query_value(k, L"given", nullptr, &type, nullptr, &size) == 0 && size >= 92 && value.room(size)
                       && calls().query_value(k, L"given", nullptr, &type, value.at, &size) == 0;
        calls().close_key(k);
        const unsigned char* p = value.at;
        if (!read || dword(p) != kRecordOfThisForm) continue;   // another form's, which that one reads
        if (HANDLE starter = OpenProcess(static_cast<DWORD>(PROCESS_QUERY_LIMITED_INFORMATION) | static_cast<DWORD>(SYNCHRONIZE), FALSE, dword(p + 4))) {
            const kal_u64 then = dword(p + 8) | (static_cast<kal_u64>(dword(p + 12)) << 32);
            const bool alive = started_at(starter) == then && WaitForSingleObject(starter, 0) != WAIT_OBJECT_0;
            CloseHandle(starter);
            if (alive) continue;
        }
        start s{};
        s.who = copied(p + 20);
        if (s.who.b[1] == 0 || runs_in(s.who)) continue;
        for (okw_uptr j = 0; name[i][j] && j < 39; ++j) s.name[j] = name[i][j];
        const unsigned char* const end = p + size;
        const DWORD count = dword(p + 16);
        p += 24 + 68;
        bool whole = true;
        for (DWORD j = 0; j < count && whole; ++j) {
            whole = p + 8 <= end && p + 8 + dword(p + 4) * 2 <= end
                 && add(s, dword(p), reinterpret_cast<const wchar_t*>(p + 8), dword(p + 4));
            if (whole) p += 8 + ((dword(p + 4) * 2 + 3) & ~DWORD{3});
        }
        s.recorded = whole;
        s.profiled = whole && !is_lent(s.name);
        take_back(s);
    }
}

// --- the starts that run -----------------------------------------------------
SRWLOCK_ g_lock{};
start*   g_running = nullptr;
HANDLE   g_port = nullptr;

// Whether nobody runs any more that what `s' was given is for.
bool job_has_none(HANDLE job);
bool is_over(const start& s) { return s.program ? WaitForSingleObject(s.program, 0) == WAIT_OBJECT_0 : job_has_none(s.job); }
bool job_has_none(HANDLE job) {
    JOB_ACCOUNTING_ a{};
    return QueryInformationJobObject(job, JobObjectBasicAccountingInformation_, &a, sizeof a, nullptr) && a.ActiveProcesses == 0;
}
// Takes back what `s' was given and releases it. With `g_lock' held, which is held until it is done: whoever waited
// for the program finds it taken back.
void finish(start* s) {
    for (start** at = &g_running; *at; at = &(*at)->next)
        if (*at == s) { *at = s->next; break; }
    { const one_at_a_time only; take_back(*s); }
    kal_free(s, sizeof(start), alignof(start));
}

constexpr DWORD kActiveProcessZero = 4;
DWORD OKW_API watch_units(LPVOID) {
    for (;;) {
        DWORD message = 0;
        unsigned long long key = 0;
        OVERLAPPED* detail = nullptr;
        if (!GetQueuedCompletionStatus(g_port, &message, &key, &detail, INFINITE) || message != kActiveProcessZero) continue;
        AcquireSRWLockExclusive(&g_lock);
        for (start* s = g_running; s; s = s->next)
            if (reinterpret_cast<unsigned long long>(s) == key && is_over(*s)) { finish(s); break; }
        ReleaseSRWLockExclusive(&g_lock);
    }
}
bool watching() {
    AcquireSRWLockExclusive(&g_lock);
    if (g_port == nullptr) {
        g_port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 1);
        HANDLE t = g_port ? CreateThread(nullptr, 0, watch_units, nullptr, 0, nullptr) : nullptr;
        if (t) CloseHandle(t);
        else if (g_port) { CloseHandle(g_port); g_port = nullptr; }
    }
    const bool is = g_port != nullptr;
    ReleaseSRWLockExclusive(&g_lock);
    return is;
}

// The program ends: what a start whose unit is empty was given is taken back now, since nothing else here will.
void take_back_what_ended() {
    if (g_running == nullptr) return;
    AcquireSRWLockExclusive(&g_lock);
    for (start* s = g_running; s;) {
        start* const next = s->next;
        if (is_over(*s)) finish(s);
        s = next;
    }
    ReleaseSRWLockExclusive(&g_lock);
}

}  // namespace

OKW_END_FN(containers_at_exit) { take_back_what_ended(); }
OKW_AT_END(containers_at_exit);

namespace okw {

okw_uptr final_dos_name(void* h, wchar_t* out, okw_uptr cap) {
    const DWORD n = GetFinalPathNameByHandleW(h, out, static_cast<DWORD>(cap), 0);
    if (n != 0 || GetLastError() != ERROR_ACCESS_DENIED) return n;
    kal_u64 want[2], is[2];
    wchar_t tail[kMaxName];
    const DWORD m = GetFinalPathNameByHandleW(h, tail, kMaxName, 0x4u /* VOLUME_NAME_NONE */);
    if (m == 0 || m >= kMaxName || m + 7 >= cap || !node_identity(h, want)) { SetLastError(ERROR_ACCESS_DENIED); return 0; }
    // The drive this program works on first: it is nearly always that one.
    wchar_t here[kMaxName];
    const DWORD w = GetCurrentDirectoryW(kMaxName, here);
    const wchar_t first = w >= 2 && here[1] == L':' ? static_cast<wchar_t>(here[0] & ~0x20) : L'C';
    const DWORD drives = GetLogicalDrives();
    for (int i = -1; i < 26; ++i) {
        const wchar_t letter = i < 0 ? first : static_cast<wchar_t>(L'A' + i);
        if (i >= 0 && (letter == first || !(drives & (1u << i)))) continue;
        const wchar_t head[] = { L'\\', L'\\', L'?', L'\\', letter, L':' };
        okw_uptr at = 0;
        for (; at < 6; ++at) out[at] = head[at];
        for (DWORD k = 0; k <= m; ++k) out[at + k] = tail[k];
        HANDLE there = at_path(out, FILE_READ_ATTRIBUTES);
        const bool this_one = there && node_identity(there, is) && is[0] == want[0] && is[1] == want[1];
        if (there) CloseHandle(there);
        if (this_one) return 6 + m;
    }
    SetLastError(ERROR_ACCESS_DENIED);
    return 0;
}

}  // namespace okw

namespace okw::confine {

bool inside_a_container() {
    static volatile long long answer = 0;   // 0 not asked, 1 no, 2 yes
    long long a = okw::atomic::load(&answer);
    if (a == 0) {
        const token_of token(GetCurrentProcess());
        DWORD in = 0;
        ULONG got = 0;
        const bool asked = token.h && NtQueryInformationToken(token.h, kTokenIsAppContainer, &in, sizeof in, &got) >= 0;
        a = asked && in != 0 ? 2 : 1;
        okw::atomic::store(&answer, a);
    }
    return a == 2;
}

// Wine exports the profile's functions and holds nobody to a container: nothing is claimed there.
bool available() {
    return !inside_a_container() && okw::system_function(L"ntdll.dll", "wine_get_version") == nullptr && calls().complete();
}

held::~held() {
    if (s_ == nullptr) return;
    { const one_at_a_time only; take_back(*s_); }
    kal_free(s_, sizeof(start), alignof(start));
}

void* held::capabilities() { return &s_->sc; }
unsigned long long held::capabilities_size() { return sizeof(security_capabilities); }

bool held::less_privileged() { return s_ != nullptr && s_->less; }
wchar_t* held::desktop() { return s_ != nullptr && s_->desktop ? s_->place : nullptr; }

int held::prepare(const wchar_t* image, kal_dir work, const kal_preopen* grants, kal_uintptr count, network net) {
    if (!available() || !every_volume_records_lists()) return kal_err_not_supported;
    s_ = static_cast<start*>(kal_alloc(sizeof(start), alignof(start)));
    if (!s_) return kal_err_no_memory;
    *s_ = start{};
    start& s = *s_;
    const one_at_a_time only;
    sweep();

    if (const int rc = name_record(s, L"openkal."); rc != kal_ok) return rc;
    void* derived = nullptr;
    if (calls().derive(s.name, &derived) < 0 || derived == nullptr) return kal_err_not_supported;
    s.who = copied(derived);
    calls().free_sid(derived);

    // The caller's network, where the start asks none of its own: what a program of this system holds as capabilities.
    // NONE AT ALL, THE LOOPBACK INCLUDED, is a less privileged container with no capability of a network: the
    // system's socket device refuses it an IPv4 or IPv6 socket of either kind, asked of it past Winsock too
    // (measured on Windows Server 2022, 2025 and Windows 11 Arm), and lets it make a local one.
    DWORD caps = 0;
    s.capability[caps++] = rendezvous_capability();
    s.less = net == network::none;
    if (s.less) s.capability[caps++] = registry_read();
    if (net == network::callers) {
        s.capability[caps++] = internet_client();
        s.capability[caps++] = private_networks();
    }
    for (DWORD i = 0; i < caps; ++i) s.capability_list[i] = { s.capability[i].b, 4 /* SE_GROUP_ENABLED */ };
    s.sc = { s.who.b, s.capability_list, caps, 0 };

    // THE GRANTS, the outer ones first, so that what one beneath another says of its own part is what holds there.
    wchar_t path[okw::kMaxName];
    grant_names names;
    if (!names.room_for(count)) return kal_err_no_memory;
    for (kal_uintptr i = 0; i < count; ++i) {
        const okw::directory dir(grants[i].dir.h);
        if (!dir) return kal_err_invalid;
        if (!read_name(names.at[i], grants[i].name, grants[i].len)) return kal_err_no_memory;
        if (!DuplicateHandle(GetCurrentProcess(), dir, GetCurrentProcess(), &names.at[i].dir, 0, FALSE, DUPLICATE_SAME_ACCESS))
            names.at[i].dir = nullptr;
        const bool writable = !(okw::rights::of(dir) & okw::rights::read_only);
        const okw_uptr n = okw::final_dos_name(dir, path, okw::kMaxName - 1);
        // A DRIVE'S TOP, AND THE NETWORK'S NAMES, ARE GIVEN TO NOBODY: it would be every file of a disk. Read-only,
        // the program has the handle and finds beneath it what every container does and what other grants give;
        // writable, it is refused.
        if (n == 0 || n >= okw::kMaxName - 1 || !on_a_drive(path, n) || n == kTop) {
            if (writable) return kal_err_not_supported;
            // The top's own names are what a directory held open lists, and what a program that opens its working
            // directory by name asks for: given where the caller may change the top's list, and nothing beneath.
            if (n == kTop && on_a_drive(path, n) && !add(s, kDriveTop, path, n)) return kal_err_no_memory;
            continue;
        }
        path[n] = 0;
        const okw_u32 before = s.count;
        if (const int rc = add_tree(s, dir, path, n, writable); rc != kal_ok) return rc;
        if (s.count != before) names.at[i].entry_at = before;
    }
    if (const int rc = leave_out_what_is_covered(s, names); rc != kal_ok) return rc;
    for (okw_u32 i = 1; i < s.count; ++i) {
        const entry e = s.entries[i];
        okw_u32 k = i;
        const auto after = [&](const entry& x) { return x.len > e.len || (x.len == e.len && x.kind == kTreeWrite && e.kind == kTreeRead); };
        for (; k > 0 && after(s.entries[k - 1]); --k) s.entries[k] = s.entries[k - 1];
        s.entries[k] = e;
    }
    const okw_u32 trees = s.count;

    // The directory it runs in, which the system opens in the program as it starts.
    {
        const okw::directory run(work.h);
        const okw_uptr n = run ? okw::final_dos_name(run, path, okw::kMaxName - 1) : 0;
        if (n != 0 && n < okw::kMaxName - 1 && on_a_drive(path, n) && !within_a_tree(s, path, n)) {
            if (!add(s, kThroughOnly, path, n) || !add_above(s, path, n)) return kal_err_no_memory;
        }
    }
    // The program's own file, by the name of the file a link leads to.
    {
        HANDLE file = at_path(image, FILE_READ_ATTRIBUTES);
        if (file == nullptr) return okw::translate_win32(GetLastError());
        const okw_uptr n = okw::final_dos_name(file, path, okw::kMaxName - 1);
        CloseHandle(file);
        if (n == 0 || n >= okw::kMaxName - 1 || !on_a_drive(path, n)) return kal_err_not_supported;
        path[n] = 0;
        if (!within_a_tree(s, path, n) && (!add(s, kImage, path, n) || !add_above(s, path, n))) return kal_err_no_memory;
    }
    for (okw_u32 i = 0; i < trees; ++i)
        if (!add_above(s, s.entries[i].path, s.entries[i].len)) return kal_err_no_memory;
    // The null device, where no container is admitted to it by the system's own list.
    if (HANDLE h = null_device(READ_CONTROL_)) {
        descriptor d;
        const bool open_already = d.read(h) && admits(d, kDevice, s.less);
        CloseHandle(h);
        if (!open_already && !add(s, kNullDevice, nullptr, 0)) return kal_err_no_memory;
    }

    s.recorded = true;    // from here what is left of it is removed with the rest
    if (!write_record(s, true)) return kal_err_not_supported;
    void* registered = nullptr;
    if (calls().create_profile(s.name, s.name, L"a program openkal started", nullptr, 0, &registered) < 0) return kal_err_not_supported;
    if (registered) calls().free_sid(registered);
    s.profiled = true;
    for (okw_u32 i = 0; i < s.count; ++i)
        if (const int rc = apply(s.who, s.entries[i], true, s.less); rc != kal_ok) return rc;
    for (okw_u32 i = 0; i < trees; ++i) {
        const entry& part = s.entries[i];
        if (part.kind != kTreeRead) continue;
        for (okw_u32 k = 0; k < trees; ++k) {
            const entry& whole = s.entries[k];
            if (whole.kind == kTreeWrite && whole.len < part.len && beneath(whole.path, whole.len, part.path, part.len))
                hold_in_place(s.who, part.path, part.len, whole.len);
        }
    }
    return give_a_desktop(s);
}

int held::enter(HANDLE process) {
    if (!watching()) return kal_err_no_memory;
    start& s = *s_;
    s.job = CreateJobObjectW(nullptr, nullptr);
    if (!s.job) return okw::translate_win32(GetLastError());
    JOB_PORT_ port{ s_, g_port };
    if (!SetInformationJobObject(s.job, JobObjectAssociateCompletionPortInformation_, &port, sizeof port))
        return okw::translate_win32(GetLastError());
    // ITS DESKTOP IS NOT THE PERSON'S TO IT: no window or clipboard of a program outside its unit is reached, and it
    // does not log the person off. A system that does not take such a limit on a unit within a unit is left without
    // it, and the container's own boundary is what holds.
    DWORD limits = 0xffu;   // every JOB_OBJECT_UILIMIT_*
    const bool limited = SetInformationJobObject(s.job, 4 /* JobObjectBasicUIRestrictions */, &limits, sizeof limits) != 0;
    if (!AssignProcessToJobObject(s.job, process)) {
        const DWORD why = GetLastError();
        limits = 0;
        if (!limited || !SetInformationJobObject(s.job, 4, &limits, sizeof limits) || !AssignProcessToJobObject(s.job, process))
            return okw::translate_win32(why);
    }
    // A system that does not know the start's word for a less privileged container makes an ordinary one, which
    // has its own loopback: what was asked is looked for in the program's token, before it runs.
    if (s.less && !made_less_privileged(process)) return kal_err_not_supported;
    s.pid = GetProcessId(process);
    // IT PUTS NO BOX ON THE PERSON'S DESKTOP. A program that cannot start in a container is reported by this system
    // with a box that waits for a person, which every program of the session then sees by its title, another confined
    // one among them (measured: `schtasks.exe - Application Error'). With the mode inherited by what it starts, the
    // start of such a program fails and says nothing.
    using set_fn = long (OKW_API*)(HANDLE, int, void*, unsigned long);
    if (const auto set = reinterpret_cast<set_fn>(okw::system_function(L"ntdll.dll", "NtSetInformationProcess"))) {
        DWORD mode = 2;   // the bit for critical errors clear, so they are failed; no box for a fault
        (void)set(process, 12 /* ProcessDefaultHardErrorMode */, &mode, sizeof mode);
    }
    return kal_ok;
}

void held::release() {
    AcquireSRWLockExclusive(&g_lock);
    s_->next = g_running;
    g_running = s_;
    ReleaseSRWLockExclusive(&g_lock);
    s_ = nullptr;
}

void ended(HANDLE process) {
    if (g_running == nullptr) return;
    const DWORD pid = GetProcessId(process);
    AcquireSRWLockExclusive(&g_lock);
    for (start* s = g_running; s; s = s->next) {
        if (s->pid != pid || s->program) continue;
        // The unit's count goes down a moment after its program's end is seen: asked again while every program the
        // unit still lists has ended.
        for (int i = 0; i < 200; ++i) {
            if (job_has_none(s->job)) { finish(s); break; }
            alignas(8) unsigned char list[8 + 8 * 64];
            const auto& l = *reinterpret_cast<const JOB_PROCESS_LIST_*>(list);
            if (!QueryInformationJobObject(s->job, JobObjectBasicProcessIdList_, list, sizeof list, nullptr)) break;
            bool runs = false;
            for (DWORD k = 0; k < l.NumberOfProcessIdsInList && !runs; ++k) {
                HANDLE m = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(l.ProcessIdList[k]));
                runs = m && WaitForSingleObject(m, 0) != WAIT_OBJECT_0;
                if (m) CloseHandle(m);
            }
            if (runs) break;
            Sleep(1);
        }
        break;
    }
    ReleaseSRWLockExclusive(&g_lock);
}

namespace {

void OKW_API the_program_has_ended(void* of, unsigned char) {
    AcquireSRWLockExclusive(&g_lock);
    for (start* s = g_running; s; s = s->next) {
        if (s != of || !s->program) continue;
        if (s->waits) calls().end_wait(s->waits);
        finish(s);
        break;
    }
    ReleaseSRWLockExclusive(&g_lock);
}

// With both locks held.
int hand_to(start& s, HANDLE dir, const wchar_t* path, okw_uptr n, bool writable) {
    // It has it, by a directory that this one is in.
    for (okw_u32 i = 0; i < s.count; ++i) {
        const entry& e = s.entries[i];
        if (tree(e.kind) && e.covered_n == 0 && (e.kind == kTreeWrite || !writable) && beneath(e.path, e.len, path, n)) return kal_ok;
    }
    const okw_u32 before = s.count;
    if (const int rc = add_tree(s, dir, path, n, writable); rc != kal_ok || s.count == before) return rc;
    if (!add_above(s, path, n)) return kal_err_no_memory;
    s.recorded = true;
    if (!write_record(s, true)) return kal_err_not_supported;
    for (okw_u32 i = before; i < s.count; ++i)
        if (const int rc = apply(s.who, s.entries[i], true, s.less); rc != kal_ok) return rc;
    // What it had within this one it has as before, and more than to read where that was so.
    for (okw_u32 i = 0; i < before; ++i)
        if (s.entries[i].kind == kTreeWrite && !writable && beneath(path, n, s.entries[i].path, s.entries[i].len))
            (void)apply(s.who, s.entries[i], true, s.less);
    return kal_ok;
}

}  // namespace

int hand_over(HANDLE process, HANDLE dir, bool writable) {
    if (!available()) return kal_err_not_supported;
    sid who{};
    if (!token_of(process).identifier(kTokenAppContainerSid, who)) return kal_err_not_supported;
    wchar_t path[okw::kMaxName];
    const okw_uptr n = okw::final_dos_name(dir, path, okw::kMaxName - 1);
    if (n == 0 || n >= okw::kMaxName - 1 || !on_a_drive(path, n) || n == kTop) return kal_err_not_supported;   // a drive's top is given to nobody
    path[n] = 0;
    AcquireSRWLockExclusive(&g_lock);
    const int rc = [&] {
        const one_at_a_time only;
        for (start* s = g_running; s; s = s->next)
            if (same(s->who.b, who)) return hand_to(*s, dir, path, n, writable);
        auto* const s = static_cast<start*>(kal_alloc(sizeof(start), alignof(start)));
        if (s == nullptr) return static_cast<int>(kal_err_no_memory);
        *s = start{};
        s->who = who;
        s->less = made_less_privileged(process);
        s->pid = GetProcessId(process);
        int made = name_record(*s, kLent);
        // Waited for by a handle that may do so: what the connection keeps may put handles into the program, and no more.
        s->program = made == kal_ok ? OpenProcess(static_cast<DWORD>(SYNCHRONIZE) | static_cast<DWORD>(PROCESS_QUERY_LIMITED_INFORMATION), FALSE, s->pid) : nullptr;
        if (made == kal_ok && s->program == nullptr) made = kal_err_permission;
        if (made == kal_ok) made = hand_to(*s, dir, path, n, writable);
        if (made != kal_ok || s->count == 0) {
            take_back(*s);
            kal_free(s, sizeof(start), alignof(start));
            return made;
        }
        s->next = g_running;
        g_running = s;
        // Where it cannot be waited for, it is taken back when this program ends, or by the next start.
        if (calls().begin_wait && calls().end_wait && !calls().begin_wait(&s->waits, s->program, the_program_has_ended, s, INFINITE, 8 /* WT_EXECUTEONLYONCE */)) s->waits = nullptr;
        return static_cast<int>(kal_ok);
    }();
    ReleaseSRWLockExclusive(&g_lock);
    return rc;
}

bool container_of(HANDLE process, wchar_t (&out)[192]) { return container_in(token_of(process).h, out); }
bool container_in(HANDLE token, wchar_t (&out)[192]) {
    sid who{};
    if (!identifier_in(token, kTokenAppContainerSid, who)) return false;
    okw_uptr at = 0;
    const auto put = [&](kal_u64 v) {
        wchar_t digits[24];
        int k = 0;
        do { digits[k++] = static_cast<wchar_t>(L'0' + v % 10); v /= 10; } while (v);
        while (k) out[at++] = digits[--k];
    };
    out[at++] = L'S'; out[at++] = L'-'; put(who.b[0]); out[at++] = L'-'; put(who.b[7]);
    for (unsigned i = 0; i < who.b[1] && at < 170; ++i) { out[at++] = L'-'; put(dword(who.b + 8 + 4 * i)); }
    out[at] = 0;
    return true;
}

rendezvous_security::rendezvous_security() {
    if (inside_a_container()) return;
    const token_of token(GetCurrentProcess());
    sid user{};
    if (!token.identifier(kTokenUser, user)) return;
    // What the system's own list of a pipe says (its user, the system and its administrators in full, everyone to
    // read), the capability every container of this implementation holds, and the lowest label: a program in a
    // container has that integrity and would otherwise write nothing.
    struct { sid who; DWORD mask; } const allowed[] = {
        { user, 0x001F01FFu }, { system_account(), 0x001F01FFu }, { administrators(), 0x001F01FFu },
        { everyone(), 0x00120089u }, { rendezvous_capability(), kReachesAListener },
    };
    sid who[5];
    DWORD mask[5];
    for (int i = 0; i < 5; ++i) { who[i] = allowed[i].who; mask[i] = allowed[i].mask; }
    low_descriptor(sd_, who, mask, 5);
    sa_.nLength = sizeof sa_;
    sa_.lpSecurityDescriptor = sd_;
    sa_.bInheritHandle = FALSE;
    ok_ = true;
}

}  // namespace okw::confine
