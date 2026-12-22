// A link whose absolute name is longer than MAX_PATH is made, for a file and for a directory, and
// reads back (openkal-windows 0.24.4). An archive with a link of 260 characters did not unpack on
// Windows Server 2022, while its files, which are opened by handle, did.
#include <cstdio>
#include <cstring>
#include <openkal/fs.h>
#include <openkal/types.h>
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

namespace {
constexpr char kPart[] = "okw-a-directory-whose-name-is-sixty-characters-long-for-this";
constexpr kal_uintptr kPartLength = sizeof kPart - 1;
constexpr int kDepth = 5;   // over 300 characters below any working directory
}

UTest a_link_beyond_the_classic_bound{"a_link_is_made_at_a_name_beyond_the_classic_bound", [] {
    kal_dir at[kDepth + 1]{}; char n[512]; kal_uintptr l = 0;
    expect(fatal(kal_fs_preopen(0, &at[0], n, sizeof n, &l) == kal_ok));
    for (int i = 0; i < kDepth; ++i) {
        const int made = kal_fs_mkdir(at[i], kPart, kPartLength);
        expect(fatal(made == kal_ok || made == kal_err_exists)) << "a directory at depth " << i << ": " << made;
        expect(fatal(kal_fs_open_dir(at[i], kPart, kPartLength, &at[i + 1]) == kal_ok));
    }
    const kal_dir deep = at[kDepth];
    const auto held = [&](const char* name, const char* target, kal_uintptr flags) {
        const kal_uintptr length = std::strlen(name);
        kal_fs_remove(deep, name, length);
        const int made = kal_fs_link_create(deep, name, length, target, std::strlen(target), flags);
        // A file's link needs the privilege or the developer mode; a machine without both says so.
        if (made == kal_err_permission && flags == 0) { std::printf("  (no privilege to link a file)\n"); return; }
        expect(made == kal_ok) << name << ": " << made;
        char read[1024] = {};
        const kal_intptr t = kal_fs_link_read(deep, name, length, read, sizeof read - 1);
        expect(t > 0 && std::strstr(read, "okw-target") != nullptr) << name << " reads back " << read;
        kal_fs_remove(deep, name, length);
    };
    held("okw-file-link", "okw-target", 0);
    held("okw-directory-link", "okw-target", KAL_FS_LINK_DIRECTORY);
    for (int i = kDepth; i > 0; --i) {
        kal_close(kal_handle{KAL_KIND_DIR, at[i].h});
        kal_fs_remove(at[i - 1], kPart, kPartLength);
    }
}};
