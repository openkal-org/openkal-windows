#include "win.h"
#include "internal.h"
#include "endpoint.h"
#include "interface.h"
#include "without_waiting.h"
#include <openkal/timeout.h>
#include <openkal/process.h>
#include <openkal/stream.h>

namespace okw { void* process_handle(kal_process p); }

// openkal.timeout on this system.
//
// A BOUNDED TRANSFER IS ONE THAT IS ISSUED, WAITED FOR NO LATER THAN ITS BOUND, AND CANCELLED THEN
// (without_waiting.h). A report of readiness is made to every context that waits for one thing, so a
// transfer that followed one could wait for the next thing, past the bound (openkal 0.27.9, clause
// 6.6). What a transfer had done when it was cancelled is its caller's.
//
// AND NO SINGLE CALL ANSWERS FOR EVERY RESOURCE HERE, WHICH IS THE ONE
// PLACE THIS SYSTEM DIFFERS FROM THE OTHER TWO IN KIND RATHER THAN IN SPELLING.
//
//   a socket            read and written with an OVERLAPPED of its own; `WSAPoll' says first that
//                       there is room, so that a send is not cancelled with a part of it gone
//   a pipe that was     the same. A write is of no more than the room the pipe states
//   opened overlapped   (FILE_PIPE_LOCAL_INFORMATION): the system does not say what a cancelled
//   (kal_process_pipe's) write had put there. Where it states none, one byte, which is there or not
//   a synchronous pipe  no transfer upon it can be given up: it is asked what is there, or how much
//   (another program's) room, and that much is transferred, by one context at a time
//   a file              always ready: a transfer does not wait for another program
//
// ⇒ What remains unbounded is a character device --- a console --- and
// `kal_err_not_supported' is what this interface states for a resource an
// implementation does not cover: "AN IMPLEMENTATION MAY PROVIDE THIS FOR SOME
// OF ITS RESOURCES AND NOT OTHERS, and reports kal_err_not_supported for the
// rest. That is not the defect clause 6.4 describes."
//
// WHAT CANNOT BE HELD. A synchronous pipe that states no room for a write is full, or has a reader
// waiting with a buffer of the pipe's size: a byte is written, which the reader takes and a full
// pipe waits for. Another program that reads or writes the same end of a synchronous pipe can have
// what was seen before this one transfers. A context of this program that writes without a bound
// while one with a bound does can fill the room that was stated, and the bounded write is then
// cancelled with a part of it gone and not counted.

