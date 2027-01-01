// Several contexts accept at one message listener, by the call and through a queue (0.24.15). Every listen upon the
// instance that waits is completed by one connector, and each context that had listened was then given a connection:
// the same one, or the next instance, which nobody had connected to. Here each connector is had by one of them, the
// others wait for theirs, and every connection is another and carries its own connector's words.
#include <array>
#include <atomic>
#include <chrono>
#include <string>
#include <thread>
#include <openkal/conn.h>
#include <openkal/event.h>
#include <openkal/fs.h>
#include <openkal/types.h>
import mcpplibs.mtest;

using namespace mcpplibs::mtest;
using namespace std::chrono_literals;

namespace {

constexpr kal_uintptr shape = KAL_CONN_MESSAGE | KAL_CONN_HANDLES;
constexpr int kBy = 4;          // contexts that accept by the call
constexpr int kRounds = 100;
constexpr kal_u64 ms = 1000000;

void close(kal_uintptr kind, kal_uintptr h) { kal_close(kal_handle{ kind, h }); }

struct name {
    kal_place place{};
    explicit name(const char* n, kal_uintptr len) {
        kal_uintptr named = 0;
        place.size = sizeof place, place.name = n, place.len = len;
        kal_fs_preopen(0, &place.dir, nullptr, 0, &named);
        kal_fs_remove(place.dir, n, len);
    }
    ~name() { kal_fs_remove(place.dir, place.name, place.len); }
};

bool reaches(int count, const std::atomic<int>& done, std::chrono::milliseconds most) {
    const auto until = std::chrono::steady_clock::now() + most;
    while (done.load() < count) {
        if (std::chrono::steady_clock::now() >= until) return false;
        std::this_thread::sleep_for(1ms);
    }
    return true;
}

bool says(kal_conn c, char word) {
    const kal_message m{ sizeof(kal_message), &word, 1, nullptr, 0 };
    kal_uintptr sent = 0;
    return kal_conn_send(c, &m, &sent) == kal_ok;
}
int heard(kal_conn c) {
    char word = 0;
    kal_message m{ sizeof(kal_message), &word, 1, nullptr, 0 };
    return kal_conn_recv(c, &m) == kal_ok && m.len == 1 ? word : -1;
}

// `n' accepted ends, each to be another and to hear one of the `n' connectors. Empty: it was so.
std::string each_its_own(const kal_conn* ours, const kal_conn* theirs, int n) {
    for (int i = 0; i < n; ++i)
        for (int k = 0; k < i; ++k)
            if (ours[i].h == ours[k].h) return "two contexts were given one connection";
    for (int i = 0; i < n; ++i)
        if (!says(theirs[i], static_cast<char>('a' + i))) return "a connector could not send";
    unsigned seen = 0;
    for (int i = 0; i < n; ++i) {
        const int word = heard(ours[i]);
        if (word < 'a' || word >= 'a' + n) return "an accepted end heard nothing: nobody is at its other end";
        seen |= 1u << (word - 'a');
    }
    return seen == (1u << n) - 1 ? std::string{} : "two accepted ends heard one connector";
}

}  // namespace

UTest of_several_that_accept_by_the_call{"of_several_that_accept_by_the_call_each_has_its_own", [] {
    const name at("accepted-by-several", 19);
    kal_listener listener{};
    expect(fatal(eq(kal_conn_listen(shape, &at.place, &listener), kal_ok)));
    std::string wrong;
    for (int round = 0; round < kRounds && wrong.empty(); ++round) {
        std::atomic<int> done{ 0 };
        std::array<int, kBy> got{};
        std::array<kal_conn, kBy> ours{}, theirs{};
        std::array<std::thread, kBy> acceptors;
        for (int i = 0; i < kBy; ++i)
            acceptors[i] = std::thread([&, i] { got[i] = kal_conn_accept(listener, &ours[i]); ++done; });
        std::this_thread::sleep_for(3ms);   // they wait
        if (kal_conn_open(shape, &at.place, &theirs[0]) != kal_ok) wrong = "no connection";
        reaches(1, done, 5000ms);
        std::this_thread::sleep_for(2ms);
        if (done.load() != 1 && wrong.empty()) wrong = std::to_string(done.load()) + " contexts returned for one connector";
        for (int i = 1; i < kBy; ++i)
            if (kal_conn_open(shape, &at.place, &theirs[i]) != kal_ok) wrong = "no further connection";
        // More connectors for whoever would be left waiting, so that a failure ends.
        std::array<kal_conn, kBy> more{};
        for (int i = 0; !reaches(kBy, done, 5000ms) && i < kBy; ++i) {
            wrong = "a context was not given its connector";
            kal_conn_open(shape, &at.place, &more[i]);
        }
        for (auto& a : acceptors) a.join();
        for (int i = 0; i < kBy; ++i)
            if (got[i] != kal_ok && wrong.empty()) wrong = "an accept answered " + std::to_string(got[i]);
        if (wrong.empty()) wrong = each_its_own(ours.data(), theirs.data(), kBy);
        for (int i = 0; i < kBy; ++i) {
            if (theirs[i].h) close(KAL_KIND_CONN, theirs[i].h);
            if (more[i].h) close(KAL_KIND_CONN, more[i].h);
            if (got[i] == kal_ok && (i == 0 || ours[i].h != ours[i - 1].h)) close(KAL_KIND_CONN, ours[i].h);
        }
        if (!wrong.empty()) wrong += " (round " + std::to_string(round) + ")";
    }
    close(KAL_KIND_LISTENER, listener.h);
    expect(eq(wrong, std::string{}));
}};

