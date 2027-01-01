// What a confined program shows, copies and reads the titles of is apart from the person's (0.24.15): it is on a
// window station and a desktop of its own. Asked past openkal, by this system's own functions, as any program asks.
//
// A copy of this program looks for a window of this one's, sends to it, hooks it, opens the clipboard and shows a
// window of its own. Held to nothing it finds, reaches and shows, or the case would show nothing.
#include <cstdio>
#include <cstring>
#include "../src/win32.h"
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

extern "C" OKW_IMPORT unsigned long OKW_API GetModuleFileNameW(void*, wchar_t*, unsigned long);
extern "C" OKW_IMPORT void* OKW_API GetModuleHandleW(const wchar_t*);

namespace {

constexpr kal_u64 kSecond = 1000000000ull;

// Asked before anything here loads a library: whether a program of this implementation has `user32' from its start.
const bool kHadWindowsAtItsStart = GetModuleHandleW(L"user32.dll") != nullptr;

template <class F> F call(const wchar_t* library, const char* name) {
    return reinterpret_cast<F>(GetProcAddress(LoadLibraryW(library), name));
}
using hook_fn = long long (OKW_API*)(int, unsigned long long, long long);
struct calls_t {
    HANDLE (OKW_API* window)(DWORD, LPCWSTR, LPCWSTR, DWORD, int, int, int, int, HANDLE, HANDLE, HANDLE, void*) =
        call<decltype(window)>(L"user32.dll", "CreateWindowExW");
    BOOL (OKW_API* destroy)(HANDLE) = call<decltype(destroy)>(L"user32.dll", "DestroyWindow");
    BOOL (OKW_API* peek)(void*, HANDLE, UINT, UINT, UINT) = call<decltype(peek)>(L"user32.dll", "PeekMessageW");
    BOOL (OKW_API* post)(HANDLE, UINT, unsigned long long, long long) = call<decltype(post)>(L"user32.dll", "PostMessageW");
    long long (OKW_API* send)(HANDLE, UINT, unsigned long long, long long, UINT, UINT, unsigned long long*) =
        call<decltype(send)>(L"user32.dll", "SendMessageTimeoutW");
    HANDLE (OKW_API* hook)(int, hook_fn, HANDLE, DWORD) = call<decltype(hook)>(L"user32.dll", "SetWindowsHookExW");
    BOOL (OKW_API* unhook)(HANDLE) = call<decltype(unhook)>(L"user32.dll", "UnhookWindowsHookEx");
    long long (OKW_API* next_hook)(HANDLE, int, unsigned long long, long long) = call<decltype(next_hook)>(L"user32.dll", "CallNextHookEx");
    HANDLE (OKW_API* find_window)(LPCWSTR, LPCWSTR) = call<decltype(find_window)>(L"user32.dll", "FindWindowW");
    int (OKW_API* window_text)(HANDLE, LPWSTR, int) = call<decltype(window_text)>(L"user32.dll", "GetWindowTextW");
    BOOL (OKW_API* enum_windows)(BOOL (OKW_API*)(HANDLE, long long), long long) = call<decltype(enum_windows)>(L"user32.dll", "EnumWindows");
    DWORD (OKW_API* window_owner)(HANDLE, DWORD*) = call<decltype(window_owner)>(L"user32.dll", "GetWindowThreadProcessId");
    int (OKW_API* message_box)(HANDLE, LPCWSTR, LPCWSTR, UINT) = call<decltype(message_box)>(L"user32.dll", "MessageBoxW");
    HANDLE (OKW_API* station_of_this)() = call<decltype(station_of_this)>(L"user32.dll", "GetProcessWindowStation");
    HANDLE (OKW_API* desktop_of)(DWORD) = call<decltype(desktop_of)>(L"user32.dll", "GetThreadDesktop");
    BOOL (OKW_API* object_information)(HANDLE, int, void*, DWORD, DWORD*) =
        call<decltype(object_information)>(L"user32.dll", "GetUserObjectInformationW");
    HANDLE (OKW_API* open_station)(LPCWSTR, BOOL, DWORD) = call<decltype(open_station)>(L"user32.dll", "OpenWindowStationW");
    BOOL (OKW_API* close_station)(HANDLE) = call<decltype(close_station)>(L"user32.dll", "CloseWindowStation");
    HANDLE (OKW_API* open_desktop)(LPCWSTR, DWORD, BOOL, DWORD) = call<decltype(open_desktop)>(L"user32.dll", "OpenDesktopW");
    BOOL (OKW_API* close_desktop)(HANDLE) = call<decltype(close_desktop)>(L"user32.dll", "CloseDesktop");
    BOOL (OKW_API* enum_desktops)(HANDLE, BOOL (OKW_API*)(LPWSTR, long long), long long) =
        call<decltype(enum_desktops)>(L"user32.dll", "EnumDesktopsW");
    BOOL (OKW_API* open_clipboard)(HANDLE) = call<decltype(open_clipboard)>(L"user32.dll", "OpenClipboard");
    BOOL (OKW_API* close_clipboard)() = call<decltype(close_clipboard)>(L"user32.dll", "CloseClipboard");
    BOOL (OKW_API* empty_clipboard)() = call<decltype(empty_clipboard)>(L"user32.dll", "EmptyClipboard");
    HANDLE (OKW_API* clipboard)(UINT) = call<decltype(clipboard)>(L"user32.dll", "GetClipboardData");
    HANDLE (OKW_API* set_clipboard)(UINT, HANDLE) = call<decltype(set_clipboard)>(L"user32.dll", "SetClipboardData");
    HANDLE (OKW_API* global)(UINT, unsigned long long) = call<decltype(global)>(L"kernel32.dll", "GlobalAlloc");
    void* (OKW_API* lock)(HANDLE) = call<decltype(lock)>(L"kernel32.dll", "GlobalLock");
    BOOL (OKW_API* unlock)(HANDLE) = call<decltype(unlock)>(L"kernel32.dll", "GlobalUnlock");
    BOOL (OKW_API* handle_count)(HANDLE, DWORD*) = call<decltype(handle_count)>(L"kernel32.dll", "GetProcessHandleCount");
    DWORD (OKW_API* thread_id)() = call<decltype(thread_id)>(L"kernel32.dll", "GetCurrentThreadId");
    BOOL (OKW_API* copy_file)(LPCWSTR, LPCWSTR, BOOL) = call<decltype(copy_file)>(L"kernel32.dll", "CopyFileW");
    BOOL (OKW_API* make_directory)(LPCWSTR, void*) = call<decltype(make_directory)>(L"kernel32.dll", "CreateDirectoryW");
};
const calls_t& os() { static const calls_t c; return c; }

std::wstring wide(std::string_view s) {
    std::wstring w(s.size() + 1, L'\0');
    const int n = s.empty() ? 0 : MultiByteToWideChar(65001, 0, s.data(), static_cast<int>(s.size()), w.data(), static_cast<int>(w.size()));
    w.resize(static_cast<std::size_t>(n));
    return w;
}
std::string narrow(const wchar_t* w) {
    std::string s(4096, '\0');
    const int n = WideCharToMultiByte(65001, 0, w, -1, s.data(), static_cast<int>(s.size()), nullptr, nullptr);
    s.resize(n > 0 ? static_cast<std::size_t>(n) - 1 : 0);
    return s;
}
std::string self() {
    wchar_t at[2048];
    const unsigned long n = GetModuleFileNameW(nullptr, at, 2048);
    return n > 0 && n < 2048 ? narrow(at) : std::string{};
}

std::string name_of(HANDLE object) {
    wchar_t name[256]{};
    DWORD needed = 0;
    return os().object_information(object, 2 /* UOI_NAME */, name, sizeof name, &needed) ? narrow(name) : std::string("?");
}
// "<station>\<desktop>" of the calling program.
std::string where_this_is() { return name_of(os().station_of_this()) + "\\" + name_of(os().desktop_of(os().thread_id())); }

// Whether the station has a desktop of that name. In the station this program is at it is asked for by its name: a
// service's own does not let even its service list its desktops (measured). In another it is looked for in the list,
// and a station that has gone with its last handle and program has none; where there is no list otherwise, the
// question has no answer.
enum class there { yes, no, unknown };
there desktop_in(const std::string& station, const std::string& desktop) {
    if (station == name_of(os().station_of_this())) {
        const HANDLE d = os().open_desktop(wide(desktop).c_str(), 0, FALSE, 0x0001u /* DESKTOP_READOBJECTS */);
        if (d) return os().close_desktop(d), there::yes;
        return GetLastError() == 2 /* ERROR_FILE_NOT_FOUND */ ? there::no : there::yes;
    }
    const HANDLE s = os().open_station(wide(station).c_str(), FALSE, 0x0001u /* WINSTA_ENUMDESKTOPS */);
    if (!s) return GetLastError() == 2 /* ERROR_FILE_NOT_FOUND */ ? there::no : there::unknown;
    std::set<std::string> all;
    const BOOL listed = os().enum_desktops(s, [](LPWSTR name, long long into) -> BOOL {
        reinterpret_cast<std::set<std::string>*>(into)->insert(narrow(name));
        return 1;
    }, reinterpret_cast<long long>(&all));
    os().close_station(s);
    return all.contains(desktop) ? there::yes : listed || all.empty() ? there::no : there::unknown;
}
std::string station_part(const std::string& place) { return place.substr(0, place.find('\\')); }
std::string desktop_part(const std::string& place) { return place.substr(place.find('\\') + 1); }

void pump() {
    alignas(8) unsigned char message[64];
    while (os().peek(message, nullptr, 0, 0, 1)) { }
}
bool open_the_clipboard(HANDLE window) {
    for (int i = 0; i < 40; ++i) {
        if (os().open_clipboard(window)) return true;
        Sleep(25);
    }
    return false;
}
void offer_on_the_clipboard(HANDLE window, const wchar_t* text) {
    if (!open_the_clipboard(window)) return;
    os().empty_clipboard();
    std::size_t n = 0;
    while (text[n]) ++n;
    if (HANDLE h = os().global(2 /* GMEM_MOVEABLE */, (n + 1) * 2)) {
        if (auto* to = static_cast<wchar_t*>(os().lock(h))) {
            for (std::size_t i = 0; i <= n; ++i) to[i] = text[i];
            os().unlock(h);
        }
        os().set_clipboard(13 /* CF_UNICODETEXT */, h);
    }
    os().close_clipboard();
}
std::string on_the_clipboard(HANDLE window) {
    if (!open_the_clipboard(window)) return "does not open";
    std::string is = "nothing";
    if (HANDLE data = os().clipboard(13))
        if (const auto* text = static_cast<const wchar_t*>(os().lock(data))) {
            is = narrow(text);
            os().unlock(data);
        }
    os().close_clipboard();
    return is;
}

void say(const std::string& line) {
    const std::string whole = line + "\n";
    DWORD n = 0;
    WriteFile(GetStdHandle(static_cast<DWORD>(-11)), whole.data(), static_cast<DWORD>(whole.size()), &n, nullptr);
}

// --- this program, started again ---------------------------------------------
kal_dir volume_of(const std::string& path) {
    for (kal_uintptr i = 0; i < kal_fs_preopen_count(); ++i) {
        kal_dir d{};
        char name[16]{};
        kal_uintptr len = 0;
        if (kal_fs_preopen(i, &d, name, sizeof name, &len) == kal_ok && len == 2 && name[1] == ':' && (name[0] | 0x20) == (path[0] | 0x20))
            return d;
    }
    return {};
}
std::string beneath_volume(const std::string& path) {
    std::string rel = path.substr(3);
    for (char& c : rel) if (c == '\\') c = '/';
    return rel;
}
kal_dir opened(const std::string& path) {
    kal_dir d{};
    const std::string rel = beneath_volume(path);
    return kal_fs_open_dir(volume_of(path), rel.data(), rel.size(), &d) == kal_ok ? d : kal_dir{};
}

// A directory of this program's own, beside its file, with a copy of it: what a program it starts is given.
struct scratch {
    std::string top;
    scratch() {
        const std::string at = self();
        top = at.substr(0, at.find_last_of('\\')) + "\\okw-desktop-" + std::to_string(kal_time_monotonic());
        os().make_directory(wide(top).c_str(), nullptr);
        os().copy_file(wide(at).c_str(), wide(top + "\\copy.exe").c_str(), 0);
    }
    ~scratch() {
        std::error_code e;
        std::filesystem::remove_all(top, e);
    }
};

struct started {
    int error = kal_ok;
    kal_process p{};
    kal_stream said{};
};
// `copy.exe' in `dir', a copy of this program, as `command' says; what it says is read here.
started start(kal_dir dir, const std::vector<std::string>& command, kal_uintptr flags, kal_job* job = nullptr) {
    started s;
    std::vector<const char*> args;
    std::vector<kal_uintptr> lens;
    for (const auto& a : command) args.push_back(a.c_str()), lens.push_back(a.size());
    kal_stream to{};
    if (const int rc = kal_process_pipe(&s.said, &to); rc != kal_ok) return s.error = rc, s;
    const kal_spawn_streams streams{ {}, to, {} };
    const kal_spawn how{ dir, dir, job, nullptr, 0, flags };
    s.error = kal_process_spawn(&how, "copy.exe", 8, args.data(), lens.data(), args.size(), nullptr, nullptr, 0, &streams, &s.p);
    kal_close(kal_handle{ KAL_KIND_STREAM_OWNED, to.h });
    return s;
}
// Everything it says until it ends, while this program serves its own windows; its status in `status'.
std::string heard(started& s, int& status, kal_u64 bound = 60 * kSecond) {
    std::string out;
    status = -1000 - s.error;
    if (s.error == kal_ok) {
        const kal_u64 until = kal_time_monotonic() + bound;
        char b[1024];
        for (;;) {
            pump();
            const kal_intptr n = kal_timeout_read(s.said, b, sizeof b, kSecond / 50);
            if (n > 0) out.append(b, static_cast<std::size_t>(n));
            else if (n == 0 || (n != -kal_err_again) || kal_time_monotonic() > until) break;
        }
        int ended = 0;
        status = -999;
        if (kal_timeout_wait_process(s.p, 10 * kSecond, &status, &ended) != kal_ok) kal_process_terminate(s.p), kal_process_wait(s.p, &status, &ended);
        else if (ended) status = -status - 1;
        kal_close(kal_handle{ KAL_KIND_PROCESS, s.p.h });
    }
    kal_close(kal_handle{ KAL_KIND_STREAM_OWNED, s.said.h });
    return out;
}
// The lines "name = answer" of what a copy said.
std::map<std::string, std::string> answers(const std::string& text) {
    std::map<std::string, std::string> out;
    for (std::size_t at = 0; at < text.size();) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(at, end - at);
        if (const auto eq = line.find(" = "); eq != std::string::npos) out[line.substr(0, eq)] = line.substr(eq + 3);
        at = end + 1;
    }
    return out;
}

