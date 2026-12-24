#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include "native_bloom.hpp" // BloomSettings, the taps
namespace dusk::native {
// Only while the main framebuffer is the active target. False: nothing drawn.
// With the second-core worker the pass is a queued job once its surfaces
// exist (gx_worker_sync.hpp gxJobBloom): true then means it was queued.
bool drawGxBloom(const BloomSettings&);
// The queued pass, run by the thread that draws (gx_command_draw.cpp).
void runGxBloomJob(const void* arguments,std::size_t bytes);
// drawGxBloom may queue (SD switch gx-bloom-job-off.txt); passes queued and
// queued passes that drew nothing.
void setGxBloomJobs(bool on);
void gxBloomJobStatistics(std::uint64_t& queued,std::uint64_t& failed);
}
