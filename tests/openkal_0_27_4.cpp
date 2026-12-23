// What openkal-windows 0.24.6 does for openkal 0.27.4, with this system's own command interpreter, which knows
// nothing of openkal: a unit is every program its first one started, whoever's console or job they took, and is
// paused as one by the system (clause 7.26); a listing and an enquiry say the same of when a node changed.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "../src/win32.h"
#include <openkal/fs.h>
#include <openkal/process.h>
#include <openkal/stream.h>
#include <openkal/time.h>
#include <openkal/version.h>
import mcpplibs.mtest;

extern "C" OKW_IMPORT BOOL OKW_API SetFileAttributesA(const char*, DWORD);

using namespace mcpplibs::mtest;

namespace {

// The volume the system is on.
kal_dir system_volume() {
    for (kal_uintptr i = 0; i < kal_fs_preopen_count(); ++i) {
        kal_dir d{}; char name[16]{}; kal_uintptr len = 0;
        if (kal_fs_preopen(i, &d, name, sizeof name, &len) == kal_ok && len == 2 && (name[0] | 0x20) == 'c' && name[1] == ':') return d;
    }
    return kal_dir{};
}
int interpret(const std::string& line, kal_uintptr flags, kal_job* unit, kal_process* out) {
    const kal_dir c = system_volume();
    const char* argv[] = { "cmd.exe", " /d /c ", line.c_str() };
    const kal_uintptr lens[] = { 7, 7, line.size() };
    const kal_spawn how{ c, c, unit, nullptr, 0,
                         flags | KAL_SPAWN_ONE_STRING | KAL_SPAWN_NULL_IN | KAL_SPAWN_NULL_OUT | KAL_SPAWN_NULL_ERR };
    return kal_process_spawn(&how, "Windows/System32/cmd.exe", 24, argv, lens, 3, nullptr, nullptr, 0, nullptr, out);
}
template <class F> bool eventually(F&& holds) {
    for (int i = 0; i < 2000; ++i) { if (holds()) return true; kal_time_sleep(5000000u); }
    return false;
}

}  // namespace

UTest paused{"a_unit_of_busy_programs_is_paused_by_the_system", [] {
    if ((kal_props(KAL_IFACE_PROCESS) & KAL_PROCESS_PROP_JOB_PAUSE) == 0) { skip("this environment freezes no job"); return; }
    kal_job unit{};
    kal_process first{};
    // Each loops until it is ended; the second is started by the first, in the background.
    const std::string busy = "for /l %i in (0,0,1) do @rem";
    const int e = interpret("start /b cmd /d /c \"" + busy + "\" & " + busy, KAL_SPAWN_KEEP_UNIT, &unit, &first);
    if (e != kal_ok) { fail("a kept unit is formed"); return; }
    kal_u64 ids[16]{};
    kal_uintptr n = 0;
    expect(eventually([&] { return kal_process_job_members(unit, ids, 16, &n) == kal_ok && n >= 2; })) << "both are its programs: " << n;
    char name[64]{};
    expect(kal_process_name(first, name, sizeof name - 1) == 7 && std::string(name) == "cmd.exe") << "the first is asked for its name: " << name;

    const auto spent = [&] { kal_job_usage u{}; u.self_size = sizeof u; kal_process_job_usage(unit, &u); return u.cpu_ns; };
    kal_time_sleep(300000000u);
    expect(spent() > 0) << "they run";
    expect(kal_process_job_pause(unit) == kal_ok) << "the unit is paused";
    kal_time_sleep(50000000u);   // the system counts a tick to whoever runs when it falls
    const kal_u64 at = spent();
    kal_time_sleep(500000000u);
    expect(spent() == at) << "none of them runs: " << spent() - at;
    expect(kal_process_job_pause(unit) == kal_ok) << "it is paused again, which changes nothing";
    expect(kal_process_job_resume(unit) == kal_ok && eventually([&] { return spent() > at; })) << "once resumed, they go on";
    expect(kal_process_job_resume(unit) == kal_ok) << "it is resumed again, which changes nothing";

    // Paused again, it is observed by its reference and ended without being resumed.
    char reference[256]{};
    kal_uintptr used = 0;
    kal_job seen{};
    kal_u32 state = 0;
    expect(kal_process_job_reference(unit, reference, sizeof reference, &used) == kal_ok && kal_process_job_open(reference, used, &seen) == kal_ok
           && kal_process_job_observe(seen, reference, used, &state) == kal_ok && state == KAL_JOB_OCCUPIED) << "its reference observes it";
    expect(kal_process_job_pause(unit) == kal_ok);
    expect(fatal(kal_process_job_terminate(unit) == kal_ok));
    int status = 0, terminated = 0;
    expect(kal_process_wait(first, &status, &terminated) == kal_ok && terminated == 1) << "it ends paused";
    expect(eventually([&] { return kal_process_job_members(unit, ids, 16, &n) == kal_ok && n == 0; })) << "with all its programs: " << n;
    expect(kal_process_job_observe(seen, reference, used, &state) == kal_ok && state == KAL_JOB_EMPTY) << "and its reference says so";
    kal_close(kal_handle{ KAL_KIND_JOB, seen.h });
    kal_close(kal_handle{ KAL_KIND_JOB, unit.h });
    kal_close(kal_handle{ KAL_KIND_PROCESS, first.h });
}};

