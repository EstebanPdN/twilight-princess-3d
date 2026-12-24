#pragma once
#include <atomic>
#include <cstdint>

namespace dusk::native {
// The completion callback belongs to GSP's event thread unless a paced
// presentation deferred the swap to the game thread. Both paths publish
// only atomic words. Never wait in a callback. A request is not a proof of
// LCD scan-out: retain the previous pending bit at each request as well.
struct TopSwaps {
    struct Slot {
        std::atomic<std::uint32_t> frame{}, vblank{}, tickLow{}, pending{};
    };
    struct Mark { std::uint32_t vblank{},tickLow{},pending{}; };
    struct Interval { std::int32_t vblanks{-1}, microseconds{-1}, previousPending{-1}; };
    Slot slots[4]{};
    std::atomic<std::uint32_t> armed{};
    void arm(std::uint32_t frame) { armed.store(frame,std::memory_order_release); }
    void publish(std::uint32_t vblank,std::uint32_t tickLow,bool pending) {
        auto frame=armed.exchange(0,std::memory_order_acquire);
        if(!frame)return;
        Slot& slot=slots[frame%4];
        slot.frame.store(0,std::memory_order_release);
        slot.vblank.store(vblank,std::memory_order_relaxed);
        slot.tickLow.store(tickLow,std::memory_order_relaxed);
        slot.pending.store(unsigned(pending),std::memory_order_relaxed);
        slot.frame.store(frame,std::memory_order_release);
    }
    bool read(std::uint32_t frame,Mark& out)const {
        if(!frame)return false;
        const Slot& slot=slots[frame%4];
        if(slot.frame.load(std::memory_order_acquire)!=frame)return false;
        out={slot.vblank.load(std::memory_order_relaxed),slot.tickLow.load(std::memory_order_relaxed),
             slot.pending.load(std::memory_order_relaxed)};
        return slot.frame.load(std::memory_order_acquire)==frame;
    }
    // At submission N the preceding frame is already drained, including
    // its completion callback. Label the interval N-2 -> N-1 explicitly.
    Interval prior(std::uint32_t n,std::uint64_t frequency)const{
        Mark a,b;
        if(n<3 || !frequency || !read(n-2,a) || !read(n-1,b))return {};
        const auto blanks=std::uint32_t(b.vblank-a.vblank);
        const auto ticks=std::uint32_t(b.tickLow-a.tickLow);
        if(blanks>600 || ticks>frequency*10)return {};
        return {std::int32_t(blanks),std::int32_t((std::uint64_t(ticks)*1000000+frequency/2)/frequency),
                std::int32_t(b.pending)};
    }
};
inline TopSwaps topSwaps;
}
