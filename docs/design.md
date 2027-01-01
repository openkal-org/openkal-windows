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
| each grant, with its rights | an entry for its identifier on the directory and on everything beneath it |
| its own file, to read and execute | an entry on that file; not on the files beside it |
| the way to them | an entry on each directory above, for its attributes and the way through it alone, where the caller may change that list |
| a drive's top that was granted read-only | an entry on the top itself, for its own names, where the caller may change its list |
| the null device, where no container is admitted to it | an entry on the device, where the caller may change its list (an administrator) |
| what a program of Windows needs to start | nothing: the system admits every container to it |
| a temporary directory and settings of its own | the profile the system registers for the start, removed with it |

No entry names every container, and nothing else in any list changes. **The entries are taken back** when the start's
unit, a job within the caller's, has no program left: at the wait for the program, at the job's report, or when the
starter ends. A starter that was ended first leaves a record in the user's registry, which no container writes; the next
confined start takes back what it says, once no program of its identifier runs. An entry left on a file that was moved
out of a grant names an identifier that nothing has any more.

**The profile's folder** stays where another program still holds a file in it, the memory a confined program handed out:
Windows Server 2022 removes no file that is held (measured; Windows 11 does). The record stays with nothing given, and a
later confined start removes the folder once nothing holds it: the next one in most runs, not in every one.

**Not the system's own propagation.** An inheritable entry set on a directory is carried down by the system, which
recomputes what each file beneath inherits from where it is now: a file moved in from a private directory would take
the grant's list, lose its own, and keep the grant's after the entry is gone. So each file is given the entry by name,
one level at a time and through no link. A new file inherits it from its directory. A file moved in before the start is
walked like any other; one moved in while the program runs keeps the list it had and is not reached.

**Grants within grants** (clause 7.27, rule 1). The outer grants are walked first, so what an inner one says of its own
files is what holds there. A directory at the place a later grant's name covers is left out of the earlier one's walk,
where it is not the later grant's own; where every container reaches it anyway, the start is refused. A read-only grant
within a writable one is also held in place: a directory is renamed by whoever may delete it or may delete what its
directory holds, so the directories on the way to it can be neither deleted nor renamed, and what they hold can.

**A drive's top is not given whole.** It would be every file of a disk. Read-only, the program has the handle and, where
the caller may change the top's list, the top's own names; beneath it, what every container has and what other grants
give. Writable, the start is refused. The specification's suite grants every preopen read-only and starts its copy at a
drive's top, which this answers.

**The network**, with `KAL_SPAWN_CONFINE` alone (clause 7.28): a start without it that asks for either flag is refused.

| the start asks | the container | the program reaches |
|---|---|---|
| nothing | holds the capabilities for the internet and for private networks | the caller's network, but for the caller's loopback, which this system gives to no container |
| `KAL_SPAWN_OWN_NETWORK` | holds neither | itself by the loopback; a host neither by name nor by number |
| `KAL_SPAWN_NO_NETWORK` | holds neither, and does not have what every container has (a less privileged container) | no IPv4 or IPv6 socket of any kind: the system's socket device refuses to make one (`STATUS_ACCESS_DENIED`, asked past Winsock); a local socket, a pipe and a name in a directory stay |

A less privileged container holds `registryRead`: without it no socket of any family was made and `cmd.exe` did not
start. It is not given the files and keys whose lists name ordinary containers alone, so fewer programs run in it;
`powershell.exe` does not. That the program was made so is read from its token before it runs, and the start is refused
where it was not. A share of this machine's own was refused to a confined program by a drive's letter and by its name
(error 65).

**What is handed across.** A receiver takes a handle out of its sender (`src/channel.cpp`), which a program in a
container cannot do to a program outside, so the sender puts it in. It has to know the receiver, and knows it from the
pair it made and gave an end of (at the start, or in a message), from the connector a listener accepted, from whoever
sent the connection, and otherwise from what was last received on it. A program that was given an end by another than
its maker, and has sent nothing on it, is not known, and the handle does not arrive. Who wrote a message is not taken
from the message: the system says it at the end that made the pipe, and at the other end whoever gave that away told it
(`other_end`), so that a program in a container has nothing taken out of a program it only names. Of a pair whose ends go
to two programs, the second is therefore the confined one's: the first, which made the pipe, is refused to it once the
other has gone. Memory without a name (clause
7.23) is a file in the maker's temporary directory, which in a container is the start's own.

