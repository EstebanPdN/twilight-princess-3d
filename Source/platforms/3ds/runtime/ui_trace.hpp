#pragma once
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
#include "environment_sample.hpp"
extern "C" unsigned long long svcGetSystemTick(void);
extern "C" void OSReport(const char*,...);
namespace dusk::native {
// Optional visual probe. Handles nested draws without global timing state.
// Slow records stay in the same log stream as the surrounding camera sample.
struct UiTrace {
    const char* owner;
    unsigned long long last;
    explicit UiTrace(const char* op):owner(op),last(traceEnvironment?svcGetSystemTick():0){}
    void lap(const char* name,unsigned x=0,unsigned y=0,unsigned z=0) {
        if(!last)return;
        const auto now=svcGetSystemTick();
        if(now-last>=268112)
            OSReport("DLUI %s %s %lu %u %u %u\n",owner,name,
                     static_cast<unsigned long>((now-last)*1000000/268111856),x,y,z);
        last=now;
    }
};
}
#define DUSK_UI_BEGIN(owner) dusk::native::UiTrace uiTrace(owner)
#define DUSK_UI_LAP(...) uiTrace.lap(__VA_ARGS__)
#else
#define DUSK_UI_BEGIN(owner) ((void)0)
#define DUSK_UI_LAP(...) ((void)0)
#endif
