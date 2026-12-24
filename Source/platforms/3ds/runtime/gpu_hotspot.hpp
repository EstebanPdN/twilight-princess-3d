#pragma once
// The PICA's hotspot profiler (3dbrew GPU/External_Registers, "Hotspot
// Profiling"): during a measurement, every interval of a fixed number of GPU
// cycles adds one to the counter of one pipeline stage, so the eight counters
// show which stage holds the GPU. Diagnostic builds only, and only when the
// A/B list asks for "hotspot" (dev_console.cpp).
//
// Registers, relative to 0x1EB00000 for GSPGPU_Write/ReadHWRegs:
//   0x400064 bit 0     enable (starts a measurement)
//   0x400068 0xFFFF     interval count; 0 runs until the result FIFO is read
//            0xFFFF0000 interval length - 1, in GPU cycles (268 MHz)
//   0x40006C           result FIFO, read four times: two u16 counters a word
//                      (array reads, vertex shader | primitive setup,
//                      rasteriser | texture reads, lighting | combiners,
//                      framebuffer operations; 3dbrew's educated guesses)
// Above 0xFFFF intervals the counters start again from zero, so the interval
// is long enough for a whole block (16384 cycles: 4 s).
//
// Safety: reading the GPU's register window blindly froze a New 3DS in
// Alpha 2 (application_dump_ctru.cpp). The result FIFO is therefore read only
// while a measurement this code started is running, which is 3dbrew's
// documented way to end a measurement with interval count 0, exactly four
// times, and never by any other path.
#include <3ds.h>
#include <cstdint>

namespace dusk::native::gpu_hotspot {
constexpr u32 enableRegister=0x400064,configRegister=0x400068,fifoRegister=0x40006C;
constexpr u32 intervalCycles=16384;
struct Profiler {
    bool running{};
    std::uint64_t startTick{};
    ::Result startResult{},configResult{};
    void start(){
        if(running)return;
        const u32 config=(intervalCycles-1)<<16; // interval count 0: until read
        const u32 enable=1;
        configResult=GSPGPU_WriteHWRegs(configRegister,&config,4);
        startResult=R_SUCCEEDED(configResult)?GSPGPU_WriteHWRegs(enableRegister,&enable,4):configResult;
        running=R_SUCCEEDED(startResult);
        startTick=svcGetSystemTick();
    }
    // Ends the measurement this object started. Without one, nothing is read.
    bool finish(u32 (&words)[4],::Result (&results)[4],std::uint64_t& ticks){
        if(!running)return false;
        running=false;
        ticks=svcGetSystemTick()-startTick;
        for(unsigned i=0;i<4;++i){words[i]=0;results[i]=GSPGPU_ReadHWRegs(fifoRegister,&words[i],4);}
        return true;
    }
};
inline Profiler profiler;
}
