// THE DIRECTORY THIS IMPLEMENTATION SUPPLIES AS `/etc' (0.23.4). etc.cpp says
// what it holds and when it is written.
#pragma once
#include "win.h"

namespace okw::etc {

// The directory, opened for the preopen table and made where it is absent:
// `openkal\etc' beneath the logon's local application data. Null where the
// logon names none or it cannot be made; the table is then as it was before.
void* open();

// What the directory `dir' holds, brought up to date where it has not been of late.
void bring_up_to_date(void* dir);

// Called by an operation of openkal.fs before it names something beneath
// `root'. Where `root' is the directory `open' gave, what it holds is brought
// up to date first; for any other directory this is one comparison. In another's
// process (0.24.8) no handle of it is kept, and it is brought up to date where it
// is opened for an operation (fs.cpp, `open_named').
void before(void* root);

// The file `localtime' of a zone, and its length; zero where there is none for it or it does not fit.
okw_uptr zone_file(const DYNAMIC_TIME_ZONE_INFORMATION_& of, char* out, okw_uptr cap);

}  // namespace okw::etc