bool can_make_a_container() { return (kal_props(KAL_IFACE_PROCESS) & KAL_PROCESS_PROP_CONFINE) != 0; }

long long OKW_API passes_on(int code, unsigned long long w, long long l) { return os().next_hook(nullptr, code, w, l); }

}  // namespace

// --- the copies --------------------------------------------------------------

// Looks for the starter's window and tries what reaches one; shows a window of its own and stays while it is looked for.
child looks{"looks", [](std::vector<std::string> a) {
    const HANDLE window = reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(std::stoull(a.at(0))));
    const DWORD thread = static_cast<DWORD>(std::stoul(a.at(1)));
    const auto yes = [](const char* name, bool is) { say(std::string(name) + " = " + (is ? "yes" : "no")); };
    say("place = " + where_this_is());
    yes("finds it by its title", os().find_window(L"STATIC", L"openkal of the person's") != nullptr);
    yes("finds a window of its class", os().find_window(L"STATIC", nullptr) != nullptr);
    wchar_t title[64]{};
    yes("reads its title", os().window_text(window, title, 64) > 0);
    struct seen { bool it; HANDLE want; } s{ false, window };
    os().enum_windows([](HANDLE w, long long p) -> BOOL {
        auto& s = *reinterpret_cast<seen*>(p);
        wchar_t t[64]{};
        if (w == s.want || (os().window_text(w, t, 64) > 0 && narrow(t) == "openkal of the person's")) s.it = true;
        return 1;
    }, reinterpret_cast<long long>(&s));
    yes("lists it", s.it);
    yes("posts it a message", os().post(window, 0x8001 /* WM_APP + 1 */, 0, 0) != 0);
    unsigned long long result = 0;
    yes("sends it a message", os().send(window, 0x8002 /* WM_APP + 2 */, 0, 0, 2 /* SMTO_ABORTIFHUNG */, 2000, &result) != 0);
    const HANDLE hook = os().hook(3 /* WH_GETMESSAGE */, passes_on, GetModuleHandleW(nullptr), thread);
    yes("hooks its thread", hook != nullptr);
    if (hook) os().unhook(hook);
    say("clipboard = " + on_the_clipboard(nullptr));
    offer_on_the_clipboard(nullptr, L"of the program's");
    const HANDLE own = os().window(0, L"STATIC", L"openkal of the program's", 0x80000000u /* WS_POPUP */, 0, 0, 10, 10, nullptr, nullptr, nullptr, nullptr);
    yes("shows a window", own != nullptr);
    say("up");
    for (int i = 0; i < 100; ++i) pump(), Sleep(10);
    return 7;
}};

