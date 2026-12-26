// What openkal-windows 0.24.12 does for openkal 0.27.6, as this system does it, beside programs that know nothing of
// openkal: the system's own calls stand for them.
//
// A NAME THAT LEADS NOWHERE (clause 7.16) while another thread puts a junction in its place again and again.
//
// A FILE ANOTHER PROGRAM HOLDS is told from one that may not be used.
//
// WHO MAY USE A FILE (KAL_RENAME_KEEP_ACCESS) is its owner and its access list, as the system writes both out.
//
// A DIRECTORY'S NAMES; a CONNECT WITHIN A BOUND at a pipe nobody accepts at; and whether names differ by case.
#include "../src/win32.h"
#include <openkal/conn.h>
#include <openkal/event.h>
#include <openkal/fs.h>
#include <openkal/process.h>
#include <openkal/stream.h>
#include <openkal/time.h>
#include <openkal/timeout.h>
#include <openkal/types.h>
#include <openkal/version.h>
import std;
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

namespace {

constexpr kal_u64 kMillisecond = 1000000, kBound = 200 * kMillisecond;

// The system's calls this test makes and the implementation does not: found where they are, so that no list of names has them.
template <class F> F call(const wchar_t* library, const char* name) { return reinterpret_cast<F>(GetProcAddress(LoadLibraryW(library), name)); }
bool emulated() { return GetProcAddress(LoadLibraryW(L"ntdll.dll"), "wine_get_version") != nullptr; }

struct system_calls {
    BOOL  (OKW_API* remove)(LPCWSTR)             = call<BOOL (OKW_API*)(LPCWSTR)>(L"kernel32.dll", "DeleteFileW");
    BOOL  (OKW_API* rename)(LPCWSTR, LPCWSTR, DWORD) = call<BOOL (OKW_API*)(LPCWSTR, LPCWSTR, DWORD)>(L"kernel32.dll", "MoveFileExW");
    BOOL  (OKW_API* mark)(LPCWSTR, DWORD)        = call<BOOL (OKW_API*)(LPCWSTR, DWORD)>(L"kernel32.dll", "SetFileAttributesW");
    BOOL  (OKW_API* copy)(LPCWSTR, LPCWSTR, BOOL) = call<BOOL (OKW_API*)(LPCWSTR, LPCWSTR, BOOL)>(L"kernel32.dll", "CopyFileW");
};

void close(kal_uintptr kind, kal_uintptr h) { if (h != 0) kal_close(kal_handle{ kind, h }); }

// A directory of this test's own beneath the one it works in, by a handle and by its whole name.
struct scratch {
    kal_dir here{}, d{};
    std::string name;
    std::wstring at;
    explicit scratch(const std::string& n) : name(n + "-" + std::to_string(kal_time_monotonic())) {
        char b[512]; kal_uintptr l = 0;
        expect(fatal(kal_fs_preopen(0, &here, b, sizeof b, &l) == kal_ok));
        expect(fatal(kal_fs_mkdir(here, name.data(), name.size()) == kal_ok && kal_fs_open_dir(here, name.data(), name.size(), &d) == kal_ok));
        at = std::filesystem::absolute(name).wstring() + L"\\";
    }
    ~scratch() { close(KAL_KIND_DIR, d.h); std::error_code e; std::filesystem::remove_all(name, e); }
};
kal_dir strict(kal_dir of) {
    kal_dir_rights r{};
    r.self_size = sizeof r;
    r.flags = KAL_DIR_NO_RESOLVE;
    kal_dir out{};
    return kal_fs_dir_attenuate(of, &r, &out) == kal_ok ? out : kal_dir{};
}

int opens(kal_dir d, std::string_view name, kal_uintptr how, std::string* text = nullptr) {
    kal_file f{};
    const int e = kal_fs_open(d, name.data(), name.size(), how, &f);
    if (e != kal_ok) return e;
    char b[64];
    const kal_intptr n = text ? kal_stream_read(kal_stream_of({ KAL_KIND_FILE, f.h }), b, sizeof b) : 0;
    if (text) *text = n < 0 ? "failed" : std::string(b, static_cast<std::size_t>(n));
    close(KAL_KIND_FILE, f.h);
    return kal_ok;
}
void put(kal_dir d, std::string_view name, std::string_view text) {
    kal_file f{};
    expect(fatal(kal_fs_open(d, name.data(), name.size(), KAL_OPEN_WRITE | KAL_OPEN_CREATE | KAL_OPEN_TRUNCATE, &f) == kal_ok));
    kal_stream_write(kal_stream_of({ KAL_KIND_FILE, f.h }), text.data(), text.size());
    close(KAL_KIND_FILE, f.h);
}
int renamed(kal_dir d, std::string_view a, std::string_view b, kal_uintptr flags) { return kal_fs_rename_flags(d, a.data(), a.size(), d, b.data(), b.size(), flags); }
int removed(kal_dir d, std::string_view name) { return kal_fs_remove(d, name.data(), name.size()); }

// A file held by a program that shares it as `shared' says.
struct held {
    HANDLE h;
    held(const std::wstring& at, DWORD access, DWORD shared) : h(CreateFileW(at.c_str(), access, shared, nullptr, OPEN_EXISTING, 0, nullptr)) {}
    ~held() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
};

}  // namespace