UTest changed{"a_listing_and_an_enquiry_say_when_a_node_changed", [] {
    kal_dir here{};
    char name[1]; kal_uintptr len = 0;
    expect(fatal(kal_fs_preopen(0, &here, name, 0, &len) == kal_ok));
    static constexpr char file[] = "openkal-0-27-4.tmp";
    kal_file f{};
    expect(fatal(kal_fs_open(here, file, sizeof file - 1, KAL_OPEN_WRITE | KAL_OPEN_CREATE | KAL_OPEN_TRUNCATE, &f) == kal_ok));
    kal_stream_write(kal_stream_of(kal_handle{ KAL_KIND_FILE, f.h }), "x", 1);
    kal_close(kal_handle{ KAL_KIND_FILE, f.h });
    kal_node_info asked{}, listed{};
    asked.self_size = listed.self_size = sizeof asked;
    expect(kal_fs_info(here, file, sizeof file - 1, 0, KAL_INFO_ALL | KAL_INFO_CHANGED, &asked) == kal_ok);
    kal_uintptr iter = 0;
    bool met = false;
    if (kal_fs_list_begin(here, &iter) == kal_ok) while (iter != 0) {
        char entry[512]; kal_uintptr n = 0;
        kal_node_info i{};
        i.self_size = sizeof i;
        if (kal_fs_list_next_info(here, &iter, entry, sizeof entry, &n, KAL_INFO_ALL | KAL_INFO_CHANGED, &i) != kal_ok) break;
        if (n == sizeof file - 1 && std::memcmp(entry, file, n) == 0) { listed = i; met = true; }
    }
    expect(met && (asked.present & KAL_INFO_CHANGED) == (listed.present & KAL_INFO_CHANGED) && asked.changed_ns == listed.changed_ns)
        << asked.changed_ns << " and " << listed.changed_ns;
    kal_fs_remove(here, file, sizeof file - 1);
}};

