// What a file holds locked is a set of bytes (openkal 0.27.5, SPEC.md entry 10), which this system's
// locks are not (src/locks.h), and a holder reads and writes at an offset within its own lock: such a
// transfer is made through a second handle, which this system takes for another holder.
#include <openkal/conn.h>
#include <openkal/fs.h>
#include <openkal/types.h>
import std;
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

namespace {
constexpr std::string_view kName = "okw-locked.tmp";
constexpr kal_uintptr S = KAL_LOCK_SHARED, X = KAL_LOCK_EXCLUSIVE, A = KAL_LOCK_ASK, W = KAL_LOCK_WAIT;
struct pair {
    kal_dir here{};
    kal_file a{}, b{};
    pair() {
        char n[512];
        kal_uintptr l = 0;
        expect(fatal(kal_fs_preopen(0, &here, n, sizeof n, &l) == kal_ok));
        if (!(kal_fs_props(here) & KAL_FS_PROP_LOCKS)) skip("nothing beneath locks here");
        const kal_uintptr how = KAL_OPEN_READ | KAL_OPEN_WRITE | KAL_OPEN_CREATE;
        expect(fatal(kal_fs_open(here, kName.data(), kName.size(), how, &a) == kal_ok));
        expect(fatal(kal_fs_open(here, kName.data(), kName.size(), how, &b) == kal_ok));
    }
    ~pair() {
        kal_close(kal_handle{ KAL_KIND_FILE, a.h });
        kal_close(kal_handle{ KAL_KIND_FILE, b.h });
        kal_fs_remove(here, kName.data(), kName.size());
    }
};
}

UTest set{"the locks of one file are exchanged, cut and given back together", [] {
    const pair p;
    const auto a = p.a, b = p.b;
    // SQLite's way from reading to writing and back: shared, reserved, pending, exclusive.
    expect(kal_fs_lock(a, 2, 510, S) == kal_ok && kal_fs_lock(a, 1, 1, X) == kal_ok && kal_fs_lock(a, 0, 1, X) == kal_ok);
    expect(kal_fs_lock(b, 1, 1, X | A) == kal_err_again && kal_fs_lock(b, 2, 510, S) == kal_ok);
    expect(kal_fs_lock(a, 2, 510, X) == kal_err_again) << "another reads";
    expect(kal_fs_lock(b, 2, 510, X) == kal_err_again) << "and the refused one still does";
    expect(kal_fs_unlock(b, 0, 0) == kal_ok && kal_fs_lock(a, 2, 510, X) == kal_ok && kal_fs_lock(b, 2, 510, S) == kal_err_again);
    expect(kal_fs_lock(a, 2, 510, S) == kal_ok && kal_fs_unlock(a, 0, 2) == kal_ok && kal_fs_lock(b, 0, 2, X) == kal_ok);
    expect(kal_fs_unlock(a, 0, 0) == kal_ok && kal_fs_unlock(b, 0, 0) == kal_ok);
    // Across several locks, and out of the middle of one.
    expect(kal_fs_lock(a, 10, 10, S) == kal_ok && kal_fs_lock(a, 30, 10, X) == kal_ok && kal_fs_lock(a, 15, 20, X) == kal_ok);
    expect(kal_fs_lock(b, 10, 5, S) == kal_ok && kal_fs_lock(b, 15, 1, S) == kal_err_again && kal_fs_lock(b, 39, 1, S) == kal_err_again && kal_fs_lock(b, 40, 1, S) == kal_ok);
    expect(kal_fs_unlock(b, 0, 0) == kal_ok && kal_fs_unlock(a, 20, 5) == kal_ok && kal_fs_lock(b, 20, 5, X) == kal_ok);
    expect(kal_fs_lock(b, 19, 1, S | A) == kal_err_again && kal_fs_lock(b, 25, 1, S | A) == kal_err_again);
    expect(kal_fs_unlock(a, 0, 0) == kal_ok && kal_fs_unlock(b, 0, 0) == kal_ok && kal_fs_lock(b, 0, 0, X) == kal_ok && kal_fs_unlock(b, 0, 0) == kal_ok);
    expect(kal_fs_lock(a, 0, 1, S | X) == kal_err_invalid && kal_fs_lock(a, 0, 1, X | A | W) == kal_err_invalid);
}};