UTest leads{"whoever changes a name meanwhile leads nobody out", [] {
    scratch s("okw-leads");
    const kal_dir d = strict(s.d);
    if (d.h == 0) { skip("this system knows no opening that follows no link"); return; }
    for (const char* n : { "in", "out" }) kal_fs_mkdir(s.d, n, std::strlen(n));
    put(s.d, "in/file", "plain");
    put(s.d, "out/file", "secret");
    std::atomic<bool> over{ false };
    std::atomic<int> led_there{ 0 };
    std::thread other([&] {
        while (!over) {
            if (renamed(s.d, "in", "aside", 0) != kal_ok) continue;    // held for the moment
            if (kal_fs_link_create(s.d, "in", 2, "out", 3, KAL_FS_LINK_DIRECTORY) == kal_ok) { ++led_there; kal_time_sleep(kMillisecond / 5); }
            removed(s.d, "in");
            while (renamed(s.d, "aside", "in", 0) != kal_ok && !over) kal_time_sleep(kMillisecond / 10);
        }
    });
    int opened = 0, refused = 0, led = 0, made_out = 0, linked_out = 0;
    const kal_u64 t0 = kal_time_monotonic();
    while (kal_time_monotonic() - t0 < 2000 * kMillisecond) {
        std::string text;
        const int e = opens(d, "in/file", KAL_OPEN_READ, &text);
        refused += e == kal_err_permission;
        opened += e == kal_ok;
        led += e == kal_ok && text != "plain";
        kal_fs_mkdir(d, "in/made", 7);
        made_out += std::filesystem::exists(s.name + "/out/made");
        removed(d, "in/made");
        // An operation that takes a whole name of the system's.
        kal_fs_link_create(d, "in/link", 7, "nowhere", 7, KAL_FS_LINK_DIRECTORY);
        std::error_code none;
        linked_out += std::filesystem::symlink_status(s.name + "/out/link", none).type() != std::filesystem::file_type::not_found;
        removed(d, "in/link");
    }
    over = true;
    other.join();
    expect(opened > 0 && refused > 0 && led_there > 0) << opened << " opened, " << refused << " refused, " << led_there.load() << " links: all were met";
    expect(eq(led, 0)) << "of what was read";
    expect(eq(made_out, 0) && eq(linked_out, 0)) << "of what was made: " << made_out << " directories, " << linked_out << " links";
    close(KAL_KIND_DIR, d.h);
}};

UTest starts{"a program is started beneath a handle whose names lead nowhere, and none that a link names", [] {
    scratch s("okw-starts");
    const kal_dir d = strict(s.d);
    if (d.h == 0) { skip("this system knows no opening that follows no link"); return; }
    kal_fs_mkdir(s.d, "bin", 3);
    expect(fatal(system_calls{}.copy(L"C:\\Windows\\System32\\cmd.exe", (s.at + L"bin\\runs.exe").c_str(), FALSE)));
    expect(fatal(kal_fs_link_create(s.d, "led", 3, "bin", 3, KAL_FS_LINK_DIRECTORY) == kal_ok));
    put(s.d, "bin/script.cmd", "@exit 0");
    const auto answers = [&](std::string_view name) {
        const kal_spawn how{ d, d, nullptr, nullptr, 0, 0 };
        const char* argv[] = { "cmd", "/c", "exit 5" };
        const kal_uintptr lens[] = { 3, 2, 6 };
        kal_process p{};
        const int e = kal_process_spawn(&how, name.data(), name.size(), argv, lens, 3, nullptr, nullptr, 0, nullptr, &p);
        int status = -1, terminated = 0;
        if (e == kal_ok) { kal_process_wait(p, &status, &terminated); close(KAL_KIND_PROCESS, p.h); }
        return e == kal_ok ? status : -e;
    };
    expect(eq(answers("bin/runs.exe"), 5));
    expect(eq(answers("led/runs.exe"), -kal_err_permission));
    expect(eq(answers("bin/none.exe"), -kal_err_not_found));
    expect(eq(answers("bin/script.cmd"), -kal_err_not_supported)) << "its interpreter would go to the name later";
    close(KAL_KIND_DIR, d.h);
}};

