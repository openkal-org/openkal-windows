// openkal.event upon an I/O completion port (openkal 0.27.1, clause 7.24).
//
// THE ENVIRONMENT COMPLETES THE OPERATIONS ITSELF. A read, a write and a receive are the system's
// own overlapped transfers into the caller's buffer, an accept is AcceptEx, and a program's end is
// a wait the system associates with the port (NtAssociateWaitCompletionPacket, Windows 8): each
// arrives at the port when it is done, and kal_event_wait takes it there. Nothing of this
// implementation watches between two waits, and nothing performs a transfer after the fact.
//
// WHAT IS SUBMITTED UPON. A pipe kal_process_pipe made (overlapped, src/process.cpp) and a socket
// (every socket here is overlapped, src/net.cpp) are associated with the queue's port at the
// submission, replacing any earlier association (FileReplaceCompletionInformation), so a stream
// moves between queues as its operations do. The system replaces none while a transfer upon the
// handle is outstanding, so an operation in the other direction finds the one there is, which is
// the same queue's. A connection is given to whoever accepted it with none (`with_no_queue').
// A file's transfer is performed at submission, which
// a disk transfer is in every environment. A console and a pipe another program opened
// synchronously are refused with kal_err_not_supported, and the program reads them another way
// (clause 7.24, item 5).
//
// A MESSAGE PIPE (0.24.6, src/channel.cpp) IS WAITED UPON AND THEN RECEIVED FROM. A receive is a
// read of no bytes, which a message completes and which takes nothing; the message is taken in
// kal_event_wait, with its handles, as kal_conn_recv takes it. An accept is the connect of the
// instance its listener waits on. A send is the write of the composed message, which is the
// record's until the pipe has it.
//
// A DIRECTORY'S NAMES (0.24.12) ARE THE SYSTEM'S OWN REPORT OF ITS CHANGES (ReadDirectoryChangesW), upon a handle the
// operation opens for itself, since a directory's is not overlapped, and which goes with the record. What it says
// of the names is not read, and one that did not fit is told with no names, which completes as any. That the directory is
// removed ends the report with STATUS_DELETE_PENDING. The names alone are asked for, and KAL_EVENT_PROP_WATCH_WRITES
// is not stated: the system tells of a write once the file is closed or written out, so one into a file that stays
// open could be waited for without end, where that property says that a write completes the watch.
//
// AN OPERATION'S RECORD LIVES UNTIL THE PORT HAS HANDED BACK ITS PACKET. The system writes into
// the OVERLAPPED and the caller's buffer until then, so a cancelled transfer (CancelIoEx, or the
// handle's release) is still waited for, and completes with kal_err_closed when it was cancelled
// before it was done. A program's end, whose wait can be cancelled outright, completes at the
// cancel; a packet that still arrives for it is recognised by its sequence and dropped.
//
// A RELEASED SOURCE'S RECORD NAMES NOTHING ANY MORE. The system gives a handle's value to the next
// one it opens, which is another source while the record of the one released still waits for its
// packet: such a record is not looked at by its handle (`released').
#include "win.h"
#include "endpoint.h"
#include "internal.h"
#include "lent.h"
#include <openkal/event.h>
#include <openkal/fs.h>
#include <openkal/conn.h>
#include <openkal/process.h>
#include <openkal/memory.h>
#include <openkal/stream.h>
#include <openkal/time.h>

namespace okw { int process_waitable(kal_process p, void** out); }

