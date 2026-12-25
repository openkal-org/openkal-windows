#include "names.h"
#include "rights.h"

namespace okw {

long open_at(void* root, const char* name, okw_uptr len, unsigned long access, unsigned long disposition,
             unsigned long options, unsigned long share, bool led, void** out) {
    wide_name w(name, len);
    if (!w.ok) return static_cast<long>(0xC0000106);   // STATUS_NAME_TOO_LONG
    object_attributes attrs{};
    attrs.length = sizeof attrs;
    attrs.root_directory = root;
    attrs.object_name = &w.string;
    attrs.attributes = obj_case_insensitive | (led ? 0u : obj_dont_reparse);
    io_status_block status{};
    return NtCreateFile(out, access | SYNCHRONIZE, &attrs, &status, nullptr, FILE_ATTRIBUTE_NORMAL, share,
                        disposition, options | file_synchronous_io_nonalert, nullptr, 0);
}

// ASKED OF A NAME THAT IS A LINK ON EVERY SYSTEM: a drive's letter, which the object manager keeps as one to the
// volume. A system that knows the attribute refuses to follow it; one that does not opens the volume. Nothing is
// made for the question.
bool can_open_unled() {
    static volatile long long known = -1;
    long long k = atomic::load(&known);
    if (k >= 0) return k == 1;
    wchar_t directory[260];
    const UINT n = GetSystemDirectoryW(directory, 260);
    k = 0;
    if (n >= 3 && n < 260 && directory[1] == L':') {
        wchar_t root[] = { L'\\', L'?', L'?', L'\\', directory[0], L':', L'\\', 0 };
        unicode_string u{ 7 * sizeof(wchar_t), 7 * sizeof(wchar_t), root };
        object_attributes attrs{};
        attrs.length = sizeof attrs;
        attrs.object_name = &u;
        attrs.attributes = obj_case_insensitive | obj_dont_reparse;
        io_status_block status{};
        void* h = nullptr;
        const long r = NtCreateFile(&h, FILE_READ_ATTRIBUTES | SYNCHRONIZE, &attrs, &status, nullptr, FILE_ATTRIBUTE_NORMAL,
                                    share_all, file_open, file_directory_file | file_synchronous_io_nonalert, nullptr, 0);
        if (ok(r)) NtClose(h);
        k = r == status_reparse_point_encountered ? 1 : 0;
    }
    atomic::store(&known, k);
    return k == 1;
}

int refused(long status, void* root) {
    const bool withheld = status == status_reparse_point_encountered || status == status_reparse_tag_not_handled;
    return withheld && (rights::of(root) & rights::unled) != 0 ? kal_err_permission : translate_nt(status);
}

// Read access is asked for because this system holds a handle's sharing against others only where it may transfer
// something; what is not shared is the renaming and the removal.
held_parts::held_parts(void* root, const char* name, okw_uptr len, last what) {
    if ((rights::of(root) & rights::unled) == 0) return;
    void* in = root;
    okw_uptr start = 0;
    for (okw_uptr i = 0; i <= len; ++i) {
        if (i < len && name[i] != '/' && name[i] != '\\') continue;
        const bool end = i == len;
        if (end && what == last::left) return;
        if (n_ == kMost) { status_ = static_cast<long>(0xC0000106); return; }
        void* h = nullptr;
        status_ = open_at(in, name + start, i - start, FILE_READ_DATA | FILE_READ_ATTRIBUTES, file_open,
                          end ? file_open_reparse_point | file_open_for_backup_intent : file_directory_file,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, false, &h);
        if (!ok(status_)) return;
        held_[n_++] = h;
        in = h;
        start = i + 1;
    }
}

held_parts::~held_parts() { while (n_ != 0) NtClose(held_[--n_]); }

}  // namespace okw
