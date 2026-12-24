#ifndef C_MATH_H
#define C_MATH_H

#include "JSystem/JMath/JMATrigonometric.h"
#if TARGET_PC
#include "angle_utils.h"
#endif

#ifndef __MWERKS__
#include <limits>
#ifndef FLT_MAX
#define FLT_MAX std::numeric_limits<float>::max()
#endif
#endif

s16 cM_rad2s(float rad);
u16 U_GetAtanTable(float, float);
s16 cM_atan2s(float y, float x);
float cM_atan2f(float y, float x);
void cM_initRnd(int, int, int);
float cM_rnd();
float cM_rndF(float);
float cM_rndFX(float);
void cM_initRnd2(int, int, int);
#if defined(DUSK_TARGET_3DS)
// Native New 3DS: the six generator states (cM_rnd, then cM_rnd2), for the
// logic state probe (f_pc_manager.cpp).
void cM_rndState(int o_state[6]);
// i_count results of cM_rndF(max) + add, drawn one after another.
void cM_rndFList(float* o_list, int i_count, float max, float add);
// The second, third and fourth of the next four numbers of cM_rnd(), i_count
// times: a caller that has no use for the first one. Numbers touch no memory, so
// 64 bytes at i_ahead, one i_step further each time, are read ahead meanwhile.
void cM_rndFours(float (*o_list)[3], int i_count, const void* i_ahead, int i_step);
// The table cM_atan2s reads: entry i is the angle of i / 1024.
const u16* cM_atanTable();
#endif
float cM_rnd2();
float cM_rndF2(float);
float cM_rndFX2(float);

inline f32 cM_scos(s16 x) {
    return JMASCos(x);
}

inline f32 cM_ssin(s16 x) {
    return JMASSin(x);
}

inline s16 cM_deg2s(f32 deg) {
#if TARGET_PC
    return cAngle_degreeToS16(deg);
#else
    return deg * 182.04445f;
#endif
}

inline s16 i_cM_deg2s(f32 deg) {
    return deg;
}

inline f32 cM_fcos(f32 x) {
    return JMASCos(cM_rad2s(x));
}

inline f32 cM_fsin(f32 x) {
    return JMASSin(cM_rad2s(x));
}

inline f32 cM_sht2d(f32 v) {
    return v * 0.005493164f;
}

inline f32 cM_s2rad(s16 x) {
    return x * 9.58738e-05f;
}

#endif /* C_MATH_H */
