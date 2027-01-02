// Where whoever starts a program names a directory in `KAL_REPORTS', what ended it is written there too: a fault, which its
// user is told as well, and that it ended itself, of which its user is told nothing but its message.
#include <openkal/abort.h>
#include <openkal/env.h>
#include <openkal/fs.h>
#include <openkal/process.h>
#include <openkal/version.h>
import std;
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

extern "C" __declspec(dllimport) void* VirtualAlloc(void*, unsigned long long, unsigned long, unsigned long);

namespace {

// A place within a function whose frame is larger than what these programs have of their stack.
[[gnu::noinline]] void* caller() { return __builtin_return_address(0); }
[[gnu::noinline]] void* in_a_large_frame(bool never) {
    void* const here = caller();
    volatile char room[64 << 10];
    if (never) for (std::size_t i = 0; i < sizeof room; ++i) room[i] = 1;
    return here;
}
// Code that this system has no table of, as that of an image a runner put into memory: it keeps a frame pointer, and reads what lies at 0. What its
// stack has is taken for where it was called from, value after value; `misleads` leaves one there that leads out of the stack.
[[gnu::noinline]] int of_no_module(bool misleads) {
#if defined(__aarch64__)
    std::array<std::uint32_t, 6> code{0xa9bf7bfd, 0x910003fd, 0xd2800000, 0xb9400000, 0xa8c17bfd, 0xd65f03c0};
    std::ignore = misleads;
#else
    std::array<std::uint8_t, 31> code{0x55, 0x48, 0x89, 0xe5, 0x48, 0x83, 0xec, 0x20, 0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0x48, 0x89, 0x04, 0x24, 0x31, 0xc0, 0x8b, 0x00, 0xc9, 0xc3, 0xcc, 0xcc, 0xcc};
    void* const other = misleads ? in_a_large_frame(false) : nullptr;
    std::memcpy(&code[10], &other, 8);
#endif
    void* const at = VirtualAlloc(nullptr, 4096, 0x3000, 0x40);
    std::memcpy(at, code.data(), sizeof code);
    __builtin___clear_cache(static_cast<char*>(at), static_cast<char*>(at) + sizeof code);
    return reinterpret_cast<int (*)()>(at)();
}
// … and a function of this program's that it calls, which fails.
[[gnu::noinline]] void fails() { *static_cast<volatile int*>(nullptr) = 1; }
[[gnu::noinline]] int by_no_module() {
    const auto of = reinterpret_cast<std::uintptr_t>(&fails);
#if defined(__aarch64__)
    std::array<std::uint32_t, 8> code{0xa9bf7bfd, 0x910003fd, 0x58000090, 0xd63f0200, 0xa8c17bfd, 0xd65f03c0, 0, 0};    // ldr x16, [pc, 16]; blr x16
    std::memcpy(&code[6], &of, 8);
#else
    std::array<std::uint8_t, 23> code{0x55, 0x48, 0x89, 0xe5, 0x48, 0x83, 0xec, 0x20, 0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xd0, 0xc9, 0xc3, 0xcc};
    std::memcpy(&code[10], &of, 8);
#endif
    void* const at = VirtualAlloc(nullptr, 4096, 0x3000, 0x40);
    std::memcpy(at, code.data(), sizeof code);
    __builtin___clear_cache(static_cast<char*>(at), static_cast<char*>(at) + sizeof code);
    return reinterpret_cast<int (*)()>(at)();
}

// What it returns to is kept signed where a processor can, as in an image of openkal's platform.
#if defined(__aarch64__)
[[gnu::target("branch-protection=pac-ret")]]
#endif
[[gnu::noinline]] void leads_there(bool fault) {
    if (fault) *static_cast<volatile int*>(nullptr) = 1;
    else kal_abort("it cannot go on\n", 16);
}
// Its name is some hundreds of letters as it is written in the file.
template <class... Any> [[gnu::noinline]] void leads_on(bool fault, const Any&... any) { leads_there(fault); [[maybe_unused]] volatile std::size_t after = (any.size() + ... + 0); }
const child kEnds{"ends", [](std::vector<std::string> a) {
    if (a.at(0) == "code" || a.at(0) == "misled") return of_no_module(a.at(0) == "misled");
    if (a.at(0) == "through") return by_no_module();
    leads_on(a.at(0) == "fault", a, std::map<std::string, std::vector<std::string>>{}, std::set<std::pair<std::string, std::string>>{}, std::map<std::wstring, std::vector<std::u16string>>{});
    return 0;
}};
// Who called it is found by the chain of frame pointers, which an optimised program of this system's keeps only where it is asked to.
[[maybe_unused]] bool came_by_it(const std::string& report) {
#if defined(__OPTIMIZE__)
    return report.contains("leads_");
#else
    return report.contains("leads_on");
#endif
}
bool each_line_is_one(const std::string& report) {
    for (const auto line : report | std::views::split('\n'))
        if (const std::string_view one{line}; !one.empty() && (!one.starts_with("openkal: ") || one.size() > 2400)) return false;
    return report.ends_with('\n');
}

struct Ended { std::string said, kept; int files { 0 }, status { 0 }; };
Ended ends(const std::string& how, const std::string& reports) {
    const std::vector<std::string> how_it_ends{how};
    const std::vector<std::string> command = child_command("ends", how_it_ends);
    std::vector<const char*> argv; std::vector<kal_uintptr> lens;
    for (auto const& a : command) { argv.push_back(a.c_str()); lens.push_back(a.size()); }
    // Its variables: this program's, and where its reports go.
    std::vector<std::string> names{"KAL_REPORTS"}, values{reports};
    for (kal_uintptr i = 0; i < kal_env_var_count(); ++i) {
        char name[1024]; static char value[32768];
        const kal_intptr n = kal_env_var_at(i, name, sizeof name);
        if (n <= 0 || n > static_cast<kal_intptr>(sizeof name)) continue;
        const kal_intptr v = kal_env_var(name, static_cast<kal_uintptr>(n), value, sizeof value);
        if (v < 0 || v > static_cast<kal_intptr>(sizeof value)) continue;
        names.emplace_back(name, static_cast<std::size_t>(n)), values.emplace_back(value, static_cast<std::size_t>(v));
    }
    std::vector<std::string> pairs; std::vector<const char*> envp; std::vector<kal_uintptr> env_lens;
    for (std::size_t i = reports.empty() ? 1 : 0; i < names.size(); ++i) pairs.push_back(names[i] + "=" + values[i]);
    for (auto const& a : pairs) { envp.push_back(a.c_str()); env_lens.push_back(a.size()); }

    char image[4096];
    const kal_intptr n = kal_env_image(image, sizeof image);
    if (n <= 3 || image[1] != ':') return {};
    kal_dir volume{}, first{};
    for (kal_uintptr i = 0; i < kal_fs_preopen_count(); ++i) {
        char name[4096]; kal_dir d{}; kal_uintptr length = 0;
        if (kal_fs_preopen(i, &d, name, sizeof name, &length) != kal_ok) continue;
        if (i == 0) first = d;
        else if (length == 2 && name[1] == ':' && (name[0] | 0x20) == (image[0] | 0x20)) volume = d;
    }
    std::string rest(image + 3, static_cast<std::size_t>(n) - 3);
    std::ranges::replace(rest, '\\', '/');
    kal_stream to_read{}, to_write{};
    if (kal_process_pipe(&to_read, &to_write) != kal_ok) return {};
    const kal_spawn how_started{ volume, first, nullptr, nullptr, 0, 0 };
    const kal_spawn_streams streams{ kal_stream{ 0 }, kal_stream{ 0 }, to_write };
    kal_process p{};
    const int e = kal_process_spawn(&how_started, rest.data(), rest.size(), argv.data(), lens.data(), argv.size(),
                                    envp.data(), env_lens.data(), envp.size(), &streams, &p);
    kal_close(kal_handle{ KAL_KIND_STREAM_OWNED, to_write.h });
    Ended out; char b[512];
    for (kal_intptr got; e == kal_ok && (got = kal_stream_read(to_read, b, sizeof b)) > 0; )
        out.said.append(b, static_cast<std::size_t>(got));
    kal_close(kal_handle{ KAL_KIND_STREAM_OWNED, to_read.h });
    if (e != kal_ok) return { "not started", "", 0, e };
    int terminated = 0;
    kal_process_wait(p, &out.status, &terminated);
    kal_close(kal_handle{ KAL_KIND_PROCESS, p.h });
    std::error_code none;
    if (!reports.empty())
        for (const auto& one : std::filesystem::directory_iterator(reports, none)) {
            std::ifstream file(one.path(), std::ios::binary);
            out.kept.assign(std::istreambuf_iterator<char>(file), {}), ++out.files;
            if (one.path().extension() != ".report") out.files = -1;
        }
    return out;
}

}  // namespace

