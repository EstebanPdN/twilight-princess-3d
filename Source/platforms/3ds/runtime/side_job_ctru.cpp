#include "side_job.hpp"
#include <3ds.h>
#include <atomic>
extern "C" void OSReport(const char*,...);
namespace dusk::native::side {
namespace {
LightEvent wake,done;
// Set by post (release), cleared by the thread when the job has ended.
std::atomic<bool> running{false};
void (*job)(void*){};
void* jobArgument{};
std::uint32_t jobFpscr{};
Thread thread{};
bool started{};
// ARM encoding: Thumb-1 (ARMv6K) has no VFP instructions.
__attribute__((target("arm"))) std::uint32_t readFpscr(){std::uint32_t value;__asm__ volatile("vmrs %0, fpscr":"=r"(value));return value;}
__attribute__((target("arm"))) void writeFpscr(std::uint32_t value){__asm__ volatile("vmsr fpscr, %0"::"r"(value));}
void loop(void*){
    for(;;){
        LightEvent_Wait(&wake);
        if(!running.load(std::memory_order_acquire))continue;
        writeFpscr(jobFpscr);
        job(jobArgument);
        running.store(false,std::memory_order_release);
        LightEvent_Signal(&done);
    }
}
}
bool start(){
    if(started)return thread!=nullptr;
    started=true;
    LightEvent_Init(&wake,RESET_ONESHOT);
    LightEvent_Init(&done,RESET_ONESHOT);
    // Below the mixer (0x20) and the GX worker (0x27): 0x30.
    thread=threadCreate(loop,nullptr,16*1024,0x30,3,true);
    OSReport(thread?"Native side job: a thread on core 3 at priority 0x30 (the mist's particles)\n"
                   :"Native side job: core 3 refused a thread; jobs run on the game thread\n");
    return thread!=nullptr;
}
bool ready(){return thread!=nullptr;}
bool busy(){return running.load(std::memory_order_acquire);}
bool post(void (*work)(void*),void* argument){
    if(!thread||!work||running.load(std::memory_order_acquire))return false;
    job=work;jobArgument=argument;jobFpscr=readFpscr();
    running.store(true,std::memory_order_release);
    LightEvent_Signal(&wake);
    return true;
}
void wait(std::uint64_t* waited){
    if(!running.load(std::memory_order_acquire))return;
    const std::uint64_t begin=svcGetSystemTick();
    // A stale signal of an earlier job only repeats the check.
    while(running.load(std::memory_order_acquire))LightEvent_Wait(&done);
    if(waited)*waited+=svcGetSystemTick()-begin;
}
}
