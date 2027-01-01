// openkal.conn's message shapes (openkal 0.27, clause 7.22; the channel of 0.26.3), as this system
// does it. conn.cpp dispatches here.
//
// A PAIR OF MESSAGE-MODE PIPES. A message is one write, read as one message
// and in one read, so that one its sender withdrew meanwhile (a send cancelled
// in a queue, event.cpp) is never read in part.
//
// EVERY PIPE IS OPENED OVERLAPPED (openkal 0.27.4). Upon a synchronous handle
// the system performs one transfer at a time, so a send waited for the receive
// another context was waiting in; and no port completes one, so a connection
// could not be submitted to a queue. A transfer made here carries an event of
// its own and is waited for. One opened synchronously, by a program of an
// earlier version, is used the same way and is refused by a queue alone.
//
// A HANDLE IS TAKEN OUT OF THE SENDER, NOT PUT INTO THE RECEIVER. A pipe names
// the process that opened its other end, and that is the opener still after
// the end was handed on to a started program, so the receiver cannot be
// named from here. So the sender keeps a copy of each handle it sends (the
// caller's stays the caller's), names itself and the copies' values in the
// message, and the receiver duplicates each copy out of the sender with
// DUPLICATE_CLOSE_SOURCE, which releases the sender's copy in the same step.
// Nothing is kept in a table here (clause 7.1). A message never received keeps
// its copies in the sender until the sender ends.
//
//     <count: u32> <sender: u32> { <kind: u32> <value: u64> } x count <the caller's bytes>
//
// A PROGRAM THAT GAVE UP ITS RIGHTS IS GIVEN THE HANDLES INSTEAD (0.24.12). One that runs at low integrity
// opens no program above it, so it can take nothing out of one. Whoever sends to it puts the copies into it:
// the count is marked with `kPlaced', and the second word names the receiver. The sender knows the receiver
// by what it received from it, so such a program speaks before it is given a handle. Values that somebody else
// says are the receiver's own are believed by a program below medium integrity alone, which is what whoever
// it speaks to is above; any other is told `kal_err_io'. One in a container is given them by whoever is not in it, also after they
// gave up their rights themselves (0.24.14, `receivers').
//
// WHOM A MESSAGE NAMES IS NOT BELIEVED, but held against who is at the other end (0.24.14, `other_end'). A confined
// program names any program of the person's it likes, and one that is not confined can open them all: it took what the
// named one held, or that program itself. What is named may be no more than who wrote: in the same container, or in
// none as they are, and at no higher integrity. Otherwise the message is `kal_err_permission'.
//
// A directory's kind carries above it the rights the handle was attenuated to (openkal 0.27.4),
// and the receiver's handle has those: an earlier receiver finds a kind it does not know.
//
// A MESSAGE THAT DOES NOT FIT STAYS. A read of no bytes waits for the next
// message and answers ERROR_MORE_DATA without taking any of it, which is also
// what a queue waits for; its size and its header are then read with
// PeekNamedPipe, which takes nothing.
#include "win.h"
#include "internal.h"
#include "handle.h"
#include "rights.h"
#include "lent.h"
#include "confine.h"
#include "without_waiting.h"
#include <openkal/conn.h>
#include <openkal/fs.h>
#include <openkal/memory.h>
#include <openkal/random.h>
#include <openkal/stream.h>
#include <openkal/time.h>
#include <openkal/types.h>

namespace {

constexpr kal_uintptr kMaxBytes = 65536;
constexpr kal_uintptr kMaxHandles = 64;
constexpr DWORD kEntry = 4 + 8;                       // kind, value
constexpr kal_u32 kKindMask = 0xffu, kRightsAt = 16, kOtherAt = 8;  // in the entry's word for the kind: a directory's rights,
                                                      // and who is at the other end of a connection (`standing')
constexpr DWORD kHead = 8;                            // count, sender
constexpr kal_u32 kCountMask = 0xffffu, kPlaced = 0x10000u;   // in the first word
constexpr DWORD kBuffer = kHead + kEntry * kMaxHandles + kMaxBytes;

void put_u32(unsigned char* p, kal_u32 v) { for (int i = 0; i < 4; ++i) p[i] = static_cast<unsigned char>(v >> (8 * i)); }
void put_u64(unsigned char* p, kal_u64 v) { for (int i = 0; i < 8; ++i) p[i] = static_cast<unsigned char>(v >> (8 * i)); }
kal_u32 get_u32(const unsigned char* p) { kal_u32 v = 0; for (int i = 3; i >= 0; --i) v = (v << 8) | p[i]; return v; }
kal_u64 get_u64(const unsigned char* p) { kal_u64 v = 0; for (int i = 7; i >= 0; --i) v = (v << 8) | p[i]; return v; }

// A buffer of this implementation's own, for one message.
struct held_bytes {
    unsigned char* at;
    kal_uintptr    size;
    held_bytes() : at(nullptr), size(0) {}
    ~held_bytes() { if (at) kal_free(at, size, 8); }
    held_bytes(const held_bytes&) = delete;
    held_bytes& operator=(const held_bytes&) = delete;
};

// ONE TRANSFER AFTER ANOTHER, EACH WAITED FOR HERE. The event's lowest position keeps the completion from a
// port the pipe is associated with (stream.cpp); the system resets the event as each transfer begins.
struct transfers {
    HANDLE     pipe;
    HANDLE     event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    OVERLAPPED ov{};
    DWORD      moved = 0;
    explicit transfers(HANDLE p) : pipe(p) {}
    ~transfers() { if (event) CloseHandle(event); }
    transfers(const transfers&) = delete;
    transfers& operator=(const transfers&) = delete;