UTest busy{"a file another program holds is told from one that may not be used", [] {
    scratch s("okw-busy");
    const system_calls sys;
    put(s.d, "file", "text");
    put(s.d, "new", "new");
    {
        const held by(s.at + L"file", GENERIC_READ, 0);
        expect(fatal(by.h != INVALID_HANDLE_VALUE));
        expect(eq(opens(s.d, "file", KAL_OPEN_READ), kal_err_again)) << "to be read";
        expect(eq(opens(s.d, "file", KAL_OPEN_WRITE | KAL_OPEN_TRUNCATE), kal_err_again)) << "to be written";
        expect(eq(removed(s.d, "file"), kal_err_again)) << "to be removed";
        expect(eq(renamed(s.d, "file", "other", 0), kal_err_again)) << "to be renamed";
        expect(eq(renamed(s.d, "new", "file", 0), kal_err_again)) << "to be replaced";
    }
    {
        const held by(s.at + L"file", GENERIC_READ, FILE_SHARE_READ);
        expect(eq(opens(s.d, "file", KAL_OPEN_READ), kal_ok)) << "what it shares is had";
        expect(eq(opens(s.d, "file", KAL_OPEN_WRITE), kal_err_again));
        expect(eq(renamed(s.d, "new", "file", 0), kal_err_again));
    }
    expect(eq(opens(s.d, "file", KAL_OPEN_READ | KAL_OPEN_WRITE), kal_ok)) << "and all of it afterwards";
    // Nobody holds it, and it is not to be written.
    expect(fatal(sys.mark((s.at + L"file").c_str(), FILE_ATTRIBUTE_READONLY)));
    expect(eq(opens(s.d, "file", KAL_OPEN_WRITE), kal_err_permission));
    expect(eq(removed(s.d, "file"), kal_ok));
    if (emulated()) return;   // wine removes a file that runs, and a name that is going at once
    // One that runs: shared for a removal, and still not removed.
    expect(fatal(sys.copy(L"C:\\Windows\\System32\\version.dll", (s.at + L"runs.dll").c_str(), FALSE)));
    const HANDLE image = LoadLibraryW((s.at + L"runs.dll").c_str());
    expect(fatal(image != nullptr));
    expect(eq(removed(s.d, "runs.dll"), kal_err_again));
    expect(eq(renamed(s.d, "new", "runs.dll", 0), kal_err_again));
    expect(eq(opens(s.d, "runs.dll", KAL_OPEN_WRITE), kal_err_again));
    call<BOOL (OKW_API*)(HANDLE)>(L"kernel32.dll", "FreeLibrary")(image);
    expect(eq(removed(s.d, "runs.dll"), kal_ok));
}};