namespace {

constexpr unsigned kMagic = 0x6b65766eu;   // "kevn"

// The keys a packet carries: a transfer's (set at the handle's association), a program's end's,
// and the wake this implementation posts.
constexpr unsigned long long kKeyTransfer = 1, kKeyEnd = 2, kKeyWake = 3;

// NTSTATUS values the packets carry. A read of no bytes that found a message answers a warning,
// and the system sends a packet for one as it does for a success.
constexpr long kStatusCancelled = static_cast<long>(0xC0000120u);
constexpr long kStatusPipeBroken = static_cast<long>(0xC000014Bu);
constexpr long kStatusEndOfFile = static_cast<long>(0xC0000011u);
constexpr DWORD kNames = 0x1 | 0x2;   // FILE_NOTIFY_CHANGE_FILE_NAME, _DIR_NAME
constexpr int  kFileModeInformation = 16;
constexpr int  kFileReplaceCompletionInformation = 61;
constexpr unsigned long kSynchronous = 0x10 | 0x20;   // FILE_SYNCHRONOUS_IO_ALERT | _NONALERT

struct completion_information { HANDLE port; void* key; };

// The waits associated with a port (ntdll, Windows 8), reached at run time.
using pfn_create_wait  = long (OKW_API*)(HANDLE*, DWORD, void*);
using pfn_associate    = long (OKW_API*)(HANDLE, HANDLE, HANDLE, void*, void*, long, unsigned long long, unsigned char*);
using pfn_cancel_wait  = long (OKW_API*)(HANDLE, unsigned char);
struct wait_calls { pfn_create_wait create; pfn_associate associate; pfn_cancel_wait cancel; int ready; };
wait_calls g_waits{ nullptr, nullptr, nullptr, 0 };

wait_calls* waits() {
    if (g_waits.ready == 0) {
        const wchar_t ntdll[] = L"ntdll.dll";
        g_waits.create = reinterpret_cast<pfn_create_wait>(okw::system_function(ntdll, "NtCreateWaitCompletionPacket"));
        g_waits.associate = reinterpret_cast<pfn_associate>(okw::system_function(ntdll, "NtAssociateWaitCompletionPacket"));
        g_waits.cancel = reinterpret_cast<pfn_cancel_wait>(okw::system_function(ntdll, "NtCancelWaitCompletionPacket"));
        g_waits.ready = (g_waits.create && g_waits.associate && g_waits.cancel) ? 1 : -1;
    }
    return g_waits.ready > 0 ? &g_waits : nullptr;
}

enum class op_kind : unsigned { read, write, recv, send, accept, exit, watch };

// One submitted operation. The OVERLAPPED is first, so the packet's pointer is the record's.
struct op {
    OVERLAPPED    ov;
    op_kind       kind;
    kal_u64       tag;
    HANDLE        h;              // the stream, the socket, the pipe, the listener; the process for an end; a watch's own
    kal_uintptr   word;           // the handle as the caller gave it
    kal_message*  msg;
    bool          message;        // upon a message pipe
    okw_outgoing  out;            // the message a send writes
    bool          sent;           // and the pipe has
    void*         into;           // a stream's read: its buffer, and how much of it
    DWORD         want;
    SOCKET        accepted;       // the socket an accept fills
    HANDLE        wait;           // an end's wait packet
    unsigned long long seq;       // an end's, as its packet carries it
    bool          cancelled;      // cancelled or its source released: an aborted result is kal_err_closed
    bool          released;       // its source is: `h' may be another's by now
    bool          detached;       // handed back already; a packet that arrives is dropped
    alignas(8) unsigned char address[2 * (sizeof(ksockaddr_storage) + 16)];
};

struct done { kal_u64 tag; kal_intptr result; kal_uintptr word, count; };

struct queue {
    unsigned     magic;
    HANDLE       port;
    SRWLOCK_     lock;
    long long    waiting;
    op**         ops;             // every record not yet released
    kal_uintptr  ops_n, ops_cap;
    HANDLE*      joined;          // the handles whose association was last this queue's
    kal_uintptr  joined_n, joined_cap;
    done*        ready;
    kal_uintptr  ready_n, ready_cap;
    unsigned long long seq;
    queue*       next;
};

SRWLOCK_  g_lock{};
queue*    g_queues = nullptr;
long long g_live = 0;   // how many queues are open: a release with none pays one load

queue* of(kal_event q) {
    auto* p = reinterpret_cast<queue*>(q.h);
    return p && p->magic == kMagic ? p : nullptr;
}

template <class T>
bool grow(T*& a, kal_uintptr n, kal_uintptr& cap, kal_uintptr want) {
    if (want <= cap) return true;
    kal_uintptr m = cap ? cap * 2 : 16;
    while (m < want) m *= 2;
    auto* b = static_cast<T*>(kal_alloc(m * sizeof(T), alignof(T)));
    if (!b) return false;
    for (kal_uintptr i = 0; i < n; ++i) b[i] = a[i];
    if (a) kal_free(a, cap * sizeof(T), alignof(T));
    a = b;
    cap = m;
    return true;
}

void ring(queue* q) { PostQueuedCompletionStatus(q->port, 0, kKeyWake, nullptr); }

// A completion handed back at the next wait; the caller holds the lock.
bool finish(queue* q, kal_u64 tag, kal_intptr result, kal_uintptr word = 0, kal_uintptr count = 0) {
    if (!grow(q->ready, q->ready_n, q->ready_cap, q->ready_n + 1)) return false;
    q->ready[q->ready_n++] = done{ tag, result, word, count };
    return true;
}

op* make_op(op_kind kind, kal_u64 tag, HANDLE h, kal_uintptr word) {
    auto* o = static_cast<op*>(kal_alloc(sizeof(op), alignof(op)));
    if (!o) return nullptr;
    o->ov = OVERLAPPED{};
    o->kind = kind;
    o->tag = tag;
    o->h = h;
    o->word = word;
    o->msg = nullptr;
    o->into = nullptr;
    o->want = 0;
    o->message = false;
    o->out = {};
    o->sent = false;
    o->accepted = INVALID_SOCKET;
    o->wait = nullptr;
    o->seq = 0;
    o->cancelled = false;
    o->released = false;
    o->detached = false;
    return o;
}

void free_op(op* o) {
    if (o->wait) CloseHandle(o->wait);
    okw_channel_discard(&o->out, o->sent);
    if (o->kind == op_kind::watch) CloseHandle(o->h);
    if (o->accepted != INVALID_SOCKET) { if (auto* n = okw::net_or_null()) n->close(o->accepted); }
    kal_free(o, sizeof(op), alignof(op));
}

// The record leaves the queue's list; the caller holds the lock.
void unlist(queue* q, op* o) {
    for (kal_uintptr i = 0; i < q->ops_n; ++i)
        if (q->ops[i] == o) { q->ops[i] = q->ops[--q->ops_n]; return; }
}

bool listed(queue* q, const op* o) {
    for (kal_uintptr i = 0; i < q->ops_n; ++i) if (q->ops[i] == o) return true;
    return false;
}

bool reads(op_kind k) { return k != op_kind::write && k != op_kind::send; }

// Whether a handle's transfers can be completed by a port: opened overlapped.
bool asynchronous(HANDLE h) {
    okw::io_status_block io{};
    unsigned long mode = 0;
    if (okw::NtQueryInformationFile(h, &io, &mode, sizeof mode, kFileModeInformation) < 0) return false;
    return (mode & kSynchronous) == 0;
}

void leave(queue* q, HANDLE h) {
    for (kal_uintptr i = 0; i < q->joined_n; ++i)
        if (q->joined[i] == h) { q->joined[i] = q->joined[--q->joined_n]; return; }
}

// THE HANDLE'S PORT IS THE QUEUE'S. A handle never associated is associated (CreateIoCompletionPort);
// one associated before --- with another queue's port, or with this one --- has its association
// replaced (FileReplaceCompletionInformation, Windows 8.1), which replaces an association and does
// not make one. The system replaces none while a transfer upon the handle is outstanding
// (STATUS_UNSUCCESSFUL), one of this queue's or one a call of another context waits for, and none
// before 8.1: the handle is then with the queue that took it last, which remembers it until it is
// released (okw::event_forget) or another takes it (`elsewhere'). Caller holds the lock.
bool associate(queue* q, HANDLE h) {
    okw::io_status_block io{};
    completion_information info{ q->port, reinterpret_cast<void*>(kKeyTransfer) };
    bool here = false;
    for (kal_uintptr i = 0; i < q->joined_n && !here; ++i) here = q->joined[i] == h;
    if ((here || CreateIoCompletionPort(h, q->port, kKeyTransfer, 0) == nullptr)
        && okw::NtSetInformationFile(h, &io, &info, sizeof info, kFileReplaceCompletionInformation) < 0) return here;
    if (!here && grow(q->joined, q->joined_n, q->joined_cap, q->joined_n + 1)) q->joined[q->joined_n++] = h;
    return true;
}

// A CONNECTION THAT WAS ACCEPTED IS WITH NO QUEUE (0.24.13). Its instance waited for a connector in this one, and is the caller's from
// now on, who may receive in another queue while a third context sends: the association could not be replaced then. Nothing is
// outstanding upon it yet, so it is taken away here, and the first submission makes one. The caller holds the lock.
void with_no_queue(queue* q, HANDLE h) {
    okw::io_status_block io{};
    completion_information none{ nullptr, nullptr };
    if (okw::NtSetInformationFile(h, &io, &none, sizeof none, kFileReplaceCompletionInformation) >= 0) leave(q, h);
}

// What a transfer's status says, as the operation of the same name answers.
kal_intptr transferred(const op& o, long status, kal_uintptr bytes) {
    if (status >= 0) return static_cast<kal_intptr>(bytes);
    if (status == kStatusCancelled) return -kal_err_closed;   // cancelled, or its source released
    if (reads(o.kind) && (status == kStatusPipeBroken || status == kStatusEndOfFile)) return 0;
    return -okw::translate_nt(status);
}

// A receive's wait, begun again: a read of no bytes, which takes nothing. False where the system refuses it.
bool wait_again(op* o) {
    o->ov = OVERLAPPED{};
    DWORD moved = 0;
    if (ReadFile(o->h, o->address, 0, &moved, &o->ov)) return true;
    const DWORD e = GetLastError();
    return e == ERROR_IO_PENDING || e == ERROR_MORE_DATA;
}

// THE LISTEN OF AN ACCEPT AT A MESSAGE LISTENER, upon the instance that waits at this moment: another context's
// accept takes an instance at any time. The record is listed and the caller holds the lock. The system's word for the
// listen; ERROR_IO_PENDING and 0 are followed by a packet.
DWORD listen_upon(queue* q, op* o) {
    const kal_listener l{ okw::conn_word(o->word) };
    for (;;) {
        o->ov = OVERLAPPED{};
        okw_u32 why = 0;
        kal_u64 turn = 0;
        if (okw_channel_listen(l, o->h, &o->ov, &turn, &why)) {
            o->seq = turn;
            return why;
        }
        o->h = okw_channel_ready(l);
        if (o->h == nullptr || !associate(q, o->h)) return ERROR_NOT_ENOUGH_MEMORY;
    }
}

// AN OPERATION UPON A MESSAGE PIPE, DONE (above): with the status its packet carries, or at the
// submission, where an accept found a connector there. What was cancelled took nothing: a message
// stays for the next receive and a connector for the next accept, and their source may have been
// released already. The caller holds the lock.
void message_done(queue* q, op* o, long status) {
    kal_intptr result = 0;
    kal_uintptr word = 0, count = 0;
    o->sent = o->kind == op_kind::send && status >= 0;
    if (status == kStatusCancelled || (o->cancelled && !o->sent)) {
        result = -kal_err_closed;
    } else if (o->kind == op_kind::recv && status == okw::status_buffer_overflow) {
        // Another context may have had the message by now, and this is a wait with a bound of its own: nothing is
        // waited for here, and the operation waits on (openkal 0.27.9, clause 6.6).
        int e = okw_conn_recv(kal_conn{ o->word }, o->msg, false);
        if (e == kal_err_again && !o->released) {
            if (wait_again(o)) return;
            e = okw::translate_win32(GetLastError());
        }
        result = e == kal_ok ? static_cast<kal_intptr>(o->msg->len) : -e;
        count = e == kal_ok ? o->msg->count : 0;
    } else if (status < 0) {
        result = -okw::translate_nt(status);
    } else if (o->kind == op_kind::recv) {
        result = -kal_err_io;   // a message of no bytes, which openkal's are not
    } else if (o->kind == op_kind::accept) {
        kal_conn c{};
        int e;
        // Where another context had this instance, the operation waits for the next connector.
        while ((e = okw_channel_accepted(kal_listener{ okw::conn_word(o->word) }, o->seq, &c)) == kal_err_again) {
            const DWORD why = listen_upon(q, o);
            if (why == 0 || why == ERROR_IO_PENDING) return;
            if (!okw_channel_connected(why)) { e = okw::translate_win32(why); break; }
        }
        if (e == kal_ok) with_no_queue(q, o->h);
        result = -e;
        word = e == kal_ok ? c.h | okw::kMessageConn : 0;
    } else {
        result = static_cast<kal_intptr>(o->msg->len);
    }
    finish(q, o->tag, result, word, count);
    unlist(q, o);
    free_op(o);
}

// A packet for a transfer or an accept; the caller holds the lock and the record is listed.
void arrived(queue* q, op* o) {
    const long status = static_cast<long>(o->ov.Internal);
    if (o->message) { message_done(q, o, status); return; }
    if (o->kind == op_kind::watch) {
        const bool told = status >= 0 || status == okw::status_delete_pending;
        finish(q, o->tag, told ? 0 : status == kStatusCancelled ? -kal_err_closed : -okw::translate_nt(status));
        unlist(q, o);
        free_op(o);
        return;
    }
    const kal_uintptr bytes = static_cast<kal_uintptr>(o->ov.InternalHigh);
    // A read that another context's cancel ended waits on (endpoint.h).
    if (status == kStatusCancelled && bytes == 0 && !o->cancelled && !o->released && !o->detached && o->into != nullptr
        && okw::read_was_ended_by_another(o->h, ERROR_OPERATION_ABORTED)) {
        o->ov = OVERLAPPED{};
        DWORD moved = 0;
        if (ReadFile(o->h, o->into, o->want, &moved, &o->ov) || GetLastError() == ERROR_IO_PENDING) return;
    }
    kal_intptr result = transferred(*o, status, bytes);
    kal_uintptr word = 0, count = 0;
    if (o->kind == op_kind::accept && result >= 0 && o->released) result = -kal_err_closed;   // what it took goes with the listener
    if (o->kind == op_kind::accept && result >= 0) {
        auto* n = okw::net_or_null();
        const SOCKET listening = static_cast<SOCKET>(reinterpret_cast<kal_uintptr>(o->h));
        unsigned long waits_then = 0;   // the listener does not wait (net.cpp); what it accepted does
        DWORD told = 0;
        if (n && n->set_option(o->accepted, 0xffff /* SOL_SOCKET */, 0x700B /* SO_UPDATE_ACCEPT_CONTEXT */,
                               reinterpret_cast<const char*>(&listening), sizeof listening) == 0
            && n->ioctl(o->accepted, 0x8004667Eu /* FIONBIO */, &waits_then, sizeof waits_then, nullptr, 0, &told, nullptr, nullptr) == 0) {
            word = okw::pack_socket(o->accepted);
            if (word) o->accepted = INVALID_SOCKET;   // the caller's now
            result = word ? 0 : -kal_err_no_memory;
        } else {
            result = -okw::last_socket_error();
        }
    }
    if (o->kind == op_kind::recv && result >= 0) {
        o->msg->len = static_cast<kal_uintptr>(result);
        o->msg->count = 0;
    }
    if (!o->detached) finish(q, o->tag, result, word, count);
    unlist(q, o);
    free_op(o);
}

// A program's end: the wait the port delivered, or one already signalled at the submission.
void ended(queue* q, op* o) {
    int status = 0, terminated = 0;
    const int e = kal_process_wait(kal_process{ o->word }, &status, &terminated);
    finish(q, o->tag, e == kal_ok ? 0 : -e, static_cast<kal_uintptr>(status), static_cast<kal_uintptr>(terminated));
}

// Cancels a listed operation; the caller holds the lock. A transfer's packet is still awaited;
// an end completes now.
void cancel(queue* q, op* o) {
    if (o->detached || o->cancelled) return;
    o->cancelled = true;
    if (o->kind == op_kind::exit) {
        o->detached = true;
        finish(q, o->tag, -kal_err_closed);
        // Removed before it was signalled, or its packet taken out of the port: nothing arrives.
        if (wait_calls* w = waits(); w && w->cancel(o->wait, 1) == 0) { unlist(q, o); free_op(o); }
        return;
    }
    CancelIoEx(o->h, &o->ov);
}

// AN ACCEPT'S SOURCE IS ITS LISTENER. The instance it listens upon at a message listener becomes a connection when
// any context accepts, and an operation upon that connection is not one upon the record that still names it.
bool same_source(const op& p, const op& o) {
    if ((p.kind == op_kind::accept) != (o.kind == op_kind::accept)) return false;
    return o.kind == op_kind::accept ? p.word == o.word : p.h == o.h;
}

// A listed record with the same source in the same direction; the caller holds the lock.
bool busy(queue* q, const op& o) {
    for (kal_uintptr i = 0; i < q->ops_n; ++i) {
        const op* p = q->ops[i];
        if (p->detached || p->released || !same_source(*p, o)) continue;
        if (o.kind == op_kind::exit ? p->kind == op_kind::exit : (p->kind != op_kind::exit && reads(p->kind) == reads(o.kind)))
            return true;
    }
    return false;
}

// AN OPERATION UPON THE SAME SOURCE IN ANOTHER QUEUE. A handle's packets go to the one port it is
// associated with, so a stream has transfers outstanding in one queue at a time: moving it to
// another while one is outstanding would send that one's packet where nothing waits for it. One
// that has none leaves the queue it was in. The caller holds g_lock and not the queue's.
bool elsewhere(queue* q, const op& o) {
    for (queue* other = g_queues; other; other = other->next) {
        if (other == q) continue;
        AcquireSRWLockExclusive(&other->lock);
        bool found = false;
        for (kal_uintptr i = 0; i < other->ops_n && !found; ++i) {
            const op* p = other->ops[i];
            found = p->kind != op_kind::exit && !p->released && same_source(*p, o);
        }
        if (!found) leave(other, o.h);
        ReleaseSRWLockExclusive(&other->lock);
        if (found) return true;
    }
    return false;
}

// THE TRANSFER, ISSUED. Its packet arrives at the port whether it completed at once or later; a
// transfer refused at once has no packet and completes here.
int issue(queue* q, op* o, void* buf, DWORD len) {
    BOOL ok = FALSE;
    DWORD moved = 0;
    if (!reads(o->kind)) ok = WriteFile(o->h, buf, len, &moved, &o->ov);
    else ok = ReadFile(o->h, buf, len, &moved, &o->ov);
    if (ok || GetLastError() == ERROR_IO_PENDING) return kal_ok;
    const DWORD e = GetLastError();
    const kal_intptr result = (reads(o->kind) && (e == ERROR_BROKEN_PIPE || e == ERROR_HANDLE_EOF))
                            ? 0 : -okw::translate_win32(e);
    if (o->kind == op_kind::recv && result >= 0) { o->msg->len = 0; o->msg->count = 0; }
    finish(q, o->tag, result);
    unlist(q, o);
    free_op(o);
    return kal_ok;
}

// What kind of source a stream is, for a submission: 1 a port completes it, 0 a file performed
// now, or the refusal.
int classify(HANDLE h, int& how) {
    if (h == nullptr || h == INVALID_HANDLE_VALUE) return kal_err_invalid;
    const DWORD type = GetFileType(h);
    if (type == FILE_TYPE_DISK) { how = 0; return kal_ok; }
    if (type == FILE_TYPE_PIPE && asynchronous(h)) { how = 1; return kal_ok; }
    return kal_err_not_supported;   // a console, a synchronous pipe, a device
}

// A record listed in the queue, or the refusal; the caller then issues it.
int enlist(queue* q, op* o) {
    if (!grow(q->ops, q->ops_n, q->ops_cap, q->ops_n + 1)) return kal_err_no_memory;
    q->ops[q->ops_n++] = o;
    return kal_ok;
}

// A record whose source is this queue's, listed, WITH THE QUEUE'S LOCK HELD for the caller to issue
// it under; or the refusal, the record released and nothing held.
int place(queue* q, op* o) {
    AcquireSRWLockExclusive(&g_lock);
    const bool moved = elsewhere(q, *o);
    ReleaseSRWLockExclusive(&g_lock);
    if (moved) { free_op(o); return kal_err_again; }
    AcquireSRWLockExclusive(&q->lock);
    const int e = busy(q, *o) || !associate(q, o->h) ? kal_err_again : enlist(q, o);
    if (e == kal_ok) return kal_ok;
    ReleaseSRWLockExclusive(&q->lock);
    free_op(o);
    return e;
}

int submit_transfer(kal_event qh, op_kind kind, HANDLE h, kal_uintptr word, void* buf, kal_uintptr len,
                    kal_message* msg, kal_u64 tag) {
    queue* q = of(qh);
    if (!q) return kal_err_invalid;
    int how = 0;
    if (const int e = classify(h, how); e != kal_ok) return e;
    const DWORD want = len > 0x7fffffffu ? 0x7fffffffu : static_cast<DWORD>(len);
    if (how == 0) {
        // A file: performed now, as kal_stream_read and kal_stream_write perform it.
        const kal_intptr r = !reads(kind) ? kal_stream_write(kal_stream{ word }, buf, len)
                                                    : kal_stream_read(kal_stream{ word }, buf, len);
        AcquireSRWLockExclusive(&q->lock);
        const bool ok = finish(q, tag, r);
        ReleaseSRWLockExclusive(&q->lock);
        if (!ok) return kal_err_no_memory;
        ring(q);
        return kal_ok;
    }
    op* o = make_op(kind, tag, h, word);
    if (!o) return kal_err_no_memory;
    o->msg = msg;
    if (reads(kind)) o->into = buf, o->want = want;
    if (const int e = place(q, o); e != kal_ok) return e;
    const int e = issue(q, o, buf, want);
    ReleaseSRWLockExclusive(&q->lock);
    ring(q);   // a transfer refused at once completed above
    return e;
}

// AN OPERATION UPON A MESSAGE PIPE, submitted; `h' is the pipe, or the instance a listener waits on.
int submit_message(kal_event qh, op_kind kind, HANDLE h, kal_uintptr word, kal_message* msg, kal_u64 tag) {
    queue* q = of(qh);
    if (!q || h == nullptr) return kal_err_invalid;
    if (!asynchronous(h)) return kal_err_not_supported;   // opened by a program of an earlier version
    op* o = make_op(kind, tag, h, word);
    if (!o) return kal_err_no_memory;
    o->message = true;
    o->msg = msg;
    const int refused = kind == op_kind::send ? okw_channel_compose(kal_conn{ okw::conn_word(word) }, msg->bytes, msg->len, msg->handles, msg->count, &o->out) : kal_ok;
    if (const int e = place(q, o); e != kal_ok) return e;
    DWORD moved = 0;
    DWORD e = 0;
    if (refused == kal_ok) {
        if (kind == op_kind::accept) e = listen_upon(q, o);
        else if (!(kind == op_kind::send ? WriteFile(h, o->out.bytes, o->out.len, &moved, &o->ov)
                                         : ReadFile(h, o->address, 0, &moved, &o->ov))) e = GetLastError();
    }
    if (refused != kal_ok || (e != 0 && e != ERROR_IO_PENDING && e != ERROR_MORE_DATA)) {
        // Done at once, and no packet arrives: a connector was there, or the operation was refused.
        if (kind == op_kind::accept && okw_channel_connected(e)) {
            message_done(q, o, 0);
        } else {
            finish(q, tag, -(refused != kal_ok ? refused : okw::translate_win32(e)));
            unlist(q, o);
            free_op(o);
        }
    }
    ReleaseSRWLockExclusive(&q->lock);
    ring(q);
    return kal_ok;
}

}  // namespace