UTest only_read{"a_file_that_is_only_read_is_removed_and_replaced_as_any_other", [] {
    kal_dir here{};
    char name[1]; kal_uintptr len = 0;
    expect(fatal(kal_fs_preopen(0, &here, name, 0, &len) == kal_ok));
    static constexpr char kept[] = "openkal-only-read.tmp", other[] = "openkal-replaces.tmp";
    const auto make = [&](const char* file, const char* text, bool read_only) {
        kal_file f{};
        expect(fatal(kal_fs_open(here, file, std::strlen(file), KAL_OPEN_WRITE | KAL_OPEN_CREATE | KAL_OPEN_TRUNCATE, &f) == kal_ok));
        kal_stream_write(kal_stream_of(kal_handle{ KAL_KIND_FILE, f.h }), text, std::strlen(text));
        kal_close(kal_handle{ KAL_KIND_FILE, f.h });
        if (read_only) expect(fatal(SetFileAttributesA(file, FILE_ATTRIBUTE_READONLY) != 0));
    };
    const auto kind = [&](const char* file) {
        kal_node_info i{};
        i.self_size = sizeof i;
        return kal_fs_info(here, file, std::strlen(file), 0, KAL_INFO_KIND | KAL_INFO_SIZE, &i) == kal_ok ? i : kal_node_info{};
    };
    make(kept, "x", true);
    expect(kal_fs_remove(here, kept, sizeof kept - 1) == kal_ok) << "it is removed";
    expect(kind(kept).kind == kal_node_absent);
    make(kept, "x", true);
    make(other, "longer", false);
    expect(kal_fs_rename(here, other, sizeof other - 1, here, kept, sizeof kept - 1) == kal_ok) << "it is replaced";
    expect(kind(kept).size == 6 && kind(other).kind == kal_node_absent);
    // Where nothing is to be replaced it stays.
    make(other, "x", false);
    if ((kal_fs_props(here) & KAL_FS_PROP_RENAME_NO_REPLACE) != 0)
        expect(kal_fs_rename_flags(here, other, sizeof other - 1, here, kept, sizeof kept - 1, KAL_RENAME_NO_REPLACE) == kal_err_exists);
    expect(kal_fs_remove(here, other, sizeof other - 1) == kal_ok && kal_fs_remove(here, kept, sizeof kept - 1) == kal_ok);
}};