child where{"where", [](std::vector<std::string>) {
    say("place = " + where_this_is());
    return 7;
}};

// Starts copies of itself by openkal, from within: one as itself, and one confined again.
child starts_further{"starts-further", [](std::vector<std::string>) {
    say("place = " + where_this_is());
    kal_dir work{};
    char name[1024];
    kal_uintptr len = 0;
    std::string grant;
    // The directory it was given is the one it runs in.
    if (kal_fs_preopen(0, &work, name, sizeof name, &len) != kal_ok) return 50;
    started one = start(work, child_command("where", {}), 0);
    int status = 0;
    const std::string said = heard(one, status);
    say("of what it starts = " + answers(said)["place"]);
    say("started = " + std::to_string(status));
    started again = start(work, child_command("where", {}), KAL_SPAWN_CONFINE);
    say("confined again = " + std::to_string(again.error));
    if (again.error == kal_ok) heard(again, status);
    else kal_close(kal_handle{ KAL_KIND_STREAM_OWNED, again.said.h });
    return 7;
}};

// Shows a box that nobody sees and that waits for one.
child boxes{"boxes", [](std::vector<std::string>) {
    say("place = " + where_this_is());
    os().message_box(nullptr, L"nobody sees this", L"openkal", 0);
    return 7;
}};

