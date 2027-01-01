// What one unit of this implementation defines for another: the operations each interface's unit
// implements for one kind of resource, which the general operations of openkal 0.27 --- kal_close,
// kal_stream_of, kal_props, and openkal.conn --- dispatch to. None begins with `kal_', so none is part
// of the surface (clause 9).
#pragma once
#include "win.h"
#include <openkal.h>

namespace okw {

// A KEPT UNIT IS MARKED IN ITS WORD (openkal 0.27.4, clause 7.26). Every unit here is a job
// object, which no member leaves; only one formed with KAL_SPAWN_KEEP_UNIT may be carried in
// a message, and the object does not say how it was formed. handle.h leaves the word's top
// byte to the interface.
inline constexpr okw_uptr kKeptUnit = okw_uptr{1} << 56;
inline bool kept_unit(okw_uptr w) { return (w & kKeptUnit) != 0; }
inline okw_uptr unit_word(okw_uptr w) { return w & ~kKeptUnit; }

// THE SHAPE OF A CONNECTION IS IN ITS WORD. A message shape here is a message-mode pipe (channel.cpp) and a
// stream a socket; their releases and their listeners differ (a socket's listener is a socket, a
// message listener the rendezvous's structure), and asking the system which one a handle is would cost
// a call on every operation. The word says it: a packed handle's generation is 24 bits above its low
// half (handle.h) and a pointer is below 2^47, so the top position is never part of either. Every
// operation on a connection takes the position off before it unpacks the word, and nothing is kept in a
// table (clause 7.1).
inline constexpr okw_uptr kMessageConn = okw_uptr{1} << 63;
inline bool message_conn(okw_uptr h) { return (h & kMessageConn) != 0; }
inline okw_uptr conn_word(okw_uptr h) { return h & ~kMessageConn; }

// The directories this program was granted, as a start would give them again; false where it was granted none
// (fs.cpp).
bool granted_to_this(kal_preopen* out, kal_uintptr cap, kal_uintptr* n);

// The most directories one start gives, and the most a program takes over (process.cpp, fs.cpp).
inline constexpr kal_uintptr kMaxGrants = 128;

// event.cpp: a source released cancels what is submitted upon it, in every queue. `h' is the system's handle of a
// stream, a file, a connection or a listener; for a program and a directory `word' is the caller's.
void event_forget(kal_uintptr kind, kal_uintptr word, void* h);
// A handle that a queue may have listened upon and that is now a connection of the caller's: with no queue.
void event_unjoin(void* h);

// observe.cpp: the calling context keeps enough of its stack for an exhausted one to be reported.
void keep_stack_for_a_report();

}  // namespace okw