A handle of a directory is not enough in a container: the system asks at each name beneath it whether the container may
reach that. A directory put into a confined program is therefore given to its container as at a start (`hand_over` in
`src/confine.cpp`), by the rights the handle has. It is taken back with what the start gave; where the sender did not start
the program, by a wait for that program's end, or by the next confined start. The top of a drive is given to nobody, and of
a directory that a confined program sent on nothing more is said than that program had.

**Its window station and desktop** (0.24.15). A container refuses no window: a confined program showed its windows on the
person's desktop and found theirs there by a title. Each start is given a desktop of its own, and it is not in the
station the person is at.

| | the station | the desktop |
|---|---|---|
| which | the one this system names after the logon session; any program may make that one, and an administrator alone may name another | named as the start |
| how many | one for all confined starts of a logon session | one for each start, for every program of its unit |
| its list admits | the user, the system, and the capability every container of this implementation holds, with what the system gives a container on `WinSta0` | the user, the system and the start's identifier |
| it goes | with its last handle and program | with the start's unit |

`lpDesktop` names the two for the program, and what it starts is there with it. Windows, their titles and messages,
hooks, global atoms and the clipboard are those of a station or a desktop, so each is apart from the person's; a
confined program is refused the clipboard besides. Nothing is recorded, since nothing here outlasts the programs. The
desktop is made by the station's handle (`NtUserCreateDesktopEx`): `CreateDesktopW` makes one in the calling
program's own station, which would have to be changed for the moment, for every context of it. A system that makes no
desktop refuses the start, so does a starter whose own unit is held off making one. A service is at the station of its
logon session already: there the desktop alone is its start's own, and the clipboard is the container's to refuse. That
station lets its service make desktops in it and list none (measured, the system's own account).

**It is no boundary against a program that asks for the person's desktop.** The system's own lists of `WinSta0` and of
its `Default` admit every container. A confined program that names `WinSta0\Default`, or `Default`, as the desktop of
one it starts has it started there: it shows windows on the person's desktop and finds one of theirs by a title it
knows, as every confined program did before. An entry that denies this implementation's capability, or the start's
identifier, changes nothing; taking out the system's entry would take the desktop from every program of the person's
that runs in a container; and a program at an integrity below low loads no `user32.dll` (all measured, Windows Server
2025). The limits of its unit and its container hold it there.

**Nobody sees a confined program's windows.** A box that waits for a person waits until the unit is ended. The
interface has no word for a confined program that is to be seen.

**What a confined program starts** is in the same container. Started with no grants of its own, it is given its
starter's, at the same names and with the same rights: the volumes it would otherwise be given are ones it cannot open.

**The program's named values.** A start in a container is refused where they lack `LOCALAPPDATA`, so where the caller
states the values, `LOCALAPPDATA`, `TEMP` and `TMP` it leaves out are the starter's, which this system rewrites to the
start's own folder. Without `SystemRoot` a program has no socket, confined or not, and no name to listen or connect at:
where the values leave it out, every start has the starter's.

**Programs outside.** A confined program listed two programs, itself and the system's idle one, opened none outside,
and was refused by every service tried that starts a program for whoever asks: the task scheduler, WMI from `wmic`,
PowerShell and VBScript; held to nothing, each of them started one. Its unit has the job's limits upon the desktop as
well: nothing of a window outside its unit is read or sent to, and the clipboard is neither read nor written. Those
limits hold a program that went to the person's desktop (above); alone they left a window to be found by its class or
title, and on Windows 11 the clipboard to be emptied. It puts no box on the person's desktop for a program that fails
to start in it: the mode that fails such errors is set upon it before it runs.

**Names.** In a container a pipe has a name only among its container's (`\\.\pipe\LOCAL\`), which is where the
implementation makes its own. A listener of messages at a name in a directory admits the containers this
implementation makes, by a capability of its own and the lowest integrity label. On Windows Server the drive letter of
a path is not told in a container, so this implementation finds it by trying the letters; a program that asks the
system for it (`git`) is refused.

**Volumes without access lists.** A FAT32 volume was read and written by a confined program that was given nothing of
it. While any volume with a letter or a directory records no lists, a confined start is refused. A volume without a
name, a system's boot partition among them, is not looked at; no volume was opened by its device's name.

### What a confined program cannot do here

The layer above tells a person these.

| | when |
|---|---|
| nothing is started confined | while a FAT or exFAT volume, a disc or another volume without access lists has a letter or a directory |
| nothing is started confined | a grant, or the program's file, lies where the caller may not change the list and containers are not admitted (a tool installed for all users in such a directory) |
| a directory is not given to be written | it is a drive's top; read-only it gives its own names at most |
| the caller's loopback is not reached | always: a proxy or a server at 127.0.0.1 is not there for it |
| `git` fails | except where the starter is an administrator on Windows 11: on Windows Server it does not tell its working directory (`unable to get current working directory`), or cannot open `nul`; for an ordinary user on Windows 11 it cannot walk the path to it |
| `node` fails (`EPERM: lstat 'C:\'`) | where the starter is no administrator: the drive's top and the directory of the profiles cannot be opened to the way through |
| `nul` cannot be opened by name (`>nul`) | on Windows Server, where the starter is no administrator |
| a file is not read | it was moved into a grant while the program ran |
| nothing it shows is seen | always: it has a desktop of its own |
| settings and caches are the program's own, and go with it | `%TEMP%` and `%LOCALAPPDATA%` are the profile's; `HKEY_CURRENT_USER` is not written |

A junction or a symbolic link within what a program is given is followed where it leads to something else it is given,
and refused where it leads out.

The names of the system's pipes are listed; a pipe is opened only where its list admits containers. What installed
programs have opened to all containers, `C:\Windows` and `C:\Program Files` among them, is read.

### What it costs

Measured by the case `what_a_confined_start_costs` on GitHub's runners, shared machines, each row over several runs;
the first figure is until the start returned, the one in brackets until the program, which only returns, had ended.

| | a plain start | confined, one file granted | confined, 10,000 files in 100 directories granted |
|---|---|---|---|
| x86_64, Windows Server 2022 and 2025 | 0.8–1.8 ms (5–12) | 6–40 ms (12–55) | 0.6–1.8 s (1.4–3.3) |
| aarch64, Windows 11 | 2–3.6 ms (10–22) | 14–87 ms (26–108) | 0.7–2.5 s (1.6–2.9) |

Each file of a grant is given an entry and has it taken back, so the cost is in the number of files. Granting the
directories of two installed tools, node and python, took 5 to 14 seconds the first time on a machine and about one
second after.

The desktop adds nothing that a start shows: making and closing one alone took 0.15 ms, and 200 starts on a desktop
of their own, beside 200 on the starter's, had the same median to within 0.2 ms (17.0 and 8.2 ms, with and without a
console of their own). Each takes 768 KB of this system's desktop heap in that station; 4,000 were made at once without
a refusal (GitHub's runners, Windows Server 2025, an administrator's session and an ordinary user's).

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
| `openkal.timeout` | A transfer with an `OVERLAPPED` of its own, cancelled at its bound ([below](#contexts-that-wait-for-one-thing)). A console is not bounded and reports `kal_err_not_supported` — which the interface's own header anticipates in terms. `kal_timeout_wait_process` is the one operation of the interface this system provides **directly**, because a bounded wait upon an object is the primitive here |
| `openkal.exec` | `VirtualAlloc` writable, `VirtualProtect` executable, `FlushInstructionCache`. The third call is not optional and the other two systems' implementations do not need to make it explicit |

## Contexts that wait for one thing

A report of readiness is made to every context that waits for one thing, and what is there is had by one of them (clause 6.6).
So a bounded transfer does not follow a report: it is issued, waited for no later than its bound, and cancelled then. A
transfer that was done by the time it was cancelled says so, and what it took is its caller's.

| Handle | What a bounded transfer is |
|---|---|
| a socket | `OVERLAPPED`; a send after `WSAPoll` has said there is room, of no more than 64 KiB |
| an overlapped pipe (`kal_process_pipe`'s) | `OVERLAPPED`; a write of no more than the room the pipe states, or of one byte where it states none |
| a synchronous pipe (another program's) | what `PeekNamedPipe` says is there, or the room, by one context at a time |
| a listener | made with `FIONBIO`: it is this module's alone |
| a file | the ordinary call |

A call upon a synchronous handle makes every other call upon it wait behind it, an enquiry among them. So `kal_stream_read`
and `kal_stream_write` say that they wait there, and whoever has a bound asks the handle nothing until none does.

**One cancel takes the other reads of a stream socket with it.** This system ends every read that waits on a socket when
one of them is cancelled (Windows Server 2025, 300 of 300; of a datagram socket, a pipe or a write beside it, none). What
was ended so took nothing, and one that nobody asked to end is issued again: a blocking read, a bounded one within the
rest of its bound, and one a queue submitted (`src/endpoint.h`).

**What is not held.**

- A synchronous pipe that states no room is full, or has a reader waiting with a buffer of the pipe's size. A byte is written:
  the waiting reader takes it, and a full pipe waits for it past the bound.
- Another program that transfers at the same end of a synchronous pipe can take what was seen.
- Where a context writes without a bound while another writes within one, the room stated can be filled between the two calls,
  and the cancelled write has put a part there that is not counted.
- A console, and any other character device.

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
