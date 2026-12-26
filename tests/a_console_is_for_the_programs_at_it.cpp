// A console is for the programs that are attached to it (0.24.7). Its stream is carried by no connection, for a copy of its
// handle in another program is that program's own console or none (clause 7.22); and a program that has no console
// opens no window on the person's desktop by starting one, which has its starter's streams all the same (0.24.11). What is
// typed there to interrupt ends no read of a program that takes requests over, and is for the unit that was given the
// foreground.
#include <cstdio>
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
#include <openkal/terminal.h>
#include <openkal/types.h>
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

extern "C" {
OKW_IMPORT BOOL OKW_API AllocConsole(void);
OKW_IMPORT BOOL OKW_API FreeConsole(void);
OKW_IMPORT void* OKW_API GetConsoleWindow(void);
OKW_IMPORT UINT OKW_API GetConsoleCP(void);
OKW_IMPORT unsigned long long OKW_API GetTickCount64(void);
OKW_IMPORT BOOL OKW_API SetStdHandle(DWORD, HANDLE);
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
const child kTells{"tells", [](std::vector<std::string>) { return kal_stream_write(kal_stdout(), "told", 4) == 4 ? 40 : 41; }};
// Reads one line, with requests taken over: 20 where it got it after an interrupt.
const child kReads{"reads", [](std::vector<std::string>) {
    const auto* asked = static_cast<const volatile kal_u32*>(kal_process_stop_requested());
    kal_stream_write(kal_stdout(), "ready", 5);
    char line[64]{};
    const kal_intptr n = kal_stream_read(kal_stdin(), line, sizeof line);
    return *asked == 0 ? 21 : n <= 0 ? 22 : line[0] == 'a' ? 20 : 23;
}};

// Reads keys as they come, and answers each line.
const child kAnswers{"answers", [](std::vector<std::string>) {
    kal_terminal_set_mode(kal_stdin(), KAL_TERM_PASS_CONTROL | KAL_TERM_PASS_INPUT);
    kal_stream_write(kal_stdout(), "ready", 5);
    std::string line;
    char piece[256];
    for (kal_intptr n; (n = kal_stream_read(kal_stdin(), piece, sizeof piece)) > 0;)
        for (kal_intptr i = 0; i < n; ++i) {
            if (piece[i] != '\r') { line += piece[i]; continue; }
            const std::string answer = "<" + line + ">\r\n";
            kal_stream_write(kal_stdout(), answer.data(), answer.size());
            line.clear();
        }
    return 0;
}};

// The status of this program started again as that child, in a unit of its own where it is given the foreground.
int status_of(std::string_view name, kal_dir volume, kal_uintptr flags, void (*meanwhile)(kal_process) = nullptr) {
    const std::vector<std::string> command = child_command(name);
    std::vector<const char*> argv;
    std::vector<kal_uintptr> lens;
    for (const auto& a : command) { argv.push_back(a.c_str()); lens.push_back(a.size()); }
    kal_job unit{};
    const kal_spawn how{ volume, volume, flags & KAL_SPAWN_FOREGROUND ? &unit : nullptr, nullptr, 0, flags };
    kal_process program{};
    if (kal_process_spawn(&how, g_self, std::strlen(g_self), argv.data(), lens.data(), argv.size(), nullptr, nullptr, 0, nullptr, &program) != kal_ok) return -1;
    if (meanwhile) meanwhile(program);
    int status = -2, terminated = 0;
    kal_process_wait(program, &status, &terminated);
    kal_close(kal_handle{ KAL_KIND_PROCESS, program.h });
    if (unit.h) kal_close(kal_handle{ KAL_KIND_JOB, unit.h });
    return status;
}
// Runs a command for a person as a shell does. 30, and 2 for each request it had itself meanwhile, and 1 where it has the
// next one once that has ended.
const child kGives{"gives", [](std::vector<std::string>) {
    const auto* asked = static_cast<const volatile kal_u32*>(kal_process_stop_requested());
    kal_dir volume{};
    if (!locate_self(&volume) || status_of("reads", volume, KAL_SPAWN_FOREGROUND) != 20) return 29;
    const kal_u32 meanwhile = *asked;
    kal_stream_write(kal_stdout(), "alone", 5);
    for (int i = 0; i < 500 && *asked == meanwhile; ++i) Sleep(20);
    return 30 + 2 * static_cast<int>(meanwhile) + (*asked != meanwhile);
}};

// Starts that one, asks it to end when the case says so, and ends as it does.
HANDLE the_word() { return CreateSemaphoreW(nullptr, 0, 1, L"Local\\openkal-test-the-word"); }
const child kAsks{"asks", [](std::vector<std::string>) {
    kal_process_stop_requested();    // what is typed is not for this one
    kal_dir volume{};
    if (!locate_self(&volume)) return 28;
    return status_of("gives", volume, 0, [](kal_process one) {
        WaitForSingleObject(the_word(), 20000);
        if (kal_process_terminate(one) == kal_ok) kal_stream_write(kal_stdout(), "asked", 5);
    });
}};

// A console with a person at it: a pseudo one, whose keys are typed by this program.
class Person {
public:
    explicit Person(std::string_view starts) {
        using Create = long (OKW_API*)(COORD_, HANDLE, HANDLE, DWORD, void**);
        const HANDLE kernel = LoadLibraryW(L"kernel32.dll");
        const auto create = reinterpret_cast<Create>(GetProcAddress(kernel, "CreatePseudoConsole"));
        close_ = reinterpret_cast<Close>(GetProcAddress(kernel, "ClosePseudoConsole"));
        if (!create || !close_) skip("this system makes no pseudo console");
        if (GetProcAddress(LoadLibraryW(L"ntdll.dll"), "wine_get_version")) skip("keys written to wine's pseudo console interrupt nobody");
        expect(fatal(CreatePipe(&keys_read_, &keys_, nullptr, 0) && CreatePipe(&shown_, &shown_write_, nullptr, 0)));
        if (create(COORD_{80, 25}, keys_read_, shown_write_, 0, &console_) < 0) skip("no pseudo console could be made");
        SetConsoleCtrlHandler(nullptr, FALSE);    // whoever started this may have it ignored, and so what this starts

        STARTUPINFOEXW startup{};
        startup.startup.cb = sizeof startup;
        startup.startup.dwFlags = STARTF_USESTDHANDLES;    // of none: those of the console, and not this program's
        unsigned char room[256];
        unsigned long long size = sizeof room;
        startup.lpAttributeList = room;
        expect(fatal(InitializeProcThreadAttributeList(static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(room), 1, 0, &size)));
        expect(fatal(UpdateProcThreadAttribute(static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(room), 0, kPseudoConsole, console_, sizeof console_, nullptr, nullptr)));
        std::wstring line;
        for (const auto& word : child_command(starts)) {
            line += L'"';
            for (const char c : word) line += static_cast<wchar_t>(static_cast<unsigned char>(c));
            line += L"\" ";
        }
        expect(fatal(CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &startup.startup, &program_)));
    }
    Person(const Person&) = delete;
    ~Person() {
        TerminateProcess(program_.hProcess, 1);
        for (const HANDLE h : {program_.hProcess, program_.hThread, keys_, shown_})
            if (h) CloseHandle(h);
        if (console_) close_(console_);
        for (const HANDLE h : {keys_read_, shown_write_})
            if (h) CloseHandle(h);
    }
    // Waits until the program says so, and a moment more, until it waits itself.
    bool is_told(std::string_view text) {
        for (int i = 0; i < 500 && said_.find(text) == said_.npos; ++i) {
            DWORD there = 0, n = 0;
            char piece[256];
            if (PeekNamedPipe(shown_, nullptr, 0, nullptr, &there, nullptr) && there != 0 && ReadFile(shown_, piece, sizeof piece, &n, nullptr)) said_.append(piece, n);
            else Sleep(20);
        }
        Sleep(200);
        return said_.find(text) != said_.npos;
    }
    void types(std::string_view text) {
        DWORD n = 0;
        WriteFile(keys_, text.data(), static_cast<DWORD>(text.size()), &n, nullptr);
        Sleep(500);
    }
    // Whether a line whose keys come one right behind another is answered.
    bool is_answered(std::string_view line) {
        DWORD n = 0;
        WriteFile(keys_, line.data(), static_cast<DWORD>(line.size()), &n, nullptr);
        WriteFile(keys_, "\r", 1, &n, nullptr);
        const std::string answer = "<" + std::string(line) + ">";
        const unsigned long long until = GetTickCount64() + 3000;
        said_.clear();
        while (said_.find(answer) == said_.npos && GetTickCount64() < until) {
            DWORD there = 0;
            char piece[256];
            if (PeekNamedPipe(shown_, nullptr, 0, nullptr, &there, nullptr) && there != 0 && ReadFile(shown_, piece, sizeof piece, &n, nullptr)) said_.append(piece, n);
            else Sleep(0);
        }
        return said_.find(answer) != said_.npos;
    }
    int ends() {
        if (WaitForSingleObject(program_.hProcess, 20000) != 0) return -1;
        DWORD status = 0;
        GetExitCodeProcess(program_.hProcess, &status);
        return static_cast<int>(status);
    }
    const std::string& said() const { return said_; }

private:
    using Close = void (OKW_API*)(void*);
    Close               close_ = nullptr;
    HANDLE              keys_read_ = nullptr, keys_ = nullptr, shown_ = nullptr, shown_write_ = nullptr;
    void*               console_ = nullptr;
    PROCESS_INFORMATION program_{};
    std::string         said_;
};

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