extern "C" {

// fs.cpp
void okw_fs_close_dir(kal_dir d);
void okw_fs_close_file(kal_file f);
kal_stream okw_fs_stream(kal_file f);
// process.cpp
void okw_process_close(kal_process p);
void okw_job_close(kal_job j);
void okw_pipe_close(kal_stream s);
// secret.cpp, datagram.cpp
void okw_secret_close(kal_secret_store s);
void okw_datagram_close(kal_datagram d);
// kal_datagram_recv_from, given up at `until' (0: never), which answers -kal_err_again
kal_intptr okw_datagram_recv(kal_datagram d, void* buf, kal_uintptr len, kal_endpoint* from, kal_u64 until);

// net.cpp: the stream shape
// The three that connect wait at most `ns' (0: as long as the system does), and answer kal_err_again after it.
int okw_net_connect(const kal_endpoint* to, kal_u64 ns, kal_conn* out);
int okw_net_listen(const kal_endpoint* local, kal_listener* out);
// A listener does not wait; `_now' answers kal_err_again where no connector is there, the other waits for one.
int okw_net_accept(kal_listener l, kal_conn* out);
int okw_net_accept_now(kal_listener l, kal_conn* out);
int okw_net_listen_at(kal_dir base, const char* name, kal_uintptr len, kal_listener* out);
int okw_net_connect_at(kal_dir base, const char* name, kal_uintptr len, kal_u64 ns, kal_conn* out);
kal_stream okw_net_stream(kal_conn c);
int okw_net_peer(kal_conn c, kal_endpoint* out);
int okw_net_local(kal_conn c, kal_endpoint* out);
int okw_net_listener_local(kal_listener l, kal_endpoint* out);
int okw_net_shutdown(kal_conn c, int direction);
void okw_net_close(kal_conn c);
void okw_net_close_listener(kal_listener l);

// channel.cpp: the message shapes (this system has no convention for handles beside a stream's bytes). Each takes a word without
// kMessageConn and gives one without it.
int okw_channel_pair(kal_conn* a, kal_conn* b);
// `end' is now held by the program `process': a program in a container that was given one end of a pair.
void okw_channel_held_by(void* end, okw_u32 process);
bool okw_channel_goes_with(void* end, bool confined);
int okw_channel_send(kal_conn c, const void* bytes, kal_uintptr len, const kal_handle* handles, kal_uintptr count);
int okw_channel_receive(kal_conn c, void* bytes, kal_uintptr room, kal_uintptr* len,
                        kal_handle* handles, kal_uintptr slots, kal_uintptr* count, bool wait);
void okw_channel_close(kal_conn c);
void okw_channel_listener_close(kal_listener l);
// For the queue (event.cpp), whose transfers the system completes: a message as its pipe takes it; the instance
// a listener waits on, and the same made where there is none; what an accept upon it answers where a connector
// was there before, and the connection that instance has become.
// `into' is the program the copies of its handles were put into, or null where they are this one's.
struct okw_outgoing { unsigned char* bytes; kal_u32 len; void* into; };
int okw_channel_compose(kal_conn c, const void* bytes, kal_uintptr len, const kal_handle* handles, kal_uintptr count, okw_outgoing* out);
void okw_channel_discard(okw_outgoing* out, bool sent);
void* okw_channel_waiting(kal_listener l);
void* okw_channel_ready(kal_listener l);
bool okw_channel_connected(okw_u32 error);
// A listen upon `instance' with `overlapped', issued while it is still the one that waits: false where another context
// had it. `turn' names the instance for the take; `error' is the system's word, 0 where it was done at once.
bool okw_channel_listen(kal_listener l, void* instance, void* overlapped, kal_u64* turn, okw_u32* error);
// The instance `turn' names, taken as a connection; kal_err_again where another context took it.
int okw_channel_accepted(kal_listener l, kal_u64 turn, kal_conn* out);
kal_stream okw_channel_stream(kal_conn c);
int okw_channel_limits(kal_uintptr* bytes, kal_uintptr* handles);
int okw_channel_adopt(kal_stream s, kal_conn* out);
int okw_channel_listen_at(kal_dir base, const char* name, kal_uintptr len, kal_listener* out);
int okw_channel_accept(kal_listener l, kal_conn* out);
int okw_channel_connect_at(kal_dir base, const char* name, kal_uintptr len, kal_u64 ns, kal_conn* out);

// conn.cpp: kal_conn_open within a bound
// kal_conn_recv; where `wait' is false, kal_err_again for a message that is not there (a message shape's).
int okw_conn_recv(kal_conn l, kal_message* m, bool wait);
int okw_conn_open(kal_uintptr shape, const kal_place* at, kal_u64 ns, kal_conn* out);

// handle.cpp: kal_close of a handle no queue can hold an operation upon, as one just received is; a queue
// performs a receive with its lock held (event.cpp)
void okw_release(kal_handle h);

// Each interface's properties (kal_props).
kal_uintptr okw_random_props(void);
kal_uintptr okw_time_props(void);
kal_uintptr okw_process_props(void);
kal_uintptr okw_task_props(void);
kal_uintptr okw_exec_props(void);
kal_uintptr okw_region_props(void);
kal_uintptr okw_prof_props(void);
kal_uintptr okw_debug_props(void);
kal_uintptr okw_datagram_props(void);
kal_uintptr okw_net_props(void);

}