    OVERLAPPED* next() {
        ov = OVERLAPPED{};
        ov.hEvent = reinterpret_cast<HANDLE>(reinterpret_cast<kal_uintptr>(event) | 1u);
        moved = 0;
        return &ov;
    }
    // What the system answered to the transfer once it is done; 0 where it succeeded.
    DWORD outcome(BOOL at_once) {
        if (at_once) return 0;
        const DWORD e = GetLastError();
        if (e != ERROR_IO_PENDING) return e;
        return GetOverlappedResult(pipe, &ov, &moved, TRUE) ? 0 : GetLastError();
    }
};

bool is_channel(HANDLE h) {
    if (h == nullptr || h == INVALID_HANDLE_VALUE || GetFileType(h) != FILE_TYPE_PIPE) return false;
    DWORD flags = 0;
    return GetNamedPipeInfo(h, &flags, nullptr, nullptr, nullptr) && (flags & PIPE_TYPE_MESSAGE) != 0;
}

// The system's handle a carried handle names, or null when it does not name one. A directory's
// is `dir', which the caller keeps until the handle is duplicated.
HANDLE handle_of(const kal_handle& c, okw::directory& dir) {
    switch (c.kind) {
        case KAL_KIND_STREAM:
        case KAL_KIND_STREAM_OWNED: return reinterpret_cast<HANDLE>(c.h);   // a stream is the handle itself
        case KAL_KIND_DIR:     return static_cast<HANDLE>(dir.open(c.h));
        case KAL_KIND_FILE:    return static_cast<HANDLE>(okw::unpack(c.h));
        case KAL_KIND_CONN: {   // a message-shaped connection; a stream-shaped one travels as its stream
            if (!okw::message_conn(c.h)) return nullptr;
            HANDLE h = static_cast<HANDLE>(okw::unpack(okw::conn_word(c.h)));
            return is_channel(h) ? h : nullptr;
        }
        case KAL_KIND_JOB:     return static_cast<HANDLE>(okw::unpack(okw::unit_word(c.h)));
        default:                return nullptr;
    }
}

// The kind a received handle is, given the kind it was sent as: a stream received is the receiver's
// own (openkal 0.27, clause 7.22).
kal_uintptr kind_received(kal_uintptr kind) {
    return kind == KAL_KIND_STREAM || kind == KAL_KIND_STREAM_OWNED ? KAL_KIND_STREAM_OWNED : kind;
}

// The word a received handle becomes: a stream is the handle itself, a connection a message-shaped one's word,
// every other kind a packed handle.
kal_uintptr word_of(kal_uintptr kind, HANDLE h) {
    if (kind_received(kind) == KAL_KIND_STREAM_OWNED) return reinterpret_cast<kal_uintptr>(h);
    const kal_uintptr w = okw::pack(h);
    if (kind == KAL_KIND_JOB && w != 0) return w | okw::kKeptUnit;
    return kind == KAL_KIND_CONN && w != 0 ? w | okw::kMessageConn : w;
}

// The integrity level of a program, as its token has it; above every level where it is not told.
constexpr kal_u32 kMediumIntegrity = 0x2000u, kNotTold = 0xffffffffu;
kal_u32 integrity_in(HANDLE token) {
    // A SID and its attributes, and behind them the SID: revision, count, six bytes of authority, and the level.
    struct { unsigned char* sid; DWORD attributes; alignas(8) unsigned char room[68]; } label{};
    ULONG written = 0;
    const long asked = NtQueryInformationToken(token, kTokenIntegrityLevel, &label, sizeof label, &written);
    return asked < 0 || label.sid == nullptr || label.sid[1] == 0 ? kNotTold : get_u32(label.sid + 8 + 4 * (label.sid[1] - 1));
}
kal_u32 integrity(HANDLE process) {
    HANDLE token = nullptr;
    if (NtOpenProcessToken(process, TOKEN_QUERY_, &token) < 0) return kNotTold;
    const kal_u32 level = integrity_in(token);
    CloseHandle(token);
    return level;
}

// WHAT A PROGRAM IS TO THE OTHERS, in 24 bits: which container it is in, 0 for none, and above its integrity in steps of
// 256. 0 is nobody that is known. The name of a container is the system's, and no program chooses its own.
constexpr kal_u32 kLevel = 0xffu;
kal_u32 of_container(const wchar_t* sid, okw_uptr n) {
    kal_u32 h = 2166136261u;
    for (okw_uptr i = 0; i < n; ++i) h = (h ^ static_cast<unsigned char>(sid[i])) * 16777619u;
    h = (h >> 16) ^ (h & 0xffffu);
    return (h == 0 ? 1u : h) << 8;
}
kal_u32 standing_in(HANDLE token) {
    const kal_u32 level = integrity_in(token);
    if (level == kNotTold) return 0;
    wchar_t sid[192];
    okw_uptr n = 0;
    if (okw::confine::container_in(token, sid)) while (sid[n]) ++n;
    return (n != 0 ? of_container(sid, n) : 0u) | ((level >> 8) & kLevel);
}
kal_u32 standing_of(HANDLE process) {
    HANDLE token = nullptr;
    if (NtOpenProcessToken(process, TOKEN_QUERY_, &token) < 0) return 0;
    const kal_u32 is = standing_in(token);
    CloseHandle(token);
    return is;
}
bool no_more_than(kal_u32 one, kal_u32 other) {
    return one != 0 && other != 0 && (one & ~kLevel) == (other & ~kLevel) && (one & kLevel) <= (other & kLevel);
}
bool is_confined(kal_u32 one) { return one != 0 && ((one & ~kLevel) != 0 || (one & kLevel) < (kMediumIntegrity >> 8)); }

bool is_the_servers(HANDLE pipe) {
    DWORD flags = 0;
    return GetNamedPipeInfo(pipe, &flags, nullptr, nullptr, nullptr) && (flags & 1u /* PIPE_SERVER_END */) != 0;
}
// Whoever wrote the message that was read last at the end that made the pipe: the system keeps it with each message, for
// this implementation opens the other end so (`kAsWhoWrites'). 0 before the first one, and where they said that they are not to be known.
kal_u32 written_by(HANDLE pipe) {
    okw::io_status_block status{};
    if (!okw::ok(okw::NtFsControlFile(pipe, nullptr, nullptr, nullptr, &status, 0x0011001Cu /* FSCTL_PIPE_IMPERSONATE */, nullptr, 0, nullptr, 0))) return 0;
    const HANDLE self = reinterpret_cast<HANDLE>(-2ll);    // this thread, which is them until the end of this
    HANDLE token = nullptr;
    const long opened = NtOpenThreadToken(self, TOKEN_QUERY_, 1 /* as this program */, &token);
    const HANDLE nobody = nullptr;
    NtSetInformationThread(self, 5 /* ThreadImpersonationToken */, &nobody, sizeof nobody);
    if (opened < 0) return 0;
    const kal_u32 is = standing_in(token);
    CloseHandle(token);
    return is;
}
constexpr DWORD kAsWhoWrites = 0x00100000u | 0x00020000u | 0x00040000u;   // SECURITY_SQOS_PRESENT | SECURITY_IMPERSONATION | SECURITY_CONTEXT_TRACKING

// The container a pipe was made in, by its name, which nobody changes: ...\AppContainerNamedObjects\<identifier>\<name>.
kal_u32 made_in(HANDLE pipe) {
    struct { unsigned long bytes; wchar_t name[512]; } is{};
    okw::io_status_block status{};
    if (!okw::ok(okw::NtQueryInformationFile(pipe, &status, &is, sizeof is, 9 /* FileNameInformation */))) return 0;
    static constexpr wchar_t kIn[] = L"\\AppContainerNamedObjects\\";
    constexpr okw_uptr k = sizeof kIn / sizeof(wchar_t) - 1;
    const okw_uptr n = is.bytes / sizeof(wchar_t) < 512 ? is.bytes / sizeof(wchar_t) : 512;
    for (okw_uptr i = 0; i + k < n; ++i) {
        okw_uptr same = 0;
        while (same < k && is.name[i + same] == kIn[same]) ++same;
        if (same != k) continue;
        okw_uptr end = i + k;
        while (end < n && is.name[end] != L'\\') ++end;
        return of_container(is.name + i + k, end - i - k) | 0x10u;
    }
    return 0;
}

// Whether a handle that was taken is of the sort its sender, who may be anybody, says: a unit, or a file, as every other kind is to
// this system. The object is asked of and not what it stands for, which may be busy for as long as somebody likes.
bool is_a(kal_uintptr kind, HANDLE h) {
    alignas(8) unsigned char room[512];
    if (!okw::ok(okw::NtQueryObject(h, 2 /* ObjectTypeInformation */, room, sizeof room, nullptr))) return false;
    const auto& name = *reinterpret_cast<const okw::unicode_string*>(room);
    const wchar_t* const wanted = kind == KAL_KIND_JOB ? L"Job" : L"File";
    const okw_uptr n = name.length / sizeof(wchar_t);
    for (okw_uptr i = 0; i < n; ++i) if (wanted[i] == 0 || name.buffer[i] != wanted[i]) return false;
    return n != 0 && wanted[n] == 0;
}

// WHO SPOKE LAST at the other end of a connection: a program's identifier, kept at the place of the connection's
// handle with the generation of its word, so that a later handle of the same value has none.
volatile long long* speakers() {
    static volatile long long at[okw::kSlots];
    return at;
}
constexpr kal_u64 kGenerationBits = 0xffffffff00000000ull;
void kept_at(volatile long long* table, kal_conn c, kal_u32 value) {
    HANDLE pipe = okw::unpack(c.h);
    if (okw::within_bound(pipe)) okw::atomic::store(&table[okw::slot_of(pipe)], static_cast<long long>((c.h & kGenerationBits) | value));
}
kal_u32 kept_in(volatile long long* table, kal_conn c) {
    HANDLE pipe = okw::unpack(c.h);
    const auto at = okw::within_bound(pipe) ? static_cast<kal_u64>(okw::atomic::load(&table[okw::slot_of(pipe)])) : 0;
    return (at & kGenerationBits) == (c.h & kGenerationBits) ? static_cast<kal_u32>(at) : 0;
}

// THE PROGRAM ITSELF, WHERE IT IS IN A CONTAINER THIS ONE IS NOT IN (0.24.14): what is sent to it is put into it, and a program that gives
// up its rights opens nobody after that, those in containers among them. It is held from when it is known until the connection
// goes, or somebody else speaks.
volatile long long* receivers() {
    static volatile long long at[okw::kSlots];
    return at;
}
void held_for(kal_conn c, HANDLE program) {
    HANDLE pipe = okw::unpack(c.h);
    if (!okw::within_bound(pipe)) { if (program != nullptr) CloseHandle(program); return; }
    if (const long long before = okw::atomic::exchange(&receivers()[okw::slot_of(pipe)], reinterpret_cast<long long>(program)); before != 0)
        CloseHandle(reinterpret_cast<HANDLE>(before));
}
void spoke(kal_conn c, kal_u32 process) {
    if (process != 0 && kept_in(speakers(), c) == process) return;
    kept_at(speakers(), c, process);
    HANDLE program = process == 0 ? nullptr : OpenProcess(PROCESS_DUP_HANDLE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process);
    if (program != nullptr) {
        const kal_u32 its = standing_of(program) & ~kLevel;
        if (its == 0 || its == (standing_of(GetCurrentProcess()) & ~kLevel)) { CloseHandle(program); program = nullptr; }
    }
    held_for(c, program);
}

// WHO HOLDS THE OTHER END, as far as whoever gave it away said (`standing'): what is at the end that made a pipe has no
// other way to be known from the one that opened it.
volatile long long* holders() {
    static volatile long long at[okw::kSlots];
    return at;
}

// THE OTHER END OF A PAIR MADE HERE, so that a program given that end is known before it speaks (0.24.14). A
// program in a container opens no program outside it, so what it is sent has to be put into it from the first
// message: a plugin is told what to listen on by the program that started it, and has said nothing by then. The
// word of each end is kept at the place of the other, and both have to be current for either to be believed.
volatile long long* partners() {
    static volatile long long at[okw::kSlots];
    return at;
}
void paired(kal_conn a, kal_conn b) {
    HANDLE x = okw::unpack(a.h), y = okw::unpack(b.h);
    if (!okw::within_bound(x) || !okw::within_bound(y)) return;
    okw::atomic::store(&partners()[okw::slot_of(x)], static_cast<long long>(b.h));
    okw::atomic::store(&partners()[okw::slot_of(y)], static_cast<long long>(a.h));
}
// The other end of a pair, where it is still this program's; its word, or 0.
kal_uintptr partner_of(HANDLE end) {
    if (!okw::within_bound(end)) return 0;
    const auto other = static_cast<kal_uintptr>(okw::atomic::load(&partners()[okw::slot_of(end)]));
    HANDLE theirs = okw::unpack(other);
    if (theirs == nullptr || !okw::within_bound(theirs)) return 0;
    return okw::unpack(static_cast<kal_uintptr>(okw::atomic::load(&partners()[okw::slot_of(theirs)]))) == end ? other : 0;
}

// WHO IS AT THE OTHER END of a connection; 0 where that is not known, and nothing they name is taken. At the end that made the
// pipe the system says who wrote. At the one that opened it: whoever has the other end was given it, and what they are is what
// was said then, or less by now; a pipe made in a container is that container's; and any other is with somebody like this program,
// for the end that made it is given to a confined program only where whoever holds this one is told (`may_be_given').
kal_u32 other_end(kal_conn c) {
    HANDLE pipe = okw::unpack(c.h);
    if (is_the_servers(pipe)) return written_by(pipe);
    if (const kal_u32 there = made_in(pipe); there != 0) return there;
    const kal_u32 told = kept_in(holders(), c);
    kal_u32 is = told != 0 ? told : standing_of(GetCurrentProcess());
    if (const kal_u32 last = kept_in(speakers(), c); last != 0)
        if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, last); p != nullptr) {
            if (const kal_u32 now = standing_of(p); no_more_than(now, is)) is = now;
            CloseHandle(p);
        }
    return is;
}

