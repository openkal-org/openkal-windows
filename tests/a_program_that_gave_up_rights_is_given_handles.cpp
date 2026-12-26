// A handle sent to a program that runs at low integrity (openkal clause 7.22, src/channel.cpp). It opens no program above
// it, so its handles are put into it; what it sends is taken out of it, as of every program.
#include <cstring>
#include <string>
#include <vector>
#include "../src/win32.h"
#include <openkal/conn.h>
#include <openkal/env.h>
#include <openkal/event.h>
#include <openkal/fs.h>
#include <openkal/process.h>
#include <openkal/stream.h>
#include <openkal/types.h>
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

namespace {

constexpr kal_uintptr kMessages = KAL_CONN_MESSAGE | KAL_CONN_HANDLES;
constexpr kal_u64 kBound = 20ull * 1000 * 1000 * 1000;

char g_self[1024];

bool locate_self(kal_dir* volume) {
    char image[1024];
    const kal_intptr n = kal_env_image(image, sizeof image - 1);
    if (n < 4 || image[1] != ':') return false;
    image[n] = '\0';
    for (kal_intptr i = 3; i <= n; ++i) g_self[i - 3] = image[i] == '\\' ? '/' : image[i];
    for (kal_uintptr i = 0; i < kal_fs_preopen_count(); ++i) {
        char name[16]{};
        kal_uintptr len = 0;
        if (kal_fs_preopen(i, volume, name, sizeof name, &len) == kal_ok && len == 2 && (name[0] | 0x20) == (image[0] | 0x20)) return true;
    }
    return false;
}

int send(kal_conn c, const std::string& bytes, std::vector<kal_handle> handles) {
    const kal_message m{ sizeof(kal_message), const_cast<char*>(bytes.data()), bytes.size(), handles.data(), handles.size() };
    kal_uintptr sent = 0;
    return kal_conn_send(c, &m, &sent);
}
// What arrives next, and the handles beside it.
int receive(kal_conn c, std::string& bytes, std::vector<kal_handle>& handles) {
    char room[64];
    kal_handle slots[4]{};
    kal_message m{ sizeof(kal_message), room, sizeof room, slots, 4 };
    const int e = kal_conn_recv(c, &m);
    if (e == kal_ok) bytes.assign(room, m.len), handles.assign(slots, slots + m.count);
    return e;
}
// A file with no name that holds `text'.
kal_file holds(const std::string& text) {
    kal_file f{};
    if (kal_fs_open(kal_dir{}, nullptr, 0, KAL_OPEN_ANONYMOUS | KAL_OPEN_READ | KAL_OPEN_WRITE, &f) != kal_ok) return kal_file{};
    kal_fs_write_at(f, text.data(), text.size(), 0);
    return f;
}
std::string text_of(kal_handle h) {
    char room[64];
    const kal_intptr n = kal_fs_read_at(kal_file{ h.h }, room, sizeof room, 0);
    return n >= 0 ? std::string(room, static_cast<std::size_t>(n)) : std::string("unreadable");
}

// Low integrity, for good.
bool give_up() {
    using Set = long (OKW_API*)(HANDLE, int, void*, ULONG);
    const auto set = reinterpret_cast<Set>(GetProcAddress(LoadLibraryW(L"ntdll.dll"), "NtSetInformationToken"));
    HANDLE token = nullptr;
    if (!set || NtOpenProcessToken(GetCurrentProcess(), 0x0080u | TOKEN_QUERY_, &token) < 0) return false;   // TOKEN_ADJUST_DEFAULT
    unsigned char low[12] = { 1, 1, 0, 0, 0, 0, 0, 16, 0x00, 0x10, 0, 0 };                                  // S-1-16-4096
    struct { void* sid; DWORD attributes; } label{ low, 0x20u };                                             // SE_GROUP_INTEGRITY
    return set(token, kTokenIntegrityLevel, &label, sizeof label) >= 0;
}

}  // namespace

child confined{"confined", [](std::vector<std::string>) {
    kal_conn c{};
    if (kal_conn_adopt(kal_stdin(), kMessages, &c) != kal_ok) return 41;
    const kal_file mine = holds("mine");    // while it may still make one
    if (mine.h == 0 || !give_up()) return 42;
    if (send(c, "here", {}) != kal_ok) return 43;
    // Two in one message, then one more: each is this program's own to read.
    std::string said;
    std::vector<kal_handle> got;
    if (receive(c, said, got) != kal_ok) return 44;
    if (got.size() != 2 || text_of(got[0]) != "first" || text_of(got[1]) != "second") return 45;
    if (receive(c, said, got) != kal_ok || got.size() != 1 || text_of(got[0]) != "third") return 46;
    // What it sends goes the other way.
    if (send(c, "back", { kal_handle{ KAL_KIND_FILE, mine.h } }) != kal_ok) return 47;
    std::string rest;
    receive(c, rest, got);    // until the other end is gone
    return 0;
}};

