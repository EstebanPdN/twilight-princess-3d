// Focused host fixture for the production aggregate stop. A case gets a
// fresh process because shutdown deliberately closes creation permanently.
#include "bootstrap.hpp"
#include "os_thread.hpp"
#include "thread_backend.hpp"
#include <dolphin/os.h>
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <thread>

using namespace std::chrono_literals;
namespace {
thread_local OSThread* owner;
OSThread mainRecord{};
}
namespace dusk::native {
void bindCurrentThread(OSThread* r){owner=r;}
unsigned testLiveThreadHandles();
unsigned testFreedThreadHandles();
unsigned testActiveThreadJoins();
std::uint64_t testJoinBudget();
}
extern "C" {
OSThread* OSGetCurrentThread(){return owner;}
void OSPanic(const char*,int,const char* format,...){
    va_list args;va_start(args,format);std::vfprintf(stderr,format,args);va_end(args);
    std::abort();
}
}
namespace {
using namespace dusk::native;
using Status=WorkerShutdownStatus;
template<class Test> void until(Test test){
    const auto end=std::chrono::steady_clock::now()+5s;
    while(!test()){
        assert(std::chrono::steady_clock::now()<end);
        std::this_thread::sleep_for(1ms);
    }
}
struct Gate {
    std::atomic<bool> entered{},release{};
    void wait(){
        entered=true;
        until([&]{return release.load();});
    }
};
void* blocking(void* p){
    static_cast<Gate*>(p)->wait();
    threadCheckpoint();
    return nullptr;
}
void* kernelTail(void* p){
    struct Tail {Gate* gate;~Tail(){gate->wait();}};
    thread_local Tail tail{static_cast<Gate*>(p)};
    return nullptr;
}
void* asleep(void* p){
    OSSleepThread(static_cast<OSThreadQueue*>(p));
    return nullptr;
}
void* never(void*){std::abort();}
void* joining(void* p){
    OSJoinThread(static_cast<OSThread*>(p),nullptr);
    return nullptr;
}
struct Nested {
    OSThread child{};
    std::atomic<bool> ready{},cleaned{};
};
void* cancelChild(void* p){
    auto& ctx=*static_cast<Nested*>(p);
    struct Cleanup {
        Nested& ctx;
        ~Cleanup(){OSCancelThread(&ctx.child);ctx.cleaned=true;}
    } cleanup{ctx};
    ctx.ready=true;
    for(;;)OSYieldThread();
}
struct Contention {OSMutex mutex{};std::atomic<bool> ready{};};
void* lockWorker(void* p){
    auto& ctx=*static_cast<Contention*>(p);
    ctx.ready=true;
    OSLockMutex(&ctx.mutex);
    OSUnlockMutex(&ctx.mutex);
    threadCheckpoint();
    return nullptr;
}
void create(OSThread& record,void* (*run)(void*),void* context=nullptr,bool resume=true,u16 attr=0){
    assert(OSCreateThread(&record,run,context,nullptr,4096,16,attr));
    if(resume)OSResumeThread(&record);
}
void complete(){
    const auto result=shutdownWorkers();
    assert(!result.remaining.workers&&!result.remaining.stackBytes&&!result.remaining.waitingQueues);
    assert(result.status==Status::complete&&!result.joining&&!testLiveThreadHandles());
    assert(shutdownWorkers(0).status==Status::complete);
    OSThread late{};
    assert(!OSCreateThread(&late,never,nullptr,nullptr,4096,16,0));
}
void stopped(const WorkerShutdownResult& result){
    assert(result.status==Status::timedOut&&result.remaining.workers&&result.remaining.stackBytes);
    assert(result.remaining.workers==testLiveThreadHandles()&&!result.joining);
}
void run(std::string_view which){
    OSThread a{},b{},c{};
    OSThreadQueue queue{};
    if(which=="mixed"){
        create(a,never,nullptr,false);
        create(b,asleep,&queue);
        create(c,asleep,&queue,true,OS_THREAD_ATTR_DETACH);
        until([]{return threadStats().waitingQueues==2;});
        complete();
        assert(testFreedThreadHandles()==3&&!queue.head&&!queue.tail);
    }else if(which=="nested"){
        create(a,joining,&b,false);create(b,asleep,&queue);
        until([]{return threadStats().waitingQueues==1;});
        OSResumeThread(&a);
        until([]{return testActiveThreadJoins()==1;});
        complete();
        assert(testFreedThreadHandles()==2);
    }else if(which=="timeout"||which=="kernel-tail"){
        Gate block;
        create(a,which=="timeout"?blocking:kernelTail,&block);
        until([&]{return block.entered.load();});
        stopped(shutdownWorkers(25'000'000));
        assert(!testFreedThreadHandles());
        block.release=true;complete();
    }else if(which=="nested-cancel"){
        Nested ctx;
        create(a,cancelChild,&ctx,false);create(ctx.child,asleep,&queue);
        until([]{return threadStats().waitingQueues==1;});
        OSResumeThread(&a);
        until([&]{return ctx.ready.load();});
        complete();
        assert(ctx.cleaned&&testFreedThreadHandles()==2);
    }else if(which=="shared-deadline"){
        Gate first,second;
        create(a,kernelTail,&first);create(b,kernelTail,&second);
        until([&]{return first.entered&&second.entered;});
        std::uint64_t startBudget=0;
        std::thread release([&]{
            until([]{return testActiveThreadJoins()==1;});
            startBudget=testJoinBudget();
            std::this_thread::sleep_for(50ms);
            first.release=true;
        });
        const auto result=shutdownWorkers(300'000'000);
        release.join();stopped(result);
        assert(result.joined==1&&testJoinBudget()+30'000'000<startBudget);
        second.release=true;complete();
    }else if(which=="mutex-timeout"){
        Contention ctx;
        OSInitMutex(&ctx.mutex);OSLockMutex(&ctx.mutex);
        create(a,lockWorker,&ctx);
        until([&]{return ctx.ready.load();});
        stopped(shutdownWorkers(25'000'000));
        OSUnlockMutex(&ctx.mutex);
        complete();
    }else if(which=="retained-ownership"){
        Gate tail;
        create(a,kernelTail,&tail);
        until([&]{return tail.entered.load();});
        // Inject a stale record only after the worker has published done.
        // Its TLS destructor touches only the gate.
        OSMutex retained{};
        a.queueMutex.head=&retained;
        tail.release=true;
        const auto result=shutdownWorkers();
        assert(result.status==Status::retainedOwnership&&result.remaining.workers==1);
        assert(!result.joining&&testLiveThreadHandles()==1&&!testFreedThreadHandles());
        a.queueMutex.head=nullptr;complete();
    }else if(which=="reuse-capacity"){
        std::array<OSThread,24> records{};
        for(auto& r:records)create(r,never,nullptr,false);
        assert(!OSCreateThread(&a,never,nullptr,nullptr,4096,16,0));
        OSCancelThread(&records[8]);
        create(a,never,nullptr,false);
        complete();
        assert(testFreedThreadHandles()==25);
    }else{
        assert(which=="empty");
        std::thread foreign([]{assert(shutdownWorkers().status==Status::wrongOwner);});
        foreign.join();complete();
    }
}
}
int main(int argc,char** argv){
    assert(argc==2);
    dusk::native::bindCurrentThread(&mainRecord);
    run(argv[1]);
}
