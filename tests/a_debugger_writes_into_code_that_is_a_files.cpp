// The code of an image that is a file's takes a debugger's breakpoints (openkal-windows 0.24.8), as the code of
// this system's own libraries does. A debugger writes them with WriteProcessMemory, which makes the page writable
// for the length of the write; this system refuses that for a view that was mapped to be read. What was written is
// this process's own: the file, and another mapping of it, hold what they held.
#include "../src/win32.h"
#include <openkal/exec.h>
#include <openkal/fs.h>
#include <openkal/stream.h>
#include <openkal/types.h>
#include <openkal/version.h>
import std;
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

extern "C" OKW_IMPORT BOOL OKW_API WriteProcessMemory(HANDLE, LPVOID, LPCVOID, unsigned long long, unsigned long long*);

namespace {
constexpr kal_uintptr kBlock = 65536;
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
int result(const void* code) { return reinterpret_cast<int (*)()>(const_cast<void*>(code))(); }
}

UTest written{"a debugger writes into code that is a file's", [] {
    if (!(kal_props(KAL_IFACE_EXEC) & KAL_EXEC_PROP_FILE)) skip("a part of a region is not made a file's here");
    kal_dir here{};
    char n[512];
    kal_uintptr l = 0;
    expect(fatal(kal_fs_preopen(0, &here, n, sizeof n, &l) == kal_ok));
    const std::string name = "okw-code.bin";
    std::vector<unsigned char> bytes(kBlock);
    std::ranges::copy(kCode, bytes.begin());
    kal_file f{};
    expect(fatal(kal_fs_open(here, name.data(), name.size(), KAL_OPEN_WRITE | KAL_OPEN_CREATE | KAL_OPEN_TRUNCATE, &f) == kal_ok));
    expect(kal_stream_write(kal_stream_of(kal_handle{KAL_KIND_FILE, f.h}), bytes.data(), kBlock) == static_cast<kal_intptr>(kBlock));
    kal_close(kal_handle{KAL_KIND_FILE, f.h});

    kal_file r{};
    expect(fatal(kal_fs_open(here, name.data(), name.size(), KAL_OPEN_READ, &r) == kal_ok));
    unsigned char* place[2] = {};
    for (auto& p : place) {
        p = static_cast<unsigned char*>(kal_exec_alloc(kBlock));
        expect(fatal(p != nullptr));
        expect(fatal(kal_exec_map_part(p, 0, kBlock, r, 0, KAL_EXEC_MAP_EXECUTE) == kal_ok));
        expect(result(p) == 42);
    }
    unsigned long long done = 0;
    expect(WriteProcessMemory(GetCurrentProcess(), place[0] + kAt, &kOther, 1, &done) && done == 1) << "error " << GetLastError();
    expect(result(place[0]) == 43) << "what was written is not what runs";
    expect(result(place[1]) == 42) << "another mapping of the file was changed";
    // The protection is what it was: the program does not write into its code.
    MEMORY_BASIC_INFORMATION_ m{};
    expect(VirtualQuery(place[0], &m, sizeof m) != 0 && m.Protect == PAGE_EXECUTE_READ) << m.Protect;

    unsigned char again[sizeof kCode] = {};
    expect(kal_stream_read(kal_stream_of(kal_handle{KAL_KIND_FILE, r.h}), again, sizeof again) == static_cast<kal_intptr>(sizeof again));
    expect(std::ranges::equal(again, kCode)) << "the file was changed";
    kal_close(kal_handle{KAL_KIND_FILE, r.h});
    for (auto* p : place) kal_exec_free(p, kBlock);
    kal_fs_remove(here, name.data(), name.size());
}};