namespace okw {

// Before a source is released (internal.h). A transfer's packet still arrives (the release cancels it
// too), and a watch's; a program's end completes now.
void event_forget(kal_uintptr kind, kal_uintptr word, void* h) {
    const bool program = kind == KAL_KIND_PROCESS, directory = kind == KAL_KIND_DIR;
    if (okw::atomic::load(&g_live) == 0) return;
    AcquireSRWLockExclusive(&g_lock);
    for (queue* q = g_queues; q; q = q->next) {
        AcquireSRWLockExclusive(&q->lock);
        bool any = false;
        for (kal_uintptr i = q->ops_n; i-- > 0;) {
            if (i >= q->ops_n) continue;
            op* o = q->ops[i];
            // An accept's source is its listener, by the listener's word: the instance it listens upon may be a
            // connection of another context's by now.
            const bool match = program     ? o->kind == op_kind::exit && o->word == word
                             : directory   ? o->kind == op_kind::watch && !o->released && o->word == word
                             : kind == KAL_KIND_LISTENER ? o->kind == op_kind::accept && !o->released && o->word == word
                                           : o->kind != op_kind::exit && o->kind != op_kind::watch && o->kind != op_kind::accept
                                                 && !o->released && o->h == h;
            if (!match) continue;
            o->released = true;
            cancel(q, o);
            any = true;
        }
        if (h) leave(q, h);
        ReleaseSRWLockExclusive(&q->lock);
        if (any) ring(q);
    }
    ReleaseSRWLockExclusive(&g_lock);
}

kal_uintptr event_props() {
    return KAL_EVENT_PROP_PIPE | KAL_EVENT_PROP_CONN | KAL_EVENT_PROP_MESSAGE | KAL_EVENT_PROP_SEND | KAL_EVENT_PROP_FILE
         | KAL_EVENT_PROP_WATCH
         | (waits() ? KAL_EVENT_PROP_EXIT : 0);
}

void event_unjoin(void* h) {
    if (okw::atomic::load(&g_live) == 0) return;
    AcquireSRWLockExclusive(&g_lock);
    for (queue* q = g_queues; q; q = q->next) {
        AcquireSRWLockExclusive(&q->lock);
        for (kal_uintptr i = 0; i < q->joined_n; ++i)
            if (q->joined[i] == h) { with_no_queue(q, h); break; }
        ReleaseSRWLockExclusive(&q->lock);
    }
    ReleaseSRWLockExclusive(&g_lock);
}

void event_close(kal_event qh) {
    queue* q = of(qh);
    if (!q) return;
    AcquireSRWLockExclusive(&g_lock);
    for (queue** p = &g_queues; *p; p = &(*p)->next)
        if (*p == q) { *p = q->next; break; }
    okw::atomic::fetch_add(&g_live, -1);
    ReleaseSRWLockExclusive(&g_lock);
    // What has not completed is cancelled, and each transfer's packet is waited for: the system
    // writes into the record and the caller's buffer until it arrives (clause 7.24, item 4).
    kal_uintptr pending = 0;
    for (kal_uintptr i = 0; i < q->ops_n; ++i) {
        op* o = q->ops[i];
        if (o->kind == op_kind::exit) {
            if (wait_calls* w = waits()) w->cancel(o->wait, 1);
            continue;
        }
        if (!o->released) CancelIoEx(o->h, &o->ov);
        ++pending;
    }
    while (pending) {
        OVERLAPPED_ENTRY_ e[16];
        ULONG n = 0;
        if (!GetQueuedCompletionStatusEx(q->port, e, 16, &n, INFINITE, FALSE)) break;
        for (ULONG i = 0; i < n; ++i)
            if (e[i].lpCompletionKey == kKeyTransfer && listed(q, reinterpret_cast<op*>(e[i].lpOverlapped))) --pending;
    }
    for (kal_uintptr i = 0; i < q->ops_n; ++i) {
        op* o = q->ops[i];
        o->sent = o->kind == op_kind::send && static_cast<long>(o->ov.Internal) >= 0;
        free_op(o);
    }
    CloseHandle(q->port);
    if (q->ops) kal_free(q->ops, q->ops_cap * sizeof(op*), alignof(op*));
    if (q->joined) kal_free(q->joined, q->joined_cap * sizeof(HANDLE), alignof(HANDLE));
    if (q->ready) kal_free(q->ready, q->ready_cap * sizeof(done), alignof(done));
    q->magic = 0;
    kal_free(q, sizeof(queue), alignof(queue));
}

}  // namespace okw

