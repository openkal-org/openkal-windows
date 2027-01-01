// A function in another context (openkal 0.27.12, kal_task_interrupt).
//
// THIS KERNEL HAS IT AS A CALL TO BE MADE IN A THREAD, of the kind that waits for nothing: a special user-mode asynchronous procedure call
// (QueueUserAPC2). It is there from Windows 11 and Windows Server 2022 on, and it is asked for by name when it is first needed. An
// ordinary one is made only where a thread says that it may be, which one that computes never does.
//
// AN EARLIER WINDOWS DOES NOT CLAIM THE OPERATION. There a thread can be stopped and its registers written, and a thread that is stopped
// holds what it held: the loader's lock, the heap's. What would run in it then may need the same.
//
// The call carries one word, so what it is to run lies here (`place'), until the call is made. That of a context that ended before is had
// again when there is no other.
#include "win.h"
#include "interface.h"
#include <openkal/task.h>

namespace {

constexpr DWORD kSetContext = 0x0010, kQueryLimited = 0x0800, kSynchronize = 0x00100000;
constexpr int   kSpecial = 1;    // QUEUE_USER_APC_FLAGS_SPECIAL_USER_APC

using queue_t    = BOOL (OKW_API*)(void (OKW_API*)(okw_uptr), HANDLE, okw_uptr, int);
using owner_of_t = DWORD (OKW_API*)(HANDLE);

// 0 not yet asked; 1 there; -1 not there. The two beside it are written before it, by whoever asks the same each time.
long long  g_there = 0;
queue_t    g_queue = nullptr;
owner_of_t g_owner = nullptr;

bool there() {
    if (const long long is = okw::atomic::load(&g_there); is != 0) return is > 0;
    const auto queue = reinterpret_cast<queue_t>(okw::system_function(L"kernelbase.dll", "QueueUserAPC2"));
    const auto owner = reinterpret_cast<owner_of_t>(okw::system_function(L"kernel32.dll", "GetProcessIdOfThread"));
    const bool both = queue != nullptr && owner != nullptr;
    g_queue = queue;
    g_owner = owner;
    okw::atomic::store(&g_there, both ? 1 : -1);
    return both;
}

struct place {
    long long of;         // whose it is; 0 nobody's, -1 while it is written or read
    void    (*fn)(void*);
    void*     arg;
};
constexpr long long kHeld = -1;
constexpr int       kPlaces = 64;
place g_places[kPlaces];

void OKW_API taken(okw_uptr at) {
    place& p = *reinterpret_cast<place*>(at);
    void (*const fn)(void*) = p.fn;
    void* const arg = p.arg;
    okw::atomic::store(&p.of, 0);
    fn(arg);
}

// The thread of this program that has this number and has not ended; null where there is none.
HANDLE thread_of(DWORD number) {
    const HANDLE h = OpenThread(kSetContext | kQueryLimited | kSynchronize, 0, number);
    if (h == nullptr) return nullptr;
    if (g_owner(h) == GetCurrentProcessId() && WaitForSingleObject(h, 0) != 0 /* WAIT_OBJECT_0: ended */) return h;
    CloseHandle(h);
    return nullptr;
}

place* one_to_write() {
    for (place& p : g_places) if (okw::atomic::change(&p.of, 0, kHeld)) return &p;
    for (place& p : g_places) {
        const long long of = okw::atomic::load(&p.of);
        if (of == 0 || of == kHeld) continue;
        if (const HANDLE h = thread_of(static_cast<DWORD>(of))) CloseHandle(h);
        else if (okw::atomic::change(&p.of, of, kHeld)) return &p;
    }
    return nullptr;
}

}  // namespace

namespace okw { bool interrupts() { return there(); } }

extern "C" int kal_task_interrupt(kal_uintptr task, void (*fn)(void*), void* arg) {
    if (!there()) return kal_err_not_supported;
    if (fn == nullptr || task == 0 || task >= 0xffffffffu) return kal_err_invalid;
    const HANDLE h = thread_of(static_cast<DWORD>(task));
    if (h == nullptr) return kal_err_invalid;
    place* const p = one_to_write();
    if (p == nullptr) {
        CloseHandle(h);
        return kal_err_again;
    }
    p->fn  = fn;
    p->arg = arg;
    okw::atomic::store(&p->of, static_cast<long long>(task));
    const bool queued = g_queue(&taken, h, reinterpret_cast<okw_uptr>(p), kSpecial) != 0;
    const DWORD why = queued ? 0 : GetLastError();
    CloseHandle(h);
    if (queued) return kal_ok;
    okw::atomic::store(&p->of, 0);
    // A thread that is ending takes none.
    return why == ERROR_INVALID_PARAMETER || why == 31 /* ERROR_GEN_FAILURE */ ? kal_err_invalid : okw::translate_win32(why);
}
