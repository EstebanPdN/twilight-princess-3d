#include "../runtime/layout_lookup.hpp"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <vector>
using namespace dusk::native::layout_lookup;
static void reset(unsigned mode){
    totals.mode=mode;
    totals.blocks=totals.requests=totals.hits=totals.reused=totals.checked=totals.different=totals.unresolved=0;
}
int main(){
    static_assert(sizeof(Window)<=720);
    int image{},face{},arc{},a{},b{},other{},otherArc{};
    unsigned calls=0;
    const auto first=[&]()->void*{++calls;return &image;};
    const auto second=[&]()->void*{++calls;return &face;};
    for(unsigned mode:{3u,0u,1u,2u}){
        calls=0;reset(mode);
        {
            Window w;
            // Separate resource tables and types, including identical IDs.
            for(unsigned i=0;i<100;++i){
                assert(w.read<true>(&arc,&a,2,3,first)==&image);
                assert(w.read<false>(&arc,&b,2,2,second)==&face);
            }
            assert(calls==(mode==1?2u:200u));
            const unsigned start=calls;
            assert(w.read<true>(&otherArc,&a,2,3,second)==&face);
            assert(w.read<true>(&arc,&other,2,3,second)==&face);
            assert(w.read<true>(&arc,&a,2,4,second)==&face);
            assert(w.read<true>(nullptr,&a,2,3,second)==&face);
            assert(w.read<true>(&arc,nullptr,2,3,second)==&face);
            assert(w.read<true>(&arc,&a,64,2,second)==&face);
            assert(w.read<false>(&arc,&b,8,3,first)==&image);
            assert(calls==start+7);
        }
        assert(totals.blocks==(mode==3?0u:1u));
        assert(totals.requests==(mode==3?0u:200u));
        assert(totals.reused==(mode==1?198u:0u));
        assert(totals.checked==(mode==2?198u:0u));
        assert(totals.different==0);
        Window next;
        assert(next.read<true>(&arc,&a,2,3,second)==&face);
    }
    reset(1);
    {
        Window w;
        const auto unresolved=[]()->void*{return nullptr;};
        assert(!w.read<true>(&arc,&a,63,2,unresolved));
        assert(w.read<true>(&arc,&a,63,2,first)==&image);
        assert(w.read<true>(&arc,&a,63,2,unresolved)==&image);
        assert(w.read<false>(&arc,&b,7,3,second)==&face);
    }
    assert(totals.unresolved==1&&totals.hits==1);
    reset(2);
    {
        Window w;
        assert(w.read<true>(&arc,&a,1,2,first)==&image);
        // Verification always supplies the live pointer, then abandons
        // reuse for the rest of this material block after a difference.
        assert(w.read<true>(&arc,&a,1,2,second)==&face);
        assert(w.read<true>(&arc,&a,1,2,first)==&image);
    }
    assert(totals.checked==1&&totals.different==1);
    reset(1);
    std::vector<std::thread> parallel;
    for(unsigned thread=0;thread<4;++thread)parallel.emplace_back([&]{
        int own{};
        for(unsigned k=0;k<2048;++k){
            unsigned n=0;Window here;
            const auto load=[&]()->void*{++n;return &own;};
            for(unsigned i=0;i<77;++i)assert(here.read<true>(&arc,&a,i%21,3,load)==&own);
            assert(n==21);
        }
    });
    for(auto& t:parallel)t.join();
    assert(totals.blocks==8192&&totals.requests==8192*77&&totals.reused==8192*56);
    std::puts("PASS layout lookups: archive, block, namespace, fallback, disagreement, four readers");
}
