#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include "free_reserve.hpp"

namespace dusk::pica {
// Reclaim only long-idle bindings behind the curtain. An instance touched
// on or after the first held picture is protected, even in a long transition.
// Unsigned time differences tolerate the picture counter wrapping.
struct TransitionTrim {
    static constexpr unsigned ageLimit=90;
    // The console lost just over 6 MiB between the previous play window
    // and the first large round of asset preparation. Allow 6.5 MiB of
    // overlap above the linear reserve. This cannot predict all loads.
    static constexpr unsigned overlap=13u<<19;
    bool requested{},enabled{},held{},trimmed{},selective{};
    unsigned start{},entries{},pressured{},removed{};
    unsigned collectFrame{},freeBefore{},expected{};
    bool pending{};
    static unsigned need(unsigned free,unsigned total){
        if(!total||free>total)return 0;
        const auto reserve=std::uint64_t(freeReserve(total))+overlap;
        return free<reserve?unsigned(reserve-free):0;
    }
    unsigned threshold(unsigned now,bool loading,unsigned free,unsigned total) {
        if(!loading){held=false;return 0;}
        if(!held){start=now;held=true;trimmed=false;++entries;}
        const unsigned age=now-start;
        if(trimmed || age>=ageLimit || !total || free>total)return 0;
        if(!need(free,total))return 0;
        trimmed=true;
        ++pressured;
        return enabled?ageLimit:0;
    }
};

// Retiring an individual binding of a shared bank releases no GPU
// storage. Rank only complete banks whose youngest binding is stale.
// Among single-use banks prefer fewer reloads, then the older bank.
struct BankTrimPlan {
    struct Candidate {unsigned slot{},bytes{},age{},references{};};
    std::array<Candidate,128> banks{};
    unsigned used{},selected{},forecast{};
    void offer(unsigned slot,unsigned bytes,unsigned age,unsigned references,unsigned found){
        if(used>=banks.size()||!references||references!=found||!bytes||age<TransitionTrim::ageLimit)return;
        banks[used++]={slot,bytes,age,references};
    }
    void choose(unsigned need){
        std::sort(banks.begin(),banks.begin()+used,[](Candidate a,Candidate b){
            if((a.references==1)!=(b.references==1))return a.references==1;
            if(a.bytes!=b.bytes)return a.bytes>b.bytes;
            if(a.age!=b.age)return a.age>b.age;
            return a.slot<b.slot;
        });
        selected=forecast=0;
        while(forecast<need&&selected<used)forecast+=banks[selected++].bytes;
    }
};
}