UTest an_interrupt_ends_no_read{"an_interrupt_ends_no_read", [] {
    Person person{"reads"};
    expect(person.is_told("ready")) << person.said();
    person.types("\x03");
    person.types("a\r");
    const int status = person.ends();
    expect(status == 20) << status;
}};

// The console's own read, waiting, misses about one in two thousand of these.
UTest a_key_is_not_left_behind_a_read_that_waits{"a_key_is_not_left_behind_a_read_that_waits", [] {
    Person person{"answers"};
    expect(person.is_told("ready")) << person.said();
    int lines = 0, left = 0;
    for (const unsigned long long until = GetTickCount64() + 12000; GetTickCount64() < until && left == 0; ++lines)
        if (!person.is_answered("w" + std::to_string(lines))) ++left;
    std::printf("%d lines\n", lines);
    expect(eq(left, 0) && lines > 1000) << lines << " lines; the last was shown as " << person.said();
}};

UTest an_interrupt_is_for_the_unit_in_the_foreground{"an_interrupt_is_for_the_unit_in_the_foreground", [] {
    const HANDLE word = the_word();
    Person person{"asks"};
    expect(person.is_told("ready")) << person.said();
    person.types("\x03");
    // What another program asks is a request to the one it names, whoever has the foreground.
    ReleaseSemaphore(word, 1, nullptr);
    expect(person.is_told("asked")) << person.said();
    person.types("a\r");
    expect(person.is_told("alone")) << person.said();
    person.types("\x03");
    const int status = person.ends();
    expect(status == 33) << status;
    CloseHandle(word);
}};

