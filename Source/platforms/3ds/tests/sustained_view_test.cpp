#include "sustained_view.hpp"
#include <cassert>
#include <cstdio>
int main(){
    using namespace dusk::native::route;
    SustainedView view;
    assert(view.worst()<0);
    for(int i=0;i<15;++i){
        view.add(YawBuckets::centre(5),i==3?1100:33,i==3?1094:27,32);
        view.add(YawBuckets::centre(6),45,38,42);
    }
    assert(view.worst()==6 && view.sectors[5].peak==1100);
    view.add(YawBuckets::centre(11),99,50,99);
    assert(view.worst()==6 && view.worst(1)==11);
    view.clear();
    assert(view.worst()==-1 && view.sectors[5].peak==0);
    for(int i=0;i<900;++i)view.add(0,33,20,21);
    assert(view.worst()==0 && view.sectors[0].valid==900 && view.sectors[0].median()==21);
    for(int i=0;i<64;++i)view.add(0,35,30+i%2,11);
    assert(view.sectors[0].median()==30.5f);
    for(int i=0;i<4;++i)view.add(6000,100,90,0);
    assert(view.worst()==0);
    std::puts("PASS yaw ranking: storage stall, median, sparse, wrapped, invalid and fixed camera");
}