// WHETHER A CONFINED PROGRAM MAY BE GIVEN THIS END. The one that opened a pipe always: the system tells the other end who writes.
// The one that made it, where the other is still this program's alone, which keeps who has this one.
bool may_be_given(HANDLE end) { return !is_channel(end) || !is_the_servers(end) || partner_of(end) != 0; }
// What is said of the other end where this one goes to somebody who is not confined, and may do with it as they like: the
// other is given to no confined program after this.
kal_u32 said_of(HANDLE end) {
    const kal_u32 told = kept_in(holders(), kal_conn{ okw::pack(end) });
    if (is_confined(told)) return told;
    if (const kal_uintptr other = partner_of(end); other != 0) {
        okw::atomic::store(&partners()[okw::slot_of(okw::unpack(other))], 0);
        return standing_of(GetCurrentProcess());
    }
    return told;
}

// The program at the other end where the handles have to be put into it, or null. The caller closes it.
HANDLE placed_into(kal_conn c, kal_u32* id) {
    if ((*id = kept_in(speakers(), c)) == 0) return nullptr;
    HANDLE receiver = nullptr;
    const auto kept = reinterpret_cast<HANDLE>(okw::atomic::load(&receivers()[okw::slot_of(okw::unpack(c.h))]));
    if (kept != nullptr && GetProcessId(kept) == *id)
        return DuplicateHandle(GetCurrentProcess(), kept, GetCurrentProcess(), &receiver, 0, FALSE, DUPLICATE_SAME_ACCESS) ? receiver : nullptr;
    receiver = OpenProcess(PROCESS_DUP_HANDLE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, *id);
    if (receiver == nullptr) return nullptr;
    const kal_u32 level = integrity(receiver);
    if (level < kMediumIntegrity && level < integrity(GetCurrentProcess())) return receiver;
    CloseHandle(receiver);
    return nullptr;
}

