#pragma once
// What the game's core spends its cycles on, asked with cpu-events.txt in a
// test image whose permissions name ControlPerformanceCounter.
// The ARM11 counts two events at a time beside its cycles, so
// the pairs take turns, one pair a picture: neighbouring pictures of one view
// give all of them. Read on the game thread at the end of each picture; every
// thread of the core is counted.
// "DLCPU frame pair pictures cycles first second", sums in thousands, one
// line a pair every 160 pictures.
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
#include <3ds.h>
#include <array>
#include <cstdint>
#include <cstdio>
extern "C" void OSReport(const char*, ...);
namespace dusk::native {
struct CpuEvents {
    struct Pair { PerfCounterEvent first, second; const char* name; };
    static constexpr std::array<Pair, 8> pairs{{
        {PERFCOUNTEREVT_CORE_INST_EXECUTED, PERFCOUNTEREVT_CORE_FOLDED_INST_EXECUTED, "instructions,folded"},
        {PERFCOUNTEREVT_CORE_STALL_BY_LACK_OF_INST, PERFCOUNTEREVT_CORE_INST_CACHE_MISS, "stall-fetch,icache-miss"},
        {PERFCOUNTEREVT_CORE_STALL_BY_DATA_HAZARD, PERFCOUNTEREVT_CORE_STALL_BY_LSU_FULL, "stall-data,stall-lsu"},
        {PERFCOUNTEREVT_CORE_DATA_CACHE_READ, PERFCOUNTEREVT_CORE_DATA_CACHE_READ_MISS, "read,read-miss"},
        {PERFCOUNTEREVT_CORE_DATA_CACHE_WRITE, PERFCOUNTEREVT_CORE_DATA_CACHE_WRITE_MISS, "write,write-miss"},
        {PERFCOUNTEREVT_CORE_INST_MICRO_TLB_MISS, PERFCOUNTEREVT_CORE_DATA_MICRO_TLB_MISS, "itlb-miss,dtlb-miss"},
        {PERFCOUNTEREVT_CORE_MAIN_TLB_MISS, PERFCOUNTEREVT_CORE_EXTERNAL_REQUEST, "main-tlb-miss,external"},
        {PERFCOUNTEREVT_CORE_BRANCH_INST, PERFCOUNTEREVT_CORE_BRANCH_MISS_PREDICTED, "branches,mispredicted"},
    }};
    struct Sum { unsigned pictures{}; std::uint64_t cycles{}, first{}, second{}; };
    std::array<Sum, pairs.size()> sums{};
    unsigned pair{}, pictures{};
    enum State : std::uint8_t { unasked, off, on } state{};

    static bool ask(std::uint64_t* out, PerfCounterOperation op, u32 a = 0, u64 b = 0) {
        u64 value = 0;
        const Result r = svcControlPerformanceCounter(&value, op, a, b);
        if (out) *out = value;
        return R_SUCCEEDED(r);
    }
    // The pair of the next picture, its counters at zero.
    bool arm() {
        constexpr u32 all = 1u << PERFCOUNTERREG_CORE_COUNT_REG_0 | 1u << PERFCOUNTERREG_CORE_COUNT_REG_1 |
                            1u << PERFCOUNTERREG_CORE_CYCLE_COUNTER;
        return ask(nullptr, PERFCOUNTEROP_SET_EVENT, PERFCOUNTERREG_CORE_COUNT_REG_0, pairs[pair].first) &&
               ask(nullptr, PERFCOUNTEROP_SET_EVENT, PERFCOUNTERREG_CORE_COUNT_REG_1, pairs[pair].second) &&
               ask(nullptr, PERFCOUNTEROP_RESET, all, all);
    }
    void begin() {
        state = off;
        auto* file = std::fopen("sdmc:/3ds/zeldatp/cpu-events.txt", "rb");
        if (!file) return;
        const bool asked = std::fgetc(file) == '1';
        std::fclose(file);
        if (!asked) return;
        u64 value = 0;
        const Result r = svcControlPerformanceCounter(&value, PERFCOUNTEROP_ENABLE, 0, 0);
        if (R_SUCCEEDED(r) && arm()) state = on;
        OSReport("Native CPU events: %s (%08lx)\n", state == on ? "counting on the game's core" : "not available",
                 static_cast<unsigned long>(r));
        for (unsigned n = 0; state == on && n < pairs.size(); ++n) OSReport("DLCPU_NAMES %u %s\n", n, pairs[n].name);
    }
    void picture(unsigned frame) {
        if (state == unasked) begin();
        if (state != on) return;
        std::uint64_t cycles = 0, first = 0, second = 0;
        const bool read = ask(&cycles, PERFCOUNTEROP_GET_VALUE, PERFCOUNTERREG_CORE_CYCLE_COUNTER) &&
                          ask(&first, PERFCOUNTEROP_GET_VALUE, PERFCOUNTERREG_CORE_COUNT_REG_0) &&
                          ask(&second, PERFCOUNTEROP_GET_VALUE, PERFCOUNTERREG_CORE_COUNT_REG_1);
        if (read) {
            Sum& s = sums[pair];
            ++s.pictures; s.cycles += cycles; s.first += first; s.second += second;
        }
        if (++pictures % 160 == 0) report(frame);
        pair = (pair + 1) % pairs.size();
        if (!read || !arm()) {
            state = off;
            OSReport("Native CPU events: stopped at picture %u\n", frame);
        }
    }
    void report(unsigned frame) {
        for (unsigned n = 0; n < pairs.size(); ++n) {
            const Sum& s = sums[n];
            OSReport("DLCPU %u %u %u %lu %lu %lu\n", frame, n, s.pictures, static_cast<unsigned long>(s.cycles / 1000),
                     static_cast<unsigned long>(s.first / 1000), static_cast<unsigned long>(s.second / 1000));
        }
        sums = {};
    }
    // The counters are the kernel's: given back before the game leaves.
    void end() {
        if (state == on) ask(nullptr, PERFCOUNTEROP_DISABLE);
        state = off;
    }
};
inline CpuEvents cpuEvents{};
}
#endif