UTest a_report_is_kept{"a_report_is_kept_beside", [] {
    const auto where = std::filesystem::temp_directory_path() / ("openkal-reports-" + std::to_string(std::random_device{}()));
    const std::string reports = where.string();
    std::filesystem::create_directory(where);
    const auto fault = ends("fault", reports);
    expect(fault.status != 0 && fault.files == 1 && fault.kept.starts_with(fault.said) && fault.kept.contains("\nopenkal: memory: ") && !fault.said.contains("memory: ") && fault.kept.starts_with("openkal: fault: ") && fault.kept.contains("openkal:   #0 ") && each_line_is_one(fault.kept)) << fault.kept << fault.said;
    std::filesystem::remove_all(where), std::filesystem::create_directory(where);
    const auto abort = ends("abort", reports);
    expect(abort.status != 0 && abort.files == 1 && abort.kept.starts_with("openkal: abort: it cannot go on\n") && each_line_is_one(abort.kept)) << abort.kept;
#if defined(__MINGW32__)
    // A linker of this ABI keeps the symbol table in the file, and its compiler is asked for frame pointers.
    expect(abort.kept.contains("openkal:   #0 ")) << abort.kept;
#endif
    expect(abort.said == "it cannot go on\n") << "its user reads what it says, and no more" << abort.said;
    std::filesystem::remove_all(where);
    // The system finds no way through such code to whoever takes a fault, and ends the program where it stands: it is told all the same.
    for (const char* const how : {"code", "misled", "through"}) {
        std::filesystem::create_directory(where);
        const auto lost = ends(how, reports);
        expect(lost.status != 0 && lost.files == 1 && lost.said.starts_with("openkal: fault: ") && lost.kept.starts_with(lost.said) && lost.kept.contains("openkal:   #0 ") && each_line_is_one(lost.kept)) << how << lost.status << lost.files << lost.kept << lost.said;
        std::filesystem::remove_all(where);
    }
    // Nobody asked for it, or it cannot be kept: nothing else changes.
    expect(ends("abort", "").said == "it cannot go on\n" && ends("abort", "Z:\\nowhere at all").said == "it cannot go on\n");
}};
