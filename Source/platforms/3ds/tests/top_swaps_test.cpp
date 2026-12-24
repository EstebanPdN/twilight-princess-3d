#include "top_swaps.hpp"
#include <cassert>
#include <cstdio>

int main(){
    dusk::native::TopSwaps s;
    assert(s.prior(2,1000000).vblanks==-1);
    s.arm(1);s.publish(UINT32_MAX,UINT32_MAX-19999,false);
    s.arm(2);s.publish(1,13400,false);
    s.publish(6,50000,true); // no second request for the same frame
    const auto regular=s.prior(3,1000000);
    assert(regular.vblanks==2 && regular.microseconds==33400 && !regular.previousPending);
    s.arm(3);s.publish(4,63400,true);
    assert(s.prior(4,1000000).previousPending==1 && s.prior(4,1000000).vblanks==3);
    s.arm(4); // missing callback
    s.arm(5);s.publish(8,130000,false);
    assert(s.prior(6,1000000).vblanks==-1 && s.prior(3,1000000).vblanks==-1);
    s.arm(6);s.publish(8,134000,false);
    assert(s.prior(7,1000000).vblanks==0);
    s.arm(7);s.publish(618,140000,false);
    assert(s.prior(8,1000000).vblanks==-1);
    puts("PASS swap requests: overlap, skips, missing callbacks, duplicate requests, counter wrap");
}