// --- the cases ---------------------------------------------------------------

UTest what_it_shows{"what_a_confined_program_shows_is_apart_from_the_persons", [] {
    std::printf("user32 at the start of a program of this implementation: %s\n", kHadWindowsAtItsStart ? "loaded" : "not loaded");
    if (!can_make_a_container()) skip("this program is in a container, or the system makes none");
    scratch s;
    const std::string before = where_this_is();
    const HANDLE window = os().window(0, L"STATIC", L"openkal of the person's", 0x80000000u /* WS_POPUP */, 0, 0, 10, 10,
                                      nullptr, nullptr, nullptr, nullptr);
    expect(fatal(window != nullptr));
    const std::vector<std::string> args{ std::to_string(reinterpret_cast<std::uintptr_t>(window)), std::to_string(os().thread_id()) };
    struct run_of { const char* what; kal_uintptr flags; bool confined; };
    for (const run_of r : { run_of{ "held to nothing", 0, false }, run_of{ "confined", KAL_SPAWN_CONFINE, true },
                            run_of{ "confined, without any network", KAL_SPAWN_CONFINE | KAL_SPAWN_NO_NETWORK, true } }) {
        offer_on_the_clipboard(window, L"of the person's");
        pump();
        started t = start(opened(s.top), child_command("looks", args), r.flags);
        expect(fatal(t.error == kal_ok)) << r.what << ": kal " << t.error;
        // While it is up, its window is looked for from here; what it sends is counted as it comes.
        std::string said;
        bool found = false;
        int posted = 0;
        const kal_u64 until = kal_time_monotonic() + 60 * kSecond;
        for (char b[1024]; kal_time_monotonic() < until;) {
            struct { HANDLE window; UINT message; unsigned long long w; long long l; DWORD time; long x, y; } m{};
            while (os().peek(&m, nullptr, 0, 0, 1)) posted += m.message == 0x8001;
            const kal_intptr n = kal_timeout_read(t.said, b, sizeof b, kSecond / 100);
            if (n > 0) said.append(b, static_cast<std::size_t>(n));
            else if (n != -kal_err_again) break;
            if (!found && said.find("up\n") != std::string::npos) found = os().find_window(L"STATIC", L"openkal of the program's") != nullptr;
        }
        int status = 0, ended = 0;
        expect(kal_timeout_wait_process(t.p, 30 * kSecond, &status, &ended) == kal_ok && status == 7) << r.what << ": ended " << status;
        kal_close(kal_handle{ KAL_KIND_PROCESS, t.p.h });
        kal_close(kal_handle{ KAL_KIND_STREAM_OWNED, t.said.h });
        auto a = answers(said);
        const std::string clipboard = on_the_clipboard(window);
        std::printf("--- %s, from %s:\n%s  its window is found from here: %s; posted messages that came: %d; the clipboard here: %s\n",
                    r.what, before.c_str(), said.c_str(), found ? "yes" : "no", posted, clipboard.c_str());
        std::fflush(stdout);
        expect(a["shows a window"] == "yes") << r.what << ": it shows no window of its own";
        if (r.confined) {
            expect(a["place"] != before && desktop_part(a["place"]) != desktop_part(before)) << r.what << ": it is on " << a["place"];
            expect(desktop_part(a["place"]).starts_with("openkal.")) << r.what << ": it is on " << a["place"];
            for (const char* reaches : { "finds it by its title", "finds a window of its class", "reads its title", "lists it",
                                         "posts it a message", "sends it a message", "hooks its thread" })
                expect(a[reaches] == "no") << r.what << ": " << reaches << " = " << a[reaches];
            expect(!found) << r.what << ": its window is on this desktop";
            expect(posted == 0) << r.what << ": a message of its came";
            // Other programs of these tests use the one clipboard a person has, at the same time: what is held to
            // is that this one read nothing of theirs and left nothing of its own there.
            expect(a["clipboard"] == "does not open" || a["clipboard"] == "nothing") << r.what << ": it read " << a["clipboard"];
            expect(clipboard != "of the program's") << r.what << ": what it wrote is on the person's clipboard";
        } else {
            expect(a["place"] == before) << "held to nothing it is on " << a["place"] << ", not on " << before;
            for (const char* reaches : { "finds it by its title", "reads its title", "lists it", "posts it a message" })
                expect(a[reaches] == "yes") << "held to nothing: " << reaches << " = " << a[reaches];
            expect(found) << "held to nothing, its window is not found from here";
            expect(posted == 1) << "held to nothing, " << posted << " messages came";
        }
    }
    os().destroy(window);
}};

