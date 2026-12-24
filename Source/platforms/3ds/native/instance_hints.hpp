#pragma once
#include <array>
#include <cstdint>
#include <span>

namespace dusk::pica::instance_hints {
// Which slot of a fixed array holds a model instance, without walking it.
// Owner thread. A set is eight places, half a line of the processor's cache:
// one read answers a search. One place for each of 256 buckets,
// the first form, missed a quarter of them in Ordon (760,112 of 1,006,062
// found), and every miss walked up to 512 slots of 28 or 48 bytes.
// A place names a slot and never the instance's own memory: it counts only
// while that slot holds the very address asked for, so places left behind and
// an address used again by another actor go through the same input, identity
// and revision checks as before.
// remember() must know of every instance that takes a slot. Then "not here" is
// the answer too, but in a set that had a ninth live instance once (spilled).
// Diagnostic builds set `requested` (DLINSTANCE at the end of the run) and take
// instance-index.txt: 0 the walk alone, 1 use, 2 both and compare.
struct Trial {
    bool requested{};
    unsigned mode{1},lookups{},hits{},checked{},wrong{};
    std::uint64_t skipped{};
};
inline Trial trial;

class Index {
public:
    // The slot of `active` that holds `key`, or null. id(slot): what it holds.
    template<class T,class Id>
    T* find(std::span<T> active,const void* key,Id id)const{
        if(!key)return nullptr;
        ++trial.lookups;
        const auto at=place(key);
        T* found=nullptr;
        if(trial.mode)for(const unsigned v:sets[at.set]){
            if(!v)break; // Filled in order and never emptied.
            const unsigned n=(v&slotMask)-1;
            if(v>>slotBits==at.tag&&n<active.size()&&id(active[n])==key){found=&active[n];++trial.hits;break;}
        }
        if(trial.mode==1&&(found||!(spilled[at.set>>5]>>(at.set&31)&1u)))return found;
        for(auto& slot:active)if(id(slot)==key){
            if(trial.mode==2){
                ++trial.checked;
                if(found)trial.skipped+=unsigned(&slot-active.data())+1;
                if(found?found!=&slot:!(spilled[at.set>>5]>>(at.set&31)&1u))++trial.wrong;
            }
            return &slot;
        }
        if(found)++trial.wrong;
        return nullptr;
    }
    // Slot n of `active` holds `key` from now on.
    template<class T,class Id>
    void remember(std::span<T> active,const void* key,unsigned n,Id id){
        if(!key||n>=slotMask)return;
        const auto at=place(key);const auto mine=std::uint16_t((n+1)|at.tag<<slotBits);
        for(auto& v:sets[at.set])if(!v||v==mine||left(active,v,at.set,id)){v=mine;return;}
        spilled[at.set>>5]|=1u<<(at.set&31);
    }
private:
    static constexpr unsigned slotBits=10,slotMask=(1u<<slotBits)-1;
    struct Place {unsigned set,tag;};
    static Place place(const void* key){
        const auto h=std::uint32_t(reinterpret_cast<std::uintptr_t>(key)>>2)*2654435769u;
        return {h>>25,h>>19&63u};
    }
    // No instance of this set and tag is in the slot the place names any more.
    template<class T,class Id>
    static bool left(std::span<T> active,unsigned v,unsigned set,Id id){
        const unsigned n=(v&slotMask)-1;
        const void* now=n<active.size()?id(active[n]):nullptr;
        if(!now)return true;
        const auto at=place(now);
        return at.set!=set||at.tag!=v>>slotBits;
    }
    std::array<std::array<std::uint16_t,8>,128> sets{}; // slot+1, tag above slotBits; 0: empty.
    std::array<std::uint32_t,4> spilled{};
};
static_assert(sizeof(Index)==2064);
}
