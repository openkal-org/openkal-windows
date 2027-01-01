// Several contexts that wait for one thing (openkal 0.27.9, clause 6.6).
//
// The suite reads one pipe. Here are bounded writes that nothing reads, the other resources a context waits for
// (src/without_waiting.h), and the queue, which performs what was submitted within a wait that has a bound of its own.
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <string>
#include <thread>
#include <vector>
#include <openkal/conn.h>
#include <openkal/datagram.h>
#include <openkal/event.h>
#include <openkal/process.h>
#include <openkal/stream.h>
#include <openkal/timeout.h>
#include <openkal/types.h>
import mcpplibs.mtest;

using namespace mcpplibs::mtest;
using namespace std::chrono_literals;

namespace {

constexpr kal_u64 ms = 1000000;
constexpr kal_u64 kBound = 300 * ms;

// Two streams, what is written to one is read from the other.
struct ends { kal_stream read{}, write{}; bool made = false; };

ends a_pipe() {
    ends e;
    e.made = kal_process_pipe(&e.read, &e.write) == kal_ok;
    return e;
}

struct a_socket {
    kal_conn a{}, b{};
    ends e;
    a_socket() {
        e.made = kal_conn_pair(0, &a, &b) == kal_ok;
        if (e.made) e.read = kal_stream_of(kal_handle{ KAL_KIND_CONN, a.h }), e.write = kal_stream_of(kal_handle{ KAL_KIND_CONN, b.h });
    }
};

bool done_within(std::atomic<int>& done, int of, std::chrono::milliseconds most) {
    const auto until = std::chrono::steady_clock::now() + most;
    while (done.load() < of) {
        if (std::chrono::steady_clock::now() >= until) return false;
        std::this_thread::sleep_for(1ms);
    }
    return true;
}

// Four contexts read one end within a bound, and one byte is written: one has it, three are told of their
// expiry, and all of them by their bound. What went otherwise; empty: nothing did.
std::string one_of_four_has_the_byte(const ends& e) {
    if (!e.made) return "no streams";
    std::atomic<int> done{ 0 };
    std::array<kal_intptr, 4> got{};
    std::vector<std::thread> readers;
    for (int i = 0; i < 4; ++i)
        readers.emplace_back([&, i] {
            char b = 0;
            got[i] = kal_timeout_read(e.read, &b, 1, kBound);
            ++done;
        });
    std::this_thread::sleep_for(60ms);
    const bool wrote = kal_stream_write(e.write, "x", 1) == 1;
    const bool bounded = done_within(done, 4, 3000ms);
    while (done.load() < 4) { kal_stream_write(e.write, "zzzz", 4); std::this_thread::sleep_for(10ms); }
    for (auto& r : readers) r.join();
    int had = 0, expired = 0;
    for (const auto n : got) had += n == 1, expired += n == -kal_err_again;
    if (!wrote) return "nothing was written";
    if (!bounded) return "a reader was asleep long after its bound";
    if (had != 1 || expired != 3) {
        std::string each;
        for (const auto n : got) each += " " + std::to_string(n);
        return std::to_string(had) + " had the byte, " + std::to_string(expired) + " expired:" + each;
    }
    return {};
}

// Two contexts write more than there is room for, and nothing is read: both return by their bound.
std::string writers_return(const ends& e) {
    if (!e.made) return "no streams";
    static const std::vector<char> much(16 << 20, 'w');
    std::atomic<int> done{ 0 };
    std::array<kal_intptr, 2> got{};
    std::vector<std::thread> writers;
    for (int i = 0; i < 2; ++i)
        writers.emplace_back([&, i] {
            got[i] = kal_timeout_write(e.write, much.data(), much.size(), kBound);
            ++done;
        });
    if (!done_within(done, 2, 3000ms)) {
        for (auto& w : writers) w.detach();
        return "a writer was asleep long after its bound";
    }
    for (auto& w : writers) w.join();
    for (const auto n : got)
        if (n != -kal_err_again && (n <= 0 || n >= static_cast<kal_intptr>(much.size())))
            return "a writer answered " + std::to_string(n);
    if (got[0] <= 0 && got[1] <= 0) return "nothing was written though there was room";
    return {};
}

// What is written arrives whole and in order, though the writer waits for the reader time and again.
std::string everything_arrives(const ends& e) {
    std::vector<char> sent(1 << 20);
    for (std::size_t i = 0; i < sent.size(); ++i) sent[i] = static_cast<char>(i * 31 + i / 251);
    std::vector<char> had;
    std::thread reader{ [&] {
        char b[3000];
        while (had.size() < sent.size()) {
            const kal_intptr n = kal_timeout_read(e.read, b, sizeof b, 2000 * ms);
            if (n <= 0) break;
            had.insert(had.end(), b, b + n);
        }
    } };
    const kal_intptr n = kal_timeout_write(e.write, sent.data(), sent.size(), 20000 * ms);
    reader.join();
    if (n != static_cast<kal_intptr>(sent.size())) return "the writer answered " + std::to_string(n);
    if (had != sent) return "what arrived is not what was sent: " + std::to_string(had.size()) + " bytes";
    return {};
}

}  // namespace

