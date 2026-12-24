// A console is for the programs that are attached to it (0.24.7). Its stream is carried by no connection, for a copy of its
// handle in another program is that program's own console or none (clause 7.22); and a program that has no console
// opens no window on the person's desktop by starting one. What is typed there to interrupt ends no read of a program that
// takes requests over.
#include <cstring>
#include <string>
#include <string_view>
#include <vector>
#include "../src/win32.h"
#include <openkal/conn.h>
#include <openkal/env.h>
#include <openkal/fs.h>
#include <openkal/process.h>
#include <openkal/stream.h>
#include <openkal/types.h>
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

extern "C" {
OKW_IMPORT BOOL OKW_API AllocConsole(void);
OKW_IMPORT BOOL OKW_API FreeConsole(void);
OKW_IMPORT void* OKW_API GetConsoleWindow(void);
OKW_IMPORT UINT OKW_API GetConsoleCP(void);
}
constexpr DWORD kPseudoConsole = 0x00020016u;    // PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE

namespace {

constexpr kal_uintptr kMessages = KAL_CONN_MESSAGE | KAL_CONN_HANDLES;

char g_self[1024];

// This program's own name, against the volume it is on.
bool locate_self(kal_dir* volume) {
    char image[1024];
    const kal_intptr n = kal_env_image(image, sizeof image - 1);
    if (n < 4 || image[1] != ':') return false;
    image[n] = '\0';
    for (kal_intptr i = 3; i <= n; ++i) g_self[i - 3] = image[i] == '\\' ? '/' : image[i];
    for (kal_uintptr i = 0; i < kal_fs_preopen_count(); ++i) {
        char name[16]{}; kal_uintptr len = 0; kal_dir d{};
        if (kal_fs_preopen(i, &d, name, sizeof name, &len) == kal_ok && len == 2 && name[1] == ':' && (name[0] | 0x20) == (image[0] | 0x20)) {
            *volume = d;
            return true;
        }
    }
    return false;
}

// Whether this program has a console, and whether it is seen.
constexpr int kNone = 10, kUnseen = 11, kSeen = 12;
int console_here() {
    if (GetConsoleCP() == 0) return kNone;
    using Visible = BOOL (OKW_API*)(void*);
    const HANDLE user = LoadLibraryW(L"user32.dll");
    const auto visible = user ? reinterpret_cast<Visible>(GetProcAddress(user, "IsWindowVisible")) : nullptr;
    void* window = GetConsoleWindow();
    return window && visible && visible(window) ? kSeen : kUnseen;
}
const child kSays{"says", [](std::vector<std::string>) { return console_here(); }};
// Reads one line, with requests taken over: 20 where it got it after an interrupt.
const child kReads{"reads", [](std::vector<std::string>) {
    const auto* asked = static_cast<const volatile kal_u32*>(kal_process_stop_requested());
    kal_stream_write(kal_stdout(), "ready", 5);
    char line[64]{};
    const kal_intptr n = kal_stream_read(kal_stdin(), line, sizeof line);
    return *asked == 0 ? 21 : n <= 0 ? 22 : line[0] == 'a' ? 20 : 23;
}};

int said_by_one_started(kal_dir volume, kal_uintptr flags) {
    const std::vector<std::string> command = child_command("says");
    std::vector<const char*> argv;
    std::vector<kal_uintptr> lens;
    for (const auto& a : command) { argv.push_back(a.c_str()); lens.push_back(a.size()); }
    const kal_spawn how{ volume, volume, nullptr, nullptr, 0, flags | KAL_SPAWN_NULL_IN | KAL_SPAWN_NULL_OUT | KAL_SPAWN_NULL_ERR };
    kal_process program{};
    if (kal_process_spawn(&how, g_self, std::strlen(g_self), argv.data(), lens.data(), argv.size(), nullptr, nullptr, 0, nullptr, &program) != kal_ok) return -1;
    int status = -2, terminated = 0;
    kal_process_wait(program, &status, &terminated);
    kal_close(kal_handle{ KAL_KIND_PROCESS, program.h });
    return status;
}

}  // namespace