// The caller's bytes and the handles in a message of `total' bytes, as its header has them; false where it is not one.
bool sized(const unsigned char* head, DWORD total, kal_uintptr* len, kal_uintptr* count) {
    const kal_uintptr n = get_u32(head) & ~kPlaced;
    if (n > kMaxHandles || total < kHead + n * kEntry) return false;
    *len = total - kHead - n * kEntry;
    *count = n;
    return true;
}

// The handle one received with the word `word' becomes; 0 where there is no room for it,
// and it is then still the caller's.
kal_uintptr take(kal_u32 word, HANDLE h) {
    if ((word & kKindMask) != KAL_KIND_DIR || (word >> kRightsAt) == 0) return word_of(word & kKindMask, h);
    void* own = nullptr;
    if (okw::rights::attenuate(h, word >> kRightsAt, nullptr, &own) != kal_ok) return 0;
    CloseHandle(h);
    return word_of(KAL_KIND_DIR, own);
}

// "\\.\pipe\openkal-channel-<process>-<count>", unique while this program runs; in a container, where a pipe has a
// name only among its container's, "\\.\pipe\LOCAL\...".
void pipe_name(wchar_t* out) {
    static long counter = 0;
    const unsigned long n = static_cast<unsigned long>(okw::atomic::increment(&counter));
    const wchar_t* const prefix = okw::confine::inside_a_container() ? L"\\\\.\\pipe\\LOCAL\\openkal-channel-"
                                                                       : L"\\\\.\\pipe\\openkal-channel-";
    int at = 0;
    for (const wchar_t* p = prefix; *p; ++p) out[at++] = *p;
    auto put = [&](unsigned long v) {
        wchar_t digits[16];
        int k = 0;
        do { digits[k++] = static_cast<wchar_t>(L'0' + v % 10); v /= 10; } while (v);
        while (k) out[at++] = digits[--k];
    };
    put(GetCurrentProcessId());
    out[at++] = L'-';
    put(n);
    out[at] = 0;
}

}  // namespace

extern "C" {

int okw_channel_pair(kal_conn* a, kal_conn* b) {
    if (a == nullptr || b == nullptr) return kal_err_invalid;
    wchar_t name[64];
    pipe_name(name);
    HANDLE server = CreateNamedPipeW(name, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED_ | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                     PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_REJECT_REMOTE_CLIENTS,
                                     1, kBuffer, kBuffer, 0, nullptr);
    if (server == INVALID_HANDLE_VALUE) return okw::translate_win32(GetLastError());
    HANDLE client = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED_ | kAsWhoWrites, nullptr);
    if (client == INVALID_HANDLE_VALUE) {
        const DWORD e = GetLastError();
        CloseHandle(server);
        return okw::translate_win32(e);
    }
    DWORD mode = PIPE_READMODE_MESSAGE;
    if (!SetNamedPipeHandleState(client, &mode, nullptr, nullptr)) {
        const DWORD e = GetLastError();
        CloseHandle(client);
        CloseHandle(server);
        return okw::translate_win32(e);
    }
    *a = kal_conn{ okw::pack(server) };
    *b = kal_conn{ okw::pack(client) };
    paired(*a, *b);
    return kal_ok;
}

// `process' now holds `end'; where that is one of a pair of this program's, it is who the other one reaches.
void okw_channel_held_by(void* end, okw_u32 process) {
    const kal_uintptr other = process == 0 ? 0 : partner_of(end);
    if (other == 0) return;
    spoke(kal_conn{ other }, process);
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process); p != nullptr) {
        kept_at(holders(), kal_conn{ other }, standing_of(p));
        CloseHandle(p);
    }
}

// Whether a program that is started may have `end' as a stream; `confined', one that is held. One that is not takes it for
// an end whose other is with somebody like itself.
bool okw_channel_goes_with(void* end, bool confined) {
    if (!is_channel(end) || integrity(GetCurrentProcess()) < kMediumIntegrity) return true;
    if (confined) return may_be_given(end);
    if (is_the_servers(end)) return true;
    return !is_confined(said_of(end)) && made_in(end) == 0;
}

