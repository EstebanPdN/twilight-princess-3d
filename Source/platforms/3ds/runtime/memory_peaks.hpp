#pragma once

#include <cstdint>
#include <cstdio>

// How close each memory budget of the application region came to its end
// since the start: the lowest free figure of every allocator that has a fixed
// size. memory_budget.hpp is sized from these lines.
namespace dusk::native::memory_peaks {

// Lowest and highest value seen. One writer: the frame loop reads everything
// between two pictures.
struct Lowest {
    std::uint32_t lowest{UINT32_MAX};
    void note(std::uint32_t value) { if (value < lowest) lowest = value; }
    std::uint32_t value() const { return lowest; }
};
struct Highest {
    std::uint32_t highest{};
    void note(std::uint32_t value) { if (value > highest) highest = value; }
};

#if defined(DUSK_GAME_DIAGNOSTICS)
// Each measurement belongs to either entry (including the preceding
// scene's retirement) or the new room's play window. Boot-wide lows stay
// independent. Snapshot the largest available block as well as total bytes.
struct CaseMemory {
    struct Heap {
        Lowest free,largest;
        unsigned count{};
        void note(unsigned total,unsigned block){free.note(total);largest.note(block);++count;}
    };
    struct Window {
        Heap heaps[7]{};
        Lowest linear,vram,application,libc;
        unsigned count{},appCount{};
        std::uint64_t linearFrame{};
        void note(unsigned ram,unsigned video,std::uint64_t frame=0){
            if(ram<linear.value())linearFrame=frame;
            linear.note(ram);vram.note(video);++count;
        }
        void region(unsigned available,unsigned heap){
            application.note(available);libc.note(heap);++appCount;
        }
    };
    Window entry{},play{};
    unsigned zone{};
    bool running{};
    Window& current(){return running?play:entry;}
    void start(unsigned id){*this={};zone=id;}
    void ready(){running=true;}
};
void beginCase(unsigned zone);
void beginPlay();
#endif

// The frame loop, between two pictures: every 30 pictures, or every picture
// with the SD switch memory-peaks.txt (an audit run: reading every free list
// takes time, so its pictures are not for timing).
//
// The game's heaps are read between pictures on purpose. An actor is built in
// a heap that first takes the whole largest free block and gives back what it
// did not use before the call returns: read at an allocation, every heap of
// the game would show nothing free. What that idiom does write is counted by
// the never-written figures instead.
void sample(std::uint64_t frame=0);
void setEveryPicture(bool on);
bool everyPicture();
// The "[memory peaks]" lines of a zone report and of a dump, followed by the
// "[memory census]" lines (writeCensus).
void write(std::FILE* file);
// Who holds the libc and linear memory now, and the ARAM stand-in's use by
// heap (memory_census_ctru.cpp; Tools/3ds/memory_census.py reads it).
void writeCensus(std::FILE* file);
// While set, write() leaves the census out: the benchmark capture's [state]
// goes into a fixed 32 KiB buffer and must not stall on the heap scan.
void skipCensus(bool on);
// Log the sampled low-water marks for every heap.
void log();
}
