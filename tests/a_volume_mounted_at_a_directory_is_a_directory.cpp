// A volume mounted at a directory is that directory, whichever way it is asked about (openkal-windows
// 0.24.8). It has the reparse point of a junction, and what that says is the volume's own name, which
// leads nowhere from where it stands: a program that follows the parts of a name by itself --- SQLite,
// `realpath' --- took it for a link, and opened nothing beneath it. A junction stays a link.
#include "../src/win32.h"
#include <openkal/fs.h>
#include <openkal/types.h>
import std;
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

extern "C" {
OKW_IMPORT BOOL OKW_API GetVolumeNameForVolumeMountPointW(const wchar_t*, wchar_t*, DWORD);
OKW_IMPORT BOOL OKW_API SetVolumeMountPointW(const wchar_t*, const wchar_t*);
OKW_IMPORT BOOL OKW_API DeleteVolumeMountPointW(const wchar_t*);
}

namespace {
int kind_of(kal_dir base, const std::string& name, kal_uintptr flags) {
    kal_node_info info{}; info.self_size = sizeof info;
    return kal_fs_info(base, name.data(), name.size(), flags, KAL_INFO_KIND, &info) == kal_ok ? info.kind : -1;
}
int listed(kal_dir base, const std::string& name) {
    kal_uintptr at = 0, n = 0;
    char entry[512];
    int kind = -1, found = -1;
    if (kal_fs_list_begin(base, &at) != kal_ok) return -1;
    while (kal_fs_list_next(base, &at, entry, sizeof entry, &n, &kind) == kal_ok && at)
        if (std::string_view(entry, n) == name) found = kind;
    return found;
}
}

UTest mounted{"a volume mounted at a directory is a directory", [] {
    kal_dir here{};
    char n[512];
    kal_uintptr l = 0;
    expect(fatal(kal_fs_preopen(0, &here, n, sizeof n, &l) == kal_ok));
    const std::string name = "okw-mounted", link = "okw-junction";
    wchar_t now[1024] = {}, volume[64] = {};
    expect(fatal(GetCurrentDirectoryW(1024, now) != 0));
    const std::wstring at = std::wstring(now) + L"\\okw-mounted\\", root(now, 3);
    kal_fs_mkdir(here, name.data(), name.size());
    const bool made = GetVolumeNameForVolumeMountPointW(root.c_str(), volume, 64) && SetVolumeMountPointW(at.c_str(), volume);
    if (!made) { kal_fs_remove(here, name.data(), name.size()); skip("no volume can be mounted here"); }
    expect(kind_of(here, name, 0) == kal_node_directory);
    expect(kind_of(here, name, KAL_FS_NO_RESOLVE) == kal_node_directory);
    expect(listed(here, name) == kal_node_directory);
    char text[1024];
    expect(kal_fs_link_read(here, name.data(), name.size(), text, sizeof text) == -kal_err_invalid);
    expect(kind_of(here, name + "/Windows", 0) == kind_of(here, name + "/Windows", KAL_FS_NO_RESOLVE));
    DeleteVolumeMountPointW(at.c_str());

    // The same reparse point with a name in it.
    expect(kal_fs_link_create(here, link.data(), link.size(), name.data(), name.size(), KAL_FS_LINK_DIRECTORY) == kal_ok);
    expect(kind_of(here, link, KAL_FS_NO_RESOLVE) == kal_node_link && kind_of(here, link, 0) == kal_node_directory);
    expect(listed(here, link) == kal_node_link);
    kal_fs_remove(here, link.data(), link.size());
    kal_fs_remove(here, name.data(), name.size());
}};