// THE MESSAGE AS THE PIPE TAKES IT, with a copy of each handle for its receiver to take. Until it is sent the
// copies are this program's; `okw_channel_discard' releases it, and the copies with it where it was not.
int okw_channel_compose(kal_conn c, const void* bytes, kal_uintptr len, const kal_handle* handles, kal_uintptr count, okw_outgoing* out) {
    if ((len > 0 && bytes == nullptr) || (count > 0 && handles == nullptr)) return kal_err_invalid;
    if (len > kMaxBytes || count > kMaxHandles) return kal_err_invalid;
    HANDLE sources[kMaxHandles];
    okw::directory dirs[kMaxHandles];
    kal_u32 words[kMaxHandles];
    for (kal_uintptr i = 0; i < count; ++i) {
        sources[i] = handle_of(handles[i], dirs[i]);
        if (sources[i] == nullptr || sources[i] == INVALID_HANDLE_VALUE) return kal_err_invalid;
        words[i] = static_cast<kal_u32>(handles[i].kind);
        // Only a kept unit is carried (openkal 0.27.4, clause 7.26).
        if (handles[i].kind == KAL_KIND_JOB && !okw::kept_unit(handles[i].h)) return kal_err_not_supported;
        // A CONSOLE'S STREAM IS CARRIED BY NO CONNECTION (0.24.7). Its handle is good for the programs attached to that
        // console. In another program a copy of it is that program's own console, or invalid, and a copy is all that can
        // cross: what the receiver wrote was shown nowhere, and nothing said so. Clause 7.22 promises the same resource,
        // so the send is refused, and the caller knows that whoever is at the console has to read and write it.
        DWORD mode = 0;
        if ((handles[i].kind == KAL_KIND_STREAM || handles[i].kind == KAL_KIND_STREAM_OWNED) && GetConsoleMode(sources[i], &mode))
            return kal_err_not_supported;
        if (handles[i].kind != KAL_KIND_DIR) continue;
        const okw_u32 rights = okw::rights::of(sources[i]);
        // What is reached is recorded in a file of the sender's, which nothing carries.
        if ((rights & okw::rights::recorded) != 0) return kal_err_not_supported;
        words[i] |= rights << kRightsAt;
    }
    const DWORD head = kHead + static_cast<DWORD>(count) * kEntry;
    out->len = head + static_cast<kal_u32>(len);
    out->bytes = static_cast<unsigned char*>(kal_alloc(out->len, 8));
    if (out->bytes == nullptr) return kal_err_no_memory;
    put_u32(out->bytes, 0);
    kal_u32 receiver = 0;
    out->into = count > 0 ? placed_into(c, &receiver) : nullptr;
    const kal_u32 placed = out->into ? kPlaced : 0;
    // An end whose holder has to be told of the other, as they are told, or not at all.
    // Of what a confined program says nothing is believed, and it says nothing.
    const bool says = count > 0 && integrity(GetCurrentProcess()) >= kMediumIntegrity;
    for (kal_uintptr i = 0; says && i < count; ++i) {
        const bool conn = handles[i].kind == KAL_KIND_CONN;
        if (!is_channel(sources[i]) || (!conn && handles[i].kind != KAL_KIND_STREAM && handles[i].kind != KAL_KIND_STREAM_OWNED)) continue;
        bool goes = out->into == nullptr || may_be_given(sources[i]);
        if (goes && out->into == nullptr && !is_the_servers(sources[i])) {
            const kal_u32 other = said_of(sources[i]);
            if (conn) words[i] |= other << kOtherAt;
            else goes = !is_confined(other);
        }
        if (goes) continue;
        okw_channel_discard(out, false);
        return kal_err_not_supported;
    }
    // What a confined program is sent is of use to it. Of a directory that came of another confined program nothing is said here:
    // it is no more than that one may have (clause 7.22, a program that passes a handle on).
    for (kal_uintptr i = 0; out->into != nullptr && i < count; ++i)
        if (handles[i].kind == KAL_KIND_DIR && ((words[i] >> kRightsAt) & okw::rights::anothers) == 0)
            (void)okw::confine::hand_over(out->into, sources[i], ((words[i] >> kRightsAt) & okw::rights::read_only) == 0);
    put_u32(out->bytes, placed);   // and how many copies there are
    put_u32(out->bytes + 4, out->into ? receiver : GetCurrentProcessId());
    for (kal_uintptr i = 0; i < count; ++i) {
        HANDLE copy = nullptr;
        if (!DuplicateHandle(GetCurrentProcess(), sources[i], out->into ? out->into : GetCurrentProcess(), &copy, 0, FALSE, DUPLICATE_SAME_ACCESS)) {
            const DWORD e = GetLastError();
            okw_channel_discard(out, false);
            return okw::translate_win32(e);
        }
        put_u32(out->bytes + kHead + i * kEntry, words[i]);
        put_u64(out->bytes + kHead + i * kEntry + 4, reinterpret_cast<kal_u64>(copy));
        put_u32(out->bytes, static_cast<kal_u32>(i + 1) | placed);
        if (out->into && (handles[i].kind == KAL_KIND_CONN || handles[i].kind == KAL_KIND_STREAM
                          || handles[i].kind == KAL_KIND_STREAM_OWNED))
            okw_channel_held_by(sources[i], receiver);
    }
    const auto* from = static_cast<const unsigned char*>(bytes);
    for (kal_uintptr i = 0; i < len; ++i) out->bytes[head + i] = from[i];
    return kal_ok;
}

void okw_channel_discard(okw_outgoing* out, bool sent) {
    if (out->bytes == nullptr) return;
    for (kal_u32 i = 0; !sent && i < (get_u32(out->bytes) & kCountMask); ++i) {
        HANDLE copy = reinterpret_cast<HANDLE>(get_u64(out->bytes + kHead + i * kEntry + 4));
        if (out->into) DuplicateHandle(out->into, copy, nullptr, nullptr, 0, FALSE, DUPLICATE_CLOSE_SOURCE);
        else CloseHandle(copy);
    }
    if (out->into) CloseHandle(out->into);
    kal_free(out->bytes, out->len, 8);
    *out = {};
}

int okw_channel_send(kal_conn c, const void* bytes, kal_uintptr len,
                     const kal_handle* handles, kal_uintptr count) {
    HANDLE pipe = static_cast<HANDLE>(okw::unpack(c.h));
    if (!pipe) return kal_err_invalid;
    okw_outgoing out{};
    if (const int rc = okw_channel_compose(c, bytes, len, handles, count, &out); rc != kal_ok) return rc;
    transfers one(pipe);
    const DWORD e = one.event == nullptr ? static_cast<DWORD>(ERROR_NOT_ENOUGH_MEMORY)
                                         : one.outcome(WriteFile(pipe, out.bytes, out.len, &one.moved, one.next()));
    okw_channel_discard(&out, e == 0);
    return e == 0 ? kal_ok : okw::translate_win32(e);
}

