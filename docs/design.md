# openkal-windows: design notes

How this package is built and why: the details the README points to.

## Observable process units

The process interface provides the OpenKal 0.24 declared-unit operations.
Observation retains the original named-job handle and queries its active
membership. A name the system dropped with its last handle is refused by
`kal_process_job_open` with `kal_err_not_supported` (0.23.0): it is not evidence
that the members have ended, and it cannot be opened again.
Retirement checks the live continuation identity and requires that no external
member remains. Closing an observation handle does not terminate the unit.

## A unit held from outside

| openkal 0.27.4 | On this system |
|---|---|
| a unit that keeps its programs | every job object; none allows a member to break away |
| list | the job's process identifiers, nested jobs included |
| pause, resume | the job is frozen and thawed (`JobObjectFreezeInformation`, a class the headers reserve), and the threads' states are read until none runs |
| refer | the job's name, `Local\openkal-unit-` and 32 random digits, read from the object |
| hand over | the handle duplicated out of the sender, as every handle in a message |

Suspending each program instead was not taken: a suspension is counted, so two holders that pause a unit would
have to resume it twice, and a program started meanwhile would be missed. A job is frozen or it is not; the system
refuses to make it what it is, and is then asked for its state. A unit within a unit has a state of its own, and
runs when neither is frozen. Whether the environment freezes a job is asked of an empty one; where it does not (wine), `KAL_PROCESS_PROP_JOB_PAUSE` is not claimed.

## A program held in a container

`KAL_SPAWN_CONFINE` makes the program in an AppContainer of its own (`src/confine.cpp`). This system then checks every
object the program opens twice: for the user, and for the container, which has what an access list names for its
identifier or for a capability it holds. Each start has an identifier nobody else has.

| The program is given | how |
|---|---|
| each grant, with its rights | an entry for its identifier on the directory and everything beneath it |
| its own file, to read and execute | an entry on that file; not on the files beside it |
| the way to them | an entry on each directory above, for its attributes and the way through it alone, where the caller may change that list |
| the null device, where no container is admitted to it | an entry on the device, where the caller may change its list (an administrator) |
| what a program of Windows needs to start | nothing: the system admits every container to it |
| a temporary directory and settings of its own | the profile the system registers for the start, removed with it |

**The entries are taken back** when the start's unit, a job within the caller's, has no program left: at the wait for
the program, at the job's report, or at the program's end. A starter that ended first leaves a record in the user's
registry, which no container writes; the next confined start takes back what it says, once no program of its identifier
runs. An entry left on a file that was moved out of a grant names an identifier that nothing has any more.

**Not the system's own propagation.** An inheritable entry set on a directory is carried down by the system, which
recomputes what each file beneath inherits from where it is now: a file moved in from a private directory would take
the grant's list, lose its own, and keep the grant's after the entry is gone. So each file is given the entry by name,
one level at a time and through no link, and nothing else in any list changes. A new file inherits it from its
directory. A file moved in before the start is walked like any other; one moved in while the program runs keeps the
list it had and is not reached.

**A drive's top is not given whole.** It would be every file of a disk. Read-only, the program has the handle and, where
the caller may change the top's list, the top's own names; beneath it, what every container has and what other grants
give. Writable, the start is refused. The specification's suite grants every preopen read-only and starts its copy at a
drive's top, which this answers.

**The network.** Without `KAL_SPAWN_OWN_NETWORK` the container holds the capabilities for the internet and for private
networks: the caller's network, but for the caller's loopback, which this system gives to no container. With it, it
holds none: it reaches itself by the loopback and nothing else. A program off every network (`KAL_SPAWN_NO_NETWORK`)
is not offered: a container keeps its own loopback. A network of the program's own without confinement is not offered
either, though the property is claimed: there is nothing here but the container that holds a program off a network.

**Names.** In a container a pipe has a name only among its container's (`\\.\pipe\LOCAL\`), which is where the
implementation makes its own. A listener of messages at a name in a directory admits the containers this
implementation makes. On Windows Server the drive letter of a path is not told in a container, so it is found by
trying the letters.

**Volumes without access lists.** A FAT32 volume was read and written by a confined program that was given nothing of
it. While any volume with a letter or a directory records no lists, a confined start is refused. A volume without a
name, a system's boot partition among them, is not looked at.

## What this environment settles

