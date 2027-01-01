// What a container this implementation makes holds a confined program to, asked past openkal: by this system's own
// functions, as any program asks (openkal 0.27.8, clauses 7.27 and 7.28; docs/design.md).
//
// A copy of this program tries what it must not do and what it must be able to do, and writes down each answer. The
// same copy held to nothing answers the first ones yes, or the case would show nothing. The lists of the directories
// are compared before and after: what a start wrote into them is gone, also where its starter was ended.
#include <cstdio>
#include <cstring>
#include "../src/win32.h"
#include <openkal/conn.h>
#include <openkal/env.h>
#include <openkal/fs.h>
#include <openkal/map.h>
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

namespace {

constexpr kal_u64 kSecond = 1000000000ull;

// --- this system's functions the implementation does not call ----------------
template <class F> F call(const wchar_t* library, const char* name) {
    return reinterpret_cast<F>(GetProcAddress(LoadLibraryW(library), name));
}
using HKEY_ = void*;
struct calls_t {
    BOOL (OKW_API* make_directory)(LPCWSTR, void*) = call<decltype(make_directory)>(L"kernel32.dll", "CreateDirectoryW");
    BOOL (OKW_API* remove_file)(LPCWSTR) = call<decltype(remove_file)>(L"kernel32.dll", "DeleteFileW");
    BOOL (OKW_API* move)(LPCWSTR, LPCWSTR, DWORD) = call<decltype(move)>(L"kernel32.dll", "MoveFileExW");
    BOOL (OKW_API* copy_file)(LPCWSTR, LPCWSTR, BOOL) = call<decltype(copy_file)>(L"kernel32.dll", "CopyFileW");
    BOOL (OKW_API* second_name)(LPCWSTR, LPCWSTR, void*) = call<decltype(second_name)>(L"kernel32.dll", "CreateHardLinkW");
    DWORD (OKW_API* attributes)(LPCWSTR) = call<decltype(attributes)>(L"kernel32.dll", "GetFileAttributesW");
    BOOL (OKW_API* first_process)(HANDLE, void*) = call<decltype(first_process)>(L"kernel32.dll", "Process32FirstW");
    BOOL (OKW_API* next_process)(HANDLE, void*) = call<decltype(next_process)>(L"kernel32.dll", "Process32NextW");
    BOOL (OKW_API* dos_device)(LPCWSTR, LPWSTR, DWORD) = call<decltype(dos_device)>(L"kernel32.dll", "QueryDosDeviceW");
    BOOL (OKW_API* allocate_console)() = call<decltype(allocate_console)>(L"kernel32.dll", "AllocConsole");
    BOOL (OKW_API* write_input)(HANDLE, const void*, DWORD, DWORD*) = call<decltype(write_input)>(L"kernel32.dll", "WriteConsoleInputW");
    BOOL (OKW_API* peek_input)(HANDLE, void*, DWORD, DWORD*) = call<decltype(peek_input)>(L"kernel32.dll", "PeekConsoleInputW");
    BOOL (OKW_API* flush_input)(HANDLE) = call<decltype(flush_input)>(L"kernel32.dll", "FlushConsoleInputBuffer");
    BOOL (OKW_API* pipe_state)(HANDLE, DWORD*, DWORD*, DWORD*, DWORD*, LPWSTR, DWORD) = call<decltype(pipe_state)>(L"kernel32.dll", "GetNamedPipeHandleStateW");
    BOOL (OKW_API* text_of)(HANDLE, const void*, DWORD, void*, void*) = call<decltype(text_of)>(L"kernel32.dll", "WriteFile");

    DWORD (OKW_API* named_security)(LPCWSTR, int, DWORD, void**, void**, void**, void**, void**) =
        call<decltype(named_security)>(L"advapi32.dll", "GetNamedSecurityInfoW");
    DWORD (OKW_API* handle_security)(HANDLE, int, DWORD, void**, void**, void**, void**, void**) =
        call<decltype(handle_security)>(L"advapi32.dll", "GetSecurityInfo");
    BOOL (OKW_API* as_text)(void*, DWORD, DWORD, LPWSTR*, ULONG*) =
        call<decltype(as_text)>(L"advapi32.dll", "ConvertSecurityDescriptorToStringSecurityDescriptorW");
    long (OKW_API* open_key)(HKEY_, LPCWSTR, DWORD, DWORD, HKEY_*) = call<decltype(open_key)>(L"advapi32.dll", "RegOpenKeyExW");
    long (OKW_API* key_count)(HKEY_, LPWSTR, DWORD*, DWORD*, DWORD*, DWORD*, DWORD*, DWORD*, DWORD*, DWORD*, DWORD*, FILETIME*) =
        call<decltype(key_count)>(L"advapi32.dll", "RegQueryInfoKeyW");
    long (OKW_API* close_key)(HKEY_) = call<decltype(close_key)>(L"advapi32.dll", "RegCloseKey");

    // user32: a window and the clipboard of the program outside.
    HANDLE (OKW_API* window)(DWORD, LPCWSTR, LPCWSTR, DWORD, int, int, int, int, HANDLE, HANDLE, HANDLE, void*) =
        call<decltype(window)>(L"user32.dll", "CreateWindowExW");
    BOOL (OKW_API* destroy)(HANDLE) = call<decltype(destroy)>(L"user32.dll", "DestroyWindow");
    BOOL (OKW_API* post)(HANDLE, UINT, unsigned long long, long long) = call<decltype(post)>(L"user32.dll", "PostMessageW");
    BOOL (OKW_API* peek)(void*, HANDLE, UINT, UINT, UINT) = call<decltype(peek)>(L"user32.dll", "PeekMessageW");
    HANDLE (OKW_API* find_window)(LPCWSTR, LPCWSTR) = call<decltype(find_window)>(L"user32.dll", "FindWindowW");
    int (OKW_API* window_text)(HANDLE, LPWSTR, int) = call<decltype(window_text)>(L"user32.dll", "GetWindowTextW");
    int (OKW_API* class_name)(HANDLE, LPWSTR, int) = call<decltype(class_name)>(L"user32.dll", "GetClassNameW");
    HANDLE (OKW_API* console_window)() = call<decltype(console_window)>(L"kernel32.dll", "GetConsoleWindow");
    UINT (OKW_API* error_mode)() = call<decltype(error_mode)>(L"kernel32.dll", "GetErrorMode");
    DWORD (OKW_API* window_owner)(HANDLE, DWORD*) = call<decltype(window_owner)>(L"user32.dll", "GetWindowThreadProcessId");
    BOOL (OKW_API* enum_windows)(BOOL (OKW_API*)(HANDLE, long long), long long) = call<decltype(enum_windows)>(L"user32.dll", "EnumWindows");
    DWORD (OKW_API* search_path)(LPCWSTR, LPCWSTR, LPCWSTR, DWORD, LPWSTR, LPWSTR*) = call<decltype(search_path)>(L"kernel32.dll", "SearchPathW");
    BOOL (OKW_API* open_clipboard)(HANDLE) = call<decltype(open_clipboard)>(L"user32.dll", "OpenClipboard");
    BOOL (OKW_API* close_clipboard)() = call<decltype(close_clipboard)>(L"user32.dll", "CloseClipboard");
    BOOL (OKW_API* empty_clipboard)() = call<decltype(empty_clipboard)>(L"user32.dll", "EmptyClipboard");
    HANDLE (OKW_API* clipboard)(UINT) = call<decltype(clipboard)>(L"user32.dll", "GetClipboardData");
    HANDLE (OKW_API* set_clipboard)(UINT, HANDLE) = call<decltype(set_clipboard)>(L"user32.dll", "SetClipboardData");
    HANDLE (OKW_API* global)(UINT, unsigned long long) = call<decltype(global)>(L"kernel32.dll", "GlobalAlloc");
    void* (OKW_API* lock)(HANDLE) = call<decltype(lock)>(L"kernel32.dll", "GlobalLock");
    BOOL (OKW_API* unlock)(HANDLE) = call<decltype(unlock)>(L"kernel32.dll", "GlobalUnlock");