UTest access_goes_over{"who may use a file goes to the one that replaces it", [] {
    scratch s("okw-access");
    if (!(kal_fs_props(s.d) & KAL_FS_PROP_RENAME_KEEP_ACCESS)) { skip("the volume records nobody's rights"); return; }
    const auto make = call<BOOL (OKW_API*)(LPCWSTR, DWORD, void**, DWORD*)>(L"advapi32.dll", "ConvertStringSecurityDescriptorToSecurityDescriptorW");
    const auto text = call<BOOL (OKW_API*)(void*, DWORD, DWORD, wchar_t**, DWORD*)>(L"advapi32.dll", "ConvertSecurityDescriptorToStringSecurityDescriptorW");
    const auto give = call<BOOL (OKW_API*)(LPCWSTR, DWORD, void*)>(L"advapi32.dll", "SetFileSecurityW");
    const auto tell = call<BOOL (OKW_API*)(LPCWSTR, DWORD, void*, DWORD, DWORD*)>(L"advapi32.dll", "GetFileSecurityW");
    constexpr DWORD kOwnerAndList = 0x1 | 0x4;
    const auto rights = [&](const wchar_t* name) {
        alignas(8) char b[4096];
        DWORD n = 0;
        wchar_t* said = nullptr;
        if (!tell((s.at + name).c_str(), kOwnerAndList, b, sizeof b, &n) || !text(b, 1, kOwnerAndList, &said, nullptr)) return std::wstring(L"none");
        return std::wstring(said);
    };
    // Its owner does all, the users of this computer read, nobody else has a part, and the directory adds nothing.
    void* list = nullptr;
    expect(fatal(make(L"D:P(A;;FA;;;OW)(A;;FA;;;BA)(A;;FR;;;BU)", 1, &list, nullptr)));
    put(s.d, "old", "old");
    put(s.d, "new", "new");
    const std::wstring usual = rights(L"new");
    expect(fatal(give((s.at + L"old").c_str(), 0x4 | 0x80000000u, list)));
    const std::wstring had = rights(L"old");
    expect(fatal(had != usual)) << "the two differ";
    expect(eq(renamed(s.d, "new", "old", KAL_RENAME_KEEP_ACCESS), kal_ok));
    std::string now;
    expect(eq(opens(s.d, "old", KAL_OPEN_READ, &now), kal_ok) && eq(now, "new"));
    expect(rights(L"old") == had) << "as the one before was";
    // One with the directory's own list gives that to a file that had another.
    put(s.d, "plain", "plain");
    put(s.d, "new", "newer");
    expect(fatal(give((s.at + L"new").c_str(), 0x4 | 0x80000000u, list)));
    expect(eq(renamed(s.d, "new", "plain", KAL_RENAME_KEEP_ACCESS), kal_ok));
    expect(rights(L"plain") == usual) << "as any file of the directory";
    // Without it the file brings its own.
    put(s.d, "new", "newest");
    expect(eq(renamed(s.d, "new", "old", 0), kal_ok) && rights(L"old") == usual);
}};

UTest watch{"a watch tells of what another program does in a directory", [] {
    scratch s("okw-watch");
    const system_calls sys;
    kal_event q{};
    expect(fatal(kal_event_open(&q) == kal_ok));
    const auto waits = [&](kal_u64 ns) {
        kal_completion c{};
        c.size = sizeof c;
        return kal_event_wait(q, &c, 1, ns) == 1 ? static_cast<long>(c.result) : 1L;   // 1: none came
    };
    const auto tells = [&](const char* what, auto&& change) {
        expect(eq(kal_event_watch(q, s.d, 1), kal_ok)) << what;
        change();
        expect(eq(waits(4000 * kMillisecond), 0L)) << what;
    };
    const auto file = [&](const wchar_t* n) { return s.at + n; };
    const auto write = [&](const wchar_t* n) {
        const HANDLE h = CreateFileW(file(n).c_str(), GENERIC_WRITE, 0, nullptr, 4 /* OPEN_ALWAYS */, 0, nullptr);
        DWORD wrote = 0;
        WriteFile(h, "text", 4, &wrote, nullptr);
        CloseHandle(h);
    };
    expect(eq(kal_event_watch(q, s.d, 1), kal_ok));
    expect(eq(waits(50 * kMillisecond), 1L)) << "nothing has changed";
    expect(eq(kal_event_watch(q, s.d, 2), kal_err_again));
    expect(eq(kal_event_cancel(q, 1), kal_ok) && eq(waits(1000 * kMillisecond), static_cast<long>(-kal_err_closed)));
    tells("a name made", [&] { write(L"a"); });
    tells("a name that became another", [&] { sys.rename(file(L"a").c_str(), file(L"b").c_str(), 0); });
    // The system tells of a write once its file is closed, which is not when it was made: it is not claimed, and not told.
    expect(!(kal_props(KAL_IFACE_EVENT) & KAL_EVENT_PROP_WATCH_WRITES));
    expect(eq(kal_event_watch(q, s.d, 1), kal_ok));
    write(L"b");
    expect(eq(waits(200 * kMillisecond), 1L)) << "a file written in place is no name's change";
    expect(eq(kal_event_cancel(q, 1), kal_ok) && eq(waits(1000 * kMillisecond), static_cast<long>(-kal_err_closed)));
    // More names than a report has room for.
    tells("many names at once", [&] { for (int i = 0; i < 200; ++i) write((L"a name of some length " + std::to_wstring(i)).c_str()); });
    tells("a name removed", [&] { sys.remove(file(L"b").c_str()); });
    // Beneath one of its directories is not in it; the directory's own entry may be.
    for (int i = 0; i < 100; ++i) { kal_event_watch(q, s.d, 3); kal_event_cancel(q, 3); while (waits(0) != 1L) {} }
    kal_event_watch(q, s.d, 4);
    kal_event other{};
    expect(eq(kal_event_open(&other), kal_ok) && eq(kal_event_watch(other, s.d, 5), kal_ok)) << "another queue watches it beside";
    close(KAL_KIND_EVENT, other.h);
    close(KAL_KIND_EVENT, q.h);
}};

