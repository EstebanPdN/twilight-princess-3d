#pragma once
#include <atomic>
#include <array>
#include <cstdint>

namespace dusk::native::movie {
// One slot per DSP block, including the three that can be in flight. The
// producer overwrites its own current slot each subframe. Only a matching
// DONE count can select a completed block. No pointers cross the ring.
struct DeviceTimeline {
    struct Slot {
        std::atomic<unsigned> turned{},frame{};
    };
    std::array<Slot,8> slots{};
    unsigned compared{},missing{},pending{},soundAhead{},videoAhead{};
    void publish(unsigned filling,unsigned frame){
        auto& slot=slots[filling%slots.size()];
        slot.turned.store(0,std::memory_order_release);
        slot.frame.store(frame,std::memory_order_release);
        slot.turned.store(filling+1,std::memory_order_release);
    }
    void observe(unsigned completed,unsigned displayed,bool swapped){
        if(!swapped){++pending;return;}
        auto& slot=slots[(completed-1)%slots.size()];
        if(!completed||slot.turned.load(std::memory_order_acquire)!=completed){++missing;return;}
        const auto frame=slot.frame.load(std::memory_order_acquire);
        if(slot.turned.load(std::memory_order_acquire)!=completed){++missing;return;}
        ++compared;
        if(frame>displayed && frame-displayed>soundAhead)soundAhead=frame-displayed;
        if(frame<displayed && displayed-frame>videoAhead)videoAhead=displayed-frame;
    }
};

// Do not skip a video frame or run a game tick early. If a second image is
// already due, let the ordinary logic clock select the next refresh instead
// of imposing another two-refresh minimum. Clear on each video draw.
struct MovieDeadline {
    bool ready{};
    unsigned adjustments{};
    void update(unsigned shown,unsigned audio,unsigned count,bool available){
        ready=shown<count && shown+1<count && audio>shown && available;
    }
    unsigned interval(unsigned requested){
        if(!ready||requested!=2)return requested;
        ready=false;++adjustments;return 1;
    }
};
}