namespace {

// Whether this word names a socket, which is the first question because a
// socket also reports `FILE_TYPE_PIPE'.
//
// THE TEST IS THAT `getsockname' SUCCEEDS, AND NOT THAT IT FAILED FOR SOME
// PARTICULAR REASON. The first form of this function read "it is a socket
// unless the failure was WSAENOTSOCK", which makes the answer depend on which
// error a system chooses for a handle that is not one --- and Wine does not
// choose the same one. Every socket this implementation hands out has been
// connected, bound or accepted, so `getsockname' succeeds upon all of them;
// anything it cannot answer for is treated as not a socket, and the file type
// then decides.
bool is_socket(SOCKET s) {
    auto* n = okw::net_or_null();
    if (n == nullptr) return false;
    ksockaddr_storage ss{};
    int len = static_cast<int>(sizeof ss);
    return n->sockname(s, &ss, &len) == 0;
}

enum class shape { socket, pipe, ready, none };

shape shape_of(SOCKET raw) {
    if (is_socket(raw)) return shape::socket;
    switch (GetFileType(reinterpret_cast<HANDLE>(raw))) {
        case FILE_TYPE_PIPE: return shape::pipe;
        case FILE_TYPE_DISK: return shape::ready;   // a read from a file does not wait
        default:             return shape::none;    // a console, or nothing at all
    }
}

// Waits for one socket until `until'. Reports kal_ok when it is ready, kal_err_again when the
// bound is over, and a translated error otherwise.
int await(SOCKET s, short events, kal_u64 until) {
    auto* n = okw::net_or_null();
    if (n == nullptr) return kal_err_not_supported;
    WSAPOLLFD_ p{ s, events, 0 };
    int r;
    do {
        const DWORD ms = okw::milliseconds_left(until);
        r = n->poll(&p, 1, ms == INFINITE ? -1 : static_cast<int>(ms > 0x7fffffffu ? 0x7fffffffu : ms));
    } while (r == 0 && !okw::over(until));
    // THE REAL ERROR IS KEPT HERE AND NARROWED WHERE A CALLER'S STREAM ASKS: a
    // listener of this implementation's is a known resource, so a failure carries
    // information a caller can act upon.
    if (r < 0) return okw::last_socket_error();
    if (r == 0) return kal_err_again;   // the bound expired
    // A socket reported as failed or hung up is ready in the sense that the
    // operation which follows will not wait: it will report what happened.
    return kal_ok;
}

// The room a pipe states for a write; -1 where it does not say.
long long room_of(HANDLE h) {
    struct { ULONG type, configuration, most, current, inbound, readable, outbound, quota, state, end; } is{};
    okw::io_status_block status{};
    if (!okw::ok(okw::NtQueryInformationFile(h, &status, &is, sizeof is, 24 /* FilePipeLocalInformation */))) return -1;
    return static_cast<long long>(is.quota);
}

// One transfer upon an overlapped handle, given up at `until': the count, or the negated condition.
kal_intptr within(HANDLE h, void* buf, DWORD want, bool write, kal_u64 until) {
    HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (ev == nullptr) return -okw::translate_win32(GetLastError());
    DWORD moved = 0, err = 0;
    bool expired = false, ok = false, again = false;
    do {
        OVERLAPPED ov{};
        // The event's lowest bit is set: a queue's port is not sent this transfer's completion (stream.cpp).
        ov.hEvent = reinterpret_cast<HANDLE>(reinterpret_cast<kal_uintptr>(ev) | 1u);
        moved = 0;
        ok = (write ? WriteFile(h, buf, want, &moved, &ov) : ReadFile(h, buf, want, &moved, &ov)) != 0;
        if (!ok) {
            err = GetLastError();
            if (err == ERROR_IO_PENDING) ok = okw::settle(h, &ov, ev, until, &moved, &err, &expired);
        }
        // A read that another context's cancel ended waits on, within the same bound (endpoint.h).
        again = !ok && !expired && !write && moved == 0 && okw::read_was_ended_by_another(h, err);
        if (again && okw::over(until)) { again = false; expired = true; }
    } while (again);
    CloseHandle(ev);
    if (ok) return static_cast<kal_intptr>(moved);
    if (expired) return -kal_err_again;
    if (!write && (err == ERROR_BROKEN_PIPE || err == ERROR_HANDLE_EOF)) return 0;
    return -okw::translate_win32(err);
}

// A turn at a handle, waited for no later than `until'.
bool turn(HANDLE h, okw::way w, kal_u64 until) {
    while (!okw::claim(h, w)) {
        if (okw::over(until)) return false;
        Sleep(1);
    }
    return true;
}

// A read of a pipe that has no transfer of its own: what is there, when something is.
kal_intptr read_synchronous(HANDLE h, void* buf, DWORD want, kal_u64 until) {
    for (;;) {
        if (!turn(h, okw::way::in, until)) return -kal_err_again;
        DWORD available = 0, got = 0;
        kal_intptr answer = -kal_err_again;
        bool done = false;
        if (!PeekNamedPipe(h, nullptr, 0, nullptr, &available, nullptr)) {
            const DWORD e = GetLastError();
            done = true;
            // What this call could not do is BOUND the operation.
            answer = e == ERROR_BROKEN_PIPE || e == ERROR_PIPE_NOT_CONNECTED ? 0 : -kal_err_not_supported;
        } else if (available > 0) {
            done = true;
            answer = ReadFile(h, buf, available < want ? available : want, &got, nullptr) ? static_cast<kal_intptr>(got)
                                                                                          : -okw::translate_win32(GetLastError());
        }
        okw::unclaim(h, okw::way::in);
        if (done || okw::over(until)) return answer;
        // The interval this interface reports as its granularity, so the cost of
        // the loop is the number already stated rather than a second one.
        Sleep(1);
    }
}

// One write upon a pipe, of no more than it has room for.
kal_intptr write_pipe(HANDLE h, const unsigned char* from, kal_uintptr len, bool overlapped, kal_u64 until) {
    if (!turn(h, okw::way::out, until)) return -kal_err_again;
    const long long room = room_of(h);
    const kal_uintptr most = room < 0 ? 512u : room == 0 ? 1u : static_cast<kal_uintptr>(room);
    const DWORD chunk = static_cast<DWORD>(len < most ? len : most);
    kal_intptr answer;
    DWORD moved = 0;
    if (overlapped) answer = within(h, const_cast<unsigned char*>(from), chunk, true, until);
    else answer = WriteFile(h, from, chunk, &moved, nullptr) ? static_cast<kal_intptr>(moved) : -okw::translate_win32(GetLastError());
    okw::unclaim(h, okw::way::out);
    return answer;
}

// One write upon a socket, when there is room.
kal_intptr write_socket(SOCKET s, const unsigned char* from, kal_uintptr len, kal_u64 until) {
    const int r = await(s, POLLWRNORM_, until);
    if (r != kal_ok) return r == kal_err_again ? -kal_err_again : -kal_err_not_supported;
    const DWORD chunk = static_cast<DWORD>(len < 65536u ? len : 65536u);
    return within(reinterpret_cast<HANDLE>(s), const_cast<unsigned char*>(from), chunk, true, until);
}

}  // namespace