UTest of_several_that_read_one_pipe_one_has_the_byte{"of_several_that_read_one_pipe_one_has_the_byte", [] {
    expect(eq(one_of_four_has_the_byte(a_pipe()), std::string{}));
    expect(eq(writers_return(a_pipe()), std::string{}));
    expect(eq(everything_arrives(a_pipe()), std::string{}));
}};

UTest so_it_is_of_a_connection{"so_it_is_of_a_connection", [] {
    const a_socket reading, writing, whole;
    expect(eq(one_of_four_has_the_byte(reading.e), std::string{}));
    expect(eq(writers_return(writing.e), std::string{}));
    expect(eq(everything_arrives(whole.e), std::string{}));
}};

// This system ends every read of a stream socket when one of them is cancelled, as an expired bound or a queue's
// cancel does (0.24.15): those that nobody asked to end wait on, and have what comes.
UTest an_expiry_ends_no_others_wait{"an_expiry_ends_no_others_wait", [] {
    const a_socket s;
    expect(fatal(s.e.made));
    kal_event queue{};
    expect(fatal(eq(kal_event_open(&queue), kal_ok)));
    for (int round = 0; round < 20; ++round) {
        std::atomic<int> done{ 0 };
        kal_intptr blocking = -1, longer = -1;
        char had[4]{};
        kal_completion of_queue{};
        of_queue.size = sizeof of_queue;
        std::thread waits{ [&] { blocking = kal_stream_read(s.e.read, &had[0], 1); ++done; } };
        std::thread bounded{ [&] { longer = kal_timeout_read(s.e.read, &had[1], 1, 5000 * ms); ++done; } };
        const bool queued = kal_event_read(queue, s.e.read, &had[2], 1, 9) == kal_ok;
        std::this_thread::sleep_for(10ms);
        char b = 0;
        const kal_intptr expired = kal_timeout_read(s.e.read, &b, 1, 20 * ms);
        std::this_thread::sleep_for(20ms);
        const int early = done.load();
        const kal_intptr of_the_queue_early = kal_event_wait(queue, &of_queue, 1, 0);
        // A byte for each of the three.
        const bool wrote = kal_stream_write(s.e.write, "abc", 3) == 3;
        const bool all = done_within(done, 2, 3000ms);
        const kal_intptr completed = queued && of_the_queue_early == 0 ? kal_event_wait(queue, &of_queue, 1, 3000 * ms) : 0;
        while (done.load() < 2) { kal_stream_write(s.e.write, "zzz", 3); std::this_thread::sleep_for(10ms); }
        waits.join();
        bounded.join();
        const bool as_it_is = queued && expired == -kal_err_again && early == 0 && of_the_queue_early == 0 && wrote && all
                           && blocking == 1 && longer == 1 && completed == 1 && of_queue.result == 1;
        expect(fatal(as_it_is)) << "round " << round << ": queued " << queued << ", the short one " << expired
            << ", ended with it " << early << " and of the queue " << of_the_queue_early << ", then the blocking read "
            << blocking << ", the bounded " << longer << ", the queue " << completed << " (" << of_queue.result << ")";
    }
    kal_close(kal_handle{ KAL_KIND_EVENT, queue.h });
}};

