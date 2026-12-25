// A program of this system that uses a library written above openkal (openkal 0.27.5,
// clause 10.2): it states that the process is its own by defining `openkal_process_lent',
// and what it arranged is found as it left it.
//
//   1. a fault ends the program as the program has it: no report is made of it, and the
//      filter the program sets for itself is not replaced by any operation;
//   2. the first directory is the one the program works in whenever a name beneath it is
//      used, and is not held: the program leaves it and removes it;
//   3. the named values are those the program has now;
//   4. a program started in the first directory works where this one does;
//   5. what needs a treatment of the process is not claimed, and refused.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include "../src/win32.h"
#include <openkal/debug.h>
#include <openkal/env.h>
#include <openkal/fs.h>
#include <openkal/process.h>
#include <openkal/prof.h>
#include <openkal/stream.h>
#include <openkal/types.h>
#include <openkal/version.h>
import mcpplibs.mtest;

using namespace mcpplibs::mtest;
namespace fs = std::filesystem;

extern "C" const int openkal_process_lent = 1;
extern "C" OKW_IMPORT BOOL OKW_API SetEnvironmentVariableW(LPCWSTR, LPCWSTR);

namespace {
kal_dir granted(kal_uintptr index, std::string* name = nullptr) {
    kal_dir d{}; char n[4096]; kal_uintptr len = 0;
    if (kal_fs_preopen(index, &d, n, sizeof n, &len) != kal_ok) return kal_dir{};
    if (name) name->assign(n, len);
    return d;
}

std::string read_beneath(kal_dir d, const std::string& name) {
    kal_file f{}; char text[256];
    if (kal_fs_open(d, name.data(), name.size(), KAL_OPEN_READ, &f) != kal_ok) return "<refused>";
    const kal_intptr n = kal_fs_read_at(f, text, sizeof text, 0);
    kal_close(kal_handle{ KAL_KIND_FILE, f.h });
    return n < 0 ? "<unread>" : std::string(text, static_cast<std::size_t>(n));
}

struct scratch {
    fs::path at, before = fs::current_path();
    scratch() {
        at = fs::canonical(fs::temp_directory_path()) / ("okw-lent-" + std::to_string(GetCurrentProcessId()));
        for (const char* d : { "one", "two" }) { fs::create_directories(at / d); std::ofstream(at / d / "name") << d; }
    }
    ~scratch() { std::error_code e; fs::current_path(before, e); fs::remove_all(at, e); }
};

std::string variable(const char* name) {
    char v[256]; const kal_intptr n = kal_env_var(name, std::strlen(name), v, sizeof v);
    return n < 0 ? "<none>" : std::string(v, static_cast<std::size_t>(n));
}

// This program again, as the child `mode', through openkal, working in the first directory, with
// `err' as its error stream where it is given one; its status.
int started(const char* mode, kal_stream err = kal_stream{ 0 }) {
    const std::vector<std::string> command = child_command(mode);
    std::vector<const char*> argv; std::vector<kal_uintptr> lens;
    for (auto const& a : command) { argv.push_back(a.c_str()); lens.push_back(a.size()); }
    char image[4096];
    const kal_intptr n = kal_env_image(image, sizeof image);
    if (n <= 3 || image[1] != ':') return -1;
    // The volume the image is on, by the name it is granted under.
    kal_dir volume{};
    for (kal_uintptr i = 1; i < kal_fs_preopen_count(); ++i) {
        std::string name;
        const kal_dir d = granted(i, &name);
        if (name.size() == 2 && name[1] == ':' && (name[0] | 0x20) == (image[0] | 0x20)) volume = d;
    }
    std::string rest(image + 3, static_cast<std::size_t>(n) - 3);
    for (char& c : rest) if (c == '\\') c = '/';
    const kal_spawn how{ volume, granted(0), nullptr, nullptr, 0, 0 };
    const kal_spawn_streams streams{ kal_stream{ 0 }, kal_stream{ 0 }, err };
    kal_process p{}; int status = -1, terminated = 0;
    if (kal_process_spawn(&how, rest.data(), rest.size(), argv.data(), lens.data(), argv.size(),
                          nullptr, nullptr, 0, err.h ? &streams : nullptr, &p) != kal_ok) return -1;
    kal_process_wait(p, &status, &terminated);
    kal_close(kal_handle{ KAL_KIND_PROCESS, p.h });
    return status;
}

long OKW_API mine(EXCEPTION_POINTERS_*) { return 0; }
}  // namespace

child works_in{"works-in", [](std::vector<std::string>) { return fs::current_path().filename() == "two" ? 0 : 5; }};
child faults{"faults", [](std::vector<std::string>) { *static_cast<volatile int*>(nullptr) = 1; return 0; }};

