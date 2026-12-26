// A name beneath a directory, opened by the object manager; and one that leads nowhere else (0.24.12,
// KAL_DIR_NO_RESOLVE, SPEC.md clause 7.16).
//
// THIS SYSTEM GOES ON THROUGH A LINK UNLESS IT IS TOLD NOT TO, and is told by an attribute of the name
// (OBJ_DONT_REPARSE, Windows 10 1607): the opening fails where any part of it is a link, whoever makes one there
// meanwhile. The last part is then opened as the link it is with FILE_OPEN_REPARSE_POINT, as everywhere.
//
// WHERE AN OPERATION TAKES A WHOLE NAME AND NO HANDLE --- a program's start, a link's making, a local socket --- the
// parts of the name are held while it runs (`held_parts'): opened as above and shared with nobody who would rename or
// remove them, so that what was looked at is what the operation finds.
#pragma once
#include "win.h"
#include <openkal/fs.h>

namespace okw {

inline constexpr unsigned long share_all = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

// One opening operation, since the object manager has one. `led' is whether a link in the name is followed.
long open_at(void* root, const char* name, okw_uptr len, unsigned long access, unsigned long disposition,
             unsigned long options, unsigned long share, bool led, void** out);

// Whether this system knows the attribute the above rests on. One that does not passes over it and follows.
bool can_open_unled();

// What an operation beneath `root' answers for a failure: a link in the way is what the right withholds, and so
// is a node no open reaches.
int refused(long status, void* root);

// The parts of `name' beneath `root' but the last, each held where it is; nothing where the names of `root' may
// lead elsewhere. With `itself' the last part is held as well.
class held_parts {
public:
    enum class last { left, itself };
    held_parts(void* root, const char* name, okw_uptr len, last what = last::left);
    ~held_parts();
    held_parts(const held_parts&) = delete;
    held_parts& operator=(const held_parts&) = delete;

    long  status() const { return status_; }                          // of the part that could not be held
    void* itself() const { return n_ != 0 ? held_[n_ - 1] : nullptr; }

private:
    static constexpr int kMost = 128;
    void* held_[kMost];
    int   n_ = 0;
    long  status_ = 0;
};

// fs.cpp: what an open node is (`out->self_size' set), as an enquiry about it says.
int kind_of_open_node(void* h, kal_node_info* out);

}  // namespace okw