extern "C" {

int kal_event_open(kal_event* out) {
    if (!out) return kal_err_invalid;
    HANDLE port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 1);
    if (!port) return okw::translate_win32(GetLastError());
    auto* q = static_cast<queue*>(kal_alloc(sizeof(queue), alignof(queue)));
    if (!q) { CloseHandle(port); return kal_err_no_memory; }
    q->magic = kMagic;
    q->port = port;
    q->lock = SRWLOCK_{};
    q->waiting = 0;
    q->ops = nullptr; q->ops_n = 0; q->ops_cap = 0;
    q->joined = nullptr; q->joined_n = 0; q->joined_cap = 0;
    q->ready = nullptr; q->ready_n = 0; q->ready_cap = 0;
    q->seq = 0;
    AcquireSRWLockExclusive(&g_lock);
    q->next = g_queues;
    g_queues = q;
    okw::atomic::fetch_add(&g_live, 1);
    ReleaseSRWLockExclusive(&g_lock);
    out->h = reinterpret_cast<kal_uintptr>(q);
    return kal_ok;
}

int kal_event_read(kal_event q, kal_stream s, void* buf, kal_uintptr len, kal_u64 tag) {
    if (!buf && len) return kal_err_invalid;
    HANDLE h = reinterpret_cast<HANDLE>(s.h);
    if (okw::is_socket_handle(h) && okw::read_ended(reinterpret_cast<SOCKET>(h))) {
        // Its read direction was ended (kal_conn_shutdown): the end of input, as kal_stream_read says.
        queue* p = of(q);
        if (!p) return kal_err_invalid;
        AcquireSRWLockExclusive(&p->lock);
        const bool ok = finish(p, tag, 0);
        ReleaseSRWLockExclusive(&p->lock);
        if (!ok) return kal_err_no_memory;
        ring(p);
        return kal_ok;
    }
    return submit_transfer(q, op_kind::read, h, s.h, buf, len, nullptr, tag);
}