extern "C" {

kal_intptr kal_timeout_read(kal_stream s, void* buf, kal_uintptr len, kal_u64 ns) {
    // A transfer of zero bytes does not wait and is not bounded. Waiting first
    // would turn a call that always succeeds into one that can expire.
    if (len == 0) return 0;
    const SOCKET raw = static_cast<SOCKET>(s.h);
    HANDLE h = reinterpret_cast<HANDLE>(s.h);
    const kal_u64 until = okw::deadline(ns);
    const DWORD want = len > 0x7fffffffu ? 0x7fffffffu : static_cast<DWORD>(len);
    // Nothing is asked of a handle that a call waits inside (without_waiting.h).
    if (!turn(h, okw::way::in, until)) return -kal_err_again;
    const shape what = shape_of(raw);
    const bool overlapped = what == shape::socket || (what == shape::pipe && okw::asynchronous(h));
    okw::unclaim(h, okw::way::in);
    switch (what) {
        case shape::socket: {
            // A socket whose read direction this program ended is at its end, at
            // once: the system reports no readiness for it (src/net.cpp).
            if (okw::read_ended(raw)) return 0;
            const kal_intptr n = within(h, buf, want, false, until);
            return n < 0 && n != -kal_err_again && okw::read_ended(raw) ? 0 : n;
        }
        case shape::pipe: return overlapped ? within(h, buf, want, false, until) : read_synchronous(h, buf, want, until);
        case shape::ready: return kal_stream_read(s, buf, len);
        // ONE ANSWER FOR A RESOURCE THIS CANNOT BOUND, a handle of zero among them: the conformance
        // suite holds a bounded operation to success, an expiry, or a refusal.
        case shape::none: return -kal_err_not_supported;
    }
    return -kal_err_not_supported;
}

// The whole buffer, or what had moved when the bound was over or a condition was met (clause 7.4):
// the room there is may be less than what is to be written.
kal_intptr kal_timeout_write(kal_stream s, const void* buf, kal_uintptr len, kal_u64 ns) {
    if (len == 0) return 0;
    const SOCKET raw = static_cast<SOCKET>(s.h);
    HANDLE h = reinterpret_cast<HANDLE>(s.h);
    const kal_u64 until = okw::deadline(ns);
    if (!turn(h, okw::way::out, until)) return -kal_err_again;
    const shape what = shape_of(raw);
    const bool overlapped = what == shape::pipe && okw::asynchronous(h);
    okw::unclaim(h, okw::way::out);
    if (what == shape::ready) return kal_stream_write(s, buf, len);
    if (what == shape::none) return -kal_err_not_supported;

    const auto* from = static_cast<const unsigned char*>(buf);
    kal_uintptr done = 0;
    for (;;) {
        const kal_intptr n = what == shape::socket ? write_socket(raw, from + done, len - done, until)
                                                   : write_pipe(h, from + done, len - done, overlapped, until);
        if (n <= 0) return done != 0 ? static_cast<kal_intptr>(done) : n;
        done += static_cast<kal_uintptr>(n);
        if (done == len || okw::over(until)) return static_cast<kal_intptr>(done);
    }
}

int kal_timeout_accept(kal_listener l, kal_u64 ns, kal_conn* out) {
    if (out == nullptr) return kal_err_invalid;
    if (okw::message_conn(l.h)) return kal_err_not_supported;   // a pipe's rendezvous is waited on whole
    const SOCKET s = okw::unpack_socket(l.h);
    if (s == INVALID_SOCKET) return kal_err_invalid;

    const kal_u64 until = okw::deadline(ns);
    for (unsigned missed = 0;;) {
        if (const int rc = await(s, POLLRDNORM_, until); rc != kal_ok) return rc;
        const int e = okw_net_accept_now(l, out);
        if (e != kal_err_again) return e;   // again: another context accepted what was reported
        if (okw::over(until)) return kal_err_again;
        if (++missed > 3) Sleep(1);
    }
}

int kal_timeout_conn_open(kal_uintptr shape, const kal_place* at, kal_u64 ns, kal_conn* out) {
    return okw_conn_open(shape, at, ns, out);
}

kal_intptr kal_timeout_recv_from(kal_datagram d, void* buf, kal_uintptr len,
                                 kal_endpoint* from, kal_u64 ns) {
    return okw_datagram_recv(d, buf, len, from, okw::deadline(ns));
}

int kal_timeout_wait_process(kal_process p, kal_u64 ns, int* status, int* terminated) {
    // THE WORD'S KIND DECIDES WHAT IT NAMES (0.13.2). A program started with a
    // bound lifetime is named by its record, and reading the word as a handle
    // waited upon nothing: every bounded wait for such a program failed, so a
    // caller bounding it waited without a bound or not at all.
    void* h = okw::process_handle(p);
    if (h == nullptr) return kal_err_invalid;

    // THE ONE OPERATION OF THIS INTERFACE THIS SYSTEM PROVIDES DIRECTLY. The
    // other two poll a child in a loop because neither has a bounded wait for
    // one; here waiting upon an object with a bound IS the primitive, and the
    // bound is stated in the same milliseconds `WSAPoll' takes.
    // The bound is measured: a wait may be answered a tick of the system's timer early.
    const kal_u64 until = okw::deadline(ns);
    DWORD r;
    do r = WaitForSingleObject(h, okw::milliseconds_left(until));
    while (r == WAIT_TIMEOUT_ && !okw::over(until));
    if (r == WAIT_TIMEOUT_) return kal_err_again;
    if (r != WAIT_OBJECT_0) return okw::translate_win32(GetLastError());

    // The program has ended, and what it ended with is read as an unbounded
    // wait reads it (process.cpp), so that the two report one program alike:
    // until 0.19.0 this one called every end a returned number, where the
    // other told the numbers this system gives a program it ended apart.
    return kal_process_wait(p, status, terminated);
}

// The bound this system distinguishes. Both `WSAPoll' and the wait upon an
// object state theirs in milliseconds, and there is no call here that takes
// less --- so a millisecond is what an implementation can honestly report.
kal_u64 kal_timeout_granularity(void) { return 1000000u; }

}  // extern "C"