UTest from_within{"what_a_confined_program_starts_is_on_its_desktop", [] {
    if (!can_make_a_container()) skip("no container here");
    scratch s;
    const std::string grant = s.top;
    const kal_preopen given[1] = { { opened(grant), grant.data(), grant.size() } };
    const std::vector<std::string> command = child_command("starts-further", {});
    std::vector<const char*> args;
    std::vector<kal_uintptr> lens;
    for (const auto& a : command) args.push_back(a.c_str()), lens.push_back(a.size());
    started t;
    kal_stream to{};
    expect(fatal(kal_process_pipe(&t.said, &to) == kal_ok));
    const kal_spawn_streams streams{ {}, to, {} };
    const kal_spawn how{ opened(s.top), opened(s.top), nullptr, given, 1, KAL_SPAWN_CONFINE };
    t.error = kal_process_spawn(&how, "copy.exe", 8, args.data(), lens.data(), args.size(), nullptr, nullptr, 0, &streams, &t.p);
    kal_close(kal_handle{ KAL_KIND_STREAM_OWNED, to.h });
    int status = 0;
    const std::string said = heard(t, status);
    auto a = answers(said);
    std::printf("%s", said.c_str());
    expect(status == 7) << "it ended " << status;
    expect(a["started"] == "7") << "what it started ended " << a["started"];
    expect(a["of what it starts"] == a["place"]) << "on " << a["of what it starts"] << ", and it is on " << a["place"];
    expect(desktop_part(a["place"]).starts_with("openkal.")) << a["place"];
    expect(a["confined again"] == std::to_string(kal_err_not_supported)) << "a container within a container: " << a["confined again"];
}};