int kal_event_write(kal_event q, kal_stream s, const void* buf, kal_uintptr len, kal_u64 tag) {
    if (!buf && len) return kal_err_invalid;
    return submit_transfer(q, op_kind::write, reinterpret_cast<HANDLE>(s.h), s.h, const_cast<void*>(buf), len, nullptr, tag);
}

int kal_event_recv(kal_event q, kal_conn c, kal_message* m, kal_u64 tag) {
    if (!m || m->size < sizeof(kal_message)) return kal_err_invalid;
    if (okw::message_conn(c.h)) return submit_message(q, op_kind::recv, static_cast<HANDLE>(okw::unpack(okw::conn_word(c.h))), c.h, m, tag);
    const SOCKET s = okw::unpack_socket(c.h);
    if (s == INVALID_SOCKET) return kal_err_invalid;
    return submit_transfer(q, op_kind::recv, reinterpret_cast<HANDLE>(s), static_cast<kal_uintptr>(s),
                           m->bytes, m->len, m, tag);
}

int kal_event_send(kal_event q, kal_conn c, const kal_message* m, kal_u64 tag) {
    if (!m || m->size < sizeof(kal_message)) return kal_err_invalid;
    if (okw::message_conn(c.h))
        return submit_message(q, op_kind::send, static_cast<HANDLE>(okw::unpack(okw::conn_word(c.h))), c.h, const_cast<kal_message*>(m), tag);
    if (m->count != 0) return kal_err_not_supported;   // no handles beside a stream's bytes here
    const SOCKET s = okw::unpack_socket(c.h);
    if (s == INVALID_SOCKET) return kal_err_invalid;
    return submit_transfer(q, op_kind::send, reinterpret_cast<HANDLE>(s), static_cast<kal_uintptr>(s),
                           m->bytes, m->len, nullptr, tag);
}

