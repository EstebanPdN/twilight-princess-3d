#pragma once
// Shared by the programs Tools/3ds/test_repeated_work.py builds (repeated_work_*_test.cpp): work the
// game thread no longer repeats, against the same text as the original does it. The runner cuts the
// game's functions into cut_*.inc; a program holds a function twice, in namespace `original`
// without DUSK_TARGET_3DS and in `console` with it, or against a plain model of the old way.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <vector>

using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using s16 = std::int16_t;
using s32 = std::int32_t;
using f32 = float;
#define ARRAY_SIZEU(o) (sizeof(o) / sizeof(o[0]))

namespace {
int failures = 0;

void expect(bool good, const char* what, unsigned long long seed, long long a = 0, long long b = 0) {
    if (!good && ++failures <= 10) {
        std::printf("DIFFERENT %s seed=%llu values=%lld %lld\n", what, seed, a, b);
    }
}

struct Random {
    std::uint64_t s;
    explicit Random(std::uint64_t seed) : s(seed * 0x9e3779b97f4a7c15ull + 0x1234567) {}
    std::uint64_t next() {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        return s;
    }
    unsigned below(unsigned n) { return unsigned(next() % n); }
};

int finish() {
    if (failures) std::printf("%d differences\n", failures);
    return failures ? 1 : 0;
}
}  // namespace
