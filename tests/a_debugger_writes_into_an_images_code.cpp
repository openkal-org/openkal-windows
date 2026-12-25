// Code a program places takes a debugger's breakpoints (openkal-windows 0.24.8). A debugger writes them with
// WriteProcessMemory, which this system refuses for a view of a section once it is to be read and executed; so a
// process that a debugger holds is given regions of its own memory. This program starts a copy of itself as a
// debugger does and lets it run; the copy writes into its code as the debugger would.
#include "../src/win32.h"
#include <openkal/exec.h>
#include <openkal/types.h>
#include <openkal/version.h>
import std;
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

extern "C" {
OKW_IMPORT BOOL OKW_API WriteProcessMemory(HANDLE, LPVOID, LPCVOID, unsigned long long, unsigned long long*);
OKW_IMPORT BOOL OKW_API WaitForDebugEvent(void*, DWORD);
OKW_IMPORT BOOL OKW_API ContinueDebugEvent(DWORD, DWORD, DWORD);
}

namespace {
constexpr DWORD kDebugOnlyThisProcess = 0x2;
constexpr DWORD kExceptionEvent = 1, kExitProcessEvent = 5;
constexpr DWORD kBreakpoint = 0x80000003, kContinue = 0x00010002, kNotHandled = 0x80010001;
struct alignas(8) debug_event { DWORD code, process, thread, pad; DWORD first; unsigned char rest[172]; };

// A function that returns 42, and the place in it of what makes it 43.
#if defined(__aarch64__)
constexpr unsigned char kCode[] = { 0x40, 0x05, 0x80, 0x52, 0xc0, 0x03, 0x5f, 0xd6 };   // mov w0, #42; ret
constexpr std::size_t kAt = 0;
constexpr unsigned char kOther = 0x60;
#else
constexpr unsigned char kCode[] = { 0xb8, 0x2a, 0x00, 0x00, 0x00, 0xc3 };               // mov eax, 42; ret
constexpr std::size_t kAt = 1;
constexpr unsigned char kOther = 0x2b;
#endif

// Places the function and writes into it as a debugger does: 0 where what was written is what runs.
int placed_and_written() {
    if (!IsDebuggerPresent()) return 2;
    constexpr kal_uintptr size = 65536;
    auto* const p = static_cast<unsigned char*>(kal_exec_alloc(size));
    if (!p) return 3;
    std::ranges::copy(kCode, p);
    if (kal_exec_publish(p, size) != kal_ok) return 4;
    const auto result = [&] { return reinterpret_cast<int (*)()>(reinterpret_cast<void*>(p))(); };
    if (result() != 42) return 5;
    unsigned long long done = 0;
    if (!WriteProcessMemory(GetCurrentProcess(), p + kAt, &kOther, 1, &done) || done != 1) return 6;
    if (result() != 43) return 7;
    if (kal_props(KAL_IFACE_EXEC) & KAL_EXEC_PROP_FILE) return 8;   // a part that is a file's would refuse the write
    kal_exec_free(p, size);
    return 0;
}
}

child debugged{"debugged", [](std::vector<std::string>) { return placed_and_written(); }};

UTest written{"a debugger writes into an image's code", [] {
    std::wstring line;
    for (const auto& word : child_command("debugged"))
        line += (line.empty() ? L"\"" : L" \"") + std::filesystem::path(word).wstring() + L"\"";
    STARTUPINFOW start{};
    start.cb = sizeof start;
    PROCESS_INFORMATION started{};
    expect(fatal(CreateProcessW(nullptr, line.data(), nullptr, nullptr, 0, kDebugOnlyThisProcess, nullptr, nullptr, &start, &started) != 0))
        << "error " << GetLastError();
    DWORD status = 99;
    bool ended = false;
    debug_event e{};
    while (!ended && WaitForDebugEvent(&e, 60000)) {
        ended = e.code == kExitProcessEvent;
        if (ended) status = e.first;
        // The system stops a program at its start with a breakpoint of its own; what else the program meets is its own.
        const bool own = e.code == kExceptionEvent && e.first != kBreakpoint;
        ContinueDebugEvent(e.process, e.thread, own ? kNotHandled : kContinue);
    }
    CloseHandle(started.hThread);
    CloseHandle(started.hProcess);
    expect(ended) << "the copy did not end";
    expect(status == 0) << "the copy ended with " << status;
}};
