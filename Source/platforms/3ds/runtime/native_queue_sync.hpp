#pragma once
// The native draw queue's sync point (native_queue.hpp) for code that changes
// something a queued record reads, or that uses the GPU itself: the records
// queued before it are drawn first and the GPU is the caller's.
//
// Hooks and not the queue itself: these headers are also built into host
// tests and tools without a queue. native_queue_ctru.cpp installs them when
// the queue starts; without one a call does nothing (sync) or refuses (job).
#include <cstddef>
namespace dusk::native {
inline void (*drawQueueSyncHook)()=nullptr;
inline void syncDrawQueue(){if(const auto hook=drawQueueSyncHook)hook();}
// A job between two records: GPU work of the game thread whose result it
// does not wait for, run in its place by the drawing thread. `kind` is a
// drawqueue::Kind (passEnd, bloom). False: not queued (no queue, or it does
// not accept now): the caller syncs and does the work itself.
inline bool (*drawQueueJobHook)(unsigned kind,const void* arguments,std::size_t bytes)=nullptr;
inline bool queueDrawJob(unsigned kind,const void* arguments,std::size_t bytes){const auto hook=drawQueueJobHook;return hook&&hook(kind,arguments,bytes);}
// True while the calling thread draws a queued record (the worker, or the
// game thread at a sync): state of the game thread is not the state the
// record was issued under and must not be read.
inline bool (*drawQueueConsumingHook)()=nullptr;
inline bool drawingQueuedRecord(){const auto hook=drawQueueConsumingHook;return hook&&hook();}
// Before game code ends or rewrites its memory [from,to), which it may do
// while the worker still draws the last picture (Queue::beginOverlap). The
// queue stops only while a record that reads some of it is still to be drawn
// (Queue::borrowing: the arrays of a model the game deforms, the images of a
// refraction). Reasons as the old overlap hook: 1 heap, 4 vertex.
inline void (*drawQueueOverlapHook)(int reason,const void* from,const void* to)=nullptr;
inline void syncDrawQueueOverlap(int reason,const void* from,const void* to){if(const auto hook=drawQueueOverlapHook)hook(reason,from,to);}
}