UTest of_the_call_and_a_queue{"of_the_call_and_a_queue_each_has_its_own", [] {
    const name at("accepted-by-both", 16);
    kal_listener listener{};
    kal_event queue{};
    expect(fatal(eq(kal_conn_listen(shape, &at.place, &listener), kal_ok)));
    expect(fatal(eq(kal_event_open(&queue), kal_ok)));
    std::string wrong;
    for (int round = 0; round < kRounds && wrong.empty(); ++round) {
        std::atomic<int> done{ 0 };
        int got = -1;
        std::array<kal_conn, 2> ours{}, theirs{};
        kal_completion of_queue{};
        of_queue.size = sizeof of_queue;
        // Either is the first to wait.
        if (round % 2 == 0 && kal_event_accept(queue, listener, 7) != kal_ok) { wrong = "no queued accept"; break; }
        std::thread acceptor([&] { got = kal_conn_accept(listener, &ours[0]); ++done; });
        std::this_thread::sleep_for(3ms);
        if (round % 2 != 0 && kal_event_accept(queue, listener, 7) != kal_ok) wrong = "no queued accept after a waiting one";
        if (kal_conn_open(shape, &at.place, &theirs[0]) != kal_ok) wrong = "no connection";
        // Which of the two has it is the system's. The queue is looked at only after the call may have had it.
        std::this_thread::sleep_for(3ms);
        kal_intptr n = kal_event_wait(queue, &of_queue, 1, 50 * ms);
        const bool queue_first = n == 1;
        if (!queue_first) reaches(1, done, 5000ms);
        else std::this_thread::sleep_for(3ms);
        if (queue_first && done.load() != 0) wrong = "one connector, and both were given a connection";
        if (!queue_first && done.load() != 1) wrong = "one connector, and neither was given it";
        // The one that waits on is not disturbed by the release of what the other was given.
        if (!queue_first && done.load() == 1 && got == kal_ok && round % 4 < 2) {
            if (!says(theirs[0], 'z') || heard(ours[0]) != 'z') wrong = "the call's end heard nothing";
            close(KAL_KIND_CONN, ours[0].h);
            close(KAL_KIND_CONN, theirs[0].h);
            ours[0] = theirs[0] = kal_conn{};
            if (kal_event_wait(queue, &of_queue, 1, 20 * ms) != 0) wrong = "the queued accept completed when the call's connection was released";
        }
        if (kal_conn_open(shape, &at.place, &theirs[1]) != kal_ok) wrong = "no second connection";
        if (!queue_first) {
            n = kal_event_wait(queue, &of_queue, 1, 5000 * ms);
        }
        if (n != 1 || of_queue.tag != 7 || of_queue.result != 0) wrong = "the queued accept was not given its connector";
        else ours[1] = kal_conn{ of_queue.word };
        std::array<kal_conn, 2> more{};
        for (int i = 0; !reaches(1, done, 5000ms) && i < 2; ++i) {
            wrong = "the call was not given its connector";
            kal_conn_open(shape, &at.place, &more[i]);
        }
        acceptor.join();
        if (got != kal_ok && wrong.empty()) wrong = "the accept answered " + std::to_string(got);
        if (wrong.empty()) {
            if (ours[0].h == 0) {   // the first pair was looked at and released
                if (!says(theirs[1], 'y') || heard(ours[1]) != 'y') wrong = "the queue's end heard nothing";
            } else
                wrong = each_its_own(ours.data(), theirs.data(), 2);
        }
        for (int i = 0; i < 2; ++i) {
            if (theirs[i].h) close(KAL_KIND_CONN, theirs[i].h);
            if (more[i].h) close(KAL_KIND_CONN, more[i].h);
        }
        if (ours[0].h) close(KAL_KIND_CONN, ours[0].h);
        if (ours[1].h && ours[1].h != ours[0].h) close(KAL_KIND_CONN, ours[1].h);
        if (!wrong.empty()) wrong += " (round " + std::to_string(round) + ")";
    }
    // A queued accept ends with its listener, also after the instance it first listened upon was another's.
    if (wrong.empty()) {
        kal_conn mine{}, theirs{};
        kal_completion last{};
        last.size = sizeof last;
        expect(eq(kal_event_accept(queue, listener, 8), kal_ok));
        std::thread acceptor([&] { expect(eq(kal_conn_accept(listener, &mine), kal_ok)); });
        std::this_thread::sleep_for(3ms);
        expect(eq(kal_conn_open(shape, &at.place, &theirs), kal_ok));
        const kal_intptr first = kal_event_wait(queue, &last, 1, 200 * ms);
        if (first == 1) {   // the queue had it: the call has the next
            kal_conn next{};
            expect(eq(kal_conn_open(shape, &at.place, &next), kal_ok));
            acceptor.join();
            close(KAL_KIND_CONN, next.h);
            close(KAL_KIND_CONN, last.word);
            expect(eq(kal_event_accept(queue, listener, 8), kal_ok));
        } else
            acceptor.join();
        close(KAL_KIND_LISTENER, listener.h);
        expect(eq(kal_event_wait(queue, &last, 1, 5000 * ms), kal_intptr{ 1 }));
        expect(eq(last.result, static_cast<kal_intptr>(-kal_err_closed)));
        close(KAL_KIND_CONN, mine.h);
        close(KAL_KIND_CONN, theirs.h);
    } else
        close(KAL_KIND_LISTENER, listener.h);
    close(KAL_KIND_EVENT, queue.h);
    expect(eq(wrong, std::string{}));
}};