UTest of_several_that_accept_one_has_the_connection{"of_several_that_accept_one_has_the_connection", [] {
    kal_endpoint any{};
    any.addr[0] = 127, any.addr[3] = 1, any.addr_len = 4;
    const kal_place at{ .size = sizeof(kal_place), .endpoint = &any };
    kal_listener l{};
    expect(fatal(eq(kal_conn_listen(0, &at, &l), kal_ok)));
    kal_endpoint bound{};
    expect(eq(kal_conn_endpoint(kal_handle{ KAL_KIND_LISTENER, l.h }, KAL_CONN_LOCAL, &bound), kal_ok));
    const kal_place there{ .size = sizeof(kal_place), .endpoint = &bound };
    bool bounded = true, once = true;
    for (int round = 0; round < 100 && bounded && once; ++round) {
        std::atomic<int> done{ 0 };
        std::array<int, 4> got{};
        std::array<kal_conn, 4> conns{};
        std::vector<std::thread> acceptors;
        for (int i = 0; i < 4; ++i)
            acceptors.emplace_back([&, i] { got[i] = kal_timeout_accept(l, 30 * ms, &conns[i]); ++done; });
        std::this_thread::sleep_for(1ms);
        kal_conn mine{};
        expect(eq(kal_conn_open(0, &there, &mine), kal_ok));
        bounded = done_within(done, 4, 2000ms);
        std::vector<kal_conn> more(4);
        for (int i = 0; !bounded && done.load() < 4 && i < 4; ++i) { kal_conn_open(0, &there, &more[i]); std::this_thread::sleep_for(20ms); }
        for (auto& a : acceptors) a.join();
        int had = 0, expired = 0;
        for (int i = 0; i < 4; ++i) {
            had += got[i] == kal_ok, expired += got[i] == kal_err_again;
            if (got[i] == kal_ok) kal_close(kal_handle{ KAL_KIND_CONN, conns[i].h });
        }
        // The bound may be over before the connection was made, on a busy machine: it is then had by nobody, and waits.
        if (had == 0 && expired == 4) {
            kal_conn late{};
            once = kal_timeout_accept(l, 1000 * ms, &late) == kal_ok;
            if (once) kal_close(kal_handle{ KAL_KIND_CONN, late.h });
        } else {
            once = had == 1 && expired == 3;
        }
        kal_close(kal_handle{ KAL_KIND_CONN, mine.h });
    }
    expect(bounded) << "an acceptor was asleep long after its bound";
    expect(once) << "one connection was not had once";
    // Without a bound it waits, and what it accepts waits as a connection does.
    kal_conn second{}, other{};
    std::thread waits{ [&] { expect(eq(kal_conn_accept(l, &second), kal_ok)); } };
    std::this_thread::sleep_for(30ms);
    expect(eq(kal_conn_open(0, &there, &other), kal_ok));
    waits.join();
    std::thread writes{ [&] { std::this_thread::sleep_for(50ms); kal_stream_write(kal_stream_of(kal_handle{ KAL_KIND_CONN, other.h }), "y", 1); } };
    char b = 0;
    expect(eq(kal_stream_read(kal_stream_of(kal_handle{ KAL_KIND_CONN, second.h }), &b, 1), kal_intptr{ 1 }));
    writes.join();
}};