UTest within{"a connect waits for its bound and no longer", [] {
    scratch s("okw-bound");
    // At an address: made, and then as any other connection is.
    kal_endpoint any{};
    any.addr[0] = 127; any.addr[3] = 1; any.addr_len = 4;
    const kal_place at{ sizeof(kal_place), kal_dir{}, nullptr, 0, &any };
    kal_listener l{};
    kal_endpoint bound{};
    expect(fatal(kal_conn_listen(0, &at, &l) == kal_ok && kal_conn_endpoint({ KAL_KIND_LISTENER, l.h }, KAL_CONN_LOCAL, &bound) == kal_ok));
    const kal_place there{ sizeof(kal_place), kal_dir{}, nullptr, 0, &bound };
    kal_conn a{}, b{};
    expect(fatal(kal_timeout_conn_open(0, &there, 5000 * kMillisecond, &a) == kal_ok && kal_conn_accept(l, &b) == kal_ok));
    std::thread late([&] { kal_time_sleep(100 * kMillisecond); kal_stream_write(kal_stream_of({ KAL_KIND_CONN, b.h }), "x", 1); });
    char c = 0;
    expect(kal_stream_read(kal_stream_of({ KAL_KIND_CONN, a.h }), &c, 1) == 1 && c == 'x') << "a read upon it waits";
    late.join();
    close(KAL_KIND_CONN, a.h);
    close(KAL_KIND_CONN, b.h);
    close(KAL_KIND_LISTENER, l.h);

    if (!(kal_fs_props(s.d) & KAL_FS_PROP_LOCAL_ENDPOINT)) return;
    // At a name, with messages: the pipe a listener waits on is taken by the first that comes.
    const kal_place name{ sizeof(kal_place), s.d, "at", 2, nullptr };
    expect(fatal(kal_conn_listen(KAL_CONN_MESSAGE, &name, &l) == kal_ok));
    kal_conn first{}, second{};
    expect(eq(kal_timeout_conn_open(KAL_CONN_MESSAGE, &name, kBound, &first), kal_ok));
    const kal_u64 t0 = kal_time_monotonic();
    expect(eq(kal_timeout_conn_open(KAL_CONN_MESSAGE, &name, kBound, &second), kal_err_again));
    const kal_u64 took = kal_time_monotonic() - t0;
    expect(took >= kBound / 2 && took < 20 * kBound) << took;
    std::thread accepts([&] { kal_time_sleep(100 * kMillisecond); kal_conn_accept(l, &b); });
    expect(eq(kal_timeout_conn_open(KAL_CONN_MESSAGE, &name, 10000 * kMillisecond, &second), kal_ok)) << "once the first is accepted";
    accepts.join();
    for (const kal_conn x : { first, second, b }) close(KAL_KIND_CONN, x.h);
    close(KAL_KIND_LISTENER, l.h);
    expect(eq(kal_timeout_conn_open(KAL_CONN_MESSAGE, &name, 10000 * kMillisecond, &first), kal_err_not_found)) << "a name left behind";
}};

UTest by_case{"whether names differ by case alone is said of the directory", [] {
    scratch s("okw-case");
    put(s.d, "name", "small");
    put(s.d, "NAME", "large");
    std::string text;
    expect(eq(opens(s.d, "name", KAL_OPEN_READ, &text), kal_ok));
    expect(eq((kal_fs_props(s.d) & KAL_FS_PROP_CASE_SENSITIVE) != 0, text == "small")) << text;
}};
