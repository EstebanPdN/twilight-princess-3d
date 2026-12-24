#pragma once
// Brings the ready models of data.twilight (runtime/data_file.hpp) into memory
// before they are drawn. The console reads and unpacks one at about 46 ms a
// megabyte, and the picture that first drew a model used to do that itself:
// 1.9 s when the lake spirit comes out (story step 30, picture 951).
//
// The game says which models its archives hold as they come and go, and when
// it makes one (model_requests.hpp). Two threads on core 2 read them, each
// into blocks of its own. The game thread hands out the reads and puts what
// has arrived into the renderer's tables, at the start of a picture, while
// nothing is queued to be drawn (pump). What is read first, and what leaves
// when memory is short: model_queue.hpp.
//
// A model that a draw does not find is left out of that picture, whole, and
// counted as late. In a lockstep test the picture waits for it instead.
#include "game_source.hpp"
#include "model_queue.hpp"
#include "shape_bounds.hpp"
#include "../runtime/data_file.hpp"
#include <atomic>
#include <cstddef>
#if defined(__3DS__)
#include "../runtime/thread_backend.hpp"
#include <3ds.h>
#else
#include <condition_variable>
#include <mutex>
#include <thread>
#endif
namespace dusk::pica {class GameAssets;}
namespace dusk::pica::models {
// What a draw finds of a model that was not resident. unknown: it is not the
// loader's, the store reads its bank. here: it is now. late: on its way.
// broken: its reads fail, one after another, though the card answers.
enum class Found:std::uint8_t {unknown,here,late,broken};

struct Host {
    std::uint32_t(*room)();         // Linear memory the models may still take.
    std::uint64_t(*microseconds)();
    bool(*lockstep)();              // Test runs whose pictures must not depend on a thread's time.
    void(*log)(const char* line);
};

class Loader {
public:
    // Once data.twilight is open. False: no memory, or a file without models.
    // Everything here runs on the renderer's owner thread.
    bool start(GameAssets&,const Host&,std::uint32_t pool);
    void stop(); // Nothing is queued to be drawn. Its models leave.
    bool on()const{return assets;}
    bool has(const SourceIdentity&)const; // In memory, whatever its last draw was told.

    // model_requests.hpp.
    void enter(const void* archive){if(assets)queue.enter(archive);}
    void hold(const void* archive,const SourceIdentity&,bool cutscene);
    void holdToo(const SourceIdentity& base,const SourceIdentity& made);
    void release(const void* archive){if(assets)queue.release(archive);}
    bool arrived(const void* archive);
    void created(const SourceIdentity&);

    // The start of a picture, the draw queue drained. hidden: the curtain is
    // closed, however long this takes.
    void pump(bool hidden);
    Found demand(const SourceIdentity&); // GameAssets: a draw needs it, and it is not resident.
    bool leftOut(const SourceIdentity&); // The draw would only be left out: it need not wait for the queue.
    void seen(Row& row){queue.seenNow(row);} // It is drawn.
    unsigned leave(); // Memory is short: whatever may leave goes, and how many.
    void report();

    struct Counts {
        unsigned read,requests,placed,late,lateHidden,leftOut,evicted,dropped,refused,failed,noRoom;
        unsigned rawKb,cardKb,cardUs,unpackUs,placeUs,longestPumpUs,peakAhead,waitedUs,longestWaitUs;
    } counts{};
private:
    friend class Queue; // plan()'s World.
    friend struct LoaderTest;
    struct Job {
        enum State:std::uint8_t {idle,queued,reading,done,failed};
        std::atomic<std::uint8_t> state{idle}; // queued to reading: a reader; reading to done or failed: the same one.
        std::atomic<std::uint32_t> rank{};     // Its need, and the earlier request first.
        // The game thread's before `queued` and after `done`.
        Row* row{}; // Null: free.
        std::byte *cpu{},*gpu{};
        dusk::native::data::ModelParts parts{};
        dusk::native::data::ReadCost cost{};
        unseen::Boxes boxes;
        std::uint32_t begun{},tried{},due{}; // Pictures. due: of a lockstep test.
        bool published{},refused{};
    };
    struct Reader {
        Loader* loader{};Need least{};
#if defined(__3DS__)
        LightEvent bell{};dusk::native::NativeThreadHandle thread{};
#else
        std::mutex lock;std::condition_variable bell;bool rung{};std::thread thread;
#endif
        void ring();
        void wait();
    };
    enum {near,far,readerCount};

    unsigned rowOf(const SourceIdentity&)const; // Its number in the file, or data::none.
    std::uint32_t linearOf(unsigned row)const;  // 0: it has no ready form.
    std::uint32_t rankOf(const Row& row)const{return unsigned(queue.need(row))<<28|(~row.order&0x0fffffff);}
    std::uint32_t free();
    unsigned slots();
    Start read(Row&);
    bool evict(Row&);
    void noRoom(Row&);
    void hurry(Row&);
    bool startReaders();
    static void serve(void* reader);
    Job* pick(Need least);
    void run(Job&);
    void await(const Job&);
    bool fetch(Row&,bool wait);
    void place(Job&);
    void vacate(Job&,bool taken);
    void watch();
    void say(const char* tag,const Row&,const char* more);

    GameAssets* assets{};
    Host host{};
    Queue queue;
    Job jobs[16];
    Reader readers[readerCount];
    std::atomic<bool> stopping{};
    // refused: there are no threads, and synchronous with it: each read ends
    // where it is asked for.
    bool hidden{},synchronous{},refused{},lockstep{},cardOut{};
    std::uint32_t planned{},plannedAt{},reported{};
    std::uint64_t book{}; // Microseconds since picture 0, see bookMicroseconds.
};
}
