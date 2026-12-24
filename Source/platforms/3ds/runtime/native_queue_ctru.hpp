#pragma once
// The native draw queue in the running game (native_queue.hpp has the ring;
// native_queue_ctru.cpp its thread on core 2). Game thread only.
#include <cstddef>
#include <cstdint>
namespace dusk::native {
struct DrawQueueChoice {bool on{},threaded{};};
// SD switches and what this build learned (two failed starts with the worker
// drawing leave it off): see native_queue_ctru.cpp. `forgeRun`: a forge.test
// run ignores what was learned.
DrawQueueChoice chooseDrawQueue(bool forgeRun);
// Starts the queue: threaded = a worker thread on core 2 (the game thread
// draws the records itself when the thread cannot be made); otherwise the
// game thread draws them at its syncs. `storage`: linear memory, 8-byte
// aligned, drawqueue::Queue::minimumStorage bytes or more. Installs the sync,
// job, consuming and overlap hooks (native_queue_sync.hpp) and the fatal and
// GPU-hang relays. False: nothing started.
bool startDrawQueue(bool threaded,void* storage,std::size_t bytes);
// Draws what is queued, stops the thread and joins it (2 s at most), before
// Citro3D is torn down.
void stopDrawQueue();
// The drawing thread's bloom pass for a queued bloom record (the bloom
// module's runner: false when not drawn).
void setDrawQueueBloomRunner(bool (*run)(const void* settings,std::size_t bytes));
// The automatic test's one-core phase: no record is queued while false.
void wantDrawQueue(bool on);
// The worker thread is the caller / exists in this start.
bool drawQueueThread();
bool drawQueueDrawing();
// The painter issued the picture's draws: records still queued are drawn by
// the worker during the next logic tick (overlap); none left: the PICA starts.
void drawQueuePainterEnd();
void finishDrawQueuePicture();
// One log line every 300 pictures (call once a picture), and at `always`.
void reportDrawQueue(bool always);
// The automatic test's zone report.
void describeDrawQueue(char* text,std::size_t size);
// native_pass_ctru.cpp: native model shapes go to the queue (game::setDrawQueue)
// and the flat hooks are set. Call after startDrawQueue (or without a queue:
// only the flat hooks).
void installNativeDrawQueue();
// Shapes are queued only while the painter paints (game_startup.cpp).
void setDrawQueuePainterOpen(bool open);
// Diagnostic A/B "overlapsync": B stops the worker at every change of the
// heaps during an overlap; the counts are of the changes that found it
// drawing: gone on with (`passed`) and stopped for (`stopped`).
#if defined(DUSK_GAME_DIAGNOSTICS)
void setOverlapSyncAlways(bool on);
void takeOverlapCounts(unsigned& passed,unsigned& stopped);
#endif
// game::setDrawQueue's push, and the end of a run drawn on the game thread.
bool queueNativeDrawRecord(const void* record,std::size_t bytes);
// What queueNativeDrawRecord does before it copies a record: the producer
// calls it before it writes a record in place in the queue (Queue::Draft).
void claimNativeDrawFront();
void endNativeRunSynced();
#if defined(DUSK_GAME_DIAGNOSTICS)
// A/B "parts" (dev_console.cpp): the GX worker's own time
// per queued record kind (game_draw_api.hpp QueuedKind's numbers; 8 is the
// bloom job) and how long it slept, between two takes. Only records the
// worker draws count (not the game thread's takeovers).
struct DrawWorkerTimes {
    static constexpr unsigned kinds=10;
    std::uint64_t ticks[kinds]{};
    std::uint32_t count[kinds]{};
    std::uint64_t idle{};
};
void setDrawWorkerTimers(bool on);
DrawWorkerTimes takeDrawWorkerTimes();
#endif
}