int okw_channel_receive(kal_conn c, void* bytes, kal_uintptr room, kal_uintptr* len,
                        kal_handle* handles, kal_uintptr slots, kal_uintptr* count, bool wait) {
    HANDLE pipe = static_cast<HANDLE>(okw::unpack(c.h));
    if (!pipe || len == nullptr || count == nullptr || (room > 0 && bytes == nullptr)
        || (slots > 0 && handles == nullptr))
        return kal_err_invalid;
    // Wait for a message without taking any of it.
    transfers one(pipe);
    if (one.event == nullptr) return kal_err_no_memory;
    held_bytes message;
    // THE WAIT, THE LOOK AND THE TAKING ARE THREE CALLS, AND SEVERAL CONTEXTS MAY WAIT (openkal 0.27.9). One message
    // completes the wait of each of them, and the next one has its own size and handles. So one context of this
    // program at a time looks at what is there and takes it, and only what is there is read, which does not wait;
    // another program that holds the same end of the connection is not held off.
    struct turn {
        HANDLE pipe;
        bool mine = true;
        explicit turn(HANDLE p) : pipe(p) { for (unsigned n = 0; !okw::claim_alone(pipe, okw::way::in); ++n) Sleep(n < 100 ? 0 : 1); }
        void end() { if (mine) okw::unclaim(pipe, okw::way::in); mine = false; }
        ~turn() { end(); }
    };
    unsigned char none[1];
    unsigned char first[kHead];
    DWORD peeked = 0, available = 0, left = 0;
    for (;;) {
        if (wait) {
            if (const DWORD e = one.outcome(ReadFile(pipe, none, 0, &one.moved, one.next())); e != 0 && e != ERROR_MORE_DATA)
                return okw::translate_win32(e);
        }
        turn taking(pipe);
        if (!PeekNamedPipe(pipe, first, sizeof first, &peeked, &available, &left)) return okw::translate_win32(GetLastError());
        if (peeked == 0 && available == 0) {   // another context had it
            if (wait) continue;
            return kal_err_again;
        }
        if (peeked < kHead) return kal_err_io;
        const DWORD total = peeked + left;
        if (total > kBuffer || !sized(first, total, len, count)) return kal_err_io;
        if (*len > room || *count > slots) return kal_err_no_space;

        // Taken, in one read. Another message is there where its sender withdrew the one asked about; it is received
        // as well, unless the caller has no room for it: it cannot be put back, and the connection has failed.
        if ((message.at = static_cast<unsigned char*>(kal_alloc(total, 8))) == nullptr) return kal_err_no_memory;
        message.size = total;
        if (const DWORD e = one.outcome(ReadFile(pipe, message.at, total, &one.moved, one.next())); e != 0)
            return e == ERROR_MORE_DATA ? kal_err_io : okw::translate_win32(e);
        break;
    }
    if (one.moved < kHead || !sized(message.at, one.moved, len, count) || *len > room || *count > slots) return kal_err_io;
    const unsigned char* head = message.at;
    const kal_uintptr n = *count;
    const unsigned char* body = head + kHead + n * kEntry;
    for (kal_uintptr i = 0; i < *len; ++i) static_cast<unsigned char*>(bytes)[i] = body[i];
    const bool placed = (get_u32(head) & kPlaced) != 0;
    const kal_u32 from = get_u32(head + 4);
    if (n == 0 && (placed || from == kept_in(speakers(), c))) return kal_ok;
    const bool confined = integrity(GetCurrentProcess()) < kMediumIntegrity;
    if (placed && (from != GetCurrentProcessId() || !confined)) return kal_err_io;
    HANDLE sender = placed ? GetCurrentProcess() : OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | (n > 0 ? PROCESS_DUP_HANDLE : 0u), FALSE, from);
    // What a confined program may open is no more than itself: the system sees to that.
    const bool believed = placed || (sender != nullptr && (confined || no_more_than(standing_of(sender), other_end(c))));
    if (believed && !placed) spoke(c, from);
    if (n == 0 || !believed) {
        const DWORD why = sender == nullptr ? GetLastError() : 0;
        if (sender != nullptr) CloseHandle(sender);
        return n == 0 ? kal_ok : why != 0 ? okw::translate_win32(why) : kal_err_permission;
    }
    int rc = kal_ok;
    const bool of_a_confined = !placed && is_confined(standing_of(sender));
    for (kal_uintptr i = 0; i < n; ++i) {
        kal_u32 word = get_u32(head + kHead + i * kEntry);
        if (of_a_confined && (word & kKindMask) == KAL_KIND_DIR) word |= okw::rights::anothers << kRightsAt;
        HANDLE theirs = reinterpret_cast<HANDLE>(get_u64(head + kHead + i * kEntry + 4));
        HANDLE mine = nullptr;
        kal_uintptr h = 0;
        // A handle is a multiple of four, below what 32 bits hold: others name a program or a thread itself.
        const auto value = reinterpret_cast<kal_u64>(theirs);
        if (value == 0 || (value & 3u) != 0 || value > 0x7fffffffu) {
            rc = kal_err_io;
        } else if (!DuplicateHandle(sender, theirs, GetCurrentProcess(), &mine, 0, FALSE,
                                    DUPLICATE_SAME_ACCESS | DUPLICATE_CLOSE_SOURCE)) {
            rc = okw::translate_win32(GetLastError());
        } else if (!is_a(word & kKindMask, mine)) {
            CloseHandle(mine);
            rc = kal_err_io;
        } else if (h = take(word, mine); h == 0) {
            CloseHandle(mine);
            rc = kal_err_no_memory;
        }
        if (rc != kal_ok) {
            for (kal_uintptr k = 0; k < i; ++k) okw_release(handles[k]);
            break;
        }
        handles[i] = kal_handle{ kind_received(word & kKindMask), h };
        // Whoever sends a connection has most often made it, and holds the other end.
        if (!placed && (word & kKindMask) == KAL_KIND_CONN) {
            const kal_conn its{ okw::conn_word(h) };
            spoke(its, from);
            // One who is confined says nothing of others that is believed; what they say is no more than themselves.
            const kal_u32 other = word >> kOtherAt, they = standing_of(sender);
            kept_at(holders(), its, is_confined(they) || other == 0 ? they : other);
        }
    }
    CloseHandle(sender);
    return rc;
}

void okw_channel_close(kal_conn c) {
    HANDLE pipe = static_cast<HANDLE>(okw::unpack(c.h));
    if (!pipe) return;
    if (okw::within_bound(pipe)) {
        okw::atomic::store(&holders()[okw::slot_of(pipe)], 0);
        okw::atomic::store(&partners()[okw::slot_of(pipe)], 0);
    }
    held_for(c, nullptr);
    okw::retire(c.h);
    CloseHandle(pipe);
}

int okw_channel_limits(kal_uintptr* bytes, kal_uintptr* handles) {
    if (bytes == nullptr || handles == nullptr) return kal_err_invalid;
    *bytes = kMaxBytes;
    *handles = kMaxHandles;
    return kal_ok;
}

