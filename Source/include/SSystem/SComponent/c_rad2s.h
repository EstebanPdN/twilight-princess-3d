#ifndef C_RAD2S_H
#define C_RAD2S_H

// Native New 3DS: cM_rad2s (c_math.cpp) without libm's fmod. The original takes the radians modulo
// 2 pi in double, multiplies by 0x8000 / pi, drops the fraction and keeps 16 bits. Whole turns only
// change the bits above those 16, so the product alone gives the same angle, unless it lies so near
// a whole number that the rounding of either way could decide: those few go the original way.
// native_math_exhaustive_test.cpp compares both on every float below 2^20.
#include <cstdint>
#include <cstring>

// The angle of `rad` (its bits: `word`) in 16.16 fixed point, rounded to the nearest. |rad| < 2^20.
static inline uint32_t cM_radTurn(float rad) {
    // 1.5 * 2^52 leaves the sum's units in the low word of the double, in two's complement.
    // (Not M_PI: global.h makes it a float where <cmath> comes later.)
    const double sum = (double)rad * (65536.0 * (0x8000 / 3.14159265358979323846)) + 6755399441055744.0;
    uint64_t bits;
    std::memcpy(&bits, &sum, sizeof(bits));
    return (uint32_t)bits;
}
// Whether the fraction is clear of a whole number by more than the error of the two roundings.
static inline bool cM_radTurnClear(uint32_t turn) {
    return ((turn + 2) & 0xffff) >= 4;
}
static inline bool cM_rad2sQuick(float rad, int16_t* o_angle) {
    uint32_t word;
    std::memcpy(&word, &rad, sizeof(word));
    if ((word & 0x7fffffff) >= 0x49800000) {  // 2^20, infinities and NaN
        return false;
    }
    const uint32_t turn = cM_radTurn(rad);
    if (!cM_radTurnClear(turn)) {
        return false;
    }
    // The original drops the fraction toward zero.
    *o_angle = (int16_t)((turn >> 16) + (word >> 31));
    return true;
}

#endif /* C_RAD2S_H */
