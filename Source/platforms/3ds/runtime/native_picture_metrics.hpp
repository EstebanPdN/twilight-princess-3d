#pragma once
#include "core_idle.hpp"
#include "top_swaps.hpp"
#include <algorithm>
#include <cstdint>

namespace dusk::native {
// Diagnostic row, stored in RAM until the zone is exported. Unavailable
// core samples use -1. The audio core has a separate service time budget.
struct NativePictureMetrics {
    std::uint32_t triangles{}, meshBytes{}, textureBytes{}, linearFree{};
    std::uint32_t queueWaitUs{}, queueTakeoverUs{}, queueSyncs{}, workerRecords{}, gameRecords{};
    std::uint32_t omitted{}, pending{}, deferred{};
    std::uint32_t banksOpened{},bankBytes{},bankPrepareUs{},bankUploadUs{};
    std::uint32_t audioSubmitted{},audioCompleted{},audioUnderruns{};
    TopSwaps::Interval priorSwap{};
    std::uint32_t wallUs{};
    std::int32_t busyUs[3]{-1,-1,-1};
    // Parts of the PICA's idle time: before the picture's first job, before
    // its closing jobs (gpu_sync.hpp GpuFrameTelemetry).
    std::uint32_t gpuIdleFirstUs{},gpuIdleLastUs{};
    // From the picture's begin to its first draw and its first list.
    std::uint32_t firstDrawUs{},firstListUs{};
};

// Called after the drawing worker joins. A counter wrap is an unsigned
// subtraction. Ignore the first window and every change of the active mask.
struct BusyWindows {
    std::uint64_t last{};
    std::uint32_t previous[coreidle::maxCores]{};
    unsigned mask{};
    void observe(NativePictureMetrics& row, std::uint64_t now, const std::uint32_t* idle,
                 unsigned active, std::uint64_t frequency) {
        const auto us = [frequency](std::uint64_t ticks) {
            return std::uint32_t((ticks*1000000u + frequency/2)/frequency);
        };
        row.wallUs=0;
        for (auto& value:row.busyUs) value=-1;
        if (last && active && active==mask && now>last && frequency && now-last<=frequency*10) {
            const auto wall = now-last;
            row.wallUs=us(wall);
            constexpr unsigned cores[]{0,2,3};
            for (unsigned i=0;i<3;++i) {
                const unsigned c=cores[i];
                if (!(active & (1u<<c))) continue;
                const auto units=std::uint32_t(idle[c]-previous[c]);
                const auto idleTicks=std::uint64_t(units)<<coreidle::unitShift;
                // Publication can straddle the two reads by a few ticks.
                // A larger excess invalidates the window instead of earning
                // a zero-cost picture.
                if (idleTicks<=wall+coreidle::gapTicks)
                    row.busyUs[i]=std::int32_t(us(wall-std::min(wall,idleTicks)));
            }
        }
        last=now;
        mask=active;
        for (unsigned c=0;c<coreidle::maxCores;++c) previous[c]=idle[c];
    }
};
}