UTest goes_with_its_unit{"a_desktop_goes_with_the_last_program_of_its_unit", [] {
    if (!can_make_a_container()) skip("no container here");
    scratch s;
    kal_job unit{};
    started t = start(opened(s.top), child_command("boxes", {}), KAL_SPAWN_CONFINE, &unit);
    expect(fatal(t.error == kal_ok)) << "kal " << t.error;
    std::string said;
    for (char b[256]; said.find('\n') == std::string::npos;) {
        const kal_intptr n = kal_timeout_read(t.said, b, sizeof b, 30 * kSecond);
        if (n <= 0) break;
        said.append(b, static_cast<std::size_t>(n));
    }
    const std::string place = answers(said)["place"], station = station_part(place), desktop = desktop_part(place);
    expect(fatal(desktop.starts_with("openkal."))) << "it said " << said;
    // The box waits for a person who does not see it: the unit is ended as ever.
    int status = 0, ended = 0;
    expect(kal_timeout_wait_process(t.p, 2 * kSecond, &status, &ended) == kal_err_again) << "the box did not wait";
    expect(desktop_in(station, desktop) == there::yes) << "no desktop " << desktop << " in " << station;
    expect(kal_process_job_terminate(unit) == kal_ok);
    expect(kal_timeout_wait_process(t.p, 30 * kSecond, &status, &ended) == kal_ok) << "it was not ended";
    kal_close(kal_handle{ KAL_KIND_PROCESS, t.p.h });
    kal_close(kal_handle{ KAL_KIND_STREAM_OWNED, t.said.h });
    bool gone = false;
    for (int i = 0; i < 500 && !gone; ++i) {
        gone = desktop_in(station, desktop) == there::no;
        if (!gone) Sleep(10);
    }
    expect(gone) << "its desktop is there after its unit ended";
    kal_close(kal_handle{ KAL_KIND_JOB, unit.h });
}};

