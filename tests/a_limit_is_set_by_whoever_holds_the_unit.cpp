// A limit on a unit is set by whoever holds the unit (openkal 0.20, clause 11 entry 43; a unit handed over, 0.27.4,
// clause 7.26): the program that formed it, and one it was sent to, whichever of them was first and whether or not the
// first is still there. This system lets a job report to one completion port, so whoever limits it second finds the
// port taken.
#include <cstring>
#include <string>
#include <vector>
#include "../src/win32.h"
#include <openkal/conn.h>
#include <openkal/env.h>
#include <openkal/fs.h>
#include <openkal/process.h>
#include <openkal/stream.h>
#include <openkal/time.h>
#include <openkal/types.h>
#include <openkal/version.h>
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

namespace {

constexpr kal_uintptr kMessages = KAL_CONN_MESSAGE | KAL_CONN_HANDLES;
constexpr kal_u64 kMiB = 1024u * 1024u;
constexpr kal_u64 kWide = 512 * kMiB, kNarrow = 64 * kMiB, kTaken = 256 * kMiB;    // what is taken is between the limits
constexpr kal_duration kLong = 30000000000ull;    // longer than any case waits for a unit to end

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

bool start(kal_dir volume, const char* errand, kal_job* unit, kal_stream in, kal_process* out) {
    const std::vector<std::string> command = child_command(errand);
    std::vector<const char*> argv;
    std::vector<kal_uintptr> lens;
    for (const auto& a : command) { argv.push_back(a.c_str()); lens.push_back(a.size()); }
    const kal_uintptr flags = (unit ? KAL_SPAWN_KEEP_UNIT : 0u) | (in.h ? 0u : KAL_SPAWN_NULL_IN) | KAL_SPAWN_NULL_OUT | KAL_SPAWN_NULL_ERR;
    const kal_spawn how{ volume, volume, unit, nullptr, 0, flags };
    const kal_spawn_streams given{ in, {0}, {0} };
    return kal_process_spawn(&how, g_self, std::strlen(g_self), argv.data(), lens.data(), argv.size(),
                             nullptr, nullptr, 0, in.h ? &given : nullptr, out) == kal_ok;
}

// A program started with a connection for its input; the other end in `mine'.
bool started(kal_dir volume, const char* errand, kal_job* unit, kal_conn& mine, kal_process& out) {
    kal_conn theirs{};
    if (kal_conn_pair(kMessages, &mine, &theirs) != kal_ok) return false;
    const bool ok = start(volume, errand, unit, kal_stream_of(kal_handle{ KAL_KIND_CONN, theirs.h }), &out);
    kal_close(kal_handle{ KAL_KIND_CONN, theirs.h });
    return ok;
}

bool send(kal_conn l, const void* bytes, kal_uintptr len, kal_job* unit) {
    kal_handle carried{ KAL_KIND_JOB, unit ? unit->h : 0 };
    const kal_message m{ sizeof(kal_message), const_cast<void*>(bytes), len, &carried, unit ? 1u : 0u };
    kal_uintptr sent = 0;
    return kal_conn_send(l, &m, &sent) == kal_ok;
}

// The unit and the number of bytes a message carries.
bool received(kal_conn l, kal_job& unit, kal_u64& value) {
    kal_handle got[1]{};
    kal_message m{ sizeof(kal_message), &value, sizeof value, got, 1 };
    if (kal_conn_recv(l, &m) != kal_ok || m.len != sizeof value || m.count != 1 || got[0].kind != KAL_KIND_JOB) return false;
    unit = kal_job{ got[0].h };
    return true;
}

// Another program is handed the unit, sets its memory limit and ends: what that answered, or 100 and more where it
// could not be asked.
int limited_by_another(kal_dir volume, kal_job unit, kal_u64 value) {
    kal_conn mine{};
    kal_process other{};
    if (!started(volume, "limits", nullptr, mine, other)) return 100;
    const bool sent = send(mine, &value, sizeof value, &unit);
    int status = 101, terminated = 0;
    kal_process_wait(other, &status, &terminated);
    kal_close(kal_handle{ KAL_KIND_PROCESS, other.h });
    kal_close(kal_handle{ KAL_KIND_CONN, mine.h });
    return sent && !terminated ? status : 102;
}

kal_uintptr members(kal_job unit) {
    kal_u64 ids[8]{};
    kal_uintptr n = 0;
    return kal_process_job_members(unit, ids, 8, &n) == kal_ok ? n : 99u;
}
template <class F> bool eventually(F&& holds) {
    for (int i = 0; i < 2000; ++i) { if (holds()) return true; kal_time_sleep(5000000u); }
    return false;
}

// A unit of two programs, one idle and one that takes memory when told (`errand'). `limits' places its limits; then
// what is taken is more than the lower, and the whole unit is to be ended for it.
template <class F> void ends_for_its_limit(F&& limits, const char* errand = "takes") {
    if ((kal_props(KAL_IFACE_PROCESS) & KAL_PROCESS_PROP_JOB_LIMIT_HARD) == 0) { skip("this environment holds no limit on a job"); return; }
    kal_dir volume{};
    if (!locate_self(&volume)) { skip("this program's own name could not be expressed against a volume"); return; }
    kal_job unit{};
    kal_conn go{};
    kal_process taker{};
    expect(fatal(started(volume, errand, &unit, go, taker)));
    expect(fatal(eventually([&] { return members(unit) == 2; }))) << "both are its programs: " << members(unit);
    limits(volume, unit);
    const char word = 'g';
    expect(send(go, &word, 1, nullptr)) << "it is told to take";
    // Neither program ends by itself in this time, so that only an end of the unit empties it.
    expect(eventually([&] { return members(unit) == 0; })) << "the whole unit is ended: " << members(unit) << " are left";
    int status = 0, terminated = 0;
    expect(kal_process_wait(taker, &status, &terminated) == kal_ok && terminated == KAL_TERMINATED_LIMIT)
        << "for its limit: status " << status << ", terminated " << terminated;
    kal_close(kal_handle{ KAL_KIND_CONN, go.h });
    kal_close(kal_handle{ KAL_KIND_PROCESS, taker.h });
    kal_close(kal_handle{ KAL_KIND_JOB, unit.h });
}

// The first program of the unit: it starts another, and takes memory when it is told. Refused, it stays, as a program
// that does not mind a refusal would, or ends.
int takes_until_refused(bool stays) {
    kal_dir volume{};
    kal_process other{};
    kal_conn in{};
    char word = 0;
    kal_message m{ sizeof(kal_message), &word, 1, nullptr, 0 };
    if (!locate_self(&volume) || !start(volume, "idles", nullptr, kal_stream{0}, &other)) return 41;
    if (kal_conn_adopt(kal_stdin(), kMessages, &in) != kal_ok || kal_conn_recv(in, &m) != kal_ok) return 42;
    for (kal_u64 held = 0; held < kTaken; held += 16 * kMiB)
        if (!VirtualAlloc(nullptr, 16 * kMiB, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)) {
            if (stays) kal_time_sleep(kLong);
            return 43;
        }
    return 44;    // nothing held it
}

}  // namespace

