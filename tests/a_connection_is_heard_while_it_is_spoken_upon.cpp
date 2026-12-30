// A connection is received from in one queue while another context sends upon it, from the moment it was accepted in another
// queue (0.24.13): the receive is submitted, and what the peer sent arrives. The accept left the connection with its own
// queue's port, and the system changes no port while a transfer is outstanding: about one receive in some hundred was
// refused as `kal_err_again', which says that another receive is outstanding.
#include <atomic>
#include <cstring>
#include <thread>
#include <openkal/conn.h>
#include <openkal/event.h>
#include <openkal/fs.h>
#include <openkal/types.h>
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

namespace {
void close(kal_uintptr kind, kal_uintptr h) { kal_close(kal_handle{ kind, h }); }
}  // namespace

UTest a_connection_is_heard_while_it_is_spoken_upon{"a_connection_is_heard_while_it_is_spoken_upon", [] {
    constexpr kal_uintptr shape = KAL_CONN_MESSAGE | KAL_CONN_HANDLES;
    kal_dir here{};
    kal_uintptr named = 0;
    if (kal_fs_preopen(0, &here, nullptr, 0, &named) != kal_ok) { fail("a directory to listen in"); return; }
    kal_place place{};
    place.size = sizeof place, place.dir = here, place.name = "heard-and-spoken-upon", place.len = 21;
    kal_fs_remove(here, place.name, place.len);
    kal_listener listener{};
    kal_event accepts{};
    if (kal_conn_listen(shape, &place, &listener) != kal_ok || kal_event_open(&accepts) != kal_ok) { fail("a listener and a queue"); return; }
    int refused = 0, unheard = 0, last = kal_ok;
    for (int n = 0; n < 2000 && unheard == 0; ++n) {
        kal_conn theirs{};
        kal_completion done{};
        done.size = sizeof done;
        if (kal_event_accept(accepts, listener, 1) != kal_ok || kal_conn_open(shape, &place, &theirs) != kal_ok
            || kal_event_wait(accepts, &done, 1, 10'000'000'000ull) != 1 || done.result != 0) { fail("a connection is accepted"); return; }
        const kal_conn ours{ done.word };
        std::atomic<bool> begun{ false };
        std::thread speaks([&] {
            char word[] = "welcome";
            const kal_message m{ sizeof(kal_message), word, sizeof word, nullptr, 0 };
            begun = true;
            for (int i = 0; i < 20; ++i) { kal_uintptr sent = 0; kal_conn_send(ours, &m, &sent); }
        });
        while (!begun) { }
        char hello[] = "hello", room[64];
        const kal_message greeting{ sizeof(kal_message), hello, sizeof hello, nullptr, 0 };
        kal_uintptr sent = 0;
        kal_conn_send(theirs, &greeting, &sent);
        kal_event hears{};
        kal_event_open(&hears);
        kal_message into{ sizeof(kal_message), room, sizeof room, nullptr, 0 };
        if (const int e = kal_event_recv(hears, ours, &into, 2); e != kal_ok) ++refused, last = e;
        else {
            kal_completion heard{};
            heard.size = sizeof heard;
            unheard += kal_event_wait(hears, &heard, 1, 10'000'000'000ull) != 1 || heard.result != static_cast<kal_intptr>(sizeof hello);
        }
        speaks.join();
        close(KAL_KIND_CONN, ours.h);
        close(KAL_KIND_EVENT, hears.h);
        close(KAL_KIND_CONN, theirs.h);
    }
    close(KAL_KIND_EVENT, accepts.h);
    close(KAL_KIND_LISTENER, listener.h);
    kal_fs_remove(here, place.name, place.len);
    expect(eq(refused, 0)) << "receives of 2000 that were refused, the last with " << last;
    expect(eq(unheard, 0)) << "what the peer sent did not arrive";
}};