int kal_event_accept(kal_event qh, kal_listener l, kal_u64 tag) {
    if (okw::message_conn(l.h)) {
        const kal_listener message{ okw::conn_word(l.h) };
        void* const next = okw_channel_ready(message);
        if (message.h != 0 && next == nullptr) return kal_err_io;   // the system has no room for one
        return submit_message(qh, op_kind::accept, static_cast<HANDLE>(next), l.h, nullptr, tag);
    }
    queue* q = of(qh);
    if (!q) return kal_err_invalid;
    const SOCKET listening = okw::unpack_socket(l.h);
    if (listening == INVALID_SOCKET) return kal_err_invalid;
    auto* n = okw::net_or_null();
    if (!n) return kal_err_io;
    // The accepted socket is made beforehand, of the listener's family, as AcceptEx takes it.
    ksockaddr_storage local{};
    int local_len = static_cast<int>(sizeof local);
    if (n->sockname(listening, &local, &local_len) != 0) return okw::last_socket_error();
    const int family = local.pad[0] | (local.pad[1] << 8);
    pfn_AcceptEx accept_ex = nullptr;
    const unsigned char guid[16] = { 0xf1, 0x7d, 0x36, 0xb5, 0xac, 0xcb, 0xcf, 0x11,
                                     0x95, 0xca, 0x00, 0x80, 0x5f, 0x48, 0xa1, 0x92 };   // WSAID_ACCEPTEX
    DWORD got = 0;
    if (n->ioctl(listening, 0xC8000006u /* SIO_GET_EXTENSION_FUNCTION_POINTER */, const_cast<unsigned char*>(guid),
                 sizeof guid, &accept_ex, sizeof accept_ex, &got, nullptr, nullptr) != 0 || !accept_ex)
        return okw::last_socket_error();
    const SOCKET fresh = n->socket(family, SOCK_STREAM_, 0, nullptr, 0, WSA_FLAG_OVERLAPPED_);
    if (fresh == INVALID_SOCKET) return okw::last_socket_error();
    HANDLE h = reinterpret_cast<HANDLE>(listening);
    op* o = make_op(op_kind::accept, tag, h, l.h);
    if (!o) { n->close(fresh); return kal_err_no_memory; }
    o->accepted = fresh;
    if (const int e = place(q, o); e != kal_ok) return e;
    const DWORD room = sizeof(ksockaddr_storage) + 16;
    DWORD received = 0;
    if (!accept_ex(listening, fresh, o->address, 0, room, room, &received, &o->ov)
        && n->last_error() != 997 /* WSA_IO_PENDING */) {
        const int e = okw::last_socket_error();
        unlist(q, o);
        free_op(o);
        ReleaseSRWLockExclusive(&q->lock);
        return e;
    }
    ReleaseSRWLockExclusive(&q->lock);
    return kal_ok;
}

