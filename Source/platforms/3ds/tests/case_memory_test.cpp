#include "memory_peaks.hpp"
#include <cassert>
#include <cstdio>
int main(){
    dusk::native::memory_peaks::CaseMemory m;
    m.start(71);
    m.current().note(111,80,350);
    m.current().region(552,123);
    m.current().heaps[2].note(99,33);
    m.ready();
    m.current().note(789,113,391);
    m.current().note(723,177,395);
    assert(m.entry.linearFrame==350&&m.play.linearFrame==395);
    m.current().region(801,234);
    m.current().heaps[2].note(51,38);
    m.current().heaps[2].note(55,21);
    assert(m.entry.linear.value()==111&&m.entry.vram.value()==80&&m.entry.count==1);
    assert(m.play.linear.value()==723&&m.play.vram.value()==113&&m.play.count==2);
    assert(m.play.application.value()==801&&m.play.libc.value()==234&&m.play.appCount==1);
    assert(m.play.heaps[2].free.value()==51&&m.play.heaps[2].largest.value()==21);
    m.start(72);
    assert(!m.entry.linearFrame&&!m.play.linearFrame);
    assert(!m.running&&m.zone==72&&!m.entry.count&&!m.play.appCount);
    assert(m.entry.linear.value()==UINT32_MAX&&m.play.heaps[2].free.value()==UINT32_MAX);
    m.ready();
    m.current().note(900,1);
    assert(m.play.linear.value()==900&&m.play.vram.value()==1&&m.play.heaps[2].count==0);
    std::puts("PASS independent loading and play minima, fragmentation, absent metrics and case reset");
}
