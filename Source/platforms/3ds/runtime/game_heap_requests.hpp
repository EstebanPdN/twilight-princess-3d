#pragma once
#include <atomic>
#include <cstdint>

namespace dusk::native {
// Count requests, not successful block sizes. An unsuccessful large request
// must remain visible even when the game continues with a smaller asset.
// The observed heap lives for the entire boot. No object is dereferenced.
struct GameHeapRequests {
    std::atomic<const void*> target{};
    std::atomic<std::uint32_t> alloc{},resize{},adaptiveChild{},fixedChild{};
    static void raisePeak(std::atomic<std::uint32_t>& maximum,std::uint32_t bytes) noexcept {
        auto seen=maximum.load(std::memory_order_relaxed);
        while(bytes>seen && !maximum.compare_exchange_weak(seen,bytes,std::memory_order_relaxed)){}
    }
    void observe(const void* heap,std::uint32_t bytes,bool resizing) noexcept {
        if(!heap || target.load(std::memory_order_relaxed)!=heap)return;
        raisePeak(resizing?resize:alloc,bytes);
    }
    // A child requested with -1 takes the largest available block and may
    // shrink later. Track that separately from fixed-size child requests.
    // Direct non-child allocations remain visible in alloc.
    void child(const void* heap,std::uint32_t bytes,bool adaptive) noexcept {
        if(!heap || target.load(std::memory_order_relaxed)!=heap)return;
        raisePeak(adaptive?adaptiveChild:fixedChild,bytes);
    }
};
#if defined(DUSK_GAME_DIAGNOSTICS)
inline GameHeapRequests gameRequests;
#endif
}
