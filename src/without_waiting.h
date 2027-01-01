// Waiting and transferring apart (openkal 0.27.9, clause 6.6).
//
// SEVERAL CONTEXTS MAY WAIT FOR ONE THING, AND A REPORT OF READINESS IS MADE TO EACH OF THEM. What
// is there is had by one; a transfer that another then begins waits for what comes next, and has no
// bound to wait within. So whoever has a bound issues the transfer with an OVERLAPPED of its own,
// waits for it no later than its bound, and cancels it then. A transfer that was done by the time it
// was cancelled says so, and what it took is its caller's: nothing is lost with a wait that ends.
#pragma once
#include "win.h"

namespace okw {

// The monotonic clock's reading at which a bound of `ns' from now is over; 0 where `ns' states none.
kal_u64 deadline(kal_u64 ns);
// Whether it is over. No bound never is.
bool over(kal_u64 until);
// What is left of it as this system's waits take it, rounded up; INFINITE where there is none.
DWORD milliseconds_left(kal_u64 until);

// Waits for a transfer that is under way upon `h' with `ov', whose event is `event', no later than
// `until', and cancels it then. True where it was done, with the count; false with the system's
// reason, `expired' set where the reason is that the bound was over.
bool settle(HANDLE h, OVERLAPPED* ov, HANDLE event, kal_u64 until, DWORD* moved, DWORD* err, bool* expired);

// A SYNCHRONOUS HANDLE (a pipe another program made) HAS NO TRANSFER THAT CAN BE GIVEN UP, AND WHILE
// ONE CALL WAITS UPON IT EVERY OTHER CALL UPON IT WAITS BEHIND, an enquiry among them. A call without a
// bound therefore says that it waits there, and whoever has a bound asks the handle nothing until none
// does; those with a bound look and transfer one at a time.
enum class way : unsigned { in = 0, out = 1 };

// Whether a handle's transfers carry an OVERLAPPED of their own to completion.
bool asynchronous(HANDLE h);

// For the length of a call that may wait upon a pipe (kal_stream_read, kal_stream_write); `pipe'
// false where the handle is not one, and nothing is said then, nor of an overlapped one.
class waiting_inside {
public:
    waiting_inside(HANDLE h, way w, bool pipe);
    ~waiting_inside();
    waiting_inside(const waiting_inside&) = delete;
    waiting_inside& operator=(const waiting_inside&) = delete;
private:
    HANDLE h_;
    way way_;
    bool said_ = false;
};

// A turn at a handle. False where another context has it, or one waits inside a call upon it.
bool claim(HANDLE h, way w);
// False only where another context has it.
bool claim_alone(HANDLE h, way w);
void unclaim(HANDLE h, way w);

}  // namespace okw