child idles{"idles", [](std::vector<std::string>) {
    kal_time_sleep(kLong);
    return 0;
}};

child takes{"takes", [](std::vector<std::string>) { return takes_until_refused(true); }};
child leaves{"leaves", [](std::vector<std::string>) { return takes_until_refused(false); }};

// The first program of a unit that once used more than its limit is to be: it takes, gives all of it back, says so,
// and stays.
child borrows{"borrows", [](std::vector<std::string>) {
    kal_dir volume{};
    kal_process other{};
    kal_conn in{};
    if (!locate_self(&volume) || !start(volume, "idles", nullptr, kal_stream{0}, &other)) return 45;
    if (kal_conn_adopt(kal_stdin(), kMessages, &in) != kal_ok) return 46;
    void* held = VirtualAlloc(nullptr, kTaken, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    const char word = held && VirtualFree(held, 0, MEM_RELEASE) ? 'd' : 'x';
    if (!send(in, &word, 1, nullptr)) return 47;
    kal_time_sleep(kLong);
    return 0;
}};

child limits{"limits", [](std::vector<std::string>) {
    kal_conn in{};
    kal_job unit{};
    kal_u64 value = 0;
    if (kal_conn_adopt(kal_stdin(), kMessages, &in) != kal_ok || !received(in, unit, value)) return 103;
    return kal_process_job_limit(unit, KAL_JOB_LIMIT_MEMORY, value);
}};

UTest handed{"a_program_a_unit_was_handed_to_limits_it", [] {
    ends_for_its_limit([](kal_dir volume, kal_job unit) {
        expect(kal_process_job_limit(unit, KAL_JOB_LIMIT_MEMORY, kWide) == kal_ok) << "its holder limits it";
        const int said = limited_by_another(volume, unit, kNarrow);
        expect(said == kal_ok) << "and so does the program it is handed to: " << said;
    });
}};

UTest left{"a_unit_first_limited_by_a_program_that_has_ended_is_limited_by_its_holder", [] {
    ends_for_its_limit([](kal_dir volume, kal_job unit) {
        const int said = limited_by_another(volume, unit, kWide);
        expect(said == kal_ok) << "the program it is handed to limits it, and ends: " << said;
        const int here = kal_process_job_limit(unit, KAL_JOB_LIMIT_MEMORY, kNarrow);
        expect(here == kal_ok) << "its holder limits it then: " << here;
    });
}};

UTest many{"more_units_than_64_are_limited_at_once", [] {
    if ((kal_props(KAL_IFACE_PROCESS) & KAL_PROCESS_PROP_JOB_LIMIT_HARD) == 0) { skip("this environment holds no limit on a job"); return; }
    kal_dir volume{};
    if (!locate_self(&volume)) { skip("this program's own name could not be expressed against a volume"); return; }
    std::vector<kal_job> held;
    std::vector<kal_process> programs;
    int limited = 0, ended = 0;
    for (int i = 0; i < 80; ++i) {
        kal_job unit{};
        kal_process p{};
        expect(fatal(start(volume, "idles", &unit, kal_stream{0}, &p))) << "unit " << i;
        held.push_back(unit);
        programs.push_back(p);
        limited += kal_process_job_limit(unit, KAL_JOB_LIMIT_MEMORY, kWide) == kal_ok;
    }
    expect(limited == 80) << limited;
    for (const kal_job u : held) kal_process_job_terminate(u);
    for (const kal_process p : programs) {
        int status = 0, terminated = 0;
        ended += kal_process_wait(p, &status, &terminated) == kal_ok && terminated != 0;
        kal_close(kal_handle{ KAL_KIND_PROCESS, p.h });
    }
    for (const kal_job u : held) kal_close(kal_handle{ KAL_KIND_JOB, u.h });
    expect(ended == 80) << ended;
}};

UTest twice{"a_second_handle_of_a_unit_limits_it_as_the_first_does", [] {
    ends_for_its_limit([](kal_dir, kal_job unit) {
        expect(kal_process_job_limit(unit, KAL_JOB_LIMIT_MEMORY, kWide) == kal_ok) << "one handle limits it";
        kal_conn a{}, b{};
        kal_job second{};
        kal_u64 value = kNarrow;
        expect(fatal(kal_conn_pair(kMessages, &a, &b) == kal_ok && send(a, &value, sizeof value, &unit) && received(b, second, value)));
        const int said = kal_process_job_limit(second, KAL_JOB_LIMIT_MEMORY, value);
        expect(said == kal_ok) << "and a second one: " << said;
        kal_close(kal_handle{ KAL_KIND_CONN, a.h });
        kal_close(kal_handle{ KAL_KIND_CONN, b.h });
    });
}};

// A program that ends by itself at the refusal ended for the limit too, and so does the rest of its unit; also where the
// program that is told of a refusal has gone, and its holder has not looked yet.
UTest refused{"a_program_that_ends_at_a_refused_allocation_ended_for_the_limit", [] {
    ends_for_its_limit([](kal_dir, kal_job unit) {
        expect(kal_process_job_limit(unit, KAL_JOB_LIMIT_MEMORY, kNarrow) == kal_ok) << "its holder limits it";
    }, "leaves");
    ends_for_its_limit([](kal_dir volume, kal_job unit) {
        expect(limited_by_another(volume, unit, kWide) == kal_ok) << "another program limits it, and ends";
        expect(kal_process_job_limit(unit, KAL_JOB_LIMIT_MEMORY, kNarrow) == kal_ok) << "its holder limits it then";
    }, "leaves");
}};

// What a unit used before is not asked for now: a limit set below it is one the unit keeps within, and ends nothing.
UTest lowered{"a_limit_below_what_a_unit_once_used_ends_nothing", [] {
    if ((kal_props(KAL_IFACE_PROCESS) & KAL_PROCESS_PROP_JOB_LIMIT_HARD) == 0) { skip("this environment holds no limit on a job"); return; }
    kal_dir volume{};
    if (!locate_self(&volume)) { skip("this program's own name could not be expressed against a volume"); return; }
    kal_job unit{};
    kal_conn link{};
    kal_process borrower{};
    expect(fatal(started(volume, "borrows", &unit, link, borrower)));
    expect(limited_by_another(volume, unit, kWide) == kal_ok) << "another program limits it, so that its holder has to look";
    char word = 0;
    kal_message m{ sizeof(kal_message), &word, 1, nullptr, 0 };
    expect(fatal(kal_conn_recv(link, &m) == kal_ok && word == 'd')) << "it took and gave back";
    expect(kal_process_job_limit(unit, KAL_JOB_LIMIT_MEMORY, kNarrow) == kal_ok) << "its holder limits it below what it had";
    kal_time_sleep(1000000000u);    // ten looks: there is no event for what does not happen
    expect(members(unit) == 2) << "both go on: " << members(unit);
    expect(kal_process_job_terminate(unit) == kal_ok);
    int status = 0, terminated = 0;
    expect(kal_process_wait(borrower, &status, &terminated) == kal_ok && terminated == 1)
        << "it was ended by its holder and for no limit: terminated " << terminated;
    kal_close(kal_handle{ KAL_KIND_CONN, link.h });
    kal_close(kal_handle{ KAL_KIND_PROCESS, borrower.h });
    kal_close(kal_handle{ KAL_KIND_JOB, unit.h });
}};