int kal_event_exit(kal_event qh, kal_process p, kal_u64 tag) {
    queue* q = of(qh);
    if (!q) return kal_err_invalid;
    wait_calls* w = waits();
    if (!w) return kal_err_not_supported;
    void* process = nullptr;
    if (const int e = okw::process_waitable(p, &process); e != kal_ok) return e;
    op* o = make_op(op_kind::exit, tag, process, p.h);
    if (!o) return kal_err_no_memory;
    if (w->create(&o->wait, 0x1F0003u /* all access */, nullptr) < 0) { free_op(o); return kal_err_no_memory; }
    AcquireSRWLockExclusive(&q->lock);
    for (kal_uintptr i = 0; i < q->ops_n; ++i)
        if (!q->ops[i]->detached && q->ops[i]->kind == op_kind::exit && q->ops[i]->word == p.h) {
            ReleaseSRWLockExclusive(&q->lock);
            free_op(o);
            return kal_err_again;
        }
    if (const int e = enlist(q, o); e != kal_ok) { ReleaseSRWLockExclusive(&q->lock); free_op(o); return e; }
    o->seq = ++q->seq;
    unsigned char signalled = 0;
    const long r = w->associate(o->wait, q->port, process, reinterpret_cast<void*>(kKeyEnd), o, 0,
                                o->seq, &signalled);
    if (r < 0) {
        unlist(q, o);
        free_op(o);
        ReleaseSRWLockExclusive(&q->lock);
        return okw::translate_nt(r);
    }
    if (signalled) {
        // Ended already: answered now; a packet that still arrives finds the record detached.
        ended(q, o);
        o->detached = true;
        ReleaseSRWLockExclusive(&q->lock);
        ring(q);
        return kal_ok;
    }
    ReleaseSRWLockExclusive(&q->lock);
    return kal_ok;
}

