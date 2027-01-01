// A function in another context (openkal 0.27.12): what the suite does not see, of this implementation. Many senders at once, more of them
// than there is room for what they send, and contexts that end before they take what was for them. A Windows without the operation says so.
#include <atomic>
#include <chrono>
#include <stdexcept>
#include <thread>
#include <vector>
#include <openkal/task.h>
#include <openkal/types.h>
#include <openkal/version.h>
import mcpplibs.mtest;

using namespace mcpplibs::mtest;
using namespace std::chrono_literals;

#if !defined(KAL_TASK_PROP_INTERRUPT)    // what a build holds may be of before 0.27.12
#define KAL_TASK_PROP_INTERRUPT ((kal_uintptr)1u << 5)
extern "C" int kal_task_interrupt(kal_uintptr task, void (*fn)(void*), void* arg);
#endif

namespace {

std::atomic<kal_uintptr> g_it{0};
std::atomic<bool>        g_enough{false};

// One that computes until it has had enough.
struct Computes {
    kal_task task{};
    explicit Computes(void (*entry)(void*) = [](void*) { g_it = kal_task_current(); while (!g_enough) { } }) {
        g_it = 0; g_enough = false;
        if (kal_task_start(entry, nullptr, &task) != kal_ok) throw std::runtime_error("no context");
        while (g_it == 0) kal_task_yield();
    }
    ~Computes() { g_enough = true; kal_task_join(task); }
};

int sent(kal_uintptr to, void (*fn)(void*), void* arg) {
    for (;;) if (const int r = kal_task_interrupt(to, fn, arg); r != kal_err_again) return r; else kal_task_yield();
}

// Skips the case where this Windows has no such call, and sees that it is refused there.
void only_where_it_is() {
    if ((kal_props(KAL_IFACE_TASK) & KAL_TASK_PROP_INTERRUPT) != 0) return;
    expect(eq(kal_task_interrupt(kal_task_current(), [](void*) { }, nullptr), static_cast<int>(kal_err_not_supported)));
    skip("this Windows makes no call in a thread that computes");
}

UTest Interrupted__NoneIsLostWhereManyAskAtOnce{"Interrupted.NoneIsLostWhereManyAskAtOnce", [] {
    only_where_it_is();
    static std::atomic<int> ran; ran = 0;
    Computes it;
    std::vector<std::jthread> askers;
    std::atomic<int> refused{0};
    for (int i = 0; i != 8; ++i)
        askers.emplace_back([&] { for (int n = 0; n != 2000; ++n) if (sent(g_it, [](void*) { ++ran; }, nullptr) != kal_ok) ++refused; });
    askers.clear();
    for (int i = 0; i != 5000 && ran != 16000; ++i) std::this_thread::sleep_for(1ms);
    expect(eq(ran.load(), 16000) && eq(refused.load(), 0));
}};

UTest Interrupted__WhatWasForOneThatEndedIsNoRoomLost{"Interrupted.WhatWasForOneThatEndedIsNoRoomLost", [] {
    only_where_it_is();
    // Each ends with something on its way to it, many more of them than there are places.
    for (int i = 0; i != 300; ++i) {
        Computes it{[](void*) { g_it = kal_task_current(); while (!g_enough) { } }};
        g_enough = true;
        for (int n = 0; n != 3; ++n) static_cast<void>(kal_task_interrupt(g_it, [](void*) { }, nullptr));
    }
    static std::atomic<int> ran; ran = 0;
    Computes it;
    for (int n = 0; n != 200; ++n) expect(eq(sent(g_it, [](void*) { ++ran; }, nullptr), kal_ok));
    for (int i = 0; i != 5000 && ran != 200; ++i) std::this_thread::sleep_for(1ms);
    expect(eq(ran.load(), 200));
    expect(eq(kal_task_interrupt(0x7ffffffe, [](void*) { }, nullptr), kal_err_invalid)) << "no such context";
}};

}  // namespace