kal_stream okw_channel_stream(kal_conn c) {
    return kal_stream{ reinterpret_cast<kal_uintptr>(okw::unpack(c.h)) };
}

int okw_channel_adopt(kal_stream s, kal_conn* out) {
    if (out == nullptr) return kal_err_invalid;
    HANDLE h = reinterpret_cast<HANDLE>(s.h);
    if (!is_channel(h)) return kal_err_invalid;
    *out = kal_conn{ okw::pack(h) };
    return kal_ok;
}

// A CHANNEL REACHED BY A NAME: a message-mode pipe of its own, whose name the
// listener writes into the file at the name in the directory. Reaching the
// directory is what lets a program read that name, as entry 27 has it, and
// the pipe's own access admits only its creator's user. A connector opens the
// pipe and has its end at once, so it may send before it is accepted; the
// acceptor has the other end of that same instance and opens the next. No
// handle crosses between the two programs here, and nothing is kept in a table:
// a listener is its pipe's name and the one instance it waits on.
//
// Where the listener closes, or its program ends, before it accepted a connector,
// that instance closes and the connector's end reports kal_err_closed, as a
// listening socket's queue does elsewhere. A connector that finds the instance
// taken by one not yet accepted waits for the next. A name left behind finds no
// pipe: kal_err_not_found.

}  // extern "C"