**The file interface is not a Unix shape.** openkal has no global namespace of
paths: every operation is relative to a directory the program holds. That was
chosen because a global namespace is unavailable in a capability-based kernel,
and the obvious objection is that no ordinary system works that way either.

This one does. Win32 has no operation that opens a name relative to a directory
handle — and the object manager Win32 is built upon does: `NtCreateFile` takes a
root directory in its object attributes and a name relative to it, and refuses a
name that leaves it. This implementation is written one layer below the
interface most programs on this system use, and there is nothing to resolve.

An implementation written on Win32 alone would have to recover each directory's
path with `GetFinalPathNameByHandleW` and concatenate, which is a name resolver
inside an implementation and is what clause 7.1 excludes. The interface asked
for the operation this system already had.

**A declined interface is a legitimate outcome, and this system is where that
stops being theory.** `openkal.space` starts a context in a copy of the calling
address space. There is no primitive here that does it: `CreateProcessW` starts
a *named program*, which is `openkal.process` and is a different operation.
Clause 3 says an implementation provides an interface in whole or not at all,
and this implementation provides fourteen of the fifteen — so a program that
calls `kal_space_start` fails at the **link**, naming the operation, which is
clause 6.1's report and is the loudest one available.

Constructing a copy out of `CreateProcessW` plus a mechanism for carrying the
caller's memory across would be the simulation clause 3.1 forbids: it would be
present, it would look like the operation, and what it produced would not be a
copy of the caller.

**Duplication of the calling image is not a Unix preference.** `openkal.process`
starts a program and does not duplicate one, and the specification's reason is
that duplication cannot be performed faithfully everywhere. This system has no
such operation at all, so an interface that offered one would have obliged this
implementation to construct it out of nothing. `CreateProcessW` is the composite
`kal_process_spawn` already is.

**The suspension primitive is the shape of the thing.** `kal_task_wait` compares
a word with an expected value and suspends without an intervening opportunity
for the value to change unobserved. It was drawn from one kernel's futex. This
system offers `WaitOnAddress`, which is the same operation, under a different
name, with no shared ancestry. A mutex built above it in the conformance suite
loses none of eighty thousand increments.

## Where this system differs, and what each difference demonstrates

**Names are compared without regard to case.** `kal_fs_props` therefore does not
report `prop_case_sensitive`, but for a directory that is marked so. A program that creates two names differing only in
case succeeds on the Linux implementation and not on this one, and no operation
could have told it which system it was on. This is what clause 6.2's properties
are for.

**The monotonic source continues while the machine is suspended.** The Linux
implementation's stops. `prop_monotonic_suspends` reports which, and a program
measuring an interval across a suspension needs to know.

**A status does not say whether the program chose it.** This system reports one
number and does not distinguish a program that returned it from a program that
was stopped. The implementation supplies a value for termination that an
ordinary program does not return, so the two remain distinguishable — which is
what the interface requires and all that it requires.

**Handles are not small integers.** Clause 6.6 requires that a released handle
not be treated as valid, and recommends dividing the word into an index and a
generation. The construction here is the same one the Linux implementation uses,
with the environment's handle recovered arithmetically from the word: it is not
a translation table, because no lookup decides what a word refers to. The bound
is stated in `src/handle.h`, and a handle beyond it is carried without a
generation rather than refused.

## No C runtime

An implementation is selected by the program, and the program may itself supply
the facilities the implementation would otherwise borrow. If it does, and the
names agree, the implementation's calls resolve to the program's and the
program's resolve back to the implementation.

This implementation therefore uses this environment's own interfaces and no C
runtime symbol at all. CI asserts it against the objects: the only undefined
names are Win32 imports, the object manager's, the suspension primitive's, and
this implementation's own.

## The `standalone` feature

Whether this implementation is the whole of the program's environment.
Ordinarily a program already carries a runtime that has received control from
the loader, and this implementation adds nothing. Where it does not, the entry
point is this implementation's and the link line names it — which is one
function here, because this environment's loader has already established the
argument vector, the named values and thread-local storage before it transfers
control.

## Interfaces provided

Fourteen of the fifteen. `openkal.space` is declined, for the reason above.

The four that openkal 0.8 added and this implementation now provides:

