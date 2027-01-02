// Whose process this is (openkal 0.27.5, SPEC.md clause 10.2).
//
// A program written above openkal has a process of its own, and this implementation arranges
// it before the program begins. A program of this system that opens an image has one that is
// that program's: how a fault is treated, the directory it works in and its named values are
// what the program made them, and it changes them when it likes. Such a program defines
// `openkal_process_lent' (process.h), or what it is composed with does for every program it is
// put in; one written above openkal says then that its process is its own by
// `openkal_process_own', which stands over it. Whatever is arranged for a process asks here first.
#pragma once
#include "handle.h"
#include "interface.h"

namespace okw {

// lent.cpp. A call and not a read of the name where it is asked: the unit that tells the linker
// what the name is where the program says nothing is then in every program that asks.
bool lent();

// Where a program that ends itself was, for whoever keeps its reports (observe.cpp).
// `frame': the calling function's, where the compiler gives it; null where it gives none.
void report_abort(const char* msg, okw_uptr len, void* frame);

// THE DIRECTORIES OF ANOTHER'S PROCESS ARE NAMED AND NOT HELD: the one the program works in,
// the volumes, the root of the network's names and `/etc'. A handle kept of one would go on
// naming the directory the program has left, keep that from being removed and a volume from
// being taken out, for as long as the program runs. A handle of this system is a multiple of
// four, so a word packed from one ends in the bits 01 (handle.h); these end in 10.
inline constexpr okw_uptr kWorkingDirectory = 0, kVolumeA = 1, kNetworkNames = 27, kEtc = 28;
inline constexpr okw_uptr named_word(okw_uptr which) { return (which << 2) | 2u; }
inline bool is_named(okw_uptr w) { return (w & 3u) == 2u && w <= named_word(kEtc) && lent(); }

// Whether a handle is a directory's that is open, or one of these.
inline bool is_open_directory(okw_uptr w) { return unpack(w) != nullptr || is_named(w); }

// A named directory, opened (fs.cpp).
void* open_named(okw_uptr w);

// The system's handle of a directory handle for the length of an operation: the handle's own,
// or one opened for the operation and closed after it. Null where the word names none, as
// `unpack' answers.
class directory {
public:
    directory() = default;
    explicit directory(okw_uptr w) { open(w); }
    directory(const directory&) = delete;
    directory& operator=(const directory&) = delete;
    ~directory() { if (opened_) CloseHandle(h_); }

    void* open(okw_uptr w) {
        h_ = unpack(w);
        if (is_named(w)) { h_ = open_named(w); opened_ = h_ != nullptr; }
        return h_;
    }
    operator void*() const { return h_; }

private:
    void* h_ = nullptr;
    bool  opened_ = false;
};

}  // namespace okw
