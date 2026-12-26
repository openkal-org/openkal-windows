// The locks a file holds (openkal 0.10; as a set of bytes, 0.27.5: SPEC.md, entry 10).
//
// THIS SYSTEM GRANTS LOCKS AND EXCHANGES NONE. The holder of a shared lock is refused the exclusive
// one by its own; two locks are not given back by one range over both, nor a part of one. What a file
// holds is written down here, each entry one lock of the system's, and a request upon the set is made
// of as many of the system's as it takes. An exclusive lock lies over nothing, so a shared one is let
// go before it is asked for, and what is left of an exclusive lock is taken again after the whole is
// given back: another program can come between, and is waited for where the lock was held already.
#pragma once
#include "win.h"

namespace okw::locks {

// Ranges are from the first byte to the one after the last. The answers are those of `kal_fs_lock'.
int take(void* h, okw_u64 from, okw_u64 to, bool exclusive, bool wait);
int give_back(void* h, okw_u64 from, okw_u64 to);
// Whether the lock would be granted. The system has no such question: the lock is taken where this
// file holds none, and given back within the call.
int ask(void* h, okw_u64 from, okw_u64 to, bool exclusive);

// Whether the file holds a lock within the range.
bool held(void* h, okw_u64 from, okw_u64 to);
// The handle is being closed: what it held is given back here. The system does so by itself only with the last handle this
// program has of the same open file, and there is another where the file came over a connection a second time.
void forget(void* h);

// Whether the environment beneath has locks at all, asked of a directory, which has none to give.
bool available(void* directory);

}  // namespace okw::locks