UTest none_is_left{"no_desktop_is_left_after_500_starts", [] {
    if (!can_make_a_container()) skip("no container here");
    scratch s;
    const kal_dir dir = opened(s.top);
    DWORD before = 0, after = 0;
    std::set<std::string> made;
    std::string station;
    std::vector<double> took;
    for (int i = 0; i < 500; ++i) {
        // Counted from the second start on: the first loads what the following ones use.
        if (i == 1) os().handle_count(GetCurrentProcess(), &before);
        const kal_u64 began = kal_time_monotonic();
        started t = start(dir, child_command("where", {}), KAL_SPAWN_CONFINE);
        took.push_back(static_cast<double>(kal_time_monotonic() - began) / 1e6);
        int status = 0;
        const std::string place = answers(heard(t, status))["place"];
        expect(fatal(status == 7 && desktop_part(place).starts_with("openkal."))) << "start " << i << " ended " << status << " on " << place;
        made.insert(desktop_part(place));
        station = station_part(place);
    }
    os().handle_count(GetCurrentProcess(), &after);
    std::ranges::sort(took);
    std::printf("500 confined starts: median %.1f ms to start, %.1f at most; handles %lu after the first, %lu after the last\n",
                took[took.size() / 2], took.back(), before, after);
    expect(made.size() == 500u) << made.size() << " desktops for 500 starts";
    std::size_t left = 500;
    for (int i = 0; i < 500 && left != 0; ++i) {
        left = static_cast<std::size_t>(std::ranges::count_if(made, [&](const std::string& d) { return desktop_in(station, d) != there::no; }));
        if (left != 0) Sleep(10);
    }
    expect(left == 0u) << left << " desktops are left";
    expect(after < before + 100) << "handles are left: " << before << " then " << after;
}};