| | on this system |
| --- | --- |
| `openkal.net` | Winsock, started once at the first socket and never stopped. Every socket is made with `WSA_FLAG_OVERLAPPED`, and version 0.13 requires it: a synchronous socket shares one completion event between its two directions, so a read waiting in one thread held back a write from another on the same connection. The transfer operations issue `ReadFile`/`WriteFile` with an `OVERLAPPED` of their own and wait for it, so the two directions no longer contend for one event. A connection's stream placed in `kal_spawn_streams` reaches the started program as an overlapped handle: a program on this implementation transfers upon it correctly, and a program that issues synchronous `ReadFile`/`WriteFile` upon an inherited handle without an `OVERLAPPED` is outside what the system defines for a socket. A caller that starts such a program relays the connection through a channel (`kal_process_channel`) instead |
| `openkal.datagram` | the same calls with `SOCK_DGRAM`, `WSASendTo`/`WSARecvFrom` with their own `OVERLAPPED` for the same reason. This system reports a truncated message as a **failure** where the other two truncate silently; the bytes that fit are delivered either way, and the interface says the excess is lost |
| `openkal.timeout` | `WSAPoll`, which answers for sockets and for nothing else. A bounded read of a stream that is not a socket reports `kal_err_not_supported` — which the interface's own header anticipates in terms. `kal_timeout_wait_process` is the one operation of the interface this system provides **directly**, because a bounded wait upon an object is the primitive here |
| `openkal.exec` | `VirtualAlloc` writable, `VirtualProtect` executable, `FlushInstructionCache`. The third call is not optional and the other two systems' implementations do not need to make it explicit |

## The region a context stands on

`kal_task_stack` reports the stack of the calling context, and this
implementation answers it with one call of this environment's own:
`GetCurrentThreadStackLimits`. Every context here is a thread this system built
--- the first one included --- so there is no record to keep and nothing to
measure, and the call cannot fail.

The call is Windows 8 and later, which is below every target this ecosystem
names. The alternative reads the thread environment block with inline assembly
or an intrinsic under three toolchains, and would be the first of either in this
package.

Which bound it answers is not published: Wine implements it as the reservation
(`DeallocationStack` and `StackBase`) and WebKit reads it as the OS-maintained
limits. That is what it is taken to mean here, and what the conformance suite
observes is the part a caller depends on rather than the choice between the
two: the region contains the stack of the thread that asked. It is measured on
this system's own runner and again under Wine on a Linux one.

## Verification

The conformance suite in the specification package, built for this target. The
feature set is enumerated rather than `optional`, and the difference is the one
interface this implementation declines: a set demanding `space` would fail to
link naming `kal_space_start` rather than report an observation.

```bash
git clone https://github.com/openkal-org/openkal .spec
bash .spec/tools/run-conformance.sh openkal-windows . \
  full,exec,random,terminal,net,datagram,timeout --target x86_64-windows-gnu
```

## Toolchains

`x86_64-windows-gnu` (GCC producing PE), and the MSVC ABI through `llvm`. The
implementation uses no GNU extension.

## This package takes no vendor SDK, on either side

The object manager's declarations were written out in `src/win.h` from the
beginning, with the reason recorded there: `<winternl.h>` is complete in one
toolchain's sources and partial in another's. That argument was always the same
argument, and it had only been applied to the half where one toolchain disagrees
with another rather than to the half where one MACHINE disagrees with another.

**Declarations.** `src/win32.h` now declares the whole of what this
implementation calls — forty-seven functions and the types and constants they
need — so nothing here opens `<windows.h>`. The list was not read out of the
sources: the header was removed and the compiler was asked what was missing.
Each name carries `__declspec(dllimport)`, which is not an optimisation — it is
what makes the objects say that these are this environment's interfaces reached
through its import table, and this package's own independence check reads exactly
that.

**Where they live.** `port/*.def` names the library each of those forty-five
symbols is exported from, and the build program turns them into import libraries.
An import library is a list of names rather than code, which is why generating
one is a complete substitute rather than an approximation. The DLL each name
belongs to was read out of the corresponding mingw import library rather than
assumed — `WaitOnAddress` and its two neighbours are **not** in `kernel32.dll`,
and putting them there produces an import table that links and then fails to
bind.

**Supplied only where the system's own are absent.** On this system they are
present, they are the vendor's, and they list every name rather than the
forty-five this implementation calls; `-L` is searched first, so supplying ours
there would shadow them and a consumer calling a forty-sixth would be told there
is no such name.

Measured 2026-08-22, on a clean continuous-integration runner, after every
object had compiled:

```
lld: error: unable to find library -lkernel32
```

The compile had been free of a vendor SDK since `win32.h`; the link had not.