int kal_event_watch(kal_event qh, kal_dir d, kal_u64 tag) {
    queue* q = of(qh);
    const okw::directory dir(d.h);
    if (!q || !dir) return kal_err_invalid;
    okw::wide_name itself("", 0);
    okw::object_attributes attrs{};
    attrs.length = sizeof attrs;
    attrs.root_directory = dir;
    attrs.object_name = &itself.string;
    attrs.attributes = okw::obj_case_insensitive;
    okw::io_status_block status{};
    void* own = nullptr;
    const long r = okw::NtCreateFile(&own, FILE_LIST_DIRECTORY | SYNCHRONIZE, &attrs, &status, nullptr, FILE_ATTRIBUTE_NORMAL,
                                     FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, okw::file_open,
                                     okw::file_directory_file | okw::file_open_for_backup_intent, nullptr, 0);
    if (!okw::ok(r)) return okw::translate_nt(r);
    op* o = make_op(op_kind::watch, tag, own, d.h);
    if (!o) { CloseHandle(own); return kal_err_no_memory; }
    AcquireSRWLockExclusive(&q->lock);
    int e = kal_ok;
    for (kal_uintptr i = 0; i < q->ops_n; ++i) {
        const op* p = q->ops[i];
        // One that is cancelled is still in the list until its packet arrives, and no longer in the way.
        if (p->kind == op_kind::watch && p->word == d.h && !p->cancelled) e = kal_err_again;
    }
    // Its handle is new, so it is no other queue's, and is not among those that are asked about at a submission.
    if (e == kal_ok && CreateIoCompletionPort(own, q->port, kKeyTransfer, 0) == nullptr) e = okw::translate_win32(GetLastError());
    if (e == kal_ok) e = enlist(q, o);
    if (e == kal_ok && !ReadDirectoryChangesW(own, o->address, sizeof o->address, FALSE, kNames, nullptr, &o->ov, nullptr)
        && GetLastError() != ERROR_IO_PENDING) {
        e = okw::translate_win32(GetLastError());
        unlist(q, o);
    }
    if (e != kal_ok) free_op(o);
    ReleaseSRWLockExclusive(&q->lock);
    return e;
}

int kal_event_post(kal_event qh, kal_u64 tag) {
    queue* q = of(qh);
    if (!q) return kal_err_invalid;
    AcquireSRWLockExclusive(&q->lock);
    const bool ok = finish(q, tag, 0);
    ReleaseSRWLockExclusive(&q->lock);
    if (!ok) return kal_err_no_memory;
    ring(q);
    return kal_ok;
}

int kal_event_cancel(kal_event qh, kal_u64 tag) {
    queue* q = of(qh);
    if (!q) return kal_err_invalid;
    AcquireSRWLockExclusive(&q->lock);
    for (kal_uintptr i = 0; i < q->ops_n; ++i) {
        op* o = q->ops[i];
        if (o->detached || o->cancelled || o->tag != tag) continue;
        cancel(q, o);
        ReleaseSRWLockExclusive(&q->lock);
        ring(q);
        return kal_ok;
    }
    ReleaseSRWLockExclusive(&q->lock);
    return kal_err_not_found;
}

kal_intptr kal_event_wait(kal_event qh, kal_completion* out, kal_uintptr count, kal_u64 timeout_ns) {
    queue* q = of(qh);
    if (!q || (count && !out)) return -kal_err_invalid;
    for (kal_uintptr i = 0; i < count; ++i)
        if (out[i].size < sizeof(kal_completion)) return -kal_err_invalid;
    if (okw::atomic::exchange(&q->waiting, 1)) return -kal_err_again;
    const kal_u64 began = kal_time_monotonic();
    kal_intptr handed = 0;
    for (;;) {
        AcquireSRWLockExclusive(&q->lock);
        if (q->ready_n) {
            const kal_uintptr n = q->ready_n < count ? q->ready_n : count;
            for (kal_uintptr i = 0; i < n; ++i) {
                out[i].tag = q->ready[i].tag;
                out[i].result = q->ready[i].result;
                out[i].word = q->ready[i].word;
                out[i].count = q->ready[i].count;
            }
            for (kal_uintptr i = n; i < q->ready_n; ++i) q->ready[i - n] = q->ready[i];
            q->ready_n -= n;
            handed = static_cast<kal_intptr>(n);
        }
        ReleaseSRWLockExclusive(&q->lock);
        if (handed || count == 0) break;
        DWORD ms = INFINITE;
        if (timeout_ns != KAL_EVENT_FOREVER) {
            const kal_u64 spent = kal_time_monotonic() - began;
            if (spent >= timeout_ns && timeout_ns != 0) break;
            const kal_u64 left = timeout_ns == 0 ? 0 : timeout_ns - spent;
            const kal_u64 left_ms = (left + 999999ull) / 1000000ull;
            ms = left_ms >= 0xfffffffeull ? 0xfffffffeu : static_cast<DWORD>(left_ms);
        }
        OVERLAPPED_ENTRY_ e[16];
        ULONG n = 0;
        if (!GetQueuedCompletionStatusEx(q->port, e, 16, &n, ms, FALSE)) {
            const DWORD err = GetLastError();
            if (err != 258 /* WAIT_TIMEOUT */) { okw::atomic::store(&q->waiting, 0); return -okw::translate_win32(err); }
            n = 0;
        }
        AcquireSRWLockExclusive(&q->lock);
        for (ULONG i = 0; i < n; ++i) {
            op* o = reinterpret_cast<op*>(e[i].lpOverlapped);
            if (e[i].lpCompletionKey == kKeyTransfer) {
                if (o && listed(q, o)) arrived(q, o);
            } else if (e[i].lpCompletionKey == kKeyEnd) {
                if (!o || !listed(q, o) || (o->seq & 0xffffffffull) != e[i].dwNumberOfBytesTransferred) continue;
                if (!o->detached) ended(q, o);
                unlist(q, o);
                free_op(o);
            }
        }
        ReleaseSRWLockExclusive(&q->lock);
        if (n == 0 && timeout_ns == 0) break;
    }
    okw::atomic::store(&q->waiting, 0);
    return handed;
}

}  // extern "C"