UTest waits{"a lock is waited for, held or not", [] {
    const pair p;
    const auto a = p.a, b = p.b;
    expect(kal_fs_lock(b, 0, 10, S) == kal_ok && kal_fs_lock(a, 0, 5, S) == kal_ok);
    std::atomic<int> had{ 0 };
    std::thread one([&] { if (kal_fs_lock(a, 0, 5, X | W) == kal_ok) had = 1; });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    expect(had == 0) << "another reads";
    expect(kal_fs_unlock(b, 0, 10) == kal_ok);
    one.join();
    expect(had == 1 && kal_fs_lock(b, 0, 1, S) == kal_err_again);
    std::thread two([&] { if (kal_fs_lock(b, 0, 5, S | W) == kal_ok) had = 2; });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    expect(had == 1 && kal_fs_unlock(a, 0, 0) == kal_ok);
    two.join();
    expect(had == 2);
}};

UTest own{"a holder reads and writes within its own lock, and its position stays", [] {
    const pair p;
    expect(kal_fs_write_at(p.a, "0123456789", 10, 0) == 10);
    kal_u64 at = 0;
    expect(kal_fs_seek(p.a, 7, KAL_SEEK_SET, &at) == kal_ok && at == 7);
    expect(kal_fs_lock(p.a, 0, 10, X) == kal_ok);
    char read[4] = {};
    expect(kal_fs_read_at(p.a, read, 3, 2) == 3 && std::string_view(read) == "234");
    expect(kal_fs_write_at(p.a, "xy", 2, 4) == 2);
    expect(kal_fs_seek(p.a, 0, KAL_SEEK_CURRENT, &at) == kal_ok && at == 7);
    expect(kal_fs_unlock(p.a, 0, 10) == kal_ok);
    expect(kal_fs_read_at(p.b, read, 3, 3) == 3 && std::string_view(read) == "3xy");
}};

UTest gone{"a lock goes with its file, although the program has the same open file a second time", [] {
    const pair p;
    kal_conn mine{}, theirs{};
    expect(fatal(kal_conn_pair(KAL_CONN_MESSAGE | KAL_CONN_HANDLES, &mine, &theirs) == kal_ok));
    char byte = 1;
    const auto comes = [&](kal_file f) {
        kal_handle handle{ KAL_KIND_FILE, f.h }, come{};
        kal_message out{ sizeof(kal_message), &byte, 1, &handle, 1 }, in{ sizeof(kal_message), &byte, 1, &come, 1 };
        kal_uintptr sent = 0;
        expect(kal_conn_send(mine, &out, &sent) == kal_ok && kal_conn_recv(theirs, &in) == kal_ok && in.count == 1 && come.kind == KAL_KIND_FILE);
        return kal_file{ come.h };
    };
    const auto first = comes(p.a), second = comes(p.a);
    expect(kal_fs_lock(first, 0, 0, X) == kal_ok && kal_fs_lock(p.b, 0, 0, X) == kal_err_again);
    kal_close(kal_handle{ KAL_KIND_FILE, first.h });
    expect(kal_fs_lock(p.b, 0, 0, X) == kal_ok) << "nobody holds it any more";
    expect(kal_fs_unlock(p.b, 0, 0) == kal_ok && kal_fs_lock(second, 0, 0, X) == kal_ok);
    for (const auto h : { kal_handle{ KAL_KIND_FILE, second.h }, kal_handle{ KAL_KIND_CONN, mine.h }, kal_handle{ KAL_KIND_CONN, theirs.h } }) kal_close(h);
}};
