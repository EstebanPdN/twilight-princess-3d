#pragma once
// The native draw queue: the game thread (core 0) issues native PICA draw
// records (native/game_draw_api.hpp queueSourceShape, queueRecord) and the
// thread that holds the GPU draws them in issue order. With a worker the
// records are drawn on core 2 while the game thread goes on; the game thread
// takes the GPU back with sync() wherever it needs it.
//
// A single-producer / single-consumer ring of word records in storage the
// caller gives. No register bank, no translated state: a record is a native
// draw record, a pass end, a bloom pass or a small function job. The
// handshake is the one of the old shape queue (park, takeover, wrap, a
// ring-full drain, overlap into the next logic tick): the producer publishes
// `head` with release after writing a record, the consumer acquires it,
// draws, and publishes `tail` with release; the game thread parks the
// worker between two records before it draws what is left itself.
//
// Portable (host tests build it with threads standing in for core 2).
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace dusk::native::drawqueue {
enum class Mode:std::uint8_t {off,deferred,threaded};
// Record kinds. passEnd: a run of queued native shapes ended (the drawing
// side's renderer state is still valid; the runner's hook says what to do).
// bloom: a bloom pass (its settings are the payload). call: a function and
// up to maxCallBytes of arguments, run in its place by the drawing thread.
enum class Kind:std::uint8_t {wrap=1,draw,passEnd,bloom,call};
// Why the game thread took the GPU back (counted per cause).
enum class SyncCause:std::uint8_t {draw,gpu,ringFull,frameEnd,heap,other,count};
inline constexpr std::size_t maxCallBytes=64;
using CallFunction=void (*)(const void* arguments,std::size_t bytes);
// What the records mean (installed before start; the consumer calls them).
struct Runner {
    // A native draw record on the drawing thread's current target: nullptr
    // on success, else the reason (fatal, reported through `fail`).
    const char* (*draw)(const void* record,std::size_t bytes,void* target){};
    // The drawing thread's current render target (the framebuffer module).
    void* (*target)(){};
    // A run of queued native shapes ended.
    void (*passEnd)(){};
    // A bloom pass. False: not drawn (counted).
    bool (*bloom)(const void* settings,std::size_t bytes){};
    // A record could not be drawn (does not return).
    void (*fail)(const char* why){};
    // Optional: after a bloom or call record (they set GPU state the draw
    // records' renderer did not apply itself, so it forgets what it applied).
    void (*afterJob)(){};
};
// What the queue needs from the system (native_queue_ctru.cpp; host tests
// supply their own). The same contract as the old shape queue.
struct Platform {
    void (*wakeWorker)(){};                      // there are records, or a park request
    void (*waitForWorker)(unsigned microseconds){}; // game thread: until the worker reports progress, at most this long
    void (*workerProgress)(){};                  // worker: it parked, or drained what a waiting picture asked for
    void (*workerIdle)(unsigned microseconds){}; // worker: nothing to do, sleep until woken, at most this long
    void (*gpuToWorker)(){};void (*gpuToGame)(){};
    // Optional: a clock in microseconds and the end of the program when the
    // worker did not stop between two records within stuckMicroseconds.
    std::uint64_t (*now)(){};void (*workerStuck)(){};
    // Optional: the game thread waits for the worker to park (true) and
    // stopped waiting (false); the worker's priority is raised meanwhile.
    void (*workerUrgent)(bool on){};
    // Optional, worker: it drew the last record of an overlap; it still holds
    // the GPU and may let the PICA start on what it drew.
    void (*drained)(){};
};
struct Counters {
    std::uint64_t queued{},drawnByWorker{},drawnByGame{},records{},syncs{},takeovers{},parkWaits{},ringFull{},wraps{},damaged{};
    std::uint64_t passEnds{},blooms{},bloomFailures{},calls{},bytes{};
    std::uint64_t partialDrains{},overlaps{},overlapsFinished{},ringPeakWords{};
    std::uint64_t syncsBy[unsigned(SyncCause::count)]{},takeoversBy[unsigned(SyncCause::count)]{};
    std::uint64_t waitMicros{},takeoverMicros{};
    std::uint64_t shortLaps{}; // wraps because the drawing side had caught up
};
class Queue {
public:
    static constexpr std::size_t minimumStorage=16*1024;
    // `storage`: 8-byte aligned, `bytes` long; it stays with the queue.
    bool start(Mode mode,void* storage,std::size_t bytes,const Runner& runner,const Platform& platform);
    Mode mode()const{return mode_;}
    // Threaded mode without its thread: the game thread consumes the
    // records. Only while nothing is queued.
    bool deferInstead();
    // ---- game thread ----
    // Records are queued only while accepting (turning it off syncs first).
    void accept(bool on){if(!on)sync(SyncCause::other);accepting_=on&&mode_!=Mode::off;}
    bool accepting()const{return accepting_&&!consuming()&&!stopping_.load(std::memory_order_relaxed);}
    // One native draw record (copied). False: not taken (not accepting, or
    // half the ring or more): the caller syncs and draws it itself.
    bool push(const void* record,std::size_t bytes){return put(Kind::draw,record,bytes,nullptr);}
    // Producer only. A draft never advances head or calls a drain (one at
    // the ring's start wraps with its commit). The worker can finish older
    // records while this span is being filled. Dropping a draft (including a
    // failed shape) leaves no published gap.
    class Draft {
        Queue* queue_{};
        std::byte* body_{};
        std::size_t capacity_{};
        std::uint32_t consumed_{}; // where the drawing side was
        bool atStart_{};
    public:
        Draft(Queue& q,std::size_t maximum);
        ~Draft(){cancel();}
        Draft(const Draft&)=delete;
        Draft& operator=(const Draft&)=delete;
        std::byte* data()const{return body_;}
        void cancel(){
            if(queue_)queue_->draft_=false;
            queue_=nullptr;body_=nullptr;
        }
        bool commit(std::size_t bytes);
    };
    // A passEnd or bloom record (other kinds are refused).
    bool job(Kind kind,const void* arguments,std::size_t bytes);
    // A function run in its place by the drawing thread.
    bool call(CallFunction function,const void* arguments,std::size_t bytes);
    // Every record queued so far is drawn and the GPU is the caller's. A
    // no-op on the consumer itself. `finishBudget`: at the picture's close
    // (frameEnd), the game thread first lets the worker finish for up to
    // that many microseconds before it takes over.
    void sync(SyncCause cause=SyncCause::other,unsigned finishBudgetMicroseconds=0){
        if(owned_.load(std::memory_order_relaxed)&&!consuming())[[unlikely]]{
            if(cause==SyncCause::frameEnd&&finishBudgetMicroseconds)waitForPictureWorker(finishBudgetMicroseconds);
            drain(cause);
        }
    }
    bool busy()const{return owned_.load(std::memory_order_relaxed);}
    // A ring that is full draws on the game thread only until the record
    // fits; the worker goes on with the rest (threaded mode).
    void setPartialDrain(bool on){partialDrain_=on;}
    // The painter ended with records the worker has not drawn: the game
    // thread runs the next logic tick while the worker draws them; game code
    // that frees or rewrites what a queued record reads syncs first while
    // overlapping() is true. False: nothing left (sync as usual).
    // `always`: also with nothing left, so that the worker comes to
    // Platform::drained while the game thread goes on (frame_replay.hpp).
    bool beginOverlap(bool always=false);
    // Worker, inside Platform::drained: the game thread waits for the GPU, so
    // what can be left for later should be.
    bool gameWants()const{return gameWants_.load(std::memory_order_acquire);}
    bool overlapping()const{return overlapping_.load(std::memory_order_relaxed);}
    // What a queued record reads outside itself in the game's own memory
    // (game thread only). borrowed(): the record queued last reads some of
    // [from,to), which the game may free or rewrite in its next logic tick.
    // borrowing(): a record still to be drawn may read some of [from,to).
    // Every other record holds values, handles and models of the native
    // engine, whose release waits for the queue by itself: a change of the
    // game's memory need not.
    void borrowed(const void* from,const void* to);
    bool borrowing(const void* from,const void* to);
    // ---- worker thread ----
    void run();   // until stop()
    void stop();  // game thread: the worker leaves run()
    const Counters& counters()const{return counters_;}
    std::uint32_t capacityWords()const{return capacity_;}
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
    // Game thread. A/B "shortring": false, a lap ends at the ring's end only.
    void setShortLaps(bool on){shortLap_=on?capacity_/shortLapPart:capacity_;}
    // The highest word a record reached since this was last asked.
    std::uint32_t takeHighest(){const auto highest=highest_;highest_=0;return highest;}
#endif
    // True on the thread that is drawing a queued record right now.
    static bool consuming(){return consumer_;}
private:
    enum Park:std::uint32_t {running,parkAsked,parked};
    static constexpr std::uint32_t header(Kind kind,std::size_t words){return std::uint32_t(kind)|std::uint32_t(words<<8);}
    bool put(Kind kind,const void* payload,std::size_t bytes,CallFunction function);
    // A lap of the ring used to be ten pictures long, so that every line of a
    // record had left the caches since it was last written: a fifth of all
    // that a record missed. As soon as the drawing side has caught up, a lap
    // of this part of the ring is enough: the next record goes to the start.
    static constexpr std::uint32_t shortLapPart=32,nowhere=~0u;
    // Where a record goes with the drawing side at `consumed`: the next word,
    // the ring's start (0), or nowhere until more is drawn.
    std::uint32_t place(std::uint32_t consumed,std::size_t words)const{
        const auto end=head_>=consumed?capacity_:consumed;
        if(end-head_>words&&(head_!=consumed||head_<shortLap_))[[likely]]return head_;
        return placeAtLapEnd(consumed,words);
    }
    std::uint32_t placeAtLapEnd(std::uint32_t consumed,std::size_t words)const;
    std::uint32_t* reserve(std::size_t words);
    void startOver();
    void advance(std::size_t words);
    // Words queued and not drawn, with the drawing side at `consumed`.
    std::uint32_t waiting(std::uint32_t consumed)const{return head_>=consumed?head_-consumed:lapEnd_-consumed+head_;}
    void publish();
    void drain(SyncCause cause,std::size_t room=0);
    void waitForPictureWorker(unsigned budgetMicroseconds);
    // The record that ends at `end` is drawn, with the drawing side at `consumed`.
    bool drawn(std::uint32_t end,std::uint32_t consumed)const;
    bool roomFor(std::size_t words)const;
    bool consumeOne(bool worker); // false: nothing left
    Mode mode_{Mode::off};bool accepting_{},partialDrain_{};
    Runner runner_{};Platform platform_{};
    std::uint32_t* ring_{};std::uint32_t capacity_{};
    std::uint32_t head_{};                 // producer
    std::uint32_t lapEnd_{};               // producer: where the lap before this one ended
    std::uint32_t shortLap_{};             // producer: a lap may end from here on
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
    std::uint32_t highest_{};              // producer (takeHighest)
#endif
    bool draft_{};                         // producer, at most one unpublished record
    // Producer: the memory that records read, and where the last of them ends.
    struct Loan {std::uintptr_t from,to;std::uint32_t end;};
    std::array<Loan,12> loans_{};unsigned loanCount_{};
    std::uint32_t tail_{};                 // consumer
    std::atomic<bool> owned_{};            // records queued, the GPU is the consumer's (game thread writes)
    static thread_local bool consumer_;
    alignas(32) std::atomic<std::uint32_t> head{};
    alignas(32) std::atomic<std::uint32_t> tail{};
    std::atomic<std::uint32_t> park_{running};
    std::atomic<bool> stopping_{},workerSleeping_{},gameWaiting_{},pictureWaiting_{};
    std::atomic<bool> overlapping_{},drainNotice_{},drainedBusy_{},gameWants_{};
    static constexpr unsigned spinRounds=4000,parkSpinRounds=2000;
    static constexpr std::uint64_t stuckMicroseconds=20'000'000;
    Counters counters_{};
};
// The one queue of the process (off until the platform starts it).
Queue& queue();
}