namespace {

constexpr kal_uintptr kKeyLength = 32;   // the pipe's name after its prefix: 16 random bytes, in hex
constexpr wchar_t kRendezvous[] = L"\\\\.\\pipe\\openkal-rendezvous-";
constexpr wchar_t kContainedRendezvous[] = L"\\\\.\\pipe\\LOCAL\\openkal-rendezvous-";   // among a container's own

// SEVERAL CONTEXTS MAY ACCEPT AT ONE LISTENER, by the call and through queues. Each listens upon the instance that
// waits, and a connector completes every listen upon it: it is had by the first that takes the instance, which makes
// the next, and the others listen upon that one. `turn' counts the instances that were taken, so that a listen is
// known to be one upon an instance that is gone; a handle's value says nothing of that.
struct listener_state {
    wchar_t name[96];
    HANDLE waiting;
    SRWLOCK_ lock;
    kal_u64 turn;
};

void rendezvous_name(const char* key, wchar_t* out, bool contained) {
    int at = 0;
    for (const wchar_t* p = contained ? kContainedRendezvous : kRendezvous; *p; ++p) out[at++] = *p;
    for (kal_uintptr i = 0; i < kKeyLength; ++i) out[at++] = static_cast<wchar_t>(key[i]);
    out[at] = 0;
}

bool hex_key(const char* key, kal_uintptr n) {
    if (n != kKeyLength) return false;
    for (kal_uintptr i = 0; i < n; ++i) {
        const char c = key[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

// A program this user holds in a container reaches it too, where it can read the name (0.24.14, confine.cpp).
HANDLE instance(const wchar_t* name, bool first) {
    okw::confine::rendezvous_security who;
    return CreateNamedPipeW(name, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED_ | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0u),
                            PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_REJECT_REMOTE_CLIENTS,
                            PIPE_UNLIMITED_INSTANCES, kBuffer, kBuffer, 0, who.attributes());
}

// The instance the next connector takes, made here where there was no room for it when the last one was taken. The
// caller holds the listener's lock.
HANDLE next_instance(listener_state& l) {
    if (l.waiting == nullptr) l.waiting = instance(l.name, false);
    if (l.waiting == INVALID_HANDLE_VALUE) l.waiting = nullptr;
    return l.waiting;
}

}  // namespace

extern "C" {

int okw_channel_listen_at(kal_dir base, const char* name, kal_uintptr len, kal_listener* out) {
    if (out == nullptr || name == nullptr || len == 0) return kal_err_invalid;
    for (kal_uintptr i = 0; i < len; ++i) if (name[i] == '/' || name[i] == '\\') return kal_err_invalid;
    if ((kal_fs_props(base) & KAL_FS_PROP_LOCAL_ENDPOINT) == 0) return kal_err_not_supported;
    unsigned char bytes[kKeyLength / 2];
    if (const int rc = kal_random_fill(bytes, sizeof bytes); rc != kal_ok) return rc;
    char key[kKeyLength];
    for (kal_uintptr i = 0; i < sizeof bytes; ++i) {
        key[2 * i] = "0123456789abcdef"[bytes[i] >> 4];
        key[2 * i + 1] = "0123456789abcdef"[bytes[i] & 15];
    }
    auto* l = static_cast<listener_state*>(kal_alloc(sizeof(listener_state), alignof(listener_state)));
    if (l == nullptr) return kal_err_no_memory;
    rendezvous_name(key, l->name, okw::confine::inside_a_container());
    l->lock = SRWLOCK_{};
    l->turn = 0;
    l->waiting = instance(l->name, true);
    if (l->waiting == INVALID_HANDLE_VALUE) {
        const DWORD e = GetLastError();
        kal_free(l, sizeof(listener_state), alignof(listener_state));
        return okw::translate_win32(e);
    }
    // The name, created where it is not: one that is there is kal_err_exists.
    kal_file f{};
    int rc = kal_fs_open(base, name, len, KAL_OPEN_WRITE | KAL_OPEN_CREATE | KAL_OPEN_EXCLUSIVE, &f);
    if (rc == kal_ok) {
        rc = kal_stream_write(okw_fs_stream(f), key, kKeyLength) == static_cast<kal_intptr>(kKeyLength) ? kal_ok
                                                                                                         : kal_err_io;
        okw_fs_close_file(f);
        if (rc != kal_ok) kal_fs_remove(base, name, len);
    }
    if (rc != kal_ok) {
        CloseHandle(l->waiting);
        kal_free(l, sizeof(listener_state), alignof(listener_state));
        return rc;
    }
    out->h = reinterpret_cast<kal_uintptr>(l);
    return kal_ok;
}

int okw_channel_accept(kal_listener lh, kal_conn* out) {
    auto* l = reinterpret_cast<listener_state*>(lh.h);
    if (l == nullptr || out == nullptr) return kal_err_invalid;
    for (;;) {
        void* const next = okw_channel_ready(lh);
        if (next == nullptr) return kal_err_io;
        transfers one(static_cast<HANDLE>(next));
        if (one.event == nullptr) return kal_err_no_memory;
        kal_u64 turn = 0;
        okw_u32 e = 0;
        if (!okw_channel_listen(lh, next, one.next(), &turn, &e)) continue;
        if (e == ERROR_IO_PENDING)
            e = GetOverlappedResult(one.pipe, &one.ov, &one.moved, TRUE) ? 0 : GetLastError();
        if (e != 0 && !okw_channel_connected(e)) {
            // A failure of the listener's, unless the instance is another's by now.
            AcquireSRWLockExclusive(&l->lock);
            const bool still = l->turn == turn;
            ReleaseSRWLockExclusive(&l->lock);
            if (still) return okw::translate_win32(e);
            continue;
        }
        const int rc = okw_channel_accepted(lh, turn, out);
        if (rc == kal_err_again) continue;
        // A queue's accept may have listened upon this instance too: it is the caller's now, and with no queue.
        if (rc == kal_ok) okw::event_unjoin(next);
        return rc;
    }
}

// A connector that came before the accept is connected already; one that came and went is too, and its end
// reports the close.
bool okw_channel_connected(okw_u32 e) { return e == ERROR_PIPE_CONNECTED || e == ERROR_NO_DATA; }

void* okw_channel_waiting(kal_listener lh) {
    auto* l = reinterpret_cast<listener_state*>(lh.h);
    if (l == nullptr) return nullptr;
    AcquireSRWLockExclusive(&l->lock);
    void* const h = l->waiting;
    ReleaseSRWLockExclusive(&l->lock);
    return h;
}

void* okw_channel_ready(kal_listener lh) {
    auto* l = reinterpret_cast<listener_state*>(lh.h);
    if (l == nullptr) return nullptr;
    AcquireSRWLockExclusive(&l->lock);
    void* const h = next_instance(*l);
    ReleaseSRWLockExclusive(&l->lock);
    return h;
}

bool okw_channel_listen(kal_listener lh, void* expected, void* overlapped, kal_u64* turn, okw_u32* error) {
    auto* l = reinterpret_cast<listener_state*>(lh.h);
    AcquireSRWLockExclusive(&l->lock);
    const bool waits = expected != nullptr && l->waiting == expected;
    if (waits) {
        *turn = l->turn;
        *error = ConnectNamedPipe(l->waiting, static_cast<OVERLAPPED*>(overlapped)) ? 0 : GetLastError();
    }
    ReleaseSRWLockExclusive(&l->lock);
    return waits;
}

int okw_channel_accepted(kal_listener lh, kal_u64 turn, kal_conn* out) {
    auto* l = reinterpret_cast<listener_state*>(lh.h);
    AcquireSRWLockExclusive(&l->lock);
    if (l->turn != turn || l->waiting == nullptr) {   // another context had it
        ReleaseSRWLockExclusive(&l->lock);
        return kal_err_again;
    }
    HANDLE accepted = l->waiting;
    // The next, before this one is handed over: while it is made, a connector
    // finds the pipe busy and waits rather than finding no pipe.
    l->waiting = nullptr;
    ++l->turn;
    next_instance(*l);
    ReleaseSRWLockExclusive(&l->lock);
    *out = kal_conn{ okw::pack(accepted) };
    if (out->h == 0) {
        CloseHandle(accepted);
        return kal_err_no_memory;
    }
    // Who connected, so that one in a container can be handed a handle before it has sent anything.
    ULONG connector = 0;
    if (GetNamedPipeClientProcessId(accepted, &connector)) spoke(*out, static_cast<kal_u32>(connector));
    return kal_ok;
}

int okw_channel_connect_at(kal_dir base, const char* name, kal_uintptr len, kal_u64 ns, kal_conn* out) {
    if (out == nullptr || name == nullptr || len == 0) return kal_err_invalid;
    for (kal_uintptr i = 0; i < len; ++i) if (name[i] == '/' || name[i] == '\\') return kal_err_invalid;
    if ((kal_fs_props(base) & KAL_FS_PROP_LOCAL_ENDPOINT) == 0) return kal_err_not_supported;
    kal_file f{};
    if (const int rc = kal_fs_open(base, name, len, KAL_OPEN_READ, &f); rc != kal_ok)
        return rc == kal_err_not_found ? kal_err_not_found : rc;
    char key[kKeyLength + 1];
    const kal_intptr n = kal_fs_read_at(f, key, sizeof key, 0);
    okw_fs_close_file(f);
    if (n < 0 || !hex_key(key, static_cast<kal_uintptr>(n))) return kal_err_not_found;   // not a channel's name
    wchar_t pipe[96];
    rendezvous_name(key, pipe, false);
    // In a container, a listener of the same container first; where there is none, one outside.
    if (okw::confine::inside_a_container()) {
        wchar_t own[96];
        rendezvous_name(key, own, true);
        if (WaitNamedPipeW(own, 1) || GetLastError() != ERROR_FILE_NOT_FOUND) rendezvous_name(key, pipe, true);
    }
    const kal_u64 began = ns == 0 ? 0 : kal_time_monotonic();
    for (;;) {
        HANDLE h = CreateFileW(pipe, okw::confine::kReachesAListener, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED_ | kAsWhoWrites, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            DWORD mode = PIPE_READMODE_MESSAGE;
            if (!SetNamedPipeHandleState(h, &mode, nullptr, nullptr)) {
                const DWORD e = GetLastError();
                CloseHandle(h);
                return okw::translate_win32(e);
            }
            *out = kal_conn{ okw::pack(h) };
            if (out->h == 0) {
                CloseHandle(h);
                return kal_err_no_memory;
            }
            return kal_ok;
        }
        const DWORD e = GetLastError();
        if (e == ERROR_FILE_NOT_FOUND) return kal_err_not_found;   // nothing listens: a name left behind
        if (e != ERROR_PIPE_BUSY) return okw::translate_win32(e);
        // Taken by a connector not yet accepted: wait for the next instance, within the bound (0.24.12). A wait
        // of zero is the pipe's own default here, and of the greatest one without end.
        DWORD ms = NMPWAIT_WAIT_FOREVER;
        if (ns != 0) {
            const kal_u64 spent = kal_time_monotonic() - began;
            if (spent >= ns) return kal_err_again;
            const kal_u64 left = (ns - spent + 999999u) / 1000000u;
            ms = left > 0x7fffffffu ? 0x7fffffffu : static_cast<DWORD>(left);
        }
        if (!WaitNamedPipeW(pipe, ms) && GetLastError() == ERROR_FILE_NOT_FOUND)
            return kal_err_not_found;
    }
}

void okw_channel_listener_close(kal_listener lh) {
    auto* l = reinterpret_cast<listener_state*>(lh.h);
    if (l == nullptr) return;
    if (l->waiting != nullptr) CloseHandle(l->waiting);
    kal_free(l, sizeof(listener_state), alignof(listener_state));
}

}  // extern "C"
