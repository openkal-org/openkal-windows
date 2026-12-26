#include "locks.h"
#include "handle.h"
#include <openkal/memory.h>

namespace okw::locks {
namespace {

struct lock {
    lock* next;
    void* h;
    okw_u64 from, to;
    bool exclusive;
    bool meets(void* file, okw_u64 a, okw_u64 b) const { return h == file && from < b && a < to; }
};

constexpr okw_uptr kLists = 64;
lock* g_lists[kLists];                  // by the slot of the handle
volatile long long g_any = 0;           // a program that locks nothing pays this one test at a close
SRWLOCK_ g_all{};
struct guard {
    guard() { AcquireSRWLockExclusive(&g_all); }
    ~guard() { ReleaseSRWLockExclusive(&g_all); }
};

lock*& list_of(void* h) { return g_lists[okw::slot_of(h) % kLists]; }

bool holds(void* h, okw_u64 from, okw_u64 to) {
    for (const lock* l = list_of(h); l; l = l->next) if (l->meets(h, from, to)) return true;
    return false;
}

// Places for what a request adds, made before anything is changed: the lock itself, and the second
// half of one it falls within.
struct places {
    lock* free[2] = {};
    bool make(int n) {
        for (int i = 0; i < n; ++i)
            if (!(free[i] = static_cast<lock*>(kal_alloc(sizeof(lock), alignof(lock))))) return false;
        return true;
    }
    lock* one() { lock* l = free[0]; free[0] = free[1]; free[1] = nullptr; return l; }
    ~places() { for (lock* l : free) if (l) kal_free(l, sizeof(lock), alignof(lock)); }
};

void write_down(places& p, void* h, okw_u64 from, okw_u64 to, bool exclusive) {
    lock* l = p.one();
    *l = { list_of(h), h, from, to, exclusive };
    list_of(h) = l;
    okw::atomic::store(&g_any, 1);
}

// THE CALLS WITHOUT A STATUS BLOCK ARE WINE'S, which refuses one that is given as a call it has not.
long system_take(void* h, okw_u64 from, okw_u64 to, bool exclusive, bool wait) {
    okw_i64 at = static_cast<okw_i64>(from), n = static_cast<okw_i64>(to - from);
    okw::io_status_block s{};
    const long r = okw::NtLockFile(h, nullptr, nullptr, nullptr, &s, &at, &n, 0, wait ? 0 : 1, exclusive ? 1 : 0);
    return r != okw::status_not_implemented ? r : okw::NtLockFile(h, nullptr, nullptr, nullptr, nullptr, &at, &n, 0, wait ? 0 : 1, exclusive ? 1 : 0);
}
long system_give(void* h, okw_u64 from, okw_u64 to) {
    okw_i64 at = static_cast<okw_i64>(from), n = static_cast<okw_i64>(to - from);
    okw::io_status_block s{};
    const long r = okw::NtUnlockFile(h, &s, &at, &n, 0);
    return r != okw::status_not_implemented ? r : okw::NtUnlockFile(h, nullptr, &at, &n, 0);
}

// Cuts the range out of every lock that meets it. `given': the system has them back already.
void cut(places& p, void* h, okw_u64 from, okw_u64 to, bool given) {
    for (lock** at = &list_of(h); *at;) {
        lock* const l = *at;
        if (!l->meets(h, from, to)) { at = &l->next; continue; }
        const okw_u64 a = l->from, b = l->to;
        const bool exclusive = l->exclusive, before = a < from, after = to < b;
        // Shared locks of one file lie over one another, so nothing of these is let go for a moment.
        const bool first = !exclusive && !given;
        if (first && before) system_take(h, a, from, false, true);
        if (first && after) system_take(h, to, b, false, true);
        if (!given) system_give(h, a, b);
        if (!first && before) system_take(h, a, from, exclusive, true);
        if (!first && after) system_take(h, to, b, exclusive, true);
        if (before) {
            l->to = from;
            at = &l->next;
            if (after) write_down(p, h, to, b, exclusive);
        } else if (after) {
            l->from = to;
            at = &l->next;
        } else {
            *at = l->next;
            kal_free(l, sizeof(lock), alignof(lock));
        }
    }
}

// The lock takes the place of what the file holds there; under `g_all'.
int exchange(void* h, okw_u64 from, okw_u64 to, bool exclusive) {
    for (const lock* l = list_of(h); l; l = l->next)
        if (l->meets(h, from, to) && l->from <= from && to <= l->to && l->exclusive == exclusive) return kal_ok;
    places p;
    if (!p.make(2)) return kal_err_no_memory;
    if (exclusive) for (const lock* l = list_of(h); l; l = l->next) if (l->meets(h, from, to)) system_give(h, l->from, l->to);
    const long r = system_take(h, from, to, exclusive, false);
    if (!okw::ok(r)) {
        if (exclusive) for (const lock* l = list_of(h); l; l = l->next) if (l->meets(h, from, to)) system_take(h, l->from, l->to, l->exclusive, true);
        return okw::translate_nt(r);
    }
    cut(p, h, from, to, exclusive);
    write_down(p, h, from, to, exclusive);
    return kal_ok;
}

// Whether another file holds what is in the way, in a range where this one holds nothing.
int in_the_way(void* h, okw_u64 from, okw_u64 to, bool exclusive) {
    for (int tries = 0;; ++tries) {
        const long r = system_take(h, from, to, exclusive, false);
        if (okw::ok(r)) { system_give(h, from, to); return kal_ok; }
        // Another program's question holds the range for a moment. What a program holds stays.
        if (tries == 2 || okw::translate_nt(r) != kal_err_again) return okw::translate_nt(r);
        Sleep(static_cast<DWORD>(tries));
    }
}

}  // namespace

int take(void* h, okw_u64 from, okw_u64 to, bool exclusive, bool wait) {
    for (;;) {
        {
            guard all;
            if (wait && !holds(h, from, to)) break;
            const int e = exchange(h, from, to, exclusive);
            if (e != kal_err_again || !wait) return e;
        }
        Sleep(1);      // the lock this file has there cannot be kept and another waited for in one call
    }
    // Waited for by the system, and by nobody else in this program.
    places p;
    if (!p.make(1)) return kal_err_no_memory;
    const long r = system_take(h, from, to, exclusive, true);
    if (!okw::ok(r)) return okw::translate_nt(r);
    guard all;
    write_down(p, h, from, to, exclusive);
    return kal_ok;
}

int give_back(void* h, okw_u64 from, okw_u64 to) {
    guard all;
    places p;
    if (!p.make(1)) return kal_err_no_memory;
    cut(p, h, from, to, false);
    return kal_ok;
}

int ask(void* h, okw_u64 from, okw_u64 to, bool exclusive) {
    guard all;
    for (okw_u64 at = from; at < to;) {
        okw_u64 end = to;
        const lock* own = nullptr;
        for (const lock* l = list_of(h); l; l = l->next) {
            if (!l->meets(h, at, to)) continue;
            if (l->from <= at) { own = l; end = l->to < to ? l->to : to; break; }
            if (l->from < end) end = l->from;
        }
        int e = kal_ok;
        if (!own) e = in_the_way(h, at, end, exclusive);
        else if (exclusive && !own->exclusive) {
            e = exchange(h, at, end, true);
            if (e == kal_ok) e = exchange(h, at, end, false);
        }
        if (e != kal_ok) return e;
        at = end;
    }
    return kal_ok;
}

bool held(void* h, okw_u64 from, okw_u64 to) {
    if (!okw::atomic::load(&g_any)) return false;
    guard all;
    return holds(h, from, to);
}

void forget(void* h) {
    if (!okw::atomic::load(&g_any)) return;
    guard all;
    for (lock** at = &list_of(h); *at;) {
        lock* const l = *at;
        if (l->h != h) { at = &l->next; continue; }
        *at = l->next;
        system_give(h, l->from, l->to);
        kal_free(l, sizeof(lock), alignof(lock));
    }
}

bool available(void* directory) {
    const long r = system_take(directory, 0, 1, true, false);
    if (okw::ok(r)) system_give(directory, 0, 1);
    return r != okw::status_not_implemented;
}

}  // namespace okw::locks