// A link to its own directory, as a root's `usr' -> `.' is one, and behind it a directory with a file link.
UTest own_directory{"a_name_beneath_a_link_to_its_own_directory_is_reached", [] {
    kal_dir here{};
    char cwd[1024]; kal_uintptr cwd_len = 0;
    expect(fatal(kal_fs_preopen(0, &here, cwd, sizeof cwd, &cwd_len) == kal_ok));
    const auto n = [](const std::string& s) { return s.size(); };
    const auto remove = [&](const std::string& s) { kal_fs_remove(here, s.data(), n(s)); };
    const std::string root = "openkal-own.tmp", other = "openkal-other.tmp";
    const std::string plain = root + "/include/plain.h", linked = root + "/include/linked.h", usr = root + "/usr", target = other + "/linked.h";
    const auto clear = [&] { for (const auto& s : { usr, linked, plain, root + "/include", root, target, other }) remove(s); };
    clear();
    for (const auto& d : { root, root + "/include", other }) expect(fatal(kal_fs_mkdir(here, d.data(), n(d)) == kal_ok));
    for (const auto& file : { plain, target }) {
        kal_file f{};
        expect(fatal(kal_fs_open(here, file.data(), n(file), KAL_OPEN_WRITE | KAL_OPEN_CREATE, &f) == kal_ok));
        kal_stream_write(kal_stream_of(kal_handle{ KAL_KIND_FILE, f.h }), "x", 1);
        kal_close(kal_handle{ KAL_KIND_FILE, f.h });
    }
    const std::string whole = std::string(cwd, cwd_len) + "/" + target;
    const int made = kal_fs_link_create(here, linked.data(), n(linked), whole.data(), n(whole), 0);
    if (made == kal_err_permission || made == kal_err_not_supported) { clear(); skip("no links are made here"); return; }
    expect(fatal(made == kal_ok));
    // TEMPORARY: what the system says to each content, asked of it directly.
    for (const wchar_t* to : { L".", L".\\", L"..", L"..\\openkal-own.tmp", L"include", L".\\include", L"include\\..", L".\\." }) {
        SetLastError(0);
        const int made = CreateSymbolicLinkW(L"openkal-own.tmp\\probe", to, 0x3);
        const DWORD why = GetLastError();
        const std::string probe = root + "/probe";
        std::printf("probe content %ls: made %d error %lu, told %d\n", to, made, why, [&] { kal_node_info i{}; i.self_size = sizeof i;
            const int e = kal_fs_info(here, probe.data(), n(probe), KAL_FS_NO_RESOLVE, KAL_INFO_KIND, &i); return e == kal_ok ? static_cast<int>(i.kind) : -e; }());
        remove(probe);
    }
    std::wstring full(cwd, cwd + cwd_len);
    for (wchar_t& c : full) if (c == L'/') c = L'\\';
    full += L"\\openkal-own.tmp\\probe";
    for (const std::wstring& at : { full, L"\\\\?\\" + full })
        for (const wchar_t* to : { L".", L".\\", L".\\.", L"..\\openkal-own.tmp", L"include" }) {
            SetLastError(0);
            const int made = CreateSymbolicLinkW(at.c_str(), to, 0x3);
            const DWORD why = GetLastError();
            const std::string probe = root + "/probe";
            kal_node_info i{}; i.self_size = sizeof i;
            const int e = kal_fs_info(here, probe.data(), n(probe), KAL_FS_NO_RESOLVE, KAL_INFO_KIND, &i);
            std::printf("probe at %ls content %ls: made %d error %lu, told %d\n", at.c_str(), to, made, why, e == kal_ok ? static_cast<int>(i.kind) : -e);
            remove(probe);
        }
    const int at_usr = kal_fs_link_create(here, usr.data(), n(usr), ".", 1, KAL_FS_LINK_DIRECTORY);
    expect(fatal(at_usr == kal_ok)) << at_usr;

    const auto opened = [&](kal_dir base, const std::string& name) {
        kal_file f{};
        const int e = kal_fs_open(base, name.data(), n(name), KAL_OPEN_READ, &f);
        if (e == kal_ok) kal_close(kal_handle{ KAL_KIND_FILE, f.h });
        return e;
    };
    const auto told = [&](kal_dir base, const std::string& name) {
        kal_node_info i{};
        i.self_size = sizeof i;
        const int e = kal_fs_info(base, name.data(), n(name), 0, KAL_INFO_KIND, &i);
        return e == kal_ok ? static_cast<int>(i.kind) : -e;
    };
    for (const std::string name : { "include/plain.h", "include/linked.h", "usr/include/plain.h", "usr/include/linked.h", "usr/usr/include/plain.h" }) {
        const std::string below = root + "/" + name;
        expect(opened(here, below) == kal_ok) << name << " from the working directory: " << opened(here, below) << ", told " << told(here, below);
        kal_dir at{};
        expect(fatal(kal_fs_open_dir(here, root.data(), n(root), &at) == kal_ok));
        expect(opened(at, name) == kal_ok) << name << " from its root: " << opened(at, name) << ", told " << told(at, name);
        kal_close(kal_handle{ KAL_KIND_DIR, at.h });
    }
    // By the whole name beneath the volume, which is how a name that begins at a root arrives.
    for (kal_uintptr i = 0; i < kal_fs_preopen_count(); ++i) {
        kal_dir volume{}; char drive[16]{}; kal_uintptr len = 0;
        if (kal_fs_preopen(i, &volume, drive, sizeof drive, &len) != kal_ok || len != 2 || drive[1] != ':' || (drive[0] | 0x20) != (cwd[0] | 0x20)) continue;
        const std::string name = std::string(cwd + 3, cwd_len - 3) + "/" + root + "/usr/include/linked.h";
        expect(opened(volume, name) == kal_ok) << name << " from the volume: " << opened(volume, name) << ", told " << told(volume, name);
    }
    for (const std::string name : { "usr", "usr/include" }) {
        const std::string below = root + "/" + name;
        kal_dir at{};
        const int e = kal_fs_open_dir(here, below.data(), n(below), &at);
        expect(e == kal_ok) << name << " is entered: " << e << ", told " << told(here, below);
        if (e != kal_ok) continue;
        const std::string rest = name == "usr" ? "include/linked.h" : "linked.h";
        expect(opened(at, rest) == kal_ok) << rest << " from " << name << ": " << opened(at, rest);
        kal_close(kal_handle{ KAL_KIND_DIR, at.h });
    }
    clear();
}};