UTest a_program_without_a_console_opens_no_window{"a_program_without_a_console_opens_no_window", [] {
    kal_dir volume{};
    if (!locate_self(&volume)) skip("this program's own name could not be expressed against a volume");
    FreeConsole();
    expect(fatal(console_here() == kNone));
    // What it starts has a console, for its own programs, that nobody sees; one without a terminal has none.
    constexpr kal_uintptr kNoStreams = KAL_SPAWN_NULL_IN | KAL_SPAWN_NULL_OUT | KAL_SPAWN_NULL_ERR;
    const int started = status_of("says", volume, kNoStreams);
    expect(started == kUnseen) << started;
    const int without = status_of("says", volume, kNoStreams | KAL_SPAWN_NO_TERMINAL);
    expect(without == kNone) << without;

    // The streams it states none of are its starter's, with a console of its own as without one.
    for (const kal_uintptr flags : {kal_uintptr{0}, kal_uintptr{KAL_SPAWN_NO_TERMINAL}}) {
        kal_stream reads{}, writes{};
        expect(fatal(kal_process_pipe(&reads, &writes) == kal_ok));
        const HANDLE before = GetStdHandle(STD_OUTPUT_HANDLE);
        SetStdHandle(STD_OUTPUT_HANDLE, reinterpret_cast<HANDLE>(writes.h));
        const int told = status_of("tells", volume, KAL_SPAWN_NULL_IN | KAL_SPAWN_NULL_ERR | flags);
        const int alone = status_of("tells", volume, flags);    // none stated
        SetStdHandle(STD_OUTPUT_HANDLE, before);
        kal_close(kal_handle{ KAL_KIND_STREAM_OWNED, writes.h });
        std::string heard;
        char piece[16];
        for (kal_intptr n; (n = kal_stream_read(reads, piece, sizeof piece)) > 0;) heard.append(piece, static_cast<std::size_t>(n));
        kal_close(kal_handle{ KAL_KIND_STREAM_OWNED, reads.h });
        expect(told == 40 && alone == 40) << told << " " << alone;
        expect(heard == "toldtold") << "\"" << heard << "\", flags " << flags;
    }
}};