// Says of its own first message that the handle in it is the receiver's already.
child forger{"forger", [](std::vector<std::string> words) {
    kal_conn c{};
    if (kal_conn_adopt(kal_stdin(), kMessages, &c) != kal_ok || words.empty()) return 41;
    const unsigned long whose = std::stoul(words[0]);
    unsigned char m[8 + 12 + 4]{ 1, 0, 1, 0 };
    std::memcpy(m + 4, &whose, 4);
    m[8] = KAL_KIND_FILE;
    m[12] = 0x44;
    std::memcpy(m + 20, "take", 4);
    kal_stream_write(kal_stdin(), m, sizeof m);
    return 0;
}};

namespace {

struct Started {
    kal_conn    conn{};
    kal_process process{};
    bool        made = false;
};
Started start(const char* errand, const std::vector<std::string>& words = {}) {
    Started s;
    kal_dir volume{};
    if (!locate_self(&volume)) skip("this program's place is not named here");
    kal_conn theirs{};
    if (kal_conn_pair(kMessages, &s.conn, &theirs) != kal_ok) return s;
    const std::vector<std::string> command = child_command(errand, words);
    std::vector<const char*> argv;
    std::vector<kal_uintptr> lens;
    for (const auto& a : command) argv.push_back(a.c_str()), lens.push_back(a.size());
    const kal_spawn how{ volume, volume, nullptr, nullptr, 0, KAL_SPAWN_NULL_OUT };
    const kal_spawn_streams given{ kal_stream_of(kal_handle{ KAL_KIND_CONN, theirs.h }), {0}, {0} };
    s.made = kal_process_spawn(&how, g_self, std::strlen(g_self), argv.data(), lens.data(), argv.size(), nullptr, nullptr, 0, &given, &s.process) == kal_ok;
    kal_close(kal_handle{ KAL_KIND_CONN, theirs.h });
    return s;
}
int ended(const Started& s) {
    int status = -1, terminated = 0;
    kal_process_wait(s.process, &status, &terminated);
    kal_close(kal_handle{ KAL_KIND_PROCESS, s.process.h });
    return terminated ? -2 : status;
}

}  // namespace

UTest a_program_that_gave_up_rights_is_given_handles{"a_program_that_gave_up_rights_is_given_handles", [] {
    const Started s = start("confined");
    expect(fatal(s.made)) << "the program is started";
    std::string said;
    std::vector<kal_handle> got;
    expect(receive(s.conn, said, got) == kal_ok && said == "here") << "it speaks first";
    const kal_file first = holds("first"), second = holds("second"), third = holds("third");
    expect(send(s.conn, "two", { kal_handle{ KAL_KIND_FILE, first.h }, kal_handle{ KAL_KIND_FILE, second.h } }) == kal_ok) << "two are sent";
    // The same by a queue, whose sends the system completes.
    kal_event queue{};
    expect(fatal(kal_event_open(&queue) == kal_ok));
    kal_handle one{ KAL_KIND_FILE, third.h };
    char word[] = "one";
    const kal_message m{ sizeof(kal_message), word, 3, &one, 1 };
    expect(kal_event_send(queue, s.conn, &m, 7) == kal_ok) << "one is sent by a queue";
    kal_completion done{ .size = sizeof(kal_completion) };
    expect(kal_event_wait(queue, &done, 1, kBound) == 1 && done.result >= 0) << "and has gone";
    expect(receive(s.conn, said, got) == kal_ok && got.size() == 1 && text_of(got[0]) == "mine") << "and it sends one of its own";
    // The sender's stay the sender's.
    expect(text_of(kal_handle{ KAL_KIND_FILE, first.h }) == "first");
    kal_close(kal_handle{ KAL_KIND_CONN, s.conn.h });
    const int status = ended(s);
    expect(status == 0) << "it read each of them (" << status << ")";
    kal_close(kal_handle{ KAL_KIND_EVENT, queue.h });
}};

UTest a_program_that_gave_up_nothing_believes_no_such_handle{"a_program_that_gave_up_nothing_believes_no_such_handle", [] {
    const Started s = start("forger", { std::to_string(GetCurrentProcessId()) });
    expect(fatal(s.made)) << "the program is started";
    std::string said;
    std::vector<kal_handle> got;
    expect(receive(s.conn, said, got) == kal_err_io) << "a value said to be this program's own is not taken for one";
    kal_close(kal_handle{ KAL_KIND_CONN, s.conn.h });
    expect(ended(s) == 0);
}};
