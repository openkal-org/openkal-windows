#include "without_waiting.h"
#include "handle.h"
#include <openkal/time.h>

namespace {

constexpr int kFileModeInformation = 16;
constexpr unsigned long kSynchronous = 0x10 | 0x20;   // FILE_SYNCHRONOUS_IO_ALERT | _NONALERT

volatile long g_claimed[2][okw::kSlots];
volatile long g_inside[2][okw::kSlots];

// A handle whose value is beyond the table has no place in it: it is not spoken for.
bool placed(HANDLE h) { return okw::within_bound(h); }
volatile long* claimed(HANDLE h, okw::way w) { return &g_claimed[static_cast<unsigned>(w)][okw::slot_of(h)]; }
volatile long* inside(HANDLE h, okw::way w) { return &g_inside[static_cast<unsigned>(w)][okw::slot_of(h)]; }

}  // namespace

namespace okw {

kal_u64 deadline(kal_u64 ns) {
    if (ns == 0) return 0;
    const kal_u64 now = kal_time_monotonic();
    return now + ns < now ? ~kal_u64{0} : now + ns;
}

bool over(kal_u64 until) { return until != 0 && kal_time_monotonic() >= until; }

DWORD milliseconds_left(kal_u64 until) {
    if (until == 0) return INFINITE;
    const kal_u64 now = kal_time_monotonic();
    const kal_u64 left = now < until ? until - now : 0;
    const kal_u64 ms = left / 1000000u + (left % 1000000u != 0);
    return ms >= 0xfffffffeull ? 0xfffffffeu : static_cast<DWORD>(ms);
}

bool settle(HANDLE h, OVERLAPPED* ov, HANDLE event, kal_u64 until, DWORD* moved, DWORD* err, bool* expired) {
    bool cancelled = false;
    // A wait may be answered a tick of the system's timer early, so the clock decides.
    while (WaitForSingleObject(event, milliseconds_left(until)) == WAIT_TIMEOUT_) {
        if (!over(until)) continue;
        CancelIoEx(h, ov);
        cancelled = true;
        break;
    }
    // Waited for whatever came of it: the system writes into `ov' and the buffer until it is done.
    if (GetOverlappedResult(h, ov, moved, TRUE)) return true;
    *err = GetLastError();
    if (cancelled && *err == ERROR_OPERATION_ABORTED) {
        *expired = true;
        if (*moved != 0) return true;
    }
    return false;
}

bool asynchronous(HANDLE h) {
    io_status_block io{};
    unsigned long mode = 0;
    if (NtQueryInformationFile(h, &io, &mode, sizeof mode, kFileModeInformation) < 0) return false;
    return (mode & kSynchronous) == 0;
}

// EACH SAYS ITS PART BEFORE IT READS THE OTHER'S, in one order for all contexts, so that of a call
// that waits and a look that begins at one moment at least one sees the other.
waiting_inside::waiting_inside(HANDLE h, way w, bool pipe) : h_(h), way_(w) {
    if (!pipe || !placed(h) || asynchronous(h)) return;
    said_ = true;
    __atomic_add_fetch(inside(h_, way_), 1, __ATOMIC_SEQ_CST);
    // The turn is held over calls that do not wait.
    for (unsigned n = 0; n < 1000 && __atomic_load_n(claimed(h_, way_), __ATOMIC_SEQ_CST) != 0; ++n) Sleep(n < 100 ? 0 : 1);
}
waiting_inside::~waiting_inside() {
    if (said_) __atomic_sub_fetch(inside(h_, way_), 1, __ATOMIC_SEQ_CST);
}

bool claim_alone(HANDLE h, way w) { return !placed(h) || __atomic_exchange_n(claimed(h, w), 1, __ATOMIC_SEQ_CST) == 0; }
void unclaim(HANDLE h, way w) {
    if (placed(h)) __atomic_store_n(claimed(h, w), 0, __ATOMIC_SEQ_CST);
}
bool claim(HANDLE h, way w) {
    if (!placed(h)) return true;
    if (!claim_alone(h, w)) return false;
    if (__atomic_load_n(inside(h, w), __ATOMIC_SEQ_CST) == 0) return true;
    unclaim(h, w);
    return false;
}

}  // namespace okw
