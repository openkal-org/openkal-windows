// A PROGRAM WHOSE STACK IS EXHAUSTED SAYS SO BEFORE IT ENDS (0.24.9). The exception that says it is dispatched on that
// stack, of which this system leaves a page by itself: the program ended with STATUS_STACK_OVERFLOW and without a word.
// The first context and one that the program starts are observed, each in a child whose error stream is read.
#include "../src/win32.h"
#include <openkal/env.h>
#include <openkal/fs.h>
#include <openkal/process.h>
#include <openkal/task.h>
#include <openkal/version.h>
import std;
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

namespace {
[[gnu::noinline]] unsigned down(unsigned depth) {
    volatile unsigned char frame[2048];
    for (unsigned at = 0; at < sizeof frame; at += 512) frame[at] = static_cast<unsigned char>(depth);
    const unsigned below = down(depth + 1);
    return below + frame[depth % sizeof frame];
}

// The child `mode' of this program: what it wrote to its error stream, and the status it ended with.
std::pair<std::string, int> ended(const char* mode) {
    const std::vector<std::string> command = child_command(mode);
    std::vector<const char*> argv; std::vector<kal_uintptr> lens;
    for (auto const& a : command) { argv.push_back(a.c_str()); lens.push_back(a.size()); }
    char image[4096];
    const kal_intptr n = kal_env_image(image, sizeof image);
    if (n <= 3 || image[1] != ':') return { "the program has no name on a volume", -1 };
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
    if (kal_process_pipe(&to_read, &to_write) != kal_ok) return { "no pipe", -1 };
    const kal_spawn how{ volume, first, nullptr, nullptr, 0, 0 };
    const kal_spawn_streams streams{ kal_stream{ 0 }, kal_stream{ 0 }, to_write };
    kal_process p{};
    const int e = kal_process_spawn(&how, rest.data(), rest.size(), argv.data(), lens.data(), argv.size(),
                                    nullptr, nullptr, 0, &streams, &p);
    kal_close(kal_handle{ KAL_KIND_STREAM_OWNED, to_write.h });
    std::string said; char b[512];
    for (kal_intptr got; e == kal_ok && (got = kal_stream_read(to_read, b, sizeof b)) > 0; )
        said.append(b, static_cast<std::size_t>(got));
    kal_close(kal_handle{ KAL_KIND_STREAM_OWNED, to_read.h });
    if (e != kal_ok) return { "not started", e };
    int status = -1, terminated = 0;
    kal_process_wait(p, &status, &terminated);
    kal_close(kal_handle{ KAL_KIND_PROCESS, p.h });
    return { said, status };
}

void is_reported(const char* mode) {
    // wine 9 ends such a program with status 0 and dispatches nothing, whatever is kept back.
    if (GetProcAddress(LoadLibraryW(L"ntdll.dll"), "wine_get_version")) skip("wine reports no exhausted stack");
    const auto [said, status] = ended(mode);
    expect(said.find("openkal: fault: the stack is exhausted") != std::string::npos) << "it says why it ended: " << said;
    expect(said.find("#0 ") != std::string::npos) << "and where it stood: " << said.substr(0, 400);
    expect(status != 0) << "it ended with " << status;
}
}  // namespace

child first{"first", [](std::vector<std::string>) { return static_cast<int>(down(0) & 1); }};
child another{"another", [](std::vector<std::string>) {
    kal_task t{};
    if (kal_task_start([](void*) { down(0); }, nullptr, &t) != kal_ok) return 7;
    kal_task_join(t);
    return 0;
}};

UTest the_first_context{"the_first_context_says_that_its_stack_is_exhausted", [] { is_reported("first"); }};
UTest a_started_context{"a_started_context_says_that_its_stack_is_exhausted", [] { is_reported("another"); }};
