# openkal-windows: what each version changed

Newest first, as the README kept them before it was shortened; the README states the current release.

## What 0.24.19 adds

- **A fault is reported wherever it is.** This system asks who takes a fault frame by frame, by the tables of the modules it loaded.
  Code that a program put into memory itself has none, as an image a runner started: each value on its stack was taken for a place it
  was called from, and where one of them led out of the stack the program ended without a word and without a report beside it. The way
  is gone once now before the system goes it, and a fault that nobody on it can take is reported then. What a handler on the way may
  take is left to it, and how the program ends is as before.

## What 0.24.18 adds

**Where a program was is known on ARM64 where return addresses are signed** (`pac-ret`, as in every image of openkal's platform). The
signature was left in the addresses of a report and of a sample, and no file or function was found at any of them but the first; it is taken
off. Nothing is other than it was on x86-64.

## What 0.24.17 adds (openkal 0.27.13, entry 91)

**Which instructions a program may use** (openkal 0.27.13, `kal_task_instructions`, `KAL_TASK_PROP_INSTRUCTIONS`), on 64-bit ARM: the value
of an identification register, composed of what this system says of each part of the architecture (`IsProcessorFeaturePresent`).

**What ended a program is kept for whoever started it** (`KAL_REPORTS`, a directory): the report of a fault, which its user reads on the
error stream, is written there as well, in `<number of the program>.report`. A program that ends itself (`kal_abort`) tells its user its message and
no more, as C has it of `abort`; there it is written with the frames it came by, so an exception nobody takes says where it was thrown. What
memory the program held, and the most it did, follows the frames there. A
directory that cannot be written to changes nothing.

## What 0.24.16 adds (openkal 0.27.12, entry 90)

**A function runs in another context** (`kal_task_interrupt`, `KAL_TASK_PROP_INTERRUPT`), from Windows 11 and Windows Server 2022 on: a special
user-mode asynchronous procedure call (`QueueUserAPC2`), which a thread that computes takes at once. An earlier Windows does not claim the
property and answers `kal_err_not_supported`; to stop a thread there and write its registers would stop one that holds the loader's lock as well.

## What 0.24.15 mends (openkal 0.27.9, clause 6.6)

**Of several contexts that wait for one thing, each with a bound returns by it.** `kal_timeout_read`, `_write`, `_accept` and
`_recv_from` waited for a report and then made the ordinary call, which waits: a second reader that was told of the same byte
slept past its bound, without one. A bounded transfer is now issued with an `OVERLAPPED` of its own and cancelled when its
bound is over (`src/without_waiting.cpp`); what it had done by then is returned. The
[design notes](design.md#contexts-that-wait-for-one-thing) say how for each kind of handle, and where a bound cannot be held.

- **A bounded write to a pipe returns by its bound.** It was made at once and waited for as long as nobody read.
- **A queue's wait keeps its own bound** where another context had the message that was reported.
- **One context at a time takes a message of a connection**: of several that received upon one, a message could be read by the
  size of the one before it.
- A listener does not wait (`FIONBIO`); `kal_conn_accept` waits for the report.
- **One context's cancel ends no other's read of a stream socket** (`src/endpoint.h`). This system ends them all, and a
  blocking read, a bounded or a queued one that nobody asked to end is issued again.
- **Of several contexts that accept at one message listener, each has its own connector** (`src/channel.cpp`). Two were given
  the same connection, or one of them an instance that nobody had connected to, by `kal_conn_accept` alone or beside a
  queued accept.

**A confined program is on a window station and a desktop of its own** (`src/confine.cpp`). It showed its windows on the
person's desktop and found theirs by a title; its windows, their titles and messages, its hooks and its clipboard are now
apart from the person's, and a box it shows is seen by nobody. A program that names the person's desktop for one it starts
still reaches it; the [design notes](design.md#a-program-held-in-a-container) say what holds it there.

## What 0.24.14 adds (openkal 0.27.8)

- **A confined program** (`KAL_SPAWN_CONFINE`, `src/confine.cpp`): made in an AppContainer of its own, with its grants and their
  rights, its own file, and what this system starts a program with. It reaches no program outside its start and has none of the
  system's services start one. Claimed: `KAL_PROCESS_PROP_CONFINE`, `KAL_PROCESS_PROP_CONFINE_PROGRAMS`.
- **A network of its own** (`KAL_SPAWN_OWN_NETWORK`), with confinement: the container without capabilities.
  `KAL_PROCESS_PROP_OWN_NETWORK`.
- **No network at all** (`KAL_SPAWN_NO_NETWORK`), with confinement: a less privileged container, which the system refuses every
  IPv4 and IPv6 socket, the loopback's included. `KAL_PROCESS_PROP_NO_NETWORK`. Without either flag a confined program has the
  caller's network but for the caller's loopback.
- A confined start is refused while a volume that records no access lists has a letter or a directory, of a writable drive's top,
  and of a directory whose list this user may not change and that containers do not have. Grants at names stay refused.
- A later grant covers its name in an earlier one (clause 7.27, rule 1): that part is not walked for the earlier grant, a read-only
  grant within a writable one is held in place, and a start where the part admits every container is refused.
- What is sent to a program in a container is put into it, from the first message: a sender knows such a receiver from the pair it
  made, the end it gave at a start or in a message, and the connector it accepted. It holds the
  receiver from then on, and so has it also after it gave up its own rights, as a machine's processors do.
- **A directory a confined program is sent while it runs is of use to it** (`KAL_CONN_PROP_DIRS_CONFINED`, `src/confine.cpp`, `hand_over`): its
  container is given the directory as at a start, by the rights of the handle, and that is recorded and taken back with the rest; where
  whoever sends it did not start the program, when that has ended. A directory that came of a confined program is vouched for by nobody.
- **What a message names is held against who wrote it** (`src/channel.cpp`, `other_end`). A handle is taken out of the program its message
  names, and a program that is not confined can open every program of the person's: a confined one named another, and had its handles
  or the program itself from whoever passed the message on. The system says who wrote at the end that made a pipe; of the other end
  whoever gives it away tells. The end that made a pipe is given to a confined program while the other one is still this program's,
  and is `kal_err_not_supported` after that.
- A program started from within a container with no grants of its own is given its starter's, at the same names.
- `kal_env_image` answers with a directory's own name where the program was started by a short one (`C:\Users\RUNNER~1`).
- A start whose caller states the program's named values has `SystemRoot` supplied, without which a program has no socket and no name to
  listen or connect at; a confined one `LOCALAPPDATA`, `TEMP` and `TMP` as well.
- **A program in a container is no second listener** at a pipe it may connect to: the right to append is that right there, and
  it is not given (`kReachesAListener`).
- A listener of messages at a name in a directory admits the containers this implementation makes; in a container, pipes are made
  among the container's own names. A path is named there also where the system does not tell its drive's letter.

**A directory that may only be read takes no place in the table of what is kept of a tree** (`src/rights.cpp`). The table has 64, for
a record and for a tree that does not change; the 65th directory of a start that is only read was refused, or came without its rights.

**`/etc` says the person's zone and language** (`src/etc.cpp`): `localtime`, a file of a zone (RFC 9636) that states no change and ends
with the rule, and `locale.conf` with `LANG=`. A C library above openkal had no zone here and showed universal time.

**A start gives 128 directories at most** (`kal_process_limits`), where it was 64: this system shows a directory at no other name than its
own, so whoever makes an environment gives one that lies elsewhere at both of its names.

## What 0.24.13 mends

**A connection that was just accepted is received from while another context sends upon it** (`src/event.cpp`). The receive was
refused as `kal_err_again` about once in some hundred connections. An accept left the connection with the port of its own queue, and
this system changes the port of a handle no more while a transfer upon it is outstanding. The connection is given with none now.

## What 0.24.12 adds (openkal 0.27.6)

It is built over openkal 0.27.4 and 0.27.5 as well: what 0.27.6 added is declared in `src/interface.h`.

- **Names that lead nowhere** (`KAL_DIR_NO_RESOLVE`, `src/names.h`): the object manager's `OBJ_DONT_REPARSE`. Whether the system
  knows it (Windows 10 1607) is asked of a drive's letter, which is a link of its own; one that does not refuses the right.
  A program's start, a link's making, a rename's new name and a connection at a name take whole names here, so the parts
  are held while they run, shared with nobody who would rename them. Three things are refused that cannot be made sure of: a stream's
  listener at a name and a command file (`kal_err_not_supported`), and a volume mounted at a directory (`kal_err_permission`).
- **Who may use a file that replaces another** (`KAL_RENAME_KEEP_ACCESS`): its owner and its access list, on a volume that
  records them. An owner this user may not name is `kal_err_permission`.
- **Whether a node may be written** (`kal_fs_set_writable_at`): the attribute `FILE_ATTRIBUTE_READONLY`. This system heeds it of
  a file, and changes the names of a directory whatever is recorded of it.
- **A directory's names, committed**, is not offered: `kal_fs_flush_dir` is `kal_err_not_supported`, and `KAL_FS_PROP_DURABLE_NAMES` is
  not stated. This system documents a flush of a file and of a volume, and none of a directory.
- **A directory's names** (`kal_event_watch`): `ReadDirectoryChangesW`, completed by the queue's port. `KAL_EVENT_PROP_WATCH_WRITES`
  is not stated: this system tells of a write once the file is closed or written out, and a file may stay open.
- **A bound upon connecting** (`kal_timeout_conn_open`): `select` for an address, the wait for the pipe for messages. At a stream's name
  a listener that takes no more and one that is gone may be refused in the same words; within a bound both are `kal_err_again`.
- **How many directories a start gives** (`kal_process_limits`): 64.
- **Not claimed:** which names were changed in a directory whose changes are kept apart, as this system keeps none apart.

**A file another program holds is `kal_err_again`** and no longer `kal_err_permission`: one opened without the sharing that is asked
for, one whose name is going while it is held, and one that a program runs from. A refusal of the system's that does not say which
it is, of a rename over such a file, is asked again for the file itself. A file this user may not use stays `kal_err_permission`, and
so does a mapped file that is to be shortened (`map.h`).

Corrected: `KAL_FS_PROP_CASE_SENSITIVE` is asked of the directory, and stated of one that is marked so (Windows 10 1803). It was stated for
every directory of NTFS, whose volume says that it could tell such names apart, while the names here do not.

Corrected: a key could stay behind a read. Where a program reads keys as they come, this system's console does not always show a
key that comes right behind another to a read that is waiting: what a person pressed last was read with their next key. A read of
such a console waits for its handle first (`src/stream.cpp`).

Corrected: a program that gave up its rights (low integrity) received no handle: it opens no program above it, and every handle of a
message was taken out of its sender. Such a receiver is given the handles, by the sender, once it has spoken (`src/channel.cpp`).
What a message says is the receiver's already is believed by a program below medium integrity alone.

Corrected: a transfer at an offset of a file with no name was `kal_err_io`. The file has a name on this system and shares it with
nobody, so there is no second handle to transfer through; the first is used, and its position put back.

Corrected: a lock outlived its file where the program had the same open file a second time, as one that came over a connection
twice: the system gives a program's locks back with its last handle. They are given back when the file is closed.

Corrected: a program limits 4,096 units at once (64 before).

Known: with the GNU ABI a program needs a linker that takes a weak definition from another object (`src/own_process.cpp`, since 0.24.8).
GNU ld 2.47 does (mingw-cross-gcc 16.2.0); 2.44 (16.1.0) does not, and reports `openkal_process_lent` as undefined.
- **A message to every host of a link** (`KAL_DGRAM_PROP_BROADCAST`): `SO_BROADCAST` is set when a datagram endpoint is opened.

## What 0.24.11 corrects

A program that is started by one without a console has the streams of its starter, where the start states none. Since
0.24.7 such a program is given a console without a window, and the system hands the standard handles on by itself only to
a program that shares its starter's console: what it wrote was shown nowhere. A service, a program of a desktop and one
under wine have no console. A program started without a terminal (`KAL_SPAWN_NO_TERMINAL`) whose streams are not stated
has those of its starter as well.

## What 0.24.10 changes

This implementation is built over openkal 0.27.4 as well as over 0.27.5. A build holds one openkal, and a platform names
it for every package; 0.24.9 asked for 0.27.5, so a build program that uses this package beside a target of a platform
that names 0.27.4 held a second openkal, which mcpp up to 2026.12.24.1 refuses. What 0.27.5 added is answered over either
(`src/interface.h`).

## What 0.24.9 adds

Corrected: a program whose stack is exhausted says so before it ends, as it says of every other fault, and where it stood.
This system dispatches the exception on the exhausted stack and leaves a page of it for that; the page did not suffice, and
the program ended with `STATUS_STACK_OVERFLOW` and without a word. Each context keeps 64 KiB back (`src/observe.cpp`), above
what it asked for. Another's process is left as it is.

## What 0.24.8 adds (openkal 0.27.5)

A program of this system that uses a library written above openkal states so by defining
`openkal_process_lent` (openkal 0.27.5, clause 10.2), and the process stays as it arranged it (`src/lent.h`,
`KAL_PROCESS_PROP_LENT`). A program that states nothing is as before, and so is one that defines `openkal_process_own`:
the program's own word stands over that of what it is composed with.

- **Faults and the console** keep the treatment they have, and the memory priority is not changed.
- **Directories.** The first is the one the program works in whenever a name beneath it is used. None is held, the
  volumes included (`src/lent.h`): a directory the program has left can be removed, and a volume taken out. Each
  operation upon one of them opens it.
- **Named values** are those the program has when one is asked for.
- **Not claimed:** requests to end, the console's foreground, samples and touches, the report of a fault.

Corrected: a debugger writes its breakpoints into the code of an image. This system lets it into memory of the process's
own and refuses it a view, which a region is made of (`src/exec.cpp`): a process that a debugger holds as it takes its
first region has regions of its own memory, and a part of one is not made a file's (`KAL_EXEC_PROP_FILE` is not claimed).

Corrected: a volume mounted at a directory is that directory, whichever way it is asked about. It has a junction's
reparse point and was a link whose content, the volume's own name, leads nowhere from where it stands; a program that
follows the parts of a name by itself found nothing beneath it, and SQLite opened no database there.

Corrected: what a file holds locked is a set of bytes (`src/locks.h`). This system grants locks and exchanges none: the
holder of a shared lock was refused the exclusive one by its own, two locks were not given back by one range over both,
nor a part of one, so a program that locks as SQLite does could read a file and never write it. Whether a lock would be
granted is answered (`KAL_LOCK_ASK`, `KAL_FS_PROP_LOCK_ASK`). A transfer at an offset within a range the same file has
locked is made; it goes through a second handle, which the system took for another holder.

Corrected: a link is not made at a name that is there already (`kal_err_exists`, `src/fs.cpp`). The node decides
whether a link was made, since this system reports a failure for one that was; a link that had been there before was
taken for the one asked for, and went on leading where it led.

Corrected: a host or a network that is not reached is `kal_err_io`, as on Linux and macOS, and a family this machine does
not have `kal_err_not_supported` (`src/endpoint.h`). The first was `kal_err_not_found`, which says that the host was
reached and nothing listens there.

## What 0.24.7 corrects

A unit's limit is set by whoever holds the unit. A job reports to one completion port, which the first program to
limit it gives it: a second one, another program the unit was handed to or another handle of the same program,
was refused with `kal_err_invalid` and no limit was set. Its limit is now placed all the same, and it looks at the
job's peak, which counts a refused allocation, every 100 ms, so that the unit is ended also where the first program
has gone. An allocation refused below what the unit once used is not seen that way: the job holds the limit all the
same.

A program that ends by itself at the refused allocation is reported as ended for the limit (`KAL_TERMINATED_LIMIT`)
also where it is waited for before the job's report was read: the job's peak says it. The record that was read for it
before (`ViolationLimitFlags`) is of notification limits alone.

A console's stream is carried by no connection (`kal_conn_send`, `kal_event_send`: `kal_err_not_supported`, and nothing
is sent; clause 7.22). It arrived as a handle that was the receiver's own console or none, and what was written there was
shown nowhere.

A program without a console opens no window by starting another. The system gives a console program whose starter has no
console one of its own, with a window: each program a service started appeared on the person's desktop. It has a console
without a window now, and so have the programs it starts.

An interrupt typed at a console does not end the input of a program that takes requests over: the read that waited there
goes on, where it reported the end of the input.

An interrupt typed at a console is for the unit that was given its foreground (`KAL_SPAWN_FOREGROUND`,
`kal_process_job_foreground`; clause 7.20) for as long as that has a program, as where a terminal has a foreground. The
system says it to every program at the console, and the one that had given the foreground took it for a request to end
itself: one that runs a command for a person ended a program that would have stopped what it does and gone on. Ctrl+Break,
a console that closes and what another program asks (`kal_process_terminate`) are requests as before.

## What 0.24.6 adds (openkal 0.27.4)

- **A unit that keeps its programs, listed, paused and handed over** (`src/process.cpp`, clause 7.26).
  Every unit here is a job object, which no member leaves, so `KAL_SPAWN_KEEP_UNIT` asks for nothing but the
  right to carry it in a message (`KAL_CONN_PROP_JOBS`). `kal_process_job_members` is the job's list, the units
  its members made among them. `kal_process_job_pause` freezes the job, which is how this system suspends its
  own applications: one act for the whole unit, what is started into it afterwards included.
  `kal_process_job_reference` reads the name every unit's job now has. `kal_process_name` is the program's file.
- **What a flush promises**: `KAL_FS_PROP_DURABLE_FLUSH` on NTFS, ReFS and the FAT family.
- **When a file's entry last changed** (`kal_node_info::changed_ns`), in an enquiry and in a listing.
- **A request to end reaches the program** (`src/process.cpp`, clause 7.31): one that took requests over
  (`kal_process_stop_requested`) is asked by `kal_process_terminate` through a semaphore named by it, and ends as it
  will. It was ended outright; one that took nothing over still is.
- A start may carry 64 grants instead of 16.
- **A message-shaped connection in a queue** (`src/channel.cpp`, `src/event.cpp`, clause 7.24): its receive, its
  send and its listener's accept, completed by the port (`KAL_EVENT_PROP_MESSAGE`, `KAL_EVENT_PROP_SEND`). Its pipes
  are opened overlapped; one a program of an earlier version opened is received from and sent upon as before, and
  refused by a queue.

Views of a started program (clauses 7.27 to 7.29) and a directory whose changes are kept apart (clause 7.30) are
not offered; their properties are not claimed, and what asks for one is refused.

Corrected: a directory with fewer rights keeps them when it is sent in a message; it arrived with all of them.
A rename between two volumes is `kal_err_not_supported`; it was reported as a failure of the device. A rename
replaces a file that is open, where the volume removes one at once (`KAL_FS_PROP_REMOVE_OPEN`); it was refused. A send upon a
message-shaped connection no longer waits for a receive another context waits in upon the same end: the system
performs one transfer at a time upon a pipe opened synchronously. An operation submitted to a queue while the other
direction's is outstanding is accepted: the system replaces no association of a handle with a transfer upon it, and
the refusal was reported as an argument that is not valid. One submitted upon a source whose handle has the value of
one released a moment before is the new source's; it was `kal_err_again` until the old one's completion was handed
back. A reparse point is a link where it holds a name --- a symbolic link, a junction --- and otherwise the file or
directory its attributes say; a local socket's name and the nodes of the Linux subsystem are `kal_node_other`. Every
one was a link, and an enquiry about a socket's name failed with `kal_err_io`. A message-shaped listener that had no
room for its next instance makes one at the next accept; it accepted nothing more. A file recorded as only to be read is
removed, and replaced by a rename, as any other: its name is the directory's. Both were refused, and a program could not
remove a git repository, whose objects are such files. A link whose content is `.' is made: the content was read as the
name of the directory itself and handed on empty, which the system refuses, so a root's `usr' -> `.' was never there.

## What 0.24.5 corrects

A write to a console is taken whatever its length. The text was converted in chunks of 4096 bytes into
2048 characters: a chunk of more was refused, and the write failed with nothing of it shown. A help page
with colours, which is one write, printed nothing (openxlings/xlings#794).

## What 0.24.4 corrects

A symbolic link is made at a name of any length. `CreateSymbolicLinkW` was given the name in the form
the system parses, which it takes to 259 characters unless the program declares `longPathAware`: an
archive holding such a link did not unpack below a long directory, with "No such file or directory",
while its files did. The name is given with the `\\?\` prefix. Measured on Windows Server 2022 and
2025 and on Windows 11 for ARM64.

## What 0.24.3 adds (openkal 0.27.2)

**A unit's processor time and its limit** (`src/process.cpp`, clause 7.25). `kal_job_usage::cpu_ns`
is the job's accounting (`TotalUserTime` and `TotalKernelTime`, which keep the programs that ended),
and `KAL_PROCESS_PROP_JOB_CPU` is claimed where a job keeps its counts (not under wine, as for the
memory). `KAL_JOB_LIMIT_PROCESSOR` is held by the job: its own time limit (`JOB_OBJECT_LIMIT_JOB_TIME`,
user time counted from when it is set) is set to the time left, and told to post its end to the
port rather than end the job; the context that waits on the port ends the whole job with the limit's
status, so `kal_process_wait` reports `KAL_TERMINATED_LIMIT`. The job counts user time alone, so the
same context reads the job's whole time again after the time left over twice the processors (10 to
500 ms). Setting the memory ceiling again keeps a time limit (`PRESERVE_JOB_TIME`) rather than start
it over. `KAL_SPAWN_NO_NETWORK` is not claimed: an AppContainer holds a program off the network but
also off the user's files.

## What 0.24.2 changes (openkal 0.27.1)

- **The import libraries are the target's machine's.** A clang build from another system generates
  them from `port/*.def` with the target's machine (`-m arm64` for aarch64, `-m i386:x86-64` for
  x86_64), as `MCPP_TARGET_ARCH` states it; an aarch64 link was refused with `machine type x64
  conflicts with arm64`. An architecture with no machine here is refused by name.
- **None is generated over a C library whose sysroot carries them.** The MinGW-w64 base lists every
  name of these libraries for each architecture it serves; this package's lists name the forty-five it
  calls and were searched first, so a program over that base (libc++'s critical sections and
  directory iteration, libunwind) found 37 names missing. The build program reads the sysroot mcpp
  gives its compiler (`MCPP_TOOLCHAIN_SYSROOT`, the paired base from mcpp 2026.12.20.1).
- **Windows on ARM64 is a row of the continuous integration**: the conformance suite and this
  package's tests cross-built for `aarch64-windows-gnu` and run on Windows 11 Arm.

## What 0.24.1 adds (openkal 0.27.1)

- **`openkal.event`** (`src/event.cpp`): a queue is an I/O completion port, and the system completes
  each operation itself. A read, a write and a stream-shaped receive are overlapped transfers into the
  caller's buffer, an accept is `AcceptEx`, and a program's end is a wait associated with the port
  (`NtAssociateWaitCompletionPacket`, Windows 8; where it is absent the end is not stated). A handle
  is associated with the queue's port at each submission (`FileReplaceCompletionInformation`, Windows
  8.1; once and for good where it cannot be replaced). A file's transfer is performed at submission.
  A console, a pipe another program opened synchronously and a message-shaped connection (a
  synchronous message pipe) are refused with `kal_err_not_supported`, so `KAL_EVENT_PROP_TERMINAL` and
  `KAL_EVENT_PROP_MESSAGE` are not stated. A cancelled transfer is still waited for, since the system
  writes into its buffer until its packet arrives, and completes with `kal_err_closed`.
- **The pipe is overlapped** (`kal_process_pipe`): a named pipe of one instance, its reading end the
  server's and its writing end the client's, so a queue can complete either end's transfers. This
  program's own transfers upon a pipe carry an `OVERLAPPED` of their own, as a socket's did; a started
  program given an end transfers upon it as upon any handle.

## What 0.24.0 changes (openkal 0.27)

openkal 0.27 converges the surface (its `docs/model.md` is the model, `docs/migration/0.27.md` the
names), and this implementation follows it: what it provided behaves as before under the new names, and what is
new is stated here.

- **One release and one stream view** (`src/handle.cpp`): `kal_close` and `kal_stream_of` dispatch on
  the handle's kind, and a connection or listener on its shape. An owned stream (`KAL_KIND_STREAM_OWNED`) is a
  pipe's end or a stream received.
- **One enquiry of properties** (`src/version.cpp`): `kal_props(KAL_IFACE_*)`.
- **`openkal.conn`** (`src/conn.cpp`). A stream is a Winsock socket --- TCP, or a local stream socket at
  a name --- and a pair of streams two sockets over the loopback; a message shape is 0.23.5's
  message-mode pipe pair. A message-shaped connection's word carries the top position, which neither a packed
  handle nor a pointer uses (`src/internal.h`); nothing is kept in a table. No program of this system
  carries handles beside a stream's bytes, so `KAL_CONN_PROP_STREAM_HANDLES` is withheld and that shape
  refused; a pipe ends whole, so a message connection is not half-closed.
- **A file with no name** (`KAL_OPEN_ANONYMOUS`): a temporary file this system removes with its last
  handle, opened sharing nothing, so no other program opens it by its name. A section the paging file
  backs would need its length before `kal_fs_truncate` gives one.
- **The pipe** is `kal_process_pipe`, and `KAL_PROCESS_PROP_PIPE`.

The sections below use the names of the openkal each version was written against.

## What 0.23.6 adds (openkal 0.26.4)

`KAL_TERM_PASS_OUTPUT`, on a console's output handle: a line feed written moves down and does
not return to the line's start (`DISABLE_NEWLINE_AUTO_RETURN`), which this console does only
while it interprets sequences, so the position is reported only together with
`KAL_TERM_SEQUENCES`; a console that refuses the bit reads back as clear. A session that relays
the terminal its command runs on needs it.

## What 0.23.5 adds (openkal 0.26.3)

**A unit in the terminal's foreground.** A console has no foreground group: every
program attached to it reads and writes it. `KAL_SPAWN_FOREGROUND` therefore asks for
nothing here but the unit it needs, and `kal_process_job_foreground` answers only
whether it was given a console (clause 7.20). **A program without a controlling
terminal.** `KAL_SPAWN_NO_TERMINAL` starts the program detached from the console
(`DETACHED_PROCESS`); a console handle among its streams, a foreground beside it and a
unit that exists are refused, as on every system (clause 7.21).

**A channel that carries handles** (`openkal.channel`, clause 7.22). A pair of
message-mode pipes: a message is one write, read as one message, the header first
and the caller's bytes straight after it. A handle is taken out of the sender rather
than put into the receiver, because a pipe names the process that opened its far end
and that is the opener still after the end was handed to a started program: the
sender keeps a copy of each handle and names itself in the message, and the receiver
duplicates each copy out of it with `DUPLICATE_CLOSE_SOURCE`. A read of no bytes
waits for the next message without taking it, and `PeekNamedPipe` measures it, so a
message that does not fit stays. **`KAL_PROCESS_PROP_UNIT_HELD` is claimed**: a unit
is a job, and no breakaway is ever allowed from one. Observed across a start in
`tests/openkal_0_27.cpp`. **Reached by a name** (`kal_channel_listen_at`,
`kal_channel_accept`, `kal_channel_connect_at`): a message-mode pipe of the
listener's own with a random name, written into the file at the name, so reaching
the directory is what lets a program open it; a connector has its end at once, and
one never accepted reports the close when the listener closes or its program ends.

## What 0.23.4 adds

**`/etc`, a directory this environment supplies among the preopens**
(mcpplibs/openkal#73). A C library above openkal reads what it knows of the network
from files under that name --- musl's resolver `/etc/resolv.conf` and `/etc/hosts`,
a TLS library its roots from `/etc/ssl/cert.pem` --- and this system keeps none of
them there. A program in an ok image therefore asked 127.0.0.1 for every name and
trusted no root: measured on a Windows runner, each request ended after thirty
seconds with no answer, and the same image reached every host within a second once
the files were where it looks.

The directory is `%LOCALAPPDATA%\openkal\etc`, the user's, supplied as `/etc` after
the volumes and `//`, so that no position given before moves. It holds:

| File | Written from |
|---|---|
| `resolv.conf` | the name servers of the interfaces that are up (`GetAdaptersAddresses`), by interface metric, at most three, the IPv4 ones alone where there is one; the machine's DNS suffix and the interfaces' as `search` |
| `hosts` | `drivers\etc\hosts` in the system directory, and `localhost` (`127.0.0.1`, `::1`) where that table does not map it, since this system resolves the name itself |
| `services` | `drivers\etc\services` in the system directory |
| `ssl/cert.pem` | the roots this system trusts for a server's authentication --- the user's trusted roots and the machine's third-party roots, less the disallowed --- in PEM |

The first operation that names something beneath `/etc` brings it up to date, and
so does one five seconds after the last; the roots are exported again when the copy
is a day old, or at once when `ssl/cert.pem` is deleted. A root this system fetches
only when a chain needs it is in the bundle once it has been fetched. A file is
replaced whole, and only when what it would hold differs; a table this system could
not read leaves its copy as it was. A program that never reads `/etc` pays one
opening at inception: iphlpapi and crypt32 are loaded, from the system directory
alone, only when it does. A logon without `LOCALAPPDATA`, or where the directory
cannot be made, has the table of 0.23.3, and a program started with grants has its
grants alone, as before.

The specification is unchanged: it leaves the set of preopens and their names to
the environment (`kal_fs_preopen`). `tests/etc_is_written_from_the_system.cpp`
starts copies of itself with `LOCALAPPDATA` naming a directory of the test's, and
observes the four files, that a second copy rewrites none of them, and that a copy
without the variable has no `/etc`.

## What 0.23.3 adds (openkal 0.26.2)

**`openkal.secret`, through Credential Manager.** A secret is a generic credential
of the user's logon (`CredWriteW`, `CredReadW`, `CredDeleteW`, from advapi32, named
in `port/advapi32.def` for a link without the vendor's libraries), kept on this
machine (`CRED_PERSIST_LOCAL_MACHINE`) and readable by the user's programs, which
is the line openkal draws: the secret is the user's, not the program's. Nothing
shows a dialog.

A credential is identified by its target name alone --- measured on Windows
Server 2022 and 2025: one target written with another user name replaces the
first --- so the target is `<service>:<account>`, the spelling gh's keyring
library writes for the same pair, and the user name is the account. Two pairs
that join to one target are told apart by the user name: the second is
`kal_err_exists` to put and has no secret to get or remove. A blob is at most 2560
bytes (2561 is refused by the system), so a longer secret is `kal_err_no_space`. A
logon that keeps generic credentials only for itself, or not at all
(`CredGetSessionTypes`), has no store this interface opens: `kal_err_not_found`.
`tests/secret_store.cpp` observes the bound, the target, the persistence and the
two pairs; the conformance suite's `secret` section runs against the runner's own
store.

## What 0.23.2 changes

**A started program is named as its starter spelled its directories** (mcpp#1032).
A start named the image's directory and the working directory by the final paths
the system reports for their handles, which are physical: under a substituted
drive a program started through `kal_process_spawn` read its module's name and its
working directory physically, while the same program started directly read them
under the drive its starter used, and an environment that authorises by spelling
refused it. A directory is now named, in order, by the name it was preopened under;
within the working directory, by the working directory's name and the rest of the
path; and otherwise by the final path, as before. A name from the first two is used
only when it opens the same object (volume serial number and file index), so a
directory renamed since it was preopened is named by its final path. No name is
kept for a handle (clause 7.1). `tests/a_started_program_is_named_as_its_starter_spelled_it.cpp`
substitutes a drive and observes both directories.

**A start that states no preference leaves the environment as it was given**
(openkal 0.26.1, clause 7.17). A start removed every `KAL_RESOURCES` variable the
caller gave and wrote this process's own preference where it was not balanced; the
variable is now written only for a start that states a preference. The low memory
priority a starter sets for economy follows the same preference: the one the given
environment carries, so a caller that composes an environment naming economy holds
a program that does not read the preference to it.

## What 0.23.1 corrects

A program for whose arguments and variables there is no memory, or whose command
line the environment cannot divide, ends with that reason on standard error.
Until 0.23.0 it ran with the empty first argument alone and no variable, and was
not told: a program then acted on a vector and an environment it was never given.

## What 0.23 changes (openkal 0.26)

**A unit's reference names its boot and its session** (clause 7.18). A unit is a
named job in the session's namespace, and its reference (`W2`) adds the count of
boots the system's loader keeps and the session. A reference of another boot is
`empty`. A reference of another session, and one whose name the system no longer
keeps --- it drops a job's name with its last handle, whether or not a member
remains --- are refused by `kal_process_job_open` with `kal_err_not_supported`:
neither can be opened however long the caller waits, where both were a name that
is not there. A reference in the earlier form (`W1`) is answered by its name as
before. `KAL_PROCESS_PROP_JOB_OBSERVE` is claimed where the session can be read
and two handles compared. `tests/a_unit_reference_names_its_boot_and_session.cpp`.

**A start is bounded by the system alone** (clause 7.6). A started program read
its arguments and variables into fixed tables --- 256 arguments, 512 variables,
64 KiB of text --- and what did not fit was left out without a report: a program
given two thousand arguments counted 255. Both vectors are measured and held in
allocations of their size. A command line beyond the 32,767 units the system
takes is `kal_err_no_space`, as before.

## What 0.22.2 corrects

The manifest declares `openkal = "^0.25.0"`. An implementation written against a
patch release of the specification conforms to every later patch of that minor
version (openkal clause 8); with an exact version, a consumer that names openkal
0.25.1 could not resolve with this implementation.

## What 0.22.1 corrects

**A handle is retired before its value is closed.** A connection, a listener and a
datagram socket were closed first and retired second. The system gives a closed
value to the next handle made in any context, so a file opened by another context
between the two took the value with the generation the socket's handle still had,
and the retire then made the file's handle stale: its stream was no stream and its
reads returned nothing of the file (openkal-linux#53; this implementation has the
same construction). The three releases retire and then close, as a file's and a
directory's do. A generation is read and advanced through the atomic operations.

## What 0.22 corrects

**A node has one identity, however it was reached.** The identity `kal_fs_info`
and `kal_fs_file_info` report is the volume's serial number and the file's index.
A handle's volume is asked `FileFsVolumeInformation`, whose serial number is 32
bits; a name, where the system has Windows 11 24H2's `FileStatBasicInformation`,
was answered with that record's serial number, the 64 bits the file system keeps.
On builds 26100 and later a file that was open and the same file asked about by
name were therefore two nodes, and a program that keys a table of files by
identity held one file twice. The handle's word is the identity's, as it is on
every earlier system and in a listing; the record's word is translated to it
through what is learned by opening one node of each volume, so an enquiry by
name stays one request after the first of a volume. Nothing is assumed about how
the two numbers relate. (Found as mcpp-language-server issue 86: clangd as an ok
image ended in its include analysis on Windows 11 24H2 alone.)

**A closed attenuation gives its place back.** `kal_fs_dir_attenuate` keeps 64
trees for the life of the program. A tree's place was taken by every attenuation
and returned by none, so the 65th was refused with `kal_err_no_memory` however
many had been closed --- a program granting three read-only directories to each
program it starts was refused its 22nd start. A tree that keeps no record gives
its place back when its last handle closes; one that keeps a record holds it
until the program ends, which is when its record is ended. The 64 now bound the
trees held at once.

CI gains a row on `windows-2025` (build 26100), the system the first of these
could be seen on.

## What 0.21 adds (openkal 0.25)

**A second name for a file** (`kal_fs_hard_link`) is the link record of
`NtSetInformationFile`, which has the rename record's layout; the file is opened by
its name without following a final link, as `CreateHardLinkW` opens it.
`KAL_FS_PROP_HARD_LINKS` is claimed where the volume reports
`FILE_SUPPORTS_HARD_LINKS`. A directory is refused with `kal_err_is_directory`
before the call, and a name on another volume (`STATUS_NOT_SAME_DEVICE`) with
`kal_err_not_supported`.

**The requests to end are counted.** The console control routine adds one to the
stop word for each event, atomically because events may overlap, and skips zero
when the count wraps.

## Version 0.19 (openkal 0.23)

**A region at an address.** `kal_exec_alloc_at` reserves at the address, and
nothing where anything is there or the address is not a multiple of the
sixty-four kibibytes of reservation. `KAL_EXEC_PROP_PLACE` is claimed.

**A part of a region is a file's** (`KAL_EXEC_PROP_FILE`, where the system has
placeholders: Windows 10 1803). A region is a placeholder replaced by a view of a
section of the paging file of the region's size. A part made a file's is the
view unmapped back to a placeholder, split, the part replaced by a view of the
file and the rest by views of the same section at the same offsets, which hold
what they held; the region is a short table of those views. Views are placed in
sixty-four kibibytes, so a part not at that granularity is `kal_err_not_supported`
and the region is unchanged. `KAL_EXEC_MAP_PREFETCH` is `PrefetchVirtualMemory`.
`kal_exec_seal_part` makes a part read-only; `KAL_EXEC_PROP_SEAL_FOREVER` is not
claimed, because the holder of a view can always change its protection.

**Grants.** `KAL_PROCESS_PROP_GRANT_DIR` is claimed. A grant is a duplicate of the
caller's handle, inheritable for the one start and named in its explicit list;
an inherited handle keeps its value, and the started program learns the values,
the names and what each carries from `KAL_PREOPENS` and `KAL_GRANT_RIGHTS`, read
only where the number in them is the program that started it. A grant is made
uninheritable as it is taken over. `KAL_SPAWN_CONFINE` is refused: this system
holds a program to directories only through the files' security descriptors,
which a start does not change.

**Attenuation and records** (`kal_fs_dir_attenuate`): the table of the other two
implementations, indexed by a handle's slot. A listing answers that a name is
absent only where no other spelling could reach an entry: a name of ASCII with
no `~` (a short name the listing does not report), in a directory whose entries
are ASCII. A record is appended through a handle of its own opened with
`FILE_APPEND_DATA`, and ended by `kal_exit` or the runtime's terminators.

**One request where the system has one.** A listing reads
`FileIdFullDirectoryInformation`, whose records carry each entry's size, times,
attributes and identity (`kal_fs_list_next_info`; `KAL_FS_PROP_LIST_INFO` where
the volume states `FILE_SUPPORTS_OPEN_BY_FILE_ID`). `kal_fs_info` asks
`NtQueryInformationByName` for the node's record --- with the volume's serial
number from 24H2 (`FileStatBasicInformation`), and otherwise
(`FileStatInformation`, 1709) with the base directory's for a name of one
component --- and opens the node where the record cannot answer: a link to be
resolved, an identity across components, a volume that refuses the record.

**Observation.** A fault no handler takes is reported, by the filter this system
calls before it ends the program, with each frame's file, offset and symbol: the
file a part of a region maps (an ELF image) or the module (a PE image, from its
COFF symbol table). Samples are taken by a context of the program's own that
suspends each other context that used the processor since the last tick.
Touches are a part's execution taken away and given back, page by page, by a
first look at the access violations of the kind that executes.
`kal_process_info` reports page faults as one count, `faults_minor`.
`kal_process_wait` reports a program this system ended for a fault as
terminated. A preference for economy lowers the started program's memory
priority; `kal_memory_info` is `GlobalMemoryStatusEx` within the job's limits.

## Version 0.18 (openkal 0.22)

**The null device at a position.** `KAL_SPAWN_NULL_IN`, `KAL_SPAWN_NULL_OUT` and
`KAL_SPAWN_NULL_ERR` place `NUL` at the started program's standard input, output
or error; `KAL_PROCESS_PROP_NULL_STREAMS` is claimed. The device is opened for the
start, placed and made inheritable as a caller's stream is, and released after
it, so the caller holds no handle for it. A flag beside a stream at the same
position is `kal_err_invalid`. Measured on this system's runner and under Wine.

## Version 0.17 (openkal 0.21)

**Instructions from a file are not provided.** `kal_exec_map_part` reports
`kal_err_not_supported` and `KAL_EXEC_PROP_FILE` is not claimed: this system maps
a view of a file only where nothing is mapped, and a part of a reservation
becomes a view (`MapViewOfFile3` with `MEM_REPLACE_PLACEHOLDER`) only where the
reservation was made of placeholders and the part split from it before anything
was committed there. A region would then be a set of pieces released one by
one, and this implementation would keep the table of them (clause 7.1). A
loader copies the file's bytes. An ended program's processor time was already
reported: the process object keeps it while the handle is held.

## Version 0.16 (openkal 0.20)

**Transfers at an offset go through a second handle.** A transfer given an offset
on a handle opened for sequential transfer moves that handle's position here, and
the specification says the position is neither used nor moved. Keeping a position
of this implementation's own would part it from the system's, which the programs
the file is given to share. So the file is opened a second time, relative to the
first handle and with exactly its access, when the first transfer at an offset
needs it; every transfer at an offset goes through that handle, whose position
nothing observes, and it is closed with the file.

**Regions** are this system's reservation calls, from which the interface's shape
comes: `VirtualAlloc` reserves and commits, `VirtualFree` decommits and releases
whole, `MEM_RESET` discards. Backing is charged apart from reservation, so
`KAL_REGION_PROP_OVERCOMMIT` is not claimed. An alignment coarser than 64 KiB is
reserved wide, released, and reserved again at the aligned address, repeated if
another context took it meanwhile.

**What a program and a unit use** is the commit charge, which is what a job
counts and limits: `K32GetProcessMemoryInfo` for a program (kept by the process
object after the program ends, while the handle is held) and the job's own
`ActiveProcesses` and `JobMemory` for a unit.

**A limit on a unit is the job's** (`KAL_PROCESS_PROP_JOB_LIMIT_HARD`):
`JOB_OBJECT_LIMIT_JOB_MEMORY` refuses an allocation that would take the job over
its limit. The specification states that the whole unit ends, and the job alone
only refuses, so each limited job reports to one completion port and a context
started with the first limit ends a job when it reports reaching its limit. A
program that ended because an allocation was refused, before the rest of its job
was ended, is told apart by the job's record of the violation; `kal_process_wait`
reports both with `KAL_TERMINATED_LIMIT`.

**A unit's termination is reported as one.** `kal_process_job_terminate` ends the
job with the number `kal_process_terminate` uses, so its programs are reported as
ended rather than as having returned 15, which they were until 0.16.

## Version 0.13

**A name that exists and is not a form this environment can start.**
`CreateProcessW` reports `ERROR_BAD_EXE_FORMAT` for an image whose header this
loader does not recognise and `ERROR_EXE_MACHINE_TYPE_MISMATCH` for one built for
a different processor; both arrive here as `kal_err_not_program` rather than
`kal_err_io`, which is what let a caller distinguish a name that is not there
from one that is and cannot be started.

**Whether a node may be started is not recorded on this system's ordinary
volumes.** `kal_fs_set_executable_at` validates its arguments as its siblings do
and reports `kal_err_not_supported`; `KAL_FS_PROP_EXECUTABLE` is not claimed, and
`kal_fs_info`/`kal_fs_file_info` never set `KAL_INFO_EXECUTABLE`. Whether a
name may be started here is decided by its form when it is started, not read
from a property a volume stores.

**A spawn inherits only the handles it placed.** `CreateProcessW` with
inheritance enabled hands the started program every inheritable handle of this
process, not only the ones a caller named — a defect distinct from the
specification, found by a detached child that kept a starter's standard output
open long after the starter had gone. The fix is `STARTUPINFOEXW` with a
`PROC_THREAD_ATTRIBUTE_HANDLE_LIST` naming exactly the deduplicated, non-null
standard handles this operation placed; a handle the caller made inheritable for
some other reason and did not place is no longer inherited.