UTest a_consoles_stream_is_carried_by_no_connection{"a_consoles_stream_is_carried_by_no_connection", [] {
    FreeConsole();
    if (!AllocConsole()) skip("no console could be allocated; not observed");
    HANDLE out = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (out == INVALID_HANDLE_VALUE) skip("the console's output could not be opened; not observed");
    kal_conn mine{}, theirs{};
    expect(fatal(kal_conn_pair(kMessages, &mine, &theirs) == kal_ok));
    const auto send = [&](kal_uintptr kind, HANDLE handle, std::string_view text) {
        kal_handle carried{ kind, reinterpret_cast<kal_uintptr>(handle) };
        const kal_message m{ sizeof(kal_message), const_cast<char*>(text.data()), text.size(), &carried, 1 };
        kal_uintptr sent = 0;
        return kal_conn_send(mine, &m, &sent);
    };
    expect(send(KAL_KIND_STREAM, out, "console") == kal_err_not_supported);
    expect(send(KAL_KIND_STREAM_OWNED, out, "console") == kal_err_not_supported);
    // Nothing of it was sent; any other stream is carried as before.
    kal_stream reads{}, writes{};
    expect(fatal(kal_process_pipe(&writes, &reads) == kal_ok));
    expect(send(KAL_KIND_STREAM, reinterpret_cast<HANDLE>(writes.h), "pipe") == kal_ok);
    char text[16]{};
    kal_handle got[1]{};
    kal_message m{ sizeof(kal_message), text, sizeof text, got, 1 };
    expect(kal_conn_recv(theirs, &m) == kal_ok && std::string_view(text, m.len) == "pipe" && m.count == 1);
    kal_close(got[0]);
    kal_close(kal_handle{ KAL_KIND_STREAM_OWNED, writes.h });
    kal_close(kal_handle{ KAL_KIND_STREAM_OWNED, reads.h });
    kal_close(kal_handle{ KAL_KIND_CONN, mine.h });
    kal_close(kal_handle{ KAL_KIND_CONN, theirs.h });
    CloseHandle(out);
    FreeConsole();
}};

// The console is a pseudo one, whose keys are typed by this program.
UTest an_interrupt_ends_no_read{"an_interrupt_ends_no_read", [] {
    using Create = long (OKW_API*)(COORD_, HANDLE, HANDLE, DWORD, void**);
    using Close  = void (OKW_API*)(void*);
    const HANDLE kernel = LoadLibraryW(L"kernel32.dll");
    const auto create = reinterpret_cast<Create>(GetProcAddress(kernel, "CreatePseudoConsole"));
    const auto close  = reinterpret_cast<Close>(GetProcAddress(kernel, "ClosePseudoConsole"));
    if (!create || !close) skip("this system makes no pseudo console");
    if (GetProcAddress(LoadLibraryW(L"ntdll.dll"), "wine_get_version")) skip("keys written to wine's pseudo console interrupt nobody");
    HANDLE keys_read = nullptr, keys = nullptr, shown = nullptr, shown_write = nullptr;
    expect(fatal(CreatePipe(&keys_read, &keys, nullptr, 0) && CreatePipe(&shown, &shown_write, nullptr, 0)));
    void* console = nullptr;
    if (create(COORD_{80, 25}, keys_read, shown_write, 0, &console) < 0) skip("no pseudo console could be made");
    SetConsoleCtrlHandler(nullptr, FALSE);    // whoever started this may have it ignored, and so what this starts

    STARTUPINFOEXW startup{};
    startup.startup.cb = sizeof startup;
    startup.startup.dwFlags = STARTF_USESTDHANDLES;    // of none: those of the console, and not this program's
    unsigned char room[256];
    unsigned long long size = sizeof room;
    startup.lpAttributeList = room;
    expect(fatal(InitializeProcThreadAttributeList(static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(room), 1, 0, &size)));
    expect(fatal(UpdateProcThreadAttribute(static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(room), 0, kPseudoConsole, console, sizeof console, nullptr, nullptr)));
    std::wstring line;
    for (const auto& word : child_command("reads")) {
        line += L'"';
        for (const char c : word) line += static_cast<wchar_t>(static_cast<unsigned char>(c));
        line += L"\" ";
    }
    PROCESS_INFORMATION program{};
    expect(fatal(CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &startup.startup, &program)));
    const auto type = [&](std::string_view text) { DWORD n = 0; WriteFile(keys, text.data(), static_cast<DWORD>(text.size()), &n, nullptr); };
    std::string all;
    for (int i = 0; i < 500 && all.find("ready") == all.npos; ++i) {
        DWORD there = 0, n = 0;
        char piece[256];
        if (PeekNamedPipe(shown, nullptr, 0, nullptr, &there, nullptr) && there != 0 && ReadFile(shown, piece, sizeof piece, &n, nullptr)) all.append(piece, n);
        else Sleep(20);
    }
    expect(all.find("ready") != all.npos) << all;
    Sleep(200);
    type("\x03");
    Sleep(500);
    type("a\r");
    expect(WaitForSingleObject(program.hProcess, 10000) == 0) << "it has its line";
    DWORD status = 0;
    GetExitCodeProcess(program.hProcess, &status);
    expect(status == 20u) << status;
    TerminateProcess(program.hProcess, 1);
    for (const HANDLE h : {program.hProcess, program.hThread, keys}) CloseHandle(h);
    CloseHandle(shown);
    close(console);
    CloseHandle(keys_read);
    CloseHandle(shown_write);
}};

UTest a_program_without_a_console_opens_no_window{"a_program_without_a_console_opens_no_window", [] {
    kal_dir volume{};
    if (!locate_self(&volume)) skip("this program's own name could not be expressed against a volume");
    FreeConsole();
    expect(fatal(console_here() == kNone));
    // What it starts has a console, for its own programs, that nobody sees; one without a terminal has none.
    const int started = said_by_one_started(volume, 0);
    expect(started == kUnseen) << started;
    const int without = said_by_one_started(volume, KAL_SPAWN_NO_TERMINAL);
    expect(without == kNone) << without;
}};