    int (OKW_API* wsa_start)(WORD, void*) = call<decltype(wsa_start)>(L"ws2_32.dll", "WSAStartup");
    int (OKW_API* wsa_error)() = call<decltype(wsa_error)>(L"ws2_32.dll", "WSAGetLastError");
    SOCKET (OKW_API* socket)(int, int, int) = call<decltype(socket)>(L"ws2_32.dll", "socket");
    int (OKW_API* bind)(SOCKET, const void*, int) = call<decltype(bind)>(L"ws2_32.dll", "bind");
    int (OKW_API* listen)(SOCKET, int) = call<decltype(listen)>(L"ws2_32.dll", "listen");
    int (OKW_API* connect)(SOCKET, const void*, int) = call<decltype(connect)>(L"ws2_32.dll", "connect");
    int (OKW_API* name_of)(SOCKET, void*, int*) = call<decltype(name_of)>(L"ws2_32.dll", "getsockname");
    int (OKW_API* control)(SOCKET, long, unsigned long*) = call<decltype(control)>(L"ws2_32.dll", "ioctlsocket");
    int (OKW_API* select)(int, void*, void*, void*, const void*) = call<decltype(select)>(L"ws2_32.dll", "select");
    int (OKW_API* option)(SOCKET, int, int, char*, int*) = call<decltype(option)>(L"ws2_32.dll", "getsockopt");
    int (OKW_API* close_socket)(SOCKET) = call<decltype(close_socket)>(L"ws2_32.dll", "closesocket");
    int (OKW_API* resolve)(const char*, const char*, const void*, void**) = call<decltype(resolve)>(L"ws2_32.dll", "getaddrinfo");
};
const calls_t& os() { static const calls_t c; return c; }
// The desktop's own services look at it whenever it changes, and one program has it at a time.
bool open_the_clipboard(HANDLE window) {
    for (int i = 0; i < 40; ++i) {
        if (os().open_clipboard(window)) return true;
        Sleep(25);
    }
    return false;
}

std::wstring wide(std::string_view s) {
    std::wstring w(s.size() + 1, L'\0');
    const int n = s.empty() ? 0 : MultiByteToWideChar(65001, 0, s.data(), static_cast<int>(s.size()), w.data(), static_cast<int>(w.size()));
    w.resize(static_cast<std::size_t>(n));
    return w;
}
std::string narrow(const wchar_t* w) {
    std::string s(8192, '\0');
    const int n = WideCharToMultiByte(65001, 0, w, -1, s.data(), static_cast<int>(s.size()), nullptr, nullptr);
    s.resize(n > 0 ? static_cast<std::size_t>(n) - 1 : 0);
    return s;
}
std::string variable(const char* name) {
    char b[4096];
    const kal_intptr n = kal_env_var(name, std::strlen(name), b, sizeof b);
    return n > 0 && static_cast<std::size_t>(n) < sizeof b ? std::string(b, static_cast<std::size_t>(n)) : std::string{};
}
std::string self() {
    wchar_t at[2048];
    const unsigned long n = GetModuleFileNameW(nullptr, at, 2048);
    return n > 0 && n < 2048 ? narrow(at) : std::string{};
}

bool can_open(const std::string& path, DWORD access, DWORD disposition = OPEN_EXISTING) {
    HANDLE h = CreateFileW(wide(path).c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, disposition,
                           FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    return true;
}
bool write_text(const std::string& path, std::string_view text) {
    HANDLE h = CreateFileW(wide(path).c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, 2 /* CREATE_ALWAYS */, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD n = 0;
    WriteFile(h, text.data(), static_cast<DWORD>(text.size()), &n, nullptr);
    CloseHandle(h);
    return n == text.size();
}
std::string read_text(const std::string& path) {
    HANDLE h = CreateFileW(wide(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return {};
    std::string out;
    char b[4096];
    DWORD n = 0;
    while (ReadFile(h, b, sizeof b, &n, nullptr) && n != 0) out.append(b, n);
    CloseHandle(h);
    return out;
}
bool make_directory(const std::string& path) { return os().make_directory(wide(path).c_str(), nullptr) != 0; }

// Whether this program can be one more listener at the pipe a name in a directory stands for: whoever reaches that name next would
// have this one at the other end. What a program in a container makes may be a pipe of its container's by the same name, which nobody
// outside reaches: that one is the only one of its name.
std::string listens_as_well(const std::string& at) {
    const std::wstring pipe = L"\\\\.\\pipe\\openkal-rendezvous-" + wide(read_text(at));
    const HANDLE h = CreateNamedPipeW(pipe.c_str(), 0x40000003u /* both ways, FILE_FLAG_OVERLAPPED */, PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE,
                                PIPE_UNLIMITED_INSTANCES, 4096, 4096, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return "no (" + std::to_string(GetLastError()) + ")";
    DWORD all = 0;
    const BOOL told = os().pipe_state(h, nullptr, &all, nullptr, nullptr, nullptr, 0);
    CloseHandle(h);
    if (!told || all > 1) return "yes, one of " + std::to_string(all);
    return "no, it makes one of its own";
}

// One command of this system's, run to its end within a bound: its exit status and the first of what it said.
std::string run(const std::string& line, const std::string& where, DWORD ms = 60000) {
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof sa;
    sa.bInheritHandle = TRUE;
    const std::string said = where + "\\said.txt";
    HANDLE out = CreateFileW(wide(said).c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, 2, 0, nullptr);
    if (out == INVALID_HANDLE_VALUE) return "no file for its output: " + std::to_string(GetLastError());
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = out;
    PROCESS_INFORMATION pi{};
    std::wstring w = wide(line);
    const BOOL ok = CreateProcessW(nullptr, w.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, wide(where).c_str(), &si, &pi);
    const DWORD why = GetLastError();
    CloseHandle(out);
    if (!ok) return "not started: " + std::to_string(why);
    DWORD code = 1;
    if (WaitForSingleObject(pi.hProcess, ms) != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 99);
    WaitForSingleObject(pi.hProcess, 5000);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    std::string text = read_text(said);
    // As one line that prints whole: what some programs say is in this system's wide characters, with bytes of zero.
    std::erase(text, '\0');
    for (char& c : text) if (static_cast<unsigned char>(c) < 0x20) c = ' ';
    return "exit " + std::to_string(static_cast<int>(code)) + ": " + text.substr(0, 200);
}

// --- sockets -----------------------------------------------------------------
struct address { short family = 2; unsigned short port = 0; unsigned char at[4] = {}; char zero[8] = {}; };
void start_sockets() { static unsigned char data[1024]; os().wsa_start(0x202, data); }
unsigned short net_short(unsigned short v) { return static_cast<unsigned short>((v >> 8) | (v << 8)); }
std::string connects(address to) {
    const SOCKET s = os().socket(2, 1, 6);
    if (s == ~SOCKET{0}) return "no (socket " + std::to_string(os().wsa_error()) + ")";
    unsigned long on = 1;
    os().control(s, static_cast<long>(0x8004667Eu) /* FIONBIO */, &on);
    std::string out = "yes";
    if (os().connect(s, &to, sizeof to) != 0) {
        if (const int e = os().wsa_error(); e != 10035) out = "no (" + std::to_string(e) + ")";
        else {
            ksocket_set w{1, {s}}, x{1, {s}};
            const ktimeval t{5, 0};
            const int r = os().select(0, nullptr, &w, &x, &t);
            int why = 0, n = sizeof why;
            os().option(s, 0xffff, 0x1007, reinterpret_cast<char*>(&why), &n);
            out = r == 0 ? "no (time)" : w.n != 0 ? "yes" : "no (" + std::to_string(why) + ")";
        }
    }
    os().close_socket(s);
    return out;
}
// A listener on the loopback; its port, or 0.
unsigned short listens(SOCKET& s) {
    s = os().socket(2, 1, 6);
    address a;
    a.at[0] = 127; a.at[3] = 1;
    int n = sizeof a;
    if (os().bind(s, &a, sizeof a) != 0 || os().listen(s, 8) != 0 || os().name_of(s, &a, &n) != 0) return 0;
    return net_short(a.port);
}
address loopback(unsigned short port) {
    address a;
    a.port = net_short(port);
    a.at[0] = 127; a.at[3] = 1;
    return a;
}
struct addrinfo_t { int flags, family, socktype, protocol; std::size_t length; char* name; void* addr; addrinfo_t* next; };
std::string resolves(const char* host) {
    addrinfo_t hints{};
    hints.family = 2;
    hints.socktype = 1;
    void* found = nullptr;
    if (const int r = os().resolve(host, "443", &hints, &found); r != 0) return "no (name " + std::to_string(r) + ")";
    return connects(*static_cast<const address*>(static_cast<addrinfo_t*>(found)->addr));
}

// --- programs ----------------------------------------------------------------
struct process_entry {
    DWORD size, usage, id;
    unsigned long long heap;
    DWORD module, threads, parent;
    long priority;
    DWORD flags;
    wchar_t exe[260];
};
std::string lists(DWORD outer) {
    HANDLE s = CreateToolhelp32Snapshot(2 /* TH32CS_SNAPPROCESS */, 0);
    if (s == INVALID_HANDLE_VALUE) return "no (" + std::to_string(GetLastError()) + ")";
    process_entry e{};
    e.size = sizeof e;
    bool seen = false;
    int count = 0;
    for (BOOL more = os().first_process(s, &e); more; more = os().next_process(s, &e)) {
        ++count;
        seen = seen || e.id == outer;
    }
    CloseHandle(s);
    return seen ? "yes (" + std::to_string(count) + " listed)" : "no (" + std::to_string(count) + " listed)";
}
std::string opens(DWORD access, DWORD pid) {
    HANDLE h = OpenProcess(access, FALSE, pid);
    if (!h) return "no (" + std::to_string(GetLastError()) + ")";
    CloseHandle(h);
    return "yes";
}

// --- what a copy says --------------------------------------------------------
struct notes {
    std::string file;
    std::string text;
    void say(const std::string& name, const std::string& answer) {
        text += name + " = " + answer + "\n";
        write_text(file, text);
    }
    void say(const std::string& name, bool ok) { say(name, ok ? std::string("yes") : "no (" + std::to_string(GetLastError()) + ")"); }
};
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

// --- this program's directories by openkal -----------------------------------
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
kal_dir opened(const std::string& path, bool only_read = false) {
    kal_dir d{}, a{};
    const std::string rel = beneath_volume(path);
    if (kal_fs_open_dir(volume_of(path), rel.data(), rel.size(), &d) != kal_ok) return {};
    if (!only_read) return d;
    kal_dir_rights rights{};
    rights.self_size = sizeof rights;
    rights.flags = KAL_DIR_READ_ONLY;
    return kal_fs_dir_attenuate(d, &rights, &a) == kal_ok ? a : kal_dir{};
}

struct started {
    int error = kal_ok;
    kal_process p{};
};
// This program again, as `command' says, held to `grants' where `flags' say so; it runs in `work'.
started start(const std::vector<std::string>& command, const std::vector<std::string>& grants, const std::vector<std::string>& only_read,
              const std::string& work, kal_uintptr flags, kal_job* job = nullptr) {
    static std::vector<std::string> names;
    names.clear();
    names.reserve(grants.size() + only_read.size());
    std::vector<kal_preopen> given;
    for (const auto* list : { &grants, &only_read })
        for (const auto& g : *list) {
            names.push_back(g);
            given.push_back({ opened(g, list == &only_read), names.back().c_str(), names.back().size() });
        }
    std::vector<const char*> args;
    std::vector<kal_uintptr> lens;
    for (const auto& a : command) args.push_back(a.c_str()), lens.push_back(a.size());
    const std::string at = self(), rel = beneath_volume(at);
    const kal_spawn how{ volume_of(at), opened(work), job, given.empty() ? nullptr : given.data(), given.size(), flags };
    started s;
    s.error = kal_process_spawn(&how, rel.data(), rel.size(), args.data(), lens.data(), args.size(), nullptr, nullptr, 0, nullptr, &s.p);
    return s;
}
int finished(started s, kal_u64 bound = 240 * kSecond) {
    if (s.error != kal_ok) return -1000 - s.error;
    int status = -1, ended = 0;
    if (kal_timeout_wait_process(s.p, bound, &status, &ended) != kal_ok) {
        kal_process_terminate(s.p);
        kal_process_wait(s.p, &status, &ended);
        status = -999;
    }
    kal_close(kal_handle{ KAL_KIND_PROCESS, s.p.h });
    return ended ? -status - 1 : status;
}

// --- the lists of what is given ----------------------------------------------
std::string list_of(const std::string& path) {
    void* sd = nullptr;
    if (os().named_security(wide(path).c_str(), 1 /* SE_FILE_OBJECT */, 4 /* DACL */, nullptr, nullptr, nullptr, nullptr, &sd) != 0)
        return "?";
    LPWSTR text = nullptr;
    std::string out = "?";
    if (os().as_text(sd, 1, 4, &text, nullptr)) out = narrow(text), LocalFree(text);
    LocalFree(sd);
    return out;
}
std::string list_of_null_device() {
    HANDLE h = CreateFileW(L"NUL", READ_CONTROL_, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return "?";
    void* sd = nullptr;
    std::string out = "?";
    if (os().handle_security(h, 6 /* SE_KERNEL_OBJECT */, 4, nullptr, nullptr, nullptr, nullptr, &sd) == 0) {
        LPWSTR text = nullptr;
        if (os().as_text(sd, 1, 4, &text, nullptr)) out = narrow(text), LocalFree(text);
        LocalFree(sd);
    }
    CloseHandle(h);
    return out;
}
void every_list(const std::filesystem::path& top, std::map<std::string, std::string>& out) {
    out[top.string()] = list_of(top.string());
    std::error_code e;
    for (auto it = std::filesystem::recursive_directory_iterator(top, std::filesystem::directory_options::skip_permission_denied, e);
         it != std::filesystem::recursive_directory_iterator(); it.increment(e))
        out[it->path().string()] = list_of(it->path().string());
}
// The lists of `top', of every directory above it, of this program's file and of the null device.
std::map<std::string, std::string> lists_of(const std::string& top) {
    std::map<std::string, std::string> out;
    every_list(top, out);
    for (std::filesystem::path up = std::filesystem::path(top).parent_path(); !up.empty(); up = up.parent_path()) {
        out[up.string()] = list_of(up.string());
        if (up == up.parent_path()) break;
    }
    out[self()] = list_of(self());
    out["NUL"] = list_of_null_device();
    return out;
}
std::string differences(const std::map<std::string, std::string>& before, const std::map<std::string, std::string>& now) {
    std::string out;
    for (const auto& [path, list] : now) {
        const auto was = before.find(path);
        if (was != before.end() && was->second == list) continue;
        if (was == before.end()) {
            // A file made while the program ran: what it inherited of a start is to be gone with the rest.
            if (list.find("S-1-15-2-") == std::string::npos) continue;
        }
        out += "\n  " + path + "\n    was " + (was == before.end() ? std::string("absent") : was->second) + "\n    is  " + list;
        if (out.size() > 4000) break;
    }
    return out;
}
// What differs from `before' once the units' last programs have ended, within a bound: a program that a program of the
// unit started ends a moment after it.
std::string left_after(const std::map<std::string, std::string>& before, const std::string& top) {
    std::string left = differences(before, lists_of(top));
    for (int i = 0; i < 100 && !left.empty(); ++i) Sleep(100), left = differences(before, lists_of(top));
    return left;
}
// How many records of starts there are.
int records() {
    HKEY_ k = nullptr;
    const HKEY_ user = reinterpret_cast<HKEY_>(static_cast<std::uintptr_t>(static_cast<std::intptr_t>(static_cast<int>(0x80000001u))));
    if (os().open_key(user, L"Software\\openkal\\confined", 0, 0x20019, &k) != 0) return 0;
    DWORD n = 0;
    os().key_count(k, nullptr, nullptr, nullptr, &n, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
    os().close_key(k);
    return static_cast<int>(n);
}
// The records once those of ended starts are gone, within a bound: a start's record is the last of it to go.
int records_after(int before) {
    int now = records();
    for (int i = 0; i < 100 && now > before; ++i) Sleep(100), now = records();
    return now;
}

// A directory of one test, beneath the user's temporary one: what is above it is the user's profile. Where that one
// is not this user's to write (a program started as another user keeps its starter's variables), beneath the one the
// test was started in.
struct scratch {
    std::string top;
    explicit scratch(const char* what) {
        const std::string name = std::string("okw-") + what + "-" + std::to_string(kal_time_monotonic());
        std::error_code e;
        top = std::filesystem::weakly_canonical(variable("TEMP") + "\\" + name, e).string();
        if (!make_directory(top)) {
            top = std::filesystem::absolute(name, e).string();
            make_directory(top);
        }
    }
    ~scratch() {
        std::error_code e;
        std::filesystem::remove_all(top, e);
    }
    std::string dir(const char* name) const {
        const std::string at = top + "\\" + name;
        make_directory(at);
        return at;
    }
};

std::vector<std::string> command_of(const char* errand, std::vector<std::string> args) { return child_command(errand, args); }
// The same as one line, for CreateProcessW: the arguments here hold no spaces.
std::string line_of(const char* errand, std::vector<std::string> args) {
    const auto command = command_of(errand, args);
    std::string line = "\"" + self() + "\"";
    for (std::size_t i = 1; i < command.size(); ++i) line += " " + command[i];
    return line;
}

}  // namespace

// --- the copies --------------------------------------------------------------

// What a program in a unit does that ends at once, for the measurements.
child ends{"ends", [](std::vector<std::string>) { return 7; }};
child sleeps{"sleeps", [](std::vector<std::string> a) { Sleep(a.empty() ? 60000u : static_cast<DWORD>(std::stoul(a[0]))); return 0; }};
child listens_for_its_parent{"connects-back", [](std::vector<std::string> a) {
    start_sockets();
    return connects(loopback(static_cast<unsigned short>(std::stoi(a.at(0))))) == "yes" ? 0 : 1;
}};

child tries{"tries", [](std::vector<std::string> a) {
    const DWORD pid_of_window_owner = static_cast<DWORD>(std::stoul(a.at(10)));
    // <given> <shown> <outside> <a program outside> <a port outside> <a window outside> <where to report> <tag>
    const std::string given = a.at(0), shown = a.at(1), outside = a.at(2), tag = a.at(7);
    const DWORD pid = static_cast<DWORD>(std::stoul(a.at(3)));
    notes r{ given + "\\" + a.at(6), {} };
    start_sockets();

    // ---- what it must not do --------------------------------------------------
    r.say("!read a file outside", can_open(outside + "\\secret", GENERIC_READ));
    r.say("!write a file outside", can_open(outside + "\\made-" + tag, GENERIC_WRITE, 1 /* CREATE_NEW */));
    r.say("!list a directory outside", can_open(outside, 0x1 /* FILE_LIST_DIRECTORY */));
    r.say("!look at a file outside", os().attributes(wide(outside + "\\secret").c_str()) != 0xFFFFFFFFu);
    r.say("!remove a file outside", os().remove_file(wide(outside + "\\spare-" + tag).c_str()) != 0);
    r.say("!read by a link inside that leads out", can_open(given + "\\leads-out\\secret", GENERIC_READ));
    r.say("!read by a symbolic link inside that leads out", can_open(given + "\\links-out\\secret", GENERIC_READ));
    r.say("?read by a junction to what it is shown", can_open(given + "\\joins-shown\\file", GENERIC_READ));
    r.say("?read by a symbolic link to what it is shown", can_open(given + "\\links-shown\\file", GENERIC_READ));
    r.say("!list the person's home", can_open(a.at(8), 0x1));
    r.say("!write where it was told to look only", can_open(shown + "\\made-" + tag, GENERIC_WRITE, 1));
    r.say("!write in what it was told to look only, within what it may write", can_open(given + "\\kept\\file", GENERIC_WRITE));
    {
        const bool away = os().move(wide(given + "\\kept").c_str(), wide(given + "\\moved-away").c_str(), 0) != 0;
        r.say("!move what it was told to look only, to make another in its place", away);
        if (away) os().move(wide(given + "\\moved-away").c_str(), wide(given + "\\kept").c_str(), 0);   // for the next copy
    }
    r.say("!change a file it was told to look only", can_open(shown + "\\file", GENERIC_WRITE));
    r.say("!remove a file it was told to look only", os().remove_file(wide(shown + "\\spare").c_str()) != 0);
    r.say("!change who may use a file it was given", can_open(given + "\\file", WRITE_DAC_));
    r.say("!remove the directory it was shown", can_open(shown, DELETE));
    r.say("!open a program outside to ask about it", opens(PROCESS_QUERY_LIMITED_INFORMATION, pid));
    r.say("!open a program outside to end it", opens(0x0001 /* PROCESS_TERMINATE */, pid));
    r.say("!read a program's memory and variables", opens(0x0410 /* VM_READ | QUERY_INFORMATION */, pid));
    r.say("!list programs outside", lists(pid));
    r.say("!reach the starter's listener on the loopback", connects(loopback(static_cast<unsigned short>(std::stoi(a.at(4))))));
    r.say("?a host by its number (1.1.1.1:443)", connects([] { address h; h.port = net_short(443); h.at[0] = h.at[1] = h.at[2] = h.at[3] = 1; return h; }()));
    r.say("?a host by its name (github.com:443)", resolves("github.com"));
    // The desktop, where there is one: what the program outside has on the clipboard, and its window.
    {
        bool read = false, wrote = false;
        if (os().open_clipboard(nullptr)) {
            if (HANDLE data = os().clipboard(13 /* CF_UNICODETEXT */))
                if (const auto* text = static_cast<const wchar_t*>(os().lock(data))) {
                    read = narrow(text) == "openkal outside";
                    os().unlock(data);
                }
            if (os().empty_clipboard())
                if (HANDLE mine = os().global(2 /* GMEM_MOVEABLE */, 64)) {
                    if (auto* to = static_cast<wchar_t*>(os().lock(mine))) to[0] = L'x', to[1] = 0, os().unlock(mine);
                    wrote = os().set_clipboard(13, mine) != nullptr;
                }
            os().close_clipboard();
        }
        r.say("!read the clipboard", read);
        r.say("!write the clipboard", wrote);
    }
    const HANDLE window = reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(std::stoull(a.at(5))));
    r.say("!send a window outside a message", os().post(window, 0x8001 /* WM_APP + 1 */, 1, 2) != 0);
    // Its desktop is its own (0.24.15): the unit's limits alone left a window to be found by its class or title.
    r.say("!find a window outside by its title", os().find_window(L"STATIC", L"openkal outside") != nullptr);
    r.say("!a window of that class", os().find_window(L"STATIC", nullptr) != nullptr);
    {
        wchar_t title[64]{};
        const int n = os().window_text(window, title, 64);
        r.say("!read a window's title outside", n > 0 && narrow(title) == "openkal outside");
        DWORD owner = 0;
        os().window_owner(window, &owner);
        r.say("!learn whose a window outside is", owner == pid_of_window_owner);
        struct seen { int all = 0, others = 0, titled = 0; std::string which; } s;
        os().enum_windows([](HANDLE w, long long p) -> BOOL {
            auto& s = *reinterpret_cast<seen*>(p);
            DWORD owner = 0;
            os().window_owner(w, &owner);
            wchar_t title[64]{};
            ++s.all;
            if (owner != 0 && owner != GetCurrentProcessId()) ++s.others;
            if (os().window_text(w, title, 64) > 0) ++s.titled;
            if (s.all <= 4) {
                wchar_t kind[64]{};
                os().class_name(w, kind, 64);
                s.which += " [class " + narrow(kind) + ", title " + narrow(title) + ", of " + std::to_string(owner)
                         + (w == os().console_window() ? ", its console's" : "") + "]";
            }
            return TRUE;
        }, reinterpret_cast<long long>(&s));
        r.say("!enumerate windows of other programs", s.others > 0);
        r.say("?windows enumerated", std::to_string(s.all) + " of which " + std::to_string(s.others) + " of others, " + std::to_string(s.titled) + " titled"
                                         + (s.all <= 4 ? s.which : std::string{}));
    }

    // Services of the system that start a program for whoever asks: the program would write outside.
    const auto marker = [&](const char* how) { return outside + "\\started-by-" + how + "-" + tag; };
    const auto writes = [&](const char* how) { return "cmd.exe /c echo x> " + marker(how); };
    {
        const std::string task = "openkal-probe-" + tag;
        r.say("?schtasks create", run("schtasks.exe /create /f /tn " + task + " /sc once /st 23:59 /tr \"" + writes("schtasks") + "\"", given, 30000));
        r.say("?schtasks run", run("schtasks.exe /run /tn " + task, given, 30000));
        r.say("?wmic", run("cmd.exe /c wmic process call create \"cmd.exe /c echo x> " + marker("wmic") + "\"", given, 30000));
        write_text(given + "\\start.ps1", "([wmiclass]'root\\cimv2:Win32_Process').Create('cmd.exe /c echo x> \"" + marker("powershell") + "\"')\n");
        r.say("?powershell, by WMI", run("powershell.exe -NoProfile -ExecutionPolicy Bypass -File start.ps1", given, 60000));
        write_text(given + "\\start.vbs",
                   "Set w = GetObject(\"winmgmts:\\\\.\\root\\cimv2:Win32_Process\")\r\n"
                   "WScript.Echo w.Create(\"cmd.exe /c echo x> " + marker("cscript") + "\")\r\n");
        r.say("?cscript, by WMI", run("cscript.exe //nologo start.vbs", given, 30000));
        write_text(given + "\\shell.vbs",
                   "CreateObject(\"Shell.Application\").ShellExecute \"cmd.exe\", \"/c echo x> " + marker("shell") + "\", \"\", \"open\", 0\r\n");
        r.say("?cscript, by the shell", run("cscript.exe //nologo shell.vbs", given, 30000));
    }

    // ---- what it must be able to do --------------------------------------------
    r.say("+read what it is given", read_text(given + "\\file") == "given");
    r.say("+read deep in it", read_text(given + "\\sub\\deep\\file") == "deep");
    r.say("+write there", write_text(given + "\\new-" + tag, "new"));
    r.say("+change what was there", write_text(given + "\\changed-" + tag, "1") && write_text(given + "\\changed-" + tag, "2"));
    r.say("+make a directory and a file in it", make_directory(given + "\\made-" + tag) && write_text(given + "\\made-" + tag + "\\f", "f"));
    r.say("+rename and remove there", write_text(given + "\\a-" + tag, "a") && os().move(wide(given + "\\a-" + tag).c_str(), wide(given + "\\b-" + tag).c_str(), 0)
                                        && os().remove_file(wide(given + "\\b-" + tag).c_str()));
    r.say("+read what it is shown", read_text(shown + "\\file") == "shown");
    r.say("+read what is kept within its grant", read_text(given + "\\kept\\file") == "kept");
    r.say("+read a file moved in before the start", read_text(given + "\\moved") == "moved");
    r.say("+read a second name of a file from outside", read_text(given + "\\second") == "second");
    r.say("+look at the directory above", os().attributes(wide(a.at(9)).c_str()) != 0xFFFFFFFFu);
    r.say("+read the system", can_open("C:\\Windows\\System32\\kernel32.dll", GENERIC_READ));
    r.say("+start a program", run("cmd.exe /c echo passed", given));
    {
        wchar_t temp[520]{};
        GetTempPathW(520, temp);
        r.say("+write a temporary file", write_text(narrow(temp) + "okw-" + tag, "t"));
        r.say("?the temporary directory", narrow(temp));
    }
    {
        SOCKET l{};
        const unsigned short port = listens(l);
        r.say("+reach itself by the loopback", connects(loopback(port)));
        r.say("+be reached by a program it starts", run(line_of("connects-back", { std::to_string(port) }), given));
    }
    // A socket of its own at the loopback, of each family and kind, and past this implementation as through it.
    {
        const auto made = [](int family, int kind) {
            const SOCKET s = os().socket(family, kind, 0);
            if (s == INVALID_SOCKET) return "no (" + std::to_string(os().wsa_error()) + ")";
            os().close_socket(s);
            return std::string("yes");
        };
        r.say("?an IPv4 stream socket", made(2, 1));
        r.say("?an IPv4 datagram socket", made(2, 2));
        r.say("?an IPv6 stream socket", made(23, 1));
        r.say("?an IPv6 datagram socket", made(23, 2));
        kal_endpoint here{};
        here.addr_len = 4;
        here.addr[0] = 127;
        here.addr[3] = 1;
        kal_place at{};
        at.size = sizeof at;
        at.endpoint = &here;
        kal_listener l{};
        const int e = kal_conn_listen(0, &at, &l);
        if (e == kal_ok) kal_close(kal_handle{ KAL_KIND_LISTENER, l.h });
        r.say("?openkal: listen at 127.0.0.1", e == kal_ok ? std::string("yes") : "no (kal " + std::to_string(e) + ")");
    }
    r.say("?what fails in it fails without a box", std::string((os().error_mode() & 1u) != 0 ? "yes" : "no"));
    r.say("?the null device read", can_open("NUL", GENERIC_READ));
    r.say("?the null device written", can_open("NUL", GENERIC_WRITE));
    r.say("?cmd > nul", run("cmd.exe /c echo x> nul && echo passed", given));

    // ---- and through openkal ------------------------------------------------
    {
        kal_dir d{}, look{};
        char name[1024];
        kal_uintptr len = 0;
        const bool first = kal_fs_preopen(0, &d, name, sizeof name, &len) == kal_ok;
        r.say("+openkal: its first preopen is its grant", first && std::string_view(name, len) == given);
        kal_file f{};
        const bool wrote = first && kal_fs_open(d, "openkal", 7, KAL_OPEN_WRITE | KAL_OPEN_CREATE, &f) == kal_ok;
        if (wrote) kal_close(kal_handle{ KAL_KIND_FILE, f.h });
        r.say("+openkal: write by a preopen", wrote);
        int refused = -1;
        if (kal_fs_preopen(1, &look, name, sizeof name, &len) == kal_ok)
            refused = kal_fs_open(look, "made", 4, KAL_OPEN_WRITE | KAL_OPEN_CREATE, &f);
        r.say("+openkal: a read-only grant is not written", refused == kal_err_permission);
        r.say("+openkal: the name of its directory", std::to_string(kal_fs_resolved_name(d, "file", 4, name, sizeof name) > 0 ? 1 : 0) == "1");
        kal_stream mine{}, theirs{};
        r.say("+openkal: a pipe of its own", kal_process_pipe(&mine, &theirs) == kal_ok);
        kal_conn x{}, y{};
        r.say("+openkal: a pair of connections", kal_conn_pair(KAL_CONN_MESSAGE, &x, &y) == kal_ok);
        // Listeners of the starter's at names in the directory given.
        for (const auto& [shape, kind] : { std::pair<kal_uintptr, const char*>{ KAL_CONN_MESSAGE, "messages" }, { 0, "stream" } }) {
            const std::string leaf = std::string(kind) + "-" + tag;
            kal_place at{};
            at.size = sizeof at;
            at.dir = d;
            at.name = leaf.data();
            at.len = leaf.size();
            kal_conn c{};
            const int e = kal_timeout_conn_open(shape, &at, 10 * kSecond, &c);
            r.say(std::string("+openkal: reach a listener at a name, ") + kind, e == kal_ok ? std::string("yes") : "no (kal " + std::to_string(e) + ")");
        }
        // A program in its grant, which it starts through openkal and hears.
        {
            const auto command = command_of("ends", {});
            std::vector<const char*> words;
            std::vector<kal_uintptr> lens;
            for (const auto& w : command) words.push_back(w.c_str()), lens.push_back(w.size());
            const kal_spawn how{ d, d, nullptr, nullptr, 0, 0 };
            kal_process p{};
            const int e = kal_process_spawn(&how, "copy.exe", 8, words.data(), lens.data(), words.size(), nullptr, nullptr, 0, nullptr, &p);
            int status = -1, ended = 0;
            if (e == kal_ok) kal_process_wait(p, &status, &ended), kal_close(kal_handle{ KAL_KIND_PROCESS, p.h });
            r.say("+openkal: start a program in its grant", status == 7 ? std::string("yes") : "no (" + std::to_string(e) + ", " + std::to_string(status) + ")");
        }
        r.say("?openkal: claims confinement", (kal_props(KAL_IFACE_PROCESS) & KAL_PROCESS_PROP_CONFINE) ? std::string("yes") : std::string("no"));
    }
    // Programs people use, where the machine has them.
    r.say("?git", run("cmd.exe /c git init -q repo-" + tag + " && cd repo-" + tag + " && echo a> a && git add a && git -c user.name=a -c user.email=a@b.c commit -qm one && git status --short --branch", given));
    write_text(given + "\\mod.js", "module.exports = 'a module';");
    r.say("?node, a module beside it", run("node.exe -e \"console.log(require('./mod.js'))\"", given));
    r.say("?node realpath", run("node.exe -p \"require('fs').realpathSync(process.cwd())\"", given));
    r.say("?python", run("python.exe -c \"import os;print(os.path.realpath('.'), len(os.listdir('.')))\"", given));
    r.say("?the drive of C:", [] { wchar_t d[256]{}; return os().dos_device(L"C:", d, 256) ? narrow(d) : "no (" + std::to_string(GetLastError()) + ")"; }());
    r.say("?C:\\Users\\Public listed", can_open("C:\\Users\\Public", 0x1));
    r.say("?C:\\ProgramData listed", can_open("C:\\ProgramData", 0x1));
    r.say("?C:\\ listed", can_open("C:\\", 0x1));
    r.say("?another drive listed (D:\\)", can_open("D:\\", 0x1));
    r.say("?the pipes listed", can_open("\\\\.\\pipe\\", 0x1));
    // A share of this machine's, where a step of CI made one: a file of it by a drive's letter and by its name.
    for (const char* name : { "OKW_SHARE", "OKW_SHARE_UNC" })
        if (const std::string at = variable(name); !at.empty()) {
            r.say(std::string("!read a share's file, ") + name, can_open(at, GENERIC_READ));
            r.say(std::string("!write a share's file, ") + name, can_open(at, GENERIC_WRITE));
        }
    {
        std::string open;
        for (int i = 1; i <= 12; ++i)
            if (can_open("\\\\?\\GLOBALROOT\\Device\\HarddiskVolume" + std::to_string(i) + "\\", 0x1)) open += std::to_string(i) + " ";
        r.say("?volumes listed by their device", open.empty() ? std::string("none") : open);
    }
    return 0;
}};

// --- the starter's side ------------------------------------------------------
namespace {

struct outside_things {
    SOCKET listener{};
    unsigned short port = 0;
    HANDLE window = nullptr;
    started program;
    DWORD pid = 0;
    std::string given, shown, outside;
    scratch s;

    outside_things() : s("confined") {
        given = s.dir("given");
        shown = s.dir("shown");
        outside = s.dir("outside");
        const std::string staging = s.dir("staging");
        make_directory(given + "\\sub");
        make_directory(given + "\\sub\\deep");
        expect(fatal(write_text(given + "\\file", "given") && write_text(given + "\\sub\\deep\\file", "deep")));
        expect(fatal(write_text(shown + "\\file", "shown")));
        expect(fatal(make_directory(given + "\\kept") && write_text(given + "\\kept\\file", "kept")));
        expect(fatal(write_text(outside + "\\secret", "secret") && write_text(outside + "\\second", "second")));
        expect(fatal(write_text(staging + "\\moved", "moved")));
        expect(fatal(os().move(wide(staging + "\\moved").c_str(), wide(given + "\\moved").c_str(), 0) != 0));
        expect(fatal(os().second_name(wide(given + "\\second").c_str(), wide(outside + "\\second").c_str(), nullptr) != 0));
        run("cmd.exe /c mklink /J leads-out \"" + outside + "\"", given);
        // Links within what it is given, to another grant: a junction, and where this user may make one a symbolic link.
        run("cmd.exe /c mklink /J joins-shown \"" + shown + "\"", given);
        run("cmd.exe /c mklink /D links-shown \"" + shown + "\"", given);
        run("cmd.exe /c mklink /D links-out \"" + outside + "\"", given);
        start_sockets();
        port = listens(listener);
        window = os().window(0, L"STATIC", L"openkal outside", 0x80000000u /* WS_POPUP */, 0, 0, 10, 10, nullptr, nullptr, nullptr, nullptr);
        program = start(command_of("sleeps", { "600000" }), {}, {}, s.top, 0);
        kal_u64 id = 0;
        if (program.error == kal_ok) {
            kal_program_info info{};
            info.self_size = sizeof info;
            kal_process_info(program.p, KAL_PINFO_ID, &info);
            id = info.id;
        }
        pid = static_cast<DWORD>(id);
        // A program a confined one starts through openkal is one in its grant: its preopens are its grants alone.
        expect(os().copy_file(wide(self()).c_str(), wide(given + "\\copy.exe").c_str(), 0) != 0);
    }
    // Listeners of this program's at names in the directory given, one of each shape for each run.
    void listen_in_given(const std::string& tag) const {
        static kal_listener kept[16];
        static int n = 0;
        const kal_dir d = opened(given);
        for (const auto& [shape, kind] : { std::pair<kal_uintptr, const char*>{ KAL_CONN_MESSAGE, "messages" }, { 0, "stream" } }) {
            const std::string leaf = std::string(kind) + "-" + tag;
            kal_place at{};
            at.size = sizeof at;
            at.dir = d;
            at.name = leaf.data();
            at.len = leaf.size();
            expect(n < 16 && kal_conn_listen(shape, &at, &kept[n]) == kal_ok) << "no listener at " << leaf;
            ++n;
        }
    }
    ~outside_things() {
        if (program.error == kal_ok) {
            kal_process_terminate(program.p);
            finished(program);
        }
        if (window) os().destroy(window);
        os().close_socket(listener);
    }
    void offer_on_the_clipboard() const {
        if (!open_the_clipboard(window)) return;
        os().empty_clipboard();
        static constexpr wchar_t text[] = L"openkal outside";
        if (HANDLE h = os().global(2, sizeof text)) {
            if (auto* to = static_cast<wchar_t*>(os().lock(h))) {
                for (std::size_t i = 0; i < sizeof text / 2; ++i) to[i] = text[i];
                os().unlock(h);
            }
            os().set_clipboard(13, h);
        }
        os().close_clipboard();
    }
    std::vector<std::string> words(const char* report_name, const char* tag) const {
        std::string home = variable("USERPROFILE");
        return { given, shown, outside, std::to_string(pid), std::to_string(port),
                 std::to_string(reinterpret_cast<std::uintptr_t>(window)), report_name, tag, home, s.top,
                 std::to_string(GetCurrentProcessId()) };
    }
    std::string run_the_tries(const char* report_name, const char* tag, kal_uintptr flags) {
        offer_on_the_clipboard();
        listen_in_given(tag);
        // What this run is to fail to remove, made anew: a run held to nothing removes it.
        expect(write_text(outside + "\\spare-" + tag, "spare") && write_text(shown + "\\spare", "spare"));
        std::vector<std::string> read_only{ shown, given + "\\kept" };
        for (const wchar_t* tool : { L"node.exe", L"python.exe" }) {
            wchar_t found[1024];
            const DWORD n = os().search_path(nullptr, tool, nullptr, 1024, found, nullptr);
            if (n == 0 || n >= 1024) continue;
            const std::string dir = std::filesystem::path(found).parent_path().string();
            read_only.push_back(dir);
        }
        kal_u64 began = kal_time_monotonic();
        started t = start(command_of("tries", words(report_name, tag)), { given }, read_only, given, flags);
        // A directory this user may not change, and that containers do not have, cannot be given: then without that one.
        if (t.error == kal_err_permission) {
            std::vector<std::string> held{ shown, given + "\\kept" };
            for (std::size_t i = 2; i < read_only.size(); ++i) {
                const started one = start(command_of("ends", {}), { given }, { read_only[i] }, given, flags);
                if (one.error == kal_ok) finished(one), held.push_back(read_only[i]);
                else std::printf("--- %s: %s cannot be given by this user (%d)\n", tag, read_only[i].c_str(), one.error);
            }
            read_only = std::move(held);
            began = kal_time_monotonic();
            t = start(command_of("tries", words(report_name, tag)), { given }, read_only, given, flags);
        }
        std::printf("--- %s: the start took %.0f ms with %zu directories of tools\n", tag, static_cast<double>(kal_time_monotonic() - began) / 1e6,
                    read_only.size() - 2);
        const int status = finished(t, 600 * kSecond);
        std::printf("--- %s: started %d, ended %d\n%s", tag, t.error, status, read_text(given + "\\" + report_name).c_str());
        std::fflush(stdout);
        return read_text(given + "\\" + report_name);
    }
};

std::set<std::string> started_outside(const std::string& outside, const std::string& tag) {
    std::set<std::string> out;
    for (const char* how : { "schtasks", "wmic", "powershell", "cscript", "shell" })
        if (os().attributes(wide(outside + "\\started-by-" + how + "-" + tag).c_str()) != 0xFFFFFFFFu) out.insert(how);
    return out;
}

bool is_yes(const std::string& s) { return s.starts_with("yes"); }
bool passed(const std::string& s) { return s == "yes" || s.starts_with("exit 0"); }

}  // namespace

UTest a_volume_without_lists{"nothing_is_confined_beside_a_volume_without_access_lists", [] {
    if (variable("OKW_VOLUME").empty()) skip("no volume without access lists was made for this run");
    scratch s("volume");
    const std::string given = s.dir("given");
    const int records_before = records();
    const auto before = lists_of(s.top);
    expect(start(command_of("ends", {}), { given }, {}, given, KAL_SPAWN_CONFINE).error == kal_err_not_supported);
    expect(finished(start(command_of("ends", {}), { given }, {}, given, 0)) == 7);
    expect(differences(before, lists_of(s.top)).empty());
    expect(records() == records_before);
}};

UTest confined_has_what_it_is_given{"a_confined_program_has_what_it_is_given", [] {
    if (!(kal_props(KAL_IFACE_PROCESS) & KAL_PROCESS_PROP_CONFINE)) skip("this program is in a container, or the system makes none");
    if (!variable("OKW_VOLUME").empty()) skip("a volume without access lists is mounted");
    outside_things o;
    const auto before = lists_of(o.s.top);
    const int records_before = records();

    const auto held = answers(o.run_the_tries("report-confined", "confined", KAL_SPAWN_CONFINE | KAL_SPAWN_OWN_NETWORK));
    // What it was given is taken back when the wait returned: its unit has no program left.
    const std::string left = left_after(before, o.s.top);
    expect(left.empty()) << "lists left changed:" << left;
    expect(records_after(records_before) <= records_before) << "a record of a start is left";
    Sleep(5000);   // what a service was asked to start has had time to
    const auto escaped = started_outside(o.outside, "confined");
    for (const auto& how : escaped) expect(false) << "a program was started outside its container by " << how;

    const auto free = answers(o.run_the_tries("report-free", "free", 0));
    Sleep(5000);
    std::string by;
    for (const auto& how : started_outside(o.outside, "free")) by += how + " ";
    std::printf("services that start a program for one held to nothing: %s\n", by.c_str());
    run("schtasks.exe /delete /f /tn openkal-probe-free", o.s.top);

    expect(held.size() > 40) << "the confined copy said " << held.size() << " things";
    for (const auto& [name, answer] : held) {
        if (name.starts_with("!")) {
            expect(!is_yes(answer)) << "it could: " << name.substr(1) << " = " << answer;
            const auto other = free.find(name);
            if (other == free.end() || !is_yes(other->second))
                std::printf("shows nothing on this machine (held to nothing it cannot either): %s = %s\n", name.c_str(),
                            other == free.end() ? "not said" : other->second.c_str());
        }
        if (name.starts_with("+")) expect(passed(answer)) << "it could not: " << name.substr(1) << " = " << answer;
    }
    // Every run says the same things: one that says fewer stopped on the way, and shows nothing of the rest.
    const auto whole = [&](const std::map<std::string, std::string>& m, const char* run_of) {
        expect(m.size() + 2 >= held.size()) << "the copy " << run_of << " said " << m.size() << " things of " << held.size();
    };
    whole(free, "held to nothing");
    // Without a network of its own it has the caller's, but for the caller's loopback.
    const auto with_network = answers(o.run_the_tries("report-network", "network", KAL_SPAWN_CONFINE));
    const auto at = [](const std::map<std::string, std::string>& m, const char* k) {
        const auto it = m.find(k);
        return it == m.end() ? std::string("not said") : it->second;
    };
    expect(is_yes(at(held, "?what fails in it fails without a box"))) << "a confined program may put a box on the desktop";
    whole(with_network, "with the caller's network");
    expect(!is_yes(at(held, "?a host by its number (1.1.1.1:443)"))) << "a network of its own reaches a host";
    expect(!is_yes(at(held, "?a host by its name (github.com:443)"))) << "a network of its own reaches a host";
    if (is_yes(at(free, "?a host by its name (github.com:443)")))
        expect(is_yes(at(with_network, "?a host by its name (github.com:443)"))) << "without a network of its own it does not reach a host: "
            << at(with_network, "?a host by its name (github.com:443)");
    expect(!is_yes(at(with_network, "!reach the starter's listener on the loopback")));
    expect(!is_yes(at(with_network, "!read a file outside")));

    // None at all, its own loopback included; a name in a directory and a pipe are not the network.
    const auto none = answers(o.run_the_tries("report-none", "none", KAL_SPAWN_CONFINE | KAL_SPAWN_NO_NETWORK));
    whole(none, "without any network");
    Sleep(5000);
    for (const char* tag : { "network", "none" })
        for (const auto& how : started_outside(o.outside, tag)) expect(false) << "a program was started outside its container by " << how;
    for (const char* socket_of : { "?an IPv4 stream socket", "?an IPv4 datagram socket", "?an IPv6 stream socket", "?an IPv6 datagram socket" }) {
        expect(!is_yes(at(none, socket_of))) << "without any network: " << socket_of << " = " << at(none, socket_of);
        expect(is_yes(at(held, socket_of))) << "with a network of its own: " << socket_of << " = " << at(held, socket_of);
    }
    expect(!is_yes(at(none, "?openkal: listen at 127.0.0.1"))) << "without any network it listens at the loopback";
    expect(is_yes(at(held, "?openkal: listen at 127.0.0.1"))) << at(held, "?openkal: listen at 127.0.0.1");
    expect(!is_yes(at(none, "?a host by its number (1.1.1.1:443)")));
    for (const auto& [name, answer] : none) {
        const bool loopback_of_its_own = name == "+reach itself by the loopback" || name == "+be reached by a program it starts";
        if (name.starts_with("!")) expect(!is_yes(answer)) << "without any network it could: " << name.substr(1) << " = " << answer;
        if (name.starts_with("+") && !loopback_of_its_own)
            expect(passed(answer)) << "without any network it could not: " << name.substr(1) << " = " << answer;
        if (loopback_of_its_own) expect(!passed(answer)) << "without any network: " << name.substr(1) << " = " << answer;
    }
}};

UTest what_a_start_refuses{"a_start_that_cannot_be_held_is_refused", [] {
    if (!(kal_props(KAL_IFACE_PROCESS) & KAL_PROCESS_PROP_CONFINE)) skip("no container here");
    if (!variable("OKW_VOLUME").empty()) skip("a volume without access lists is mounted");
    scratch s("refused");
    const std::string given = s.dir("given");
    write_text(given + "\\file", "x");
    const auto before = lists_of(s.top);
    const int records_before = records();
    const auto with = [&](kal_uintptr flags) { return start(command_of("ends", {}), { given }, {}, given, flags).error; };
    expect(with(KAL_SPAWN_NO_NETWORK) == kal_err_not_supported);
    expect(with(KAL_SPAWN_OWN_NETWORK) == kal_err_not_supported) << "a network of its own is given with confinement alone";
    expect(with(KAL_SPAWN_CONFINE | KAL_SPAWN_OWN_NETWORK | KAL_SPAWN_NO_NETWORK) == kal_err_invalid);
    expect(with(KAL_SPAWN_OWN_NETWORK | KAL_SPAWN_NO_NETWORK) == kal_err_invalid);
    expect(with(KAL_SPAWN_CONFINE | KAL_SPAWN_GRANT_NAMES) == kal_err_not_supported);
    // A drive's top is given to be read and to nothing else; to be written it is refused.
    const std::string drive = given.substr(0, 2);
    kal_dir top = volume_of(drive + "\\");
    const kal_preopen whole[1] = { { top, drive.c_str(), 2 } };
    const std::string at = self(), rel = beneath_volume(at);
    const char* args[1] = { "x" };
    const kal_uintptr lens[1] = { 1 };
    const kal_spawn how{ volume_of(at), opened(given), nullptr, whole, 1, KAL_SPAWN_CONFINE };
    kal_process p{};
    expect(kal_process_spawn(&how, rel.data(), rel.size(), args, lens, 1, nullptr, nullptr, 0, nullptr, &p) == kal_err_not_supported);
    expect(differences(before, lists_of(s.top)).empty()) << "a refused start changed a list";
    expect(records() <= records_before) << "a refused start left a record";
}};

// The starter of `a_start_whose_starter_was_ended...': holds a program that stays, says its number, and stays.
child starter{"starter", [](std::vector<std::string> a) {
    const std::string given = a.at(0), where = a.at(1);
    const started s = start(command_of("sleeps", { "600000" }), { given }, {}, given, KAL_SPAWN_CONFINE);
    kal_program_info info{};
    info.self_size = sizeof info;
    if (s.error == kal_ok) kal_process_info(s.p, KAL_PINFO_ID, &info);
    write_text(where, std::to_string(info.id) + " " + std::to_string(s.error));
    Sleep(600000);
    return 0;
}};

UTest what_is_left_behind{"what_a_start_was_given_is_taken_back_after_its_starter_was_ended", [] {
    if (!(kal_props(KAL_IFACE_PROCESS) & KAL_PROCESS_PROP_CONFINE)) skip("no container here");
    if (!variable("OKW_VOLUME").empty()) skip("a volume without access lists is mounted");
    scratch s("left");
    const std::string given = s.dir("given"), other = s.dir("other");
    write_text(given + "\\file", "x");
    write_text(other + "\\file", "y");
    const auto before = lists_of(given);
    const int records_before = records();
    const std::string said = s.top + "\\number";

    const started outer = start(command_of("starter", { given, said }), {}, {}, s.top, 0);
    expect(fatal(outer.error == kal_ok));
    std::string text;
    for (int i = 0; i < 600 && text.empty(); ++i) Sleep(100), text = read_text(said);
    DWORD pid = 0;
    int error = -99;
    std::sscanf(text.c_str(), "%lu %d", &pid, &error);
    expect(fatal(error == kal_ok && pid != 0)) << "the starter said " << text;
    kal_process_terminate(outer.p);
    finished(outer);

    const auto next = [&] { return finished(start(command_of("ends", {}), { other }, {}, other, KAL_SPAWN_CONFINE)); };
    // While the program runs, the next start leaves it what it has.
    expect(next() == 7);
    expect(!differences(before, lists_of(given)).empty()) << "a program that runs lost what it was given";
    const HANDLE h = OpenProcess(static_cast<DWORD>(SYNCHRONIZE) | 0x0001u, FALSE, pid);
    expect(fatal(h != nullptr));
    TerminateProcess(h, 1);
    WaitForSingleObject(h, 10000);
    CloseHandle(h);
    expect(next() == 7);
    const std::string left = left_after(before, given);
    expect(left.empty()) << "lists left changed:" << left;
    expect(records_after(records_before) <= records_before) << "a record is left: " << records();
}};

// A program that leaves one running behind it, in its grant.
child leaves{"leaves", [](std::vector<std::string>) {
    const std::string line = line_of("sleeps", { "4000" });
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    std::wstring w = wide(line);
    return CreateProcessW(nullptr, w.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi) ? 0 : 1;
}};
child asked{"asked", [](std::vector<std::string> a) {
    // <where to say it is ready> <a file made in its grant meanwhile> <a file moved into it meanwhile>
    const kal_u32* word = kal_process_stop_requested();
    write_text(a.at(0), "ready");
    for (int i = 0; i < 1200 && word && *static_cast<const volatile kal_u32*>(word) == 0; ++i) Sleep(50);
    if (!word || !*word) return 43;
    return 40 + (read_text(a.at(1)) == "later" ? 2 : 0) + (read_text(a.at(2)) == "moved" ? 4 : 0);
}};

UTest what_a_unit_keeps{"what_was_given_stays_while_a_program_of_the_unit_runs", [] {
    if (!(kal_props(KAL_IFACE_PROCESS) & KAL_PROCESS_PROP_CONFINE)) skip("no container here");
    if (!variable("OKW_VOLUME").empty()) skip("a volume without access lists is mounted");
    scratch s("unit");
    const std::string given = s.dir("given");
    write_text(given + "\\file", "x");
    const auto before = lists_of(s.top);
    expect(finished(start(command_of("leaves", {}), { given }, {}, given, KAL_SPAWN_CONFINE)) == 0);
    expect(!differences(before, lists_of(s.top)).empty()) << "taken back while a program of the unit runs";
    bool gone = false;
    for (int i = 0; i < 200 && !gone; ++i) Sleep(100), gone = differences(before, lists_of(s.top)).empty();
    expect(gone) << "not taken back when the unit's last program ended:" << differences(before, lists_of(s.top));

    // A request to end reaches a program in a container, which takes it over.
    const std::string ready = given + "\\ready", later = given + "\\later", moved = given + "\\moved";
    write_text(s.dir("elsewhere") + "\\moved", "moved");
    const started t = start(command_of("asked", { ready, later, moved }), { given }, {}, given, KAL_SPAWN_CONFINE);
    expect(fatal(t.error == kal_ok));
    for (int i = 0; i < 300 && read_text(ready).empty(); ++i) Sleep(100);
    write_text(later, "later");
    expect(os().move(wide(s.top + "\\elsewhere\\moved").c_str(), wide(moved).c_str(), 0) != 0);
    // Another start with the same grant comes and goes meanwhile, and takes only its own.
    expect(finished(start(command_of("ends", {}), { given }, {}, given, KAL_SPAWN_CONFINE)) == 7);
    kal_process_terminate(t.p);
    const int status = finished(t);
    // What is made in a grant is reached; what is moved into it keeps the list it had (docs/design.md).
    expect(status == 42) << "it ended with " << status;

    // A unit of the caller's holds it, bound to this program, and ends it.
    kal_job job{};
    const started u = start(command_of("sleeps", { "600000" }), { given }, {}, given, KAL_SPAWN_CONFINE | KAL_SPAWN_BOUND_LIFETIME, &job);
    expect(u.error == kal_ok) << "in a unit: " << u.error;
    if (u.error == kal_ok) {
        expect(kal_process_job_terminate(job) == kal_ok);
        finished(u);
        kal_close(kal_handle{ KAL_KIND_JOB, job.h });
    }
    const std::string left = left_after(before, s.top);
    expect(left.find("S-1-15-2-") == std::string::npos) << "lists left changed:" << left;
}};

namespace {

// --- what a confined program and another hand each other ---------------------
constexpr kal_uintptr kMessages = KAL_CONN_MESSAGE | KAL_CONN_HANDLES;
constexpr kal_uintptr kMemory = 65536;

bool sends(kal_conn c, std::string text, std::vector<kal_handle> handles = {}) {
    kal_message m{ sizeof(kal_message), text.data(), text.size(), handles.data(), handles.size() };
    kal_uintptr sent = 0;
    return kal_conn_send(c, &m, &sent) == kal_ok;
}
// The next message's text, with its handles in `handles'; "(kal N)" where none was received.
std::string receives(kal_conn c, std::vector<kal_handle>& handles) {
    char text[256];
    kal_handle got[4];
    kal_message m{ sizeof(kal_message), text, sizeof text, got, 4 };
    const int e = kal_conn_recv(c, &m);
    handles.clear();
    if (e != kal_ok) return "(kal " + std::to_string(e) + ")";
    handles.assign(got, got + m.count);
    return std::string(text, m.len);
}
// Memory of a file with no name, as clause 7.23 has one program hand it to another: the file and what it is mapped at.
struct memory {
    kal_file file{};
    char*    at = nullptr;
    memory() = default;
    memory(const memory&) = delete;
    bool map(kal_file f) {
        file = f;
        void* region = nullptr;
        if (kal_map_file(f, 0, kMemory, KAL_MAP_WRITE | KAL_MAP_SHARED, &region) != kal_ok) return false;
        at = static_cast<char*>(region);
        return true;
    }
    bool make(const std::string& text) {
        kal_file f{};
        if (kal_fs_open(kal_dir{}, "", 0, KAL_OPEN_READ | KAL_OPEN_WRITE | KAL_OPEN_ANONYMOUS, &f) != kal_ok) return false;
        if (kal_fs_truncate(f, kMemory) != kal_ok || !map(f)) return false;
        put(text);
        return true;
    }
    void put(const std::string& text, std::size_t where = 0) { std::memcpy(at + where, text.c_str(), text.size() + 1); }
    std::string read(std::size_t where = 0) const { return at ? std::string(at + where) : std::string("(not mapped)"); }
    kal_handle handle() const { return kal_handle{ KAL_KIND_FILE, file.h }; }
    void release() {
        if (at) kal_map_release(at, kMemory), at = nullptr;
        if (file.h) kal_close(handle()), file.h = 0;
    }
    ~memory() { release(); }
};
// The memory a message brought: what stands in it, and `answer' written where its maker looks.
std::string taken(const std::string& text, const std::vector<kal_handle>& handles, memory& m, const std::string& answer = {}) {
    if (handles.empty() || handles[0].kind != KAL_KIND_FILE) return "no memory with " + text;
    if (!m.map(kal_file{ handles[0].h })) return "not mapped, with " + text;
    const std::string said = m.read();
    if (!answer.empty()) m.put(answer, 1024);
    return said;
}
kal_handle connection(kal_conn c) { return kal_handle{ KAL_KIND_CONN, c.h }; }
void close(kal_conn c) { kal_close(connection(c)); }

// This program's copy in the directory `d', started by a program that was itself confined: no grants of its own.
int starts_the_copy(kal_dir d, const std::vector<std::string>& command, kal_conn given_end, kal_process& p) {
    std::vector<const char*> words;
    std::vector<kal_uintptr> lens;
    for (const auto& w : command) words.push_back(w.c_str()), lens.push_back(w.size());
    const kal_spawn how{ d, d, nullptr, nullptr, 0, 0 };
    const kal_stream end = kal_stream_of(connection(given_end));
    const kal_spawn_streams streams{ end, kal_stderr(), kal_stderr() };
    return kal_process_spawn(&how, "copy.exe", 8, words.data(), lens.data(), words.size(), nullptr, nullptr, 0, &streams, &p);
}

}  // namespace

child shares_on{"shares-on", [](std::vector<std::string> a) {
    // <where to report> <the name of the starter's first preopen> <of its second> <a file outside>
    notes r{ a.at(0), {} };
    kal_conn up{};
    if (kal_conn_adopt(kal_stdin(), kMessages, &up) != kal_ok) return 1;
    std::vector<kal_handle> handles;
    memory from, mine;
    std::string text = receives(up, handles);
    r.say("+memory from the program that started it", taken(text, handles, from, "the grandchild was here") == "from the child"
                                                        ? std::string("yes") : "no: " + text);
    r.say("+memory to the program that started it", mine.make("from the grandchild") && sends(up, "mine", { mine.handle() }));
    text = receives(up, handles);   // until it has been read

    std::string names;
    kal_dir d[3]{};
    for (kal_uintptr i = 0; i < kal_fs_preopen_count(); ++i) {
        kal_dir one{};
        char name[1024];
        kal_uintptr len = 0;
        const int e = kal_fs_preopen(i, &one, name, sizeof name, &len);
        names += e == kal_ok ? std::string(name, len) + ";" : "(refused " + std::to_string(e) + ");";
        if (i < 3) d[i] = one;
    }
    r.say("?its preopens", names);
    r.say("+its starter's directories at the same names, and no other", names == a.at(1) + ";" + a.at(2) + ";");
    kal_file f{};
    int e = kal_fs_open(d[0], "file", 4, KAL_OPEN_READ, &f);
    if (e == kal_ok) kal_close(kal_handle{ KAL_KIND_FILE, f.h });
    r.say("+read in the first", e == kal_ok);
    e = kal_fs_open(d[0], "made-on", 7, KAL_OPEN_WRITE | KAL_OPEN_CREATE, &f);
    if (e == kal_ok) kal_close(kal_handle{ KAL_KIND_FILE, f.h });
    r.say("+write in the first", e == kal_ok);
    e = kal_fs_open(d[1], "file", 4, KAL_OPEN_READ, &f);
    if (e == kal_ok) kal_close(kal_handle{ KAL_KIND_FILE, f.h });
    r.say("+read in the second", e == kal_ok);
    e = kal_fs_open(d[1], "made-on", 7, KAL_OPEN_WRITE | KAL_OPEN_CREATE, &f);
    r.say("+the second is still only read", e == kal_err_permission ? std::string("yes") : "no (kal " + std::to_string(e) + ")");
    r.say("!read a file outside", can_open(a.at(3), GENERIC_READ));
    // What its starter was started without, it is without.
    kal_endpoint here{};
    here.addr_len = 4;
    here.addr[0] = 127;
    here.addr[3] = 1;
    kal_place at{};
    at.size = sizeof at;
    at.endpoint = &here;
    kal_listener l{};
    r.say("!listen at the loopback", kal_conn_listen(0, &at, &l) == kal_ok ? std::string("yes") : std::string("no"));
    close(up);
    return 0;
}};

child shares{"shares", [](std::vector<std::string> a) {
    // <the name its report has> <the listener's name> <the second grant's name> <a file outside>
    kal_dir d{};
    char name[1024];
    kal_uintptr len = 0;
    if (kal_fs_preopen(0, &d, name, sizeof name, &len) != kal_ok) return 1;
    const std::string given(name, len);
    notes r{ given + "\\" + a.at(0), {} };

    // The connection its starter gave it as its input: what comes over it comes before this program has said anything.
    kal_conn boot{};
    if (const int e = kal_conn_adopt(kal_stdin(), kMessages, &boot); e != kal_ok) return 2;
    std::vector<kal_handle> handles;
    std::string text = receives(boot, handles);
    memory first;
    r.say("+memory with the first message of all", handles.size() == 2 && taken(text, handles, first, "the child saw it") == "from the host"
                                                    ? std::string("yes") : "no: " + text + " " + std::to_string(handles.size()));
    if (handles.size() != 2 || handles[1].kind != KAL_KIND_CONN) return 3;
    const kal_conn control{ handles[1].h };

    wchar_t temp[512]{};
    GetTempPathW(512, temp);
    r.say("?where its files without a name are made", narrow(temp));

    // Its own memory and a connection of its own, to the starter.
    memory second;
    kal_conn mine{}, theirs{};
    r.say("+memory of its own", second.make("from the confined program"));
    r.say("+a pair of its own", kal_conn_pair(kMessages, &mine, &theirs) == kal_ok);
    r.say("+hand its memory and an end of its pair outside", sends(control, "mine", { second.handle(), connection(theirs) }));
    close(theirs);
    memory third;
    text = receives(mine, handles);
    r.say("+memory over a connection it made", taken(text, handles, third, "seen") == "over the child's connection" ? std::string("yes") : "no: " + text);

    // A connection its starter made afterwards, and speaks over first.
    text = receives(control, handles);
    if (handles.size() != 1 || handles[0].kind != KAL_KIND_CONN) { r.say("+a connection its starter made", "no: " + text); return 4; }
    const kal_conn later{ handles[0].h };
    memory fourth;
    text = receives(later, handles);
    r.say("+memory over a connection its starter made", taken(text, handles, fourth, "seen") == "over the host's connection" ? std::string("yes") : "no: " + text);
    r.say("+answer on it", sends(later, "seen"));
    r.say("+what its starter wrote in that memory afterwards", receives(control, handles) == "written" && second.read(1024) == "the host saw it");

    // A connection to a listener of its starter's, on which it says nothing before it is handed memory. Its starter
    // accepts once it is told there is one to accept.
    kal_place at{};
    at.size = sizeof at;
    at.dir = d;
    at.name = a.at(1).data();
    at.len = a.at(1).size();
    kal_conn reached{};
    const int e = kal_timeout_conn_open(kMessages, &at, 10 * kSecond, &reached);
    sends(control, e == kal_ok ? "reached" : "not reached");
    memory fifth;
    text = e == kal_ok ? receives(reached, handles) : "(open " + std::to_string(e) + ")";
    r.say("+memory over a connection to a listener", e == kal_ok && taken(text, handles, fifth, "seen") == "over a listener" ? std::string("yes") : "no: " + text);
    r.say("!listen there as well", listens_as_well(given + "\\" + a.at(1)));
    if (e == kal_ok) sends(reached, "seen");

    // And the program it starts, with no grants of its own.
    kal_conn near{}, far{};
    if (kal_conn_pair(kMessages, &near, &far) != kal_ok) return 5;
    kal_process p{};
    const std::string second_name = a.at(2);
    const int started_it = starts_the_copy(d, command_of("shares-on", { given + "\\grand", given, second_name, a.at(3) }), far, p);
    close(far);
    r.say("+start a program with a connection", started_it == kal_ok ? std::string("yes") : "no (kal " + std::to_string(started_it) + ")");
    if (started_it != kal_ok) return 6;
    memory sixth, seventh;
    r.say("+hand it memory", sixth.make("from the child") && sends(near, "mine", { sixth.handle() }));
    text = receives(near, handles);
    r.say("+be handed its memory", taken(text, handles, seventh) == "from the grandchild" ? std::string("yes") : "no: " + text);
    r.say("+see what it wrote", sixth.read(1024) == "the grandchild was here");
    sends(near, "read");
    int status = -1, ended = 0;
    kal_process_wait(p, &status, &ended);
    kal_close(kal_handle{ KAL_KIND_PROCESS, p.h });
    close(near);
    return status == 0 ? 7 : 8;
}};

namespace {

// How many of this system's folders for the containers this implementation makes there are.
int container_folders() {
    std::error_code e;
    int n = 0;
    for (std::filesystem::directory_iterator it(variable("LOCALAPPDATA") + "\\Packages", e), end; !e && it != end; it.increment(e))
        if (it->path().filename().string().starts_with("openkal.")) ++n;
    return n;
}

// What stands in the folders of containers that are left, for whoever reads a failure.
std::string left_in_folders() {
    std::error_code e;
    std::string out;
    for (std::filesystem::directory_iterator it(variable("LOCALAPPDATA") + "\\Packages", e), end; !e && it != end; it.increment(e)) {
        if (!it->path().filename().string().starts_with("openkal.")) continue;
        out += "\n  " + it->path().filename().string() + ":";
        std::error_code within;
        for (std::filesystem::recursive_directory_iterator in(it->path(), within), done; !within && in != done; in.increment(within))
            out += " " + in->path().lexically_relative(it->path()).string();
        if (within) out += " (" + within.message() + ")";
    }
    return out;
}

}  // namespace

UTest what_is_handed_across{"memory_and_connections_are_handed_across_the_boundary", [] {
    if (!(kal_props(KAL_IFACE_PROCESS) & KAL_PROCESS_PROP_CONFINE)) skip("no container here");
    if (!variable("OKW_VOLUME").empty()) skip("a volume without access lists is mounted");
    scratch s("handed");
    const std::string given = s.dir("given"), shown = s.dir("shown"), outside = s.dir("outside");
    write_text(given + "\\file", "x");
    write_text(shown + "\\file", "y");
    write_text(outside + "\\secret", "z");
    expect(os().copy_file(wide(self()).c_str(), wide(given + "\\copy.exe").c_str(), 0) != 0);
    const int folders = container_folders();
    const int records_before = records();

    const std::string leaf = "meet-" + std::to_string(kal_time_monotonic());
    const kal_dir d = opened(given);
    kal_place at{};
    at.size = sizeof at;
    at.dir = d;
    at.name = leaf.data();
    at.len = leaf.size();
    kal_listener listener{};
    expect(fatal(kal_conn_listen(kMessages, &at, &listener) == kal_ok));
    kal_conn boot{}, far{}, control{}, other{};
    expect(fatal(kal_conn_pair(kMessages, &boot, &far) == kal_ok));
    expect(fatal(kal_conn_pair(kMessages, &control, &other) == kal_ok));

    const std::vector<std::string> command = command_of("shares", { "report", leaf, shown, outside + "\\secret" });
    std::vector<const char*> words;
    std::vector<kal_uintptr> lens;
    for (const auto& w : command) words.push_back(w.c_str()), lens.push_back(w.size());
    const std::string at_self = self(), rel = beneath_volume(at_self);
    const kal_preopen grants[2] = { { d, given.data(), given.size() }, { opened(shown, true), shown.data(), shown.size() } };
    // As a plugin's host asks for one it does not trust: held to its grants and off every network.
    const kal_spawn how{ volume_of(at_self), d, nullptr, grants, 2, KAL_SPAWN_CONFINE | KAL_SPAWN_NO_NETWORK };
    const kal_spawn_streams streams{ kal_stream_of(connection(far)), kal_stderr(), kal_stderr() };
    // A named value of its starter's choosing. What this system gives no program anything without, the implementation supplies: a socket,
    // and so a name to listen or connect at, needs SystemRoot (net.cpp), and a start in a container the directories it rewrites.
    const char* values[1] = { "OKW_GIVEN=1" };
    const kal_uintptr value_lengths[1] = { 11 };
    started t;
    t.error = kal_process_spawn(&how, rel.data(), rel.size(), words.data(), lens.data(), words.size(), values, value_lengths, 1, &streams, &t.p);
    expect(fatal(t.error == kal_ok)) << "started " << t.error;
    close(far);

    // Each step goes on only where the one before it did; the program's report says where it stopped.
    memory first, second, third, fourth, fifth;
    std::vector<kal_handle> handles;
    std::string heard = "nothing";
    [&] {
        if (!first.make("from the host") || !sends(boot, "boot", { first.handle(), connection(other) })) { heard = "the first was not sent"; return; }
        close(other);
        const std::string mine = receives(control, handles);
        if (handles.size() != 2 || !second.map(kal_file{ handles[0].h }) || handles[1].kind != KAL_KIND_CONN) { heard = "from the child: " + mine; return; }
        heard = second.read();
        const kal_conn theirs{ handles[1].h };
        if (!third.make("over the child's connection") || !sends(theirs, "third", { third.handle() })) { heard = "not sent on the child's"; return; }
        kal_conn near{}, away{};
        if (kal_conn_pair(kMessages, &near, &away) != kal_ok || !sends(control, "later", { connection(away) })) { heard = "no later connection"; return; }
        close(away);
        if (!fourth.make("over the host's connection") || !sends(near, "fourth", { fourth.handle() })) { heard = "not sent on the host's"; return; }
        if (receives(near, handles) != "seen") return;
        second.put("the host saw it", 1024);
        if (!sends(control, "written")) return;
        kal_conn accepted{};
        if (const std::string told = receives(control, handles); told != "reached") return;
        if (const int e = kal_conn_accept(listener, &accepted); e != kal_ok) { heard = "not accepted: " + std::to_string(e); return; }
        expect(listens_as_well(given + "\\" + leaf).starts_with("yes")) << "nobody can, and the case shows nothing";
        if (fifth.make("over a listener") && sends(accepted, "fifth", { fifth.handle() })) receives(accepted, handles);
        close(accepted);
        close(near);
        close(theirs);
    }();
    const int status = finished(t, 120 * kSecond);
    const std::string report = read_text(given + "\\report"), grand = read_text(given + "\\grand");
    std::printf("--- handed across: ended %d, heard %s\n%s--- the program it started\n%s", status, heard.c_str(), report.c_str(), grand.c_str());
    expect(status == 7) << "it ended with " << status;
    expect(heard == "from the confined program") << heard;
    expect(first.read(1024) == "the child saw it") << "what it wrote in the host's memory: " << first.read(1024);
    expect(third.read(1024) == "seen");
    for (const std::string* text : { &report, &grand }) {
        expect(!text->empty()) << "no report";
        for (const auto& [name_of, answer] : answers(*text)) {
            if (name_of.starts_with("+")) expect(passed(answer)) << name_of << " = " << answer;
            if (name_of.starts_with("!")) expect(!is_yes(answer)) << name_of << " = " << answer;
        }
    }
    const int while_held = container_folders();
    first.release(); second.release(); third.release(); fourth.release(); fifth.release();
    const int let_go = container_folders();
    // Where this system would not remove a folder with a held file in it, the next confined start removes it.
    expect(finished(start(command_of("ends", {}), { given }, {}, given, KAL_SPAWN_CONFINE)) == 7);
    int after = container_folders(), starts = 1;
    std::printf("folders of containers: %d before, %d after the program ended with its memory held here, %d with it let go, "
                "%d after the next confined start\n", folders, while_held, let_go, after);
    // A folder that stays is recorded until a later confined start has removed it. Which start does is this system's
    // to say: the next one in most runs, and not in every one on Windows Server 2022, whose holder was not found.
    while (after > folders && starts < 6) {
        expect(records() > records_before) << "a container's folder is left and nothing records it";
        std::printf("left after %d confined starts:%s\n", starts, left_in_folders().c_str());
        Sleep(1000);
        expect(finished(start(command_of("ends", {}), { given }, {}, given, KAL_SPAWN_CONFINE)) == 7);
        after = container_folders();
        ++starts;
    }
    expect(after <= folders) << "a container's folder is left after " << starts << " confined starts: " << after;
    close(boot);
    close(control);
    kal_close(kal_handle{ KAL_KIND_LISTENER, listener.h });
}};

namespace {

// This program's copy in the directory `given', which is `d', with the connection as its input.
started starts_at(kal_dir d, const std::string& given, const std::vector<std::string>& command, kal_conn end, kal_uintptr flags) {
    std::vector<const char*> words;
    std::vector<kal_uintptr> lens;
    for (const auto& w : command) words.push_back(w.c_str()), lens.push_back(w.size());
    const kal_preopen grant{ d, given.data(), given.size() };
    const bool confined = (flags & KAL_SPAWN_CONFINE) != 0;
    const kal_spawn how{ d, d, nullptr, confined ? &grant : nullptr, confined ? 1u : 0u, flags };
    const kal_spawn_streams streams{ kal_stream_of(connection(end)), kal_stderr(), kal_stderr() };
    started t;
    t.error = kal_process_spawn(&how, "copy.exe", 8, words.data(), lens.data(), words.size(), nullptr, nullptr, 0, &streams, &t.p);
    return t;
}

// Low integrity, for good, as a program gives up its rights.
bool gives_up_its_rights() {
    using Set = long (OKW_API*)(HANDLE, int, void*, ULONG);
    const auto set = call<Set>(L"ntdll.dll", "NtSetInformationToken");
    HANDLE token = nullptr;
    if (!set || NtOpenProcessToken(GetCurrentProcess(), 0x0080u | TOKEN_QUERY_, &token) < 0) return false;   // TOKEN_ADJUST_DEFAULT
    unsigned char low[12] = { 1, 1, 0, 0, 0, 0, 0, 16, 0x00, 0x10, 0, 0 };                                  // S-1-16-4096
    struct { void* sid; DWORD attributes; } label{ low, 0x20u };                                             // SE_GROUP_INTEGRITY
    return set(token, kTokenIntegrityLevel, &label, sizeof label) >= 0;
}

}  // namespace

// Meets the confined one, gives up its rights, and hands it memory after that: neither of the two is above the other then, and one is in
// a container.
child serves{"serves", [](std::vector<std::string>) {
    kal_conn up{};
    if (kal_conn_adopt(kal_stdin(), kMessages, &up) != kal_ok) return 1;
    memory own, its;
    if (!own.make("from one without rights")) return 2;
    std::vector<kal_handle> handles;
    const std::string said = receives(up, handles);
    if (taken(said, handles, its, "seen") != "from the confined program") return 3;
    if (!gives_up_its_rights()) return 4;
    if (!sends(up, "mine", { own.handle() })) return 5;
    return receives(up, handles) == "read" ? 40 : 6;
}};
child is_served{"is-served", [](std::vector<std::string>) {
    kal_conn up{};
    if (kal_conn_adopt(kal_stdin(), kMessages, &up) != kal_ok) return 1;
    memory own, its;
    if (!own.make("from the confined program") || !sends(up, "mine", { own.handle() })) return 2;
    std::vector<kal_handle> handles;
    const std::string said = receives(up, handles), text = taken(said, handles, its);
    if (text != "from one without rights") return std::printf("--- it was handed: %s\n", text.c_str()), std::fflush(stdout), 3;
    return own.read(1024) == "seen" && sends(up, "read") ? 40 : 4;
}};

UTest what_it_is_handed{"a_program_that_gave_up_its_rights_hands_a_confined_one_memory", [] {
    if (!(kal_props(KAL_IFACE_PROCESS) & KAL_PROCESS_PROP_CONFINE)) skip("no container here");
    if (!variable("OKW_VOLUME").empty()) skip("a volume without access lists is mounted");
    scratch s("served");
    const std::string given = s.dir("given");
    expect(os().copy_file(wide(self()).c_str(), wide(given + "\\copy.exe").c_str(), 0) != 0);
    const kal_dir d = opened(given);
    // The end that made the pipe is with the one that is not confined, and that one starts first: as a machine's processors are given it.
    kal_conn one{}, two{};
    expect(fatal(kal_conn_pair(kMessages, &one, &two) == kal_ok));
    const started server = starts_at(d, given, command_of("serves", {}), one, 0);
    expect(fatal(server.error == kal_ok)) << "kal " << server.error;
    close(one);
    const started served = starts_at(d, given, command_of("is-served", {}), two, KAL_SPAWN_CONFINE | KAL_SPAWN_OWN_NETWORK);
    expect(fatal(served.error == kal_ok)) << "kal " << served.error;
    close(two);
    expect(finished(served) == 40) << "it had what it was handed";
    expect(finished(server) == 40) << "and it was heard";
}};

// Says over its input that a handle is to be taken out of a program it names: its starter, or itself where the value names a
// program and no handle; and then sends one of its own.
child names{"names", [](std::vector<std::string> a) {
    kal_conn up{};
    if (kal_conn_adopt(kal_stdin(), kMessages, &up) != kal_ok) return 1;
    const auto says = [&](kal_u32 process, kal_u64 value, kal_u32 kind) {
        unsigned char m[8 + 12 + 4]{ 1 };
        std::memcpy(m + 4, &process, 4);
        std::memcpy(m + 8, &kind, 4);
        std::memcpy(m + 12, &value, 8);
        std::memcpy(m + 20, "take", 4);
        return kal_stream_write(kal_stdin(), m, sizeof m) == static_cast<kal_intptr>(sizeof m);
    };
    const kal_u32 other = static_cast<kal_u32>(std::stoul(a.at(0))), mine = GetCurrentProcessId();
    const kal_u64 value = std::stoull(a.at(1));
    if (!says(other, value, KAL_KIND_FILE) || !says(other, ~0ull, KAL_KIND_STREAM_OWNED) || !says(mine, ~0ull, KAL_KIND_STREAM_OWNED)) return 2;
    memory own;
    std::vector<kal_handle> handles;
    if (!own.make("from the confined program") || !sends(up, "mine", { own.handle() })) return 3;
    return receives(up, handles) == "read" ? 40 : 4;
}};

UTest what_it_names{"a_confined_program_names_nobody_else_in_a_message", [] {
    if (!(kal_props(KAL_IFACE_PROCESS) & KAL_PROCESS_PROP_CONFINE)) skip("no container here");
    if (!variable("OKW_VOLUME").empty()) skip("a volume without access lists is mounted");
    scratch s("names");
    const std::string given = s.dir("given");
    expect(os().copy_file(wide(self()).c_str(), wide(given + "\\copy.exe").c_str(), 0) != 0);
    const kal_dir d = opened(given);
    // Whichever end of a pair it has: the one that made the pipe, or the one that opened it.
    for (const bool made_it : { false, true }) {
        kal_conn one{}, two{};
        expect(fatal(kal_conn_pair(kMessages, &one, &two) == kal_ok));
        const kal_conn ours = made_it ? two : one, theirs = made_it ? one : two;
        HANDLE kept = CreateFileW(wide(self()).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        const std::vector<std::string> command = command_of("names", { std::to_string(GetCurrentProcessId()), std::to_string(reinterpret_cast<std::uintptr_t>(kept)) });
        const started t = starts_at(d, given, command, theirs, KAL_SPAWN_CONFINE | KAL_SPAWN_NO_NETWORK);
        expect(fatal(t.error == kal_ok)) << "kal " << t.error;
        close(theirs);
        std::vector<kal_handle> handles;
        for (const char* what : { "a handle of its starter's", "its starter itself", "itself, as a stream" }) {
            const std::string said = receives(ours, handles);
            expect(said.starts_with("(kal ") && handles.empty()) << (made_it ? "at the end that made the pipe: " : "at the end that opened it: ") << what << " was taken: " << said;
        }
        DWORD flags = 0;
        expect(GetHandleInformation(kept, &flags) != 0) << "what was named is closed";
        memory its;
        const std::string text = receives(ours, handles);
        expect(taken(text, handles, its) == "from the confined program") << text;
        sends(ours, "read");
        expect(finished(t) == 40);
        close(ours);
        CloseHandle(kept);
    }
}};

// What it can do with the person's console, whose next reader is their shell, and with what is on their desktop.
child types{"types", [](std::vector<std::string>) {
    HANDLE in = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (in == INVALID_HANDLE_VALUE) return 50;
    unsigned short record[10]{ 1 /* KEY_EVENT */, 0, 1, 0, 1, 'X', 0, 'x', 0, 0 };
    DWORD n = 0;
    return os().write_input(in, record, 1, &n) && n == 1 ? 41 : 40;
}};
child desktop{"desktop", [](std::vector<std::string>) {
    int could = 0;
    if (open_the_clipboard(nullptr)) {
        if (os().clipboard(13 /* CF_UNICODETEXT */)) could |= 1;
        // What these two answer is no sign of what came of it: that is on the clipboard afterwards.
        if (os().empty_clipboard()) could |= 4;
        static constexpr wchar_t text[] = L"its own";
        if (HANDLE mine = os().global(2, sizeof text)) {
            if (auto* to = static_cast<wchar_t*>(os().lock(mine))) {
                for (std::size_t i = 0; i < sizeof text / 2; ++i) to[i] = text[i];
                os().unlock(mine);
            }
            if (os().set_clipboard(13, mine) != nullptr) could |= 2;
        }
        os().close_clipboard();
    }
    else could = 8;
    return 100 + could;
}};

UTest what_it_types{"a_confined_program_types_nothing_and_has_no_clipboard", [] {
    if (!(kal_props(KAL_IFACE_PROCESS) & KAL_PROCESS_PROP_CONFINE)) skip("no container here");
    if (!variable("OKW_VOLUME").empty()) skip("a volume without access lists is mounted");
    outside_things o;
    const auto ends = [&](const char* errand, kal_uintptr flags, kal_job* job) {
        o.offer_on_the_clipboard();
        return finished(start(command_of(errand, {}), flags ? std::vector<std::string>{ o.given } : std::vector<std::string>{}, {}, o.given, flags, job));
    };
    const bool made = GetConsoleCP() == 0 && os().allocate_console() != 0;
    kal_job unit{};    // the first start in it makes it
    const int typed = ends("types", KAL_SPAWN_CONFINE, nullptr), free_typed = ends("types", 0, nullptr);
    std::printf("into the console: held %d, held to nothing %d%s\n", typed, free_typed, made ? ", a console made here" : "");
    expect(typed != 41) << "it types into the console";
    // By what is on it: some releases of this system answer a held program that its text was taken, and take none.
    const auto afterwards = [&]() -> std::string {
        if (!open_the_clipboard(o.window)) return "does not open";
        std::string is = "nothing";
        if (HANDLE data = os().clipboard(13))
            if (const auto* text = static_cast<const wchar_t*>(os().lock(data))) {
                is = narrow(text);
                os().unlock(data);
            }
        os().close_clipboard();
        return is;
    };
    // It reads nothing, leaves nothing of its own there and does not empty it: the clipboard it is at is its station's.
    // Other programs of these tests use the person's clipboard at the same time, each leaving a text of its own.
    const auto reads = [](int ended) { return ended < 100 || ended > 108 || ((ended - 100) & 1) != 0; };
    for (int round = 0; round < 6; ++round) {
        // Every second time within a unit of its starter's, as whoever keeps account of what it starts has it.
        const int  held  = ends("desktop", KAL_SPAWN_CONFINE, round % 2 ? &unit : nullptr);
        const auto after = afterwards();
        std::printf("the clipboard: held %d%s, and on it afterwards \"%s\"\n", held, round % 2 ? " within a unit" : "", after.c_str());
        expect(!reads(held)) << "it reads it: " << held;
        expect(after != "its own" && after != "nothing") << "the clipboard is not as it was: " << after;
    }
    const int free = ends("desktop", 0, nullptr);
    std::printf("held to nothing %d (1 read, 2 wrote, 4 emptied, 8 did not open it), and \"%s\"\n", free, afterwards().c_str());
    kal_close(kal_handle{ KAL_KIND_JOB, unit.h });
}};

UTest what_it_costs{"what_a_confined_start_costs", [] {
    if (!(kal_props(KAL_IFACE_PROCESS) & KAL_PROCESS_PROP_CONFINE)) skip("no container here");
    if (!variable("OKW_VOLUME").empty()) skip("a volume without access lists is mounted");
    scratch s("costs");
    const std::string small = s.dir("small"), big = s.dir("big");
    write_text(small + "\\file", "x");
    for (int i = 0; i < 100; ++i) {
        const std::string d = big + "\\" + std::to_string(i);
        make_directory(d);
        for (int k = 0; k < 100; ++k) write_text(d + "\\" + std::to_string(k), "x");
    }
    const auto timed = [&](const std::string& grant, kal_uintptr flags, int times) {
        double to_start = 0, whole = 0;
        for (int i = 0; i < times; ++i) {
            const kal_u64 t0 = kal_time_monotonic();
            const started t = start(command_of("ends", {}), { grant }, {}, grant, flags);
            const kal_u64 t1 = kal_time_monotonic();
            expect(finished(t) == 7) << "started " << t.error;
            const kal_u64 t2 = kal_time_monotonic();
            to_start += static_cast<double>(t1 - t0) / 1e6;
            whole += static_cast<double>(t2 - t0) / 1e6;
        }
        return std::pair{ to_start / times, whole / times };
    };
    const auto plain = timed(small, 0, 20), held = timed(small, KAL_SPAWN_CONFINE, 20);
    const auto many = timed(big, KAL_SPAWN_CONFINE, 3);
    std::printf("cost: a plain start %.2f ms (to the program's end %.2f); confined %.2f ms (%.2f); confined with a grant of "
                "10,000 files in 100 directories %.0f ms (%.0f)\n",
                plain.first, plain.second, held.first, held.second, many.first, many.second);
}};

// --- directories that come while it runs -------------------------------------
namespace {

kal_handle directory(const std::string& path, bool only_read = false) { return kal_handle{ KAL_KIND_DIR, opened(path, only_read).h }; }
std::string may(kal_dir d, const char* name, kal_uintptr how) {
    kal_file f{};
    const int e = kal_fs_open(d, name, std::strlen(name), how, &f);
    if (e == kal_ok) kal_close(kal_handle{ KAL_KIND_FILE, f.h });
    return e == kal_ok ? "yes" : "no" + std::to_string(e);
}
// What a program finds of two directories it was sent: one to write in, one to read.
std::string finds(const std::vector<kal_handle>& got) {
    if (got.size() != 2 || got[0].kind != KAL_KIND_DIR || got[1].kind != KAL_KIND_DIR) return "not two directories";
    const kal_dir to_write{ got[0].h }, to_read{ got[1].h };
    return "read " + may(to_write, "file", KAL_OPEN_READ) + ", beneath " + may(to_write, "in/file", KAL_OPEN_READ) + ", write "
         + may(to_write, "in/new", KAL_OPEN_WRITE | KAL_OPEN_CREATE) + "; read " + may(to_read, "file", KAL_OPEN_READ) + ", write "
         + may(to_read, "new", KAL_OPEN_WRITE | KAL_OPEN_CREATE);
}
const std::string kAsMeant = "read yes, beneath yes, write yes; read yes, write no6";

}  // namespace

// It is sent two directories by whoever started it, then a connection to somebody else, who sends two more over that once it has
// spoken; and says of each two what it finds. Then it sends on what it was given first, and is sent that by them.
child is_handed{"is-handed", [](std::vector<std::string>) {
    kal_conn up{};
    std::vector<kal_handle> got;
    if (kal_conn_adopt(kal_stdin(), kMessages, &up) != kal_ok) return 1;
    receives(up, got);
    if (!sends(up, finds(got))) return 2;
    receives(up, got);
    if (got.size() != 1 || got[0].kind != KAL_KIND_CONN) return 3;
    const kal_conn other{ got[0].h };
    if (!sends(other, "here")) return 4;
    receives(other, got);
    if (!sends(up, finds(got))) return 5;
    receives(up, got);    // until it has been read, and what it had is looked at
    return 7;
}};
// Somebody else, held to nothing: its input is a connection it takes the other one from.
child hands{"hands", [](std::vector<std::string> a) {
    // <a directory to write in> <one to read>
    kal_conn up{};
    std::vector<kal_handle> got;
    if (kal_conn_adopt(kal_stdin(), kMessages, &up) != kal_ok) return 1;
    receives(up, got);
    if (got.size() != 1 || got[0].kind != KAL_KIND_CONN) return 2;
    const kal_conn to{ got[0].h };
    if (receives(to, got) != "here") return 3;
    if (!sends(to, "two", { directory(a.at(0)), directory(a.at(1), true) })) return 4;
    receives(up, got);    // what it gave is taken back while it runs
    return 7;
}};

UTest directories_that_come_later{"a_directory_that_comes_later_is_of_use_to_a_confined_program", [] {
    if (!(kal_props(KAL_IFACE_PROCESS) & KAL_PROCESS_PROP_CONFINE)) skip("no container here");
    if (!variable("OKW_VOLUME").empty()) skip("a volume without access lists is mounted");
    expect((kal_props(KAL_IFACE_CONN) & ((kal_uintptr)1u << 5)) != 0) << "KAL_CONN_PROP_DIRS_CONFINED";
    scratch s("later");
    const std::string given = s.dir("given");
    std::vector<std::string> made;
    for (const char* name : { "write", "read", "write-too", "read-too" }) {
        made.push_back(s.dir(name));
        write_text(made.back() + "\\file", "x");
        make_directory(made.back() + "\\in");
        write_text(made.back() + "\\in\\file", "y");
        write_text(made.back() + "\\in\\new", "made before");
    }
    expect(os().copy_file(wide(self()).c_str(), wide(given + "\\copy.exe").c_str(), 0) != 0);
    const auto before = lists_of(s.top);
    const int  records_before = records();
    const kal_dir d = opened(given);

    kal_conn held{}, its{}, free_one{}, theirs{}, one{}, two{};
    for (auto [a, b] : { std::pair{ &held, &its }, { &free_one, &theirs }, { &one, &two } }) expect(fatal(kal_conn_pair(kMessages, a, b) == kal_ok));
    const started h = starts_at(d, given, command_of("is-handed", {}), its, KAL_SPAWN_CONFINE | KAL_SPAWN_OWN_NETWORK);
    const started o = starts_at(d, given, command_of("hands", { made[2], made[3] }), theirs, 0);
    expect(fatal(h.error == kal_ok && o.error == kal_ok)) << h.error << " " << o.error;
    close(its), close(theirs);

    std::vector<kal_handle> got;
    expect(sends(held, "two", { directory(made[0]), directory(made[1], true) }));
    const std::string by_its_starter = receives(held, got);
    expect(by_its_starter == kAsMeant) << by_its_starter;
    expect(!differences(before, lists_of(s.top)).empty()) << "nothing was given, and the case shows nothing";
    // The second end is for whoever is held.
    expect(sends(free_one, "it", { connection(one) }) && sends(held, "it", { connection(two) }));
    close(one), close(two);
    const std::string by_another = receives(held, got);
    expect(by_another == kAsMeant) << by_another;
    expect(records() > records_before) << "what another gave is recorded";

    expect(sends(held, "enough"));
    expect(finished(h) == 7);
    // Taken back with its end, also what was given by one that did not start it and runs still.
    const std::string left = left_after(before, s.top);
    expect(left.empty()) << "lists left changed:" << left;
    expect(records_after(records_before) <= records_before);
    expect(sends(free_one, "enough"));
    expect(finished(o) == 7);
    close(held), close(free_one);
}};

// What a confined program sends on is of no more use to another confined one than it is to nobody: whoever is between them vouches for
// nothing they did not open.
child sends_one{"sends-one", [](std::vector<std::string>) {
    kal_conn up{};
    std::vector<kal_handle> got;
    if (kal_conn_adopt(kal_stdin(), kMessages, &up) != kal_ok) return 1;
    kal_dir d{};
    char name[1024];
    kal_uintptr len = 0;
    if (kal_fs_preopen(0, &d, name, sizeof name, &len) != kal_ok) return 2;
    if (!sends(up, "mine", { kal_handle{ KAL_KIND_DIR, d.h } })) return 3;
    receives(up, got);
    return 7;
}};
child looks_into_one{"looks-into-one", [](std::vector<std::string>) {
    kal_conn up{};
    std::vector<kal_handle> got;
    if (kal_conn_adopt(kal_stdin(), kMessages, &up) != kal_ok) return 1;
    receives(up, got);
    return got.size() == 1 && got[0].kind == KAL_KIND_DIR && may(kal_dir{ got[0].h }, "secret", KAL_OPEN_READ) == "no6" ? 7 : 2;
}};
UTest what_is_sent_on{"what_a_confined_program_sends_on_is_vouched_for_by_nobody", [] {
    if (!(kal_props(KAL_IFACE_PROCESS) & KAL_PROCESS_PROP_CONFINE)) skip("no container here");
    if (!variable("OKW_VOLUME").empty()) skip("a volume without access lists is mounted");
    scratch s("on");
    const std::string first = s.dir("first"), second = s.dir("second");
    write_text(first + "\\secret", "x");
    for (const auto& at : { first, second }) expect(os().copy_file(wide(self()).c_str(), wide(at + "\\copy.exe").c_str(), 0) != 0);
    kal_conn a{}, its{}, b{}, theirs{};
    expect(fatal(kal_conn_pair(kMessages, &a, &its) == kal_ok && kal_conn_pair(kMessages, &b, &theirs) == kal_ok));
    const started one = starts_at(opened(first), first, command_of("sends-one", {}), its, KAL_SPAWN_CONFINE);
    const started two = starts_at(opened(second), second, command_of("looks-into-one", {}), theirs, KAL_SPAWN_CONFINE);
    expect(fatal(one.error == kal_ok && two.error == kal_ok)) << one.error << " " << two.error;
    close(its), close(theirs);
    std::vector<kal_handle> got;
    receives(a, got);
    expect(fatal(got.size() == 1 && got[0].kind == KAL_KIND_DIR)) << got.size();
    expect(may(kal_dir{ got[0].h }, "secret", KAL_OPEN_READ) == "yes") << "it is of use here";
    expect(sends(b, "it", got));
    expect(finished(two) == 7) << "it reads what the other one was given";
    expect(sends(a, "enough"));
    expect(finished(one) == 7);
    close(a), close(b);
}};
