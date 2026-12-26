// Native draw queue (runtime/native_queue.cpp):
//  1. Deferred mode: every record (draws of random sizes, pass ends, bloom
//     and call jobs) is run once, in issue order, with its bytes intact, at
//     the game thread's syncs; the ring wraps many times.
//  2. Threaded mode: a consumer thread stands in for core 2; the game thread
//     syncs at random places (taking over what the worker has not drawn),
//     overlaps into the next "tick" and fills the ring (partial drains).
//     Every record is run once, in order, by the thread that holds the GPU
//     at that moment, never by two at once. Built a second time with
//     ThreadSanitizer (argument "threads").
//  3. In both: one draw in six reads some cells of the "game's memory" by
//     their address (Queue::borrowed). The game thread rewrites cells at
//     random places, and stops the queue first only while Queue::borrowing()
//     says so of them. No draw finds a cell rewritten, and most rewrites need
//     no stop.
//     Also with more of those draws waiting than the queue keeps apart.
//  4. A drawing side that keeps up: the queue runs dry every few records, and
//     its laps then take a small part of the ring; the former way uses it all.
#include "../runtime/native_queue.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>
using namespace dusk::native::drawqueue;
#define CHECK(condition) do{if(!(condition)){std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#condition);std::exit(1);}}while(0)
namespace {
std::uint32_t seed=0x2545F491u;
std::uint32_t random32(){seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed;}
unsigned pick(unsigned n){return random32()%n;}
// Every record carries its sequence number and a pattern derived from it.
std::uint64_t expected{};          // next sequence number to be run
Queue* threadedQueue{};            // the threaded part's queue (failure report)
std::atomic<int> drawing{};        // threads inside a record right now
std::atomic<int> owner{};          // 1 game, 2 worker: who holds the GPU
thread_local int me{1};
// The game's memory: a draw that borrows reads one to three cells of it. What
// the draw with a sequence number reads is written before the draw is queued.
// More places than the queue tells apart (Queue::loans_).
constexpr unsigned cellCount=64;
std::uint32_t cells[cellCount]{};
struct Loan {
    unsigned first{},count{};std::uint32_t values[3]{};
    bool reads(unsigned from,unsigned to)const{return first<to&&from<first+count;}
};
Loan loans[4096]{}; // More than the ring holds of the smallest record.
unsigned long long rewrites{},stops{},wentOn{},needless{},loansRead{};
void enter(){CHECK(drawing.fetch_add(1)==0);CHECK(owner.load()==me);}
void leave(){drawing.fetch_sub(1);}
void checkPayload(const void* data,std::size_t bytes){
    CHECK(bytes>=8);CHECK(reinterpret_cast<std::uintptr_t>(data)%8==0);
    std::uint64_t sequence;std::memcpy(&sequence,data,8);
    if(sequence!=expected){
        if(threadedQueue){
            const auto& c=threadedQueue->counters();
            std::printf("thread %d: syncs %llu takeovers %llu partial %llu overlaps %llu ring full %llu wraps %llu\n",me,
                (unsigned long long)c.syncs,(unsigned long long)c.takeovers,(unsigned long long)c.partialDrains,
                (unsigned long long)c.overlaps,(unsigned long long)c.ringFull,(unsigned long long)c.wraps);
        }
        std::printf("FAIL sequence %llu, expected %llu\n",(unsigned long long)sequence,(unsigned long long)expected);std::exit(1);
    }
    ++expected;
    if(const auto& loan=loans[sequence%4096];loan.count){
        for(unsigned n=0;n<loan.count;++n)if(cells[loan.first+n]!=loan.values[n]){
            std::printf("FAIL draw %llu reads memory the game rewrote\n",(unsigned long long)sequence);std::exit(1);
        }
        ++loansRead;
    }
    const auto* b=static_cast<const std::uint8_t*>(data);
    for(std::size_t i=8;i<bytes;++i)CHECK(b[i]==std::uint8_t(sequence*31+i));
}
void* theTarget(){return reinterpret_cast<void*>(std::uintptr_t(0x1234));}
const char* draw(const void* data,std::size_t bytes,void* target){
    enter();CHECK(target==theTarget());checkPayload(data,bytes);leave();return nullptr;
}
void passEnd(){enter();leave();}
bool bloom(const void* data,std::size_t bytes){enter();checkPayload(data,bytes);leave();return true;}
void called(const void* data,std::size_t bytes){enter();checkPayload(data,bytes);leave();}
[[noreturn]] void fail(const char* why){std::printf("FAIL record: %s\n",why);std::exit(1);}
Runner runner(){Runner r;r.draw=draw;r.target=theTarget;r.passEnd=passEnd;r.bloom=bloom;r.fail=fail;return r;}
std::uint64_t issued{};
std::vector<std::uint8_t> payload(std::size_t bytes){
    std::vector<std::uint8_t> p(bytes);
    std::memcpy(p.data(),&issued,8);
    for(std::size_t i=8;i<bytes;++i)p[i]=std::uint8_t(issued*31+i);
    return p;
}
// Deferred mode: a record that is still waiting reads one of these cells.
bool waits(unsigned from,unsigned to){
    for(auto n=expected;n<issued;++n)if(loans[n%4096].reads(from,to))return true;
    return false;
}
// What native_queue_ctru.cpp overlapSync does, then the game rewrites a few
// cells. `alone`: nothing is drawn meanwhile, so what waits is known.
void rewrite(Queue& q,bool alone=false){
    ++rewrites;
    const unsigned from=pick(cellCount),to=from+1+pick(std::min(4u,cellCount-from));
    if(q.busy()){
        const bool stop=q.borrowing(cells+from,cells+to);
        if(alone&&stop&&!waits(from,to))++needless;
        if(stop){++stops;q.sync(SyncCause::heap);}
        else ++wentOn;
    }
    for(unsigned n=from;n<to;++n)++cells[n];
}
// Issues one random record; false when the queue refused it (then the game
// thread syncs and "draws" it itself, keeping the order).
void issue(Queue& q){
    const unsigned what=pick(20);
    if(what==0){
        // passEnd carries no sequence: drawn in place, checked by the owner rule only.
        const unsigned none=0;
        if(!q.job(Kind::passEnd,&none,sizeof(none)))q.sync();
        return;
    }
    std::size_t bytes=8+pick(what==1?maxCallBytes-7:what==2?48:pick(8)?200:3000);
    if(what==1&&bytes>maxCallBytes)bytes=maxCallBytes;
    auto p=payload(bytes);
    bool taken;
    const bool draws=what>2,borrows=draws&&!pick(6);
    auto& loan=loans[issued%4096];loan={};
    if(borrows){
        loan.count=1+pick(3);loan.first=pick(cellCount-loan.count+1);
        std::memcpy(loan.values,cells+loan.first,4*loan.count);
    }
    if(what==1)taken=q.call(called,p.data(),bytes);
    else if(what==2)taken=q.job(Kind::bloom,p.data(),bytes);
#if defined(DUSK_TEST_QUEUE_DRAFT)
    else if(what>8){
        Queue::Draft span(q,bytes+pick(512));
        if(span.data()){
            CHECK(reinterpret_cast<std::uintptr_t>(span.data())%8==0);
            CHECK(!Queue::Draft(q,16).data());
            CHECK(!q.push(p.data(),bytes));
            std::memcpy(span.data(),p.data(),bytes/2);
            if(!pick(100))q.sync(SyncCause::heap);
            std::memcpy(span.data()+bytes/2,p.data()+bytes/2,bytes-bytes/2);
            if(!pick(15)){
                span.cancel();taken=q.push(p.data(),bytes);
            }else{
                taken=span.commit(bytes);
                CHECK(taken&&!span.data()&&!span.commit(bytes));
            }
        }else taken=q.push(p.data(),bytes);
    }
#endif
    else taken=q.push(p.data(),bytes);
    if(!taken){q.sync();CHECK(!q.busy());enter();checkPayload(p.data(),bytes);leave();}
    else if(borrows)q.borrowed(cells+loan.first,cells+loan.first+loan.count);
    ++issued;
}
void deferred(){
    alignas(8) static std::uint8_t storage[Queue::minimumStorage];
    Queue q;Platform platform{};
    platform.gpuToWorker=+[]{owner.store(1);};platform.gpuToGame=+[]{owner.store(1);};
    owner.store(1);
    CHECK(q.start(Mode::deferred,storage,sizeof(storage),runner(),platform));
#if defined(DUSK_TEST_QUEUE_DRAFT)
    CHECK(!Queue::Draft(q,0).data()&&!Queue::Draft(q,sizeof storage/2).data()&&!Queue::Draft(q,~std::size_t(0)).data());
    {
        Queue::Draft pending(q,16);
        CHECK(pending.data());
        std::memset(pending.data(),0xff,16);
        CHECK(!pending.commit(0)&&!pending.commit(17));
        q.sync();
        CHECK(!q.busy()&&!q.counters().records);
        q.accept(false);
        CHECK(!pending.commit(16));
    }
    q.accept(true);
    CHECK(!q.busy()&&!q.counters().bytes);
#endif
    for(unsigned n=0;n<200000;++n){
        issue(q);
        if(!pick(50))q.sync();
        if(!pick(40))rewrite(q,true);
    }
    q.sync();CHECK(expected==issued);CHECK(!q.borrowing(cells,cells+cellCount));
    CHECK(rewrites&&stops&&wentOn&&loansRead);
    std::printf("deferred: %llu of %llu changes of memory stopped the queue, %llu of them for memory no waiting draw reads\n",stops,rewrites,needless);
    CHECK(stops<rewrites/2&&needless<stops/2);
    CHECK(q.counters().damaged==0);CHECK(q.counters().wraps>10);
    std::printf("deferred: %llu records, %llu wraps, %llu ring full, %llu calls, %llu blooms\n",
        static_cast<unsigned long long>(q.counters().records),static_cast<unsigned long long>(q.counters().wraps),
        static_cast<unsigned long long>(q.counters().ringFull),static_cast<unsigned long long>(q.counters().calls),
        static_cast<unsigned long long>(q.counters().blooms));
}
// The drawing side keeps up (Queue::place). A borrowed record of a lap before
// does not count as still to be drawn, and memory that no waiting record reads
// stops nothing (there are never more loans here than the queue tells apart).
void dry(){
    alignas(8) static std::uint8_t storage[Queue::minimumStorage*16];
    Queue q;Platform platform{};
    platform.gpuToWorker=+[]{owner.store(1);};platform.gpuToGame=+[]{owner.store(1);};
    owner.store(1);expected=issued=0;std::memset(loans,0,sizeof loans);
    CHECK(q.start(Mode::deferred,storage,sizeof(storage),runner(),platform));
    const std::uint32_t room=q.capacityWords();
    for(const bool former:{false,true}){
        q.setShortLaps(!former);(void)q.takeHighest();
        const auto before=q.counters();
        for(unsigned n=0;n<60000;++n){
            issue(q);
            if(!pick(3))q.sync();
            if(pick(60))continue; // rarely: laps end in between
            if(!former)for(unsigned n=0;n<cellCount;++n)CHECK(q.borrowing(cells+n,cells+n+1)==waits(n,n+1));
            rewrite(q);
        }
        q.sync();
        const auto& c=q.counters();const auto highest=q.takeHighest();
        const auto full=c.ringFull-before.ringFull;
        std::printf("dry, %s: %llu wraps, %llu short laps, highest word %u of %u, %llu ring full\n",former?"former way":"short laps",
            static_cast<unsigned long long>(c.wraps-before.wraps),static_cast<unsigned long long>(c.shortLaps-before.shortLaps),highest,room,
            static_cast<unsigned long long>(full));
        CHECK(c.damaged==0);
        if(former)CHECK(c.shortLaps==before.shortLaps&&c.wraps>before.wraps&&highest>room/10*9&&!full);
        // Until the wrap record is read there is only the lap before: a burst
        // may fill it, and what stands there is then drawn.
        else CHECK(c.shortLaps>1000&&c.wraps==c.shortLaps&&highest<room/4&&c.ringPeakWords<room/4&&full<100);
    }
    CHECK(expected==issued&&!q.borrowing(cells,cells+cellCount));
}
// More loans at once than the queue tells apart: it may stop for memory that
// lies between two of them, but it misses none.
void many(){
    alignas(8) static std::uint8_t storage[Queue::minimumStorage*16];
    Queue q;Platform platform{};
    platform.gpuToWorker=+[]{owner.store(1);};platform.gpuToGame=+[]{owner.store(1);};
    owner.store(1);expected=issued=0;std::memset(loans,0,sizeof loans);
    CHECK(q.start(Mode::deferred,storage,sizeof(storage),runner(),platform));
    unsigned crowded=0,beside=0;
    for(unsigned round=0;round<3000;++round){
        for(unsigned n=pick(200);n;--n)issue(q);
        unsigned read=0;
        for(unsigned n=0;n<cellCount;++n){
            const bool stop=q.borrowing(cells+n,cells+n+1);
            if(waits(n,n+1)){CHECK(stop);++read;}
            else beside+=stop;
        }
        crowded+=read>30;
        q.sync();CHECK(!q.borrowing(cells,cells+cellCount));
    }
    std::printf("many: %u rounds with over 30 cells read, %u cells between two of them\n",crowded,beside);
    CHECK(crowded>100&&beside);
}
// Threaded mode: events as condition variables.
struct Event {
    std::mutex m;std::condition_variable c;bool set{};
    void signal(){{std::lock_guard l(m);set=true;}c.notify_one();}
    void wait(unsigned microseconds){
        std::unique_lock l(m);
        c.wait_for(l,std::chrono::microseconds(microseconds),[&]{return set;});
        set=false;
    }
};
Event wake,progress;
// The worker stands at a record, so what is still to be drawn is known.
void whileTheWorkerStands(Queue& q){
    static std::atomic<bool> there,go;
    const auto plain=[&](bool borrows){
        const auto p=payload(borrows?1024:256);auto& loan=loans[issued%4096];loan={};
        if(borrows)loan={0,1,{cells[0]}};
        CHECK(q.push(p.data(),p.size()));++issued;
        if(borrows)q.borrowed(cells,cells+1);
    };
    const auto stand=[&]{
        const unsigned none=0;there=go=false;
        CHECK(q.call(+[](const void*,std::size_t){there=true;while(!go.load())std::this_thread::yield();},&none,sizeof none));
    };
    // Between two draws that read the same place: the second counts.
    q.sync();plain(true);stand();plain(true);
    while(!there.load())std::this_thread::yield();
    CHECK(q.borrowing(cells,cells+1));go=true;q.sync();
    // At an early word of a lap: a draw of the lap before that ended further on is over all the same.
    const auto idle=[&]{while(q.beginOverlap())std::this_thread::sleep_for(std::chrono::microseconds(20));};
    plain(true);idle();
    for(const auto wraps=q.counters().wraps;q.counters().wraps==wraps;idle())plain(false);
    stand();
    for(unsigned words=0;words<q.capacityWords()/8;words+=64)plain(false);
    CHECK(!q.borrowing(cells,cells+1));go=true;q.sync();
}
// A second image (frame_replay.hpp): the worker comes to Platform::drained
// after every painter, also with nothing left to draw or nothing queued at all,
// and what it waits for there ends as soon as the game thread needs the GPU.
void ahead(){
    alignas(8) static std::uint8_t storage[Queue::minimumStorage];
    static Queue q;static std::atomic<unsigned> drained,gaveUp;static std::atomic<bool> inside,longWait;
    expected=issued=0;std::memset(loans,0,sizeof loans);
    Platform platform{};
    platform.wakeWorker=+[]{wake.signal();};
    platform.waitForWorker=+[](unsigned us){progress.wait(us);};
    platform.workerProgress=+[]{progress.signal();};
    platform.workerIdle=+[](unsigned us){wake.wait(us);};
    platform.gpuToWorker=+[]{owner.store(2);};
    platform.gpuToGame=+[]{CHECK(!inside.load());owner.store(1);};
    platform.drained=+[]{
        inside=true;CHECK(owner.load()==2);CHECK(expected==issued);++drained;
        const auto end=std::chrono::steady_clock::now()+(longWait?std::chrono::seconds(20):std::chrono::seconds(0));
        while(std::chrono::steady_clock::now()<end){if(q.gameWants()){++gaveUp;break;}std::this_thread::yield();}
        inside=false;
    };
    owner.store(1);
    CHECK(q.start(Mode::threaded,storage,sizeof(storage),runner(),platform));
    CHECK(!q.beginOverlap());
    std::thread worker([]{me=2;q.run();});
    for(unsigned picture=0;picture<600;++picture){
        longWait=picture%2;
        for(unsigned n=picture%3?pick(20):0;n;--n)issue(q);
        if(picture%5==1)q.sync(); // the picture's last draws were the game thread's
        const unsigned before=drained,given=gaveUp;
        CHECK(q.beginOverlap(true));CHECK(q.busy()&&q.overlapping());
        while(drained==before)std::this_thread::yield();
        CHECK(!q.borrowing(cells,cells+cellCount)); // a change of the game's memory stops nothing
        q.sync(picture%4<2?SyncCause::frameEnd:SyncCause::gpu,picture%4<2?500:0);
        CHECK(!q.busy()&&!q.overlapping()&&!inside&&owner.load()==1);
        CHECK(drained==before+1&&gaveUp==given+(longWait?1u:0u));
    }
    q.stop();worker.join();
    std::printf("ahead: %u times past the last draw, %u cut short\n",drained.load(),gaveUp.load());
}
void threaded(){
    alignas(8) static std::uint8_t storage[Queue::minimumStorage];
    static Queue q;threadedQueue=&q;
    expected=issued=0;rewrites=stops=wentOn=loansRead=0;
    Platform platform{};
    platform.wakeWorker=+[]{wake.signal();};
    platform.waitForWorker=+[](unsigned us){progress.wait(us);};
    platform.workerProgress=+[]{progress.signal();};
    platform.workerIdle=+[](unsigned us){wake.wait(us);};
    // The GPU changes hands only with the worker parked or idle on both sides.
    platform.gpuToWorker=+[]{owner.store(2);};
    platform.gpuToGame=+[]{owner.store(1);};
    platform.now=+[]{return std::uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());};
    platform.workerStuck=+[]{std::printf("FAIL worker stuck\n");std::exit(1);};
    platform.drained=+[]{CHECK(owner.load()==2);};
    owner.store(1);
    CHECK(q.start(Mode::threaded,storage,sizeof(storage),runner(),platform));
    q.setPartialDrain(true);
    std::thread worker([]{me=2;threadedQueue->run();});
    for(unsigned picture=0;picture<3000;++picture){
        // Every 16th picture a burst that overfills the ring (partial drains).
        const unsigned records=picture%16?pick(120):400;
        for(unsigned n=0;n<records;++n){
            issue(q);
            if(!pick(400))q.sync(SyncCause::gpu);
            if(!pick(150))rewrite(q);
        }
        // The painter's end: overlap into the next tick, or sync at once.
        if(!pick(2)&&q.beginOverlap()){
            CHECK(q.overlapping());
            std::this_thread::sleep_for(std::chrono::microseconds(pick(200)));
            for(unsigned n=pick(6);n;--n){rewrite(q);std::this_thread::sleep_for(std::chrono::microseconds(pick(60)));}
            if(!pick(3))q.sync(SyncCause::heap);
        }
        q.sync(SyncCause::frameEnd,pick(2)?500:0);
        CHECK(!q.busy());CHECK(!q.overlapping());
    }
    for(unsigned n=0;n<20;++n)whileTheWorkerStands(q);
    q.stop();worker.join();
    CHECK(expected==issued);CHECK(q.counters().damaged==0);
    const auto& c=q.counters();
    std::printf("threaded: %llu records (worker %llu, game %llu draws), %llu syncs, %llu takeovers, %llu partial drains, %llu overlaps, %llu wraps (%llu short laps)\n",
        static_cast<unsigned long long>(c.records),static_cast<unsigned long long>(c.drawnByWorker),static_cast<unsigned long long>(c.drawnByGame),
        static_cast<unsigned long long>(c.syncs),static_cast<unsigned long long>(c.takeovers),static_cast<unsigned long long>(c.partialDrains),
        static_cast<unsigned long long>(c.overlaps),static_cast<unsigned long long>(c.wraps),static_cast<unsigned long long>(c.shortLaps));
    CHECK(c.drawnByWorker>0);CHECK(c.partialDrains>0);CHECK(c.shortLaps>0&&c.wraps>=c.shortLaps);
    std::printf("threaded: %llu draws read the game's memory; %llu changes of it, %llu stopped the queue and %llu found it at work and did not\n",
        loansRead,rewrites,stops,wentOn);
    CHECK(loansRead&&stops&&wentOn);
}
}
int main(int argc,char** argv){
    const bool threadsOnly=argc>1&&!std::strcmp(argv[1],"threads");
    if(!threadsOnly){deferred();dry();many();}
    ahead();
    threaded();
    std::printf("native_queue_test: pass\n");
    return 0;
}