UTest a_fault{"a_fault_is_ended_as_the_program_has_it", [] {
    const auto before = SetUnhandledExceptionFilter(&mine);
    kal_stream to_read{}, to_write{};
    expect(kal_process_pipe(&to_read, &to_write) == kal_ok) << "a pipe";
    started("faults", to_write);
    kal_close(kal_handle{ KAL_KIND_STREAM_OWNED, to_write.h });
    std::string said; char b[512];
    for (kal_intptr n; (n = kal_stream_read(to_read, b, sizeof b)) > 0; ) said.append(b, static_cast<std::size_t>(n));
    kal_close(kal_handle{ KAL_KIND_STREAM_OWNED, to_read.h });
    expect(said.find("openkal: fault") == std::string::npos) << "no report is made of it" << said;
    expect(SetUnhandledExceptionFilter(before) == &mine) << "the program's filter is the one it set";
}};

UTest directories{"the_first_directory_is_the_programs_when_it_is_used", [] {
    const scratch s;
    std::string name;
    fs::current_path(s.at / "one");
    const kal_dir first = granted(0, &name);
    expect(eq(name, (s.at / "one").generic_string())) << "it has the name of the directory";
    expect(eq(read_beneath(first, "name"), std::string("one"))) << "a name beneath it";
    fs::current_path(s.at / "two");
    expect(eq(read_beneath(first, "name"), std::string("two"))) << "the same handle after the program works elsewhere";
    granted(0, &name);
    expect(eq(name, (s.at / "two").generic_string())) << "and its name";
    expect(eq(started("works-in"), 0)) << "a program started in it";

    kal_uintptr it = 0; char entry[64]; kal_uintptr n = 0; int kind = 0, seen = 0;
    if (kal_fs_list_begin(first, &it) == kal_ok)
        while (kal_fs_list_next(first, &it, entry, sizeof entry, &n, &kind) == kal_ok && n != 0) seen += std::string(entry, n) == "name";
    expect(eq(seen, 1)) << "it is listed";
    kal_close(kal_handle{ KAL_KIND_DIR, first.h });
    expect(eq(read_beneath(first, "name"), std::string("two"))) << "a granted directory is not the caller's to release";

    // Opened by nobody else, sharing nothing: it is so only where no handle of it is open.
    const std::wstring left = (s.at / "one").wstring();
    void* alone = CreateFileW(left.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    expect(alone != INVALID_HANDLE_VALUE) << "the directory the program left is not held";
    if (alone != INVALID_HANDLE_VALUE) CloseHandle(alone);
    std::error_code e;
    fs::remove_all(s.at / "one", e);
    expect(!e && !fs::exists(s.at / "one")) << "and is removed";

    int volumes = 0;
    for (kal_uintptr i = 1; i < kal_fs_preopen_count(); ++i) {
        const kal_dir d = granted(i, &name);
        if (name.size() == 2 && name[1] == ':') volumes += (kal_fs_props(d) & KAL_FS_PROP_MODIFIED_TIME) != 0;
    }
    expect(volumes >= 1) << "the volumes are there";
}};

UTest values{"the_named_values_are_the_programs_now", [] {
    expect(eq(variable("OKW_LENT"), std::string("<none>"))) << "not there yet";
    const kal_uintptr count = kal_env_var_count();
    SetEnvironmentVariableW(L"OKW_LENT", L"one");
    expect(eq(variable("OKW_LENT"), std::string("one"))) << "set by the program";
    expect(eq(variable("okw_Lent"), std::string("one"))) << "whatever the case it is asked in";
    expect(eq(kal_env_var_count(), count + 1)) << "it is counted";
    int found = 0;
    for (kal_uintptr i = 0; i < kal_env_var_count(); ++i) {
        char n[256]; const kal_intptr k = kal_env_var_at(i, n, sizeof n);
        found += k > 0 && std::string(n, static_cast<std::size_t>(k)) == "OKW_LENT";
    }
    expect(eq(found, 1)) << "and listed";
    SetEnvironmentVariableW(L"OKW_LENT", L"C:\\a \u00e4");
    expect(eq(variable("OKW_LENT"), std::string("C:\\a \xc3\xa4"))) << "changed by the program, as it was set";
    SetEnvironmentVariableW(L"OKW_LENT", nullptr);
    expect(eq(variable("OKW_LENT"), std::string("<none>"))) << "taken away by the program";
}};

UTest claims{"what_needs_a_treatment_of_the_process_is_not_claimed", [] {
    const kal_uintptr process = kal_props(KAL_IFACE_PROCESS);
    expect((process & KAL_PROCESS_PROP_LENT) != 0) << "the statement is kept to";
    expect((process & KAL_PROCESS_PROP_STOP_REQUESTED) == 0 && kal_process_stop_requested() == nullptr) << "requests to end";
    expect((process & KAL_PROCESS_PROP_FOREGROUND) == 0) << "the console's foreground";
    expect(kal_props(KAL_IFACE_PROF) == 0 && kal_prof_sample_begin(100) == kal_err_not_supported) << "samples";
    expect(kal_props(KAL_IFACE_DEBUG) == 0) << "the report of a fault";
}};