UTest of_several_that_receive_a_datagram_one_has_it{"of_several_that_receive_a_datagram_one_has_it", [] {
    kal_endpoint any{};
    any.addr[0] = 127, any.addr[3] = 1, any.addr_len = 4;
    kal_datagram d{}, sender{};
    expect(fatal(eq(kal_datagram_open(&any, &d), kal_ok)));
    expect(eq(kal_datagram_open(nullptr, &sender), kal_ok));
    kal_endpoint bound{};
    expect(eq(kal_datagram_local(d, &bound), kal_ok));
    std::atomic<int> done{ 0 };
    std::array<kal_intptr, 4> got{};
    std::vector<std::thread> receivers;
    for (int i = 0; i < 4; ++i)
        receivers.emplace_back([&, i] {
            char b[8];
            got[i] = kal_timeout_recv_from(d, b, sizeof b, nullptr, kBound);
            ++done;
        });
    std::this_thread::sleep_for(60ms);
    expect(eq(kal_datagram_send_to(sender, "x", 1, &bound), kal_intptr{ 1 }));
    const bool bounded = done_within(done, 4, 3000ms);
    expect(bounded) << "a receiver was asleep long after its bound";
    while (done.load() < 4) { kal_datagram_send_to(sender, "z", 1, &bound); std::this_thread::sleep_for(10ms); }
    for (auto& r : receivers) r.join();
    int had = 0, expired = 0;
    for (const auto n : got) had += n == 1, expired += n == -kal_err_again;
    expect(eq(had, 1) && eq(expired, 3));
}};

// A queue and contexts of their own receive messages of one connection: each is had whole, once, and the queue's wait
// keeps its bound though another had what was reported.
UTest a_queue_and_others_receive_messages_of_one_connection{"a_queue_and_others_receive_messages_of_one_connection", [] {
    kal_conn a{}, b{};
    expect(fatal(eq(kal_conn_pair(KAL_CONN_MESSAGE, &a, &b), kal_ok)));
    std::atomic<int> had{ 0 }, wrong{ 0 };
    std::atomic<bool> over{ false };
    constexpr int kMessages = 3000;
    const auto size_of = [](unsigned char which) -> std::size_t { return which % 8 == 0 ? 60000u : 1u + which; };
    const auto look = [&](const std::vector<unsigned char>& room, std::size_t len) {
        if (len != size_of(room[0]) || room[len - 1] != room[0]) ++wrong;
        ++had;
    };
    std::thread queued{ [&] {
        kal_event q{};
        if (kal_event_open(&q) != kal_ok) return;
        std::vector<unsigned char> room(65536);
        kal_message m{};
        bool submitted = false;
        while (!over) {
            if (!submitted) {
                m = kal_message{ .size = sizeof m, .bytes = room.data(), .len = room.size() };
                if (kal_event_recv(q, b, &m, 1) != kal_ok) break;
                submitted = true;
            }
            kal_completion c{};
            c.size = sizeof c;
            const auto begun = std::chrono::steady_clock::now();
            const kal_intptr n = kal_event_wait(q, &c, 1, 5 * ms);
            if (std::chrono::steady_clock::now() - begun > 1000ms) ++wrong;
            if (n != 1) continue;
            submitted = false;
            if (c.result == -kal_err_closed) break;
            if (c.result < 0) { ++wrong; break; }
            look(room, static_cast<std::size_t>(c.result));
        }
        kal_close(kal_handle{ KAL_KIND_EVENT, q.h });
    } };
    std::array<std::thread, 2> others;
    for (auto& other : others)
        other = std::thread{ [&] {
            std::vector<unsigned char> room(65536);
            for (;;) {
                kal_message m{ .size = sizeof m, .bytes = room.data(), .len = room.size() };
                const int e = kal_conn_recv(b, &m);
                if (e != kal_ok) { if (e != kal_err_closed) ++wrong; return; }
                look(room, m.len);
            }
        } };
    std::vector<unsigned char> bytes(65536);
    for (int i = 0; i < kMessages; ++i) {
        const auto which = static_cast<unsigned char>((i * 37) % 251);
        const std::size_t len = size_of(which);
        std::memset(bytes.data(), which, len);
        kal_message m{ .size = sizeof m, .bytes = bytes.data(), .len = len };
        kal_uintptr sent = 0;
        if (kal_conn_send(a, &m, &sent) != kal_ok) break;
    }
    const auto until = std::chrono::steady_clock::now() + 5000ms;
    while (had.load() < kMessages && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(1ms);
    kal_close(kal_handle{ KAL_KIND_CONN, a.h });
    for (auto& other : others) other.join();
    over = true;
    queued.join();
    expect(eq(wrong.load(), 0));
    expect(eq(had.load(), kMessages));
    kal_close(kal_handle{ KAL_KIND_CONN, b.h });
}};
