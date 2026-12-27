// Runs on 3DS/Azahar against the original portable mtxvec.c bodies compiled
// separately with the production command (only __3DS__ and symbol names differ).
// Non-NaN output bits must match; NaN classified only. Array probes also guard
// the words before/after the destination range.
#include <3ds.h>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <sys/stat.h>

using Mtx = float[3][4];
using ROMtx = float[4][3];
struct Vec { float x, y, z; };

extern "C" void C_MTXMultVec(const Mtx, const Vec*, Vec*);
extern "C" void C_MTXMultVecArray(const Mtx, const Vec*, Vec*, unsigned);
extern "C" void C_MTXMultVecSR(const Mtx, const Vec*, Vec*);
extern "C" void C_MTXMultVecArraySR(const Mtx, const Vec*, Vec*, unsigned);
extern "C" void C_MTXROMultVecArray(const ROMtx, const Vec*, Vec*, unsigned);
extern "C" void DuskMtxMultVecReference(const Mtx, const Vec*, Vec*);
extern "C" void DuskMtxMultVecArrayReference(const Mtx, const Vec*, Vec*, unsigned);
extern "C" void DuskMtxMultVecSRReference(const Mtx, const Vec*, Vec*);
extern "C" void DuskMtxMultVecArraySRReference(const Mtx, const Vec*, Vec*, unsigned);
extern "C" void DuskMtxROMultVecArrayReference(const ROMtx, const Vec*, Vec*, unsigned);
extern "C" void DuskMtxMultVecArm11(const Mtx, const Vec*, Vec*);
extern "C" void DuskMtxMultVecArrayArm11(const Mtx, const Vec*, Vec*, unsigned);
extern "C" void DuskMtxMultVecSRArm11(const Mtx, const Vec*, Vec*);
extern "C" void DuskMtxMultVecArraySRArm11(const Mtx, const Vec*, Vec*, unsigned);
extern "C" void DuskMtxROMultVecArrayArm11(const ROMtx, const Vec*, Vec*, unsigned);

extern "C" unsigned CheckVec3Abi(void*, const Mtx, const Vec*, Vec*);
extern "C" unsigned CheckVec4Abi(void*, const Mtx, const Vec*, Vec*, unsigned);

// Same callee-saved/sp/fpscr checks as mtx_concat_arm11_test.cpp, for a
// four-argument call. The count arrives on the stack (AAPCS 5th argument).
asm(R"(
.syntax unified
.arch armv6k
.fpu vfp
.arm
.section .text.CheckVec3Abi,"ax",%progbits
.balign 4
.global CheckVec3Abi
.type CheckVec3Abi,%function
CheckVec3Abi:
    push {r4-r11, lr}
    sub sp, sp, #4
    vpush {d8-d15}
    sub sp, sp, #8
    mov ip, r0
    mov r0, r1
    mov r1, r2
    mov r2, r3
    mov r3, sp
    str r3, [sp]
    vmrs r3, fpscr
    str r3, [sp, #4]
    .macro SEED_PAIR reg, lo, hi
    mov r3, #\lo
    mov lr, #\hi
    vmov \reg, r3, lr
    .endm
    SEED_PAIR d8, 8, 24
    SEED_PAIR d9, 9, 25
    SEED_PAIR d10, 10, 26
    SEED_PAIR d11, 11, 27
    SEED_PAIR d12, 12, 28
    SEED_PAIR d13, 13, 29
    SEED_PAIR d14, 14, 30
    SEED_PAIR d15, 15, 31
    .purgem SEED_PAIR
    mov r4, #0x44
    mov r5, #0x55
    mov r6, #0x66
    mov r7, #0x77
    mov r8, #0x88
    mov r9, #0x99
    mov r10, #0xaa
    mov r11, #0xbb
    blx ip
    mov r0, #0
    .macro CHECK_R reg, value
    cmp \reg, #\value
    orrne r0, r0, #1
    .endm
    CHECK_R r4, 0x44
    CHECK_R r5, 0x55
    CHECK_R r6, 0x66
    CHECK_R r7, 0x77
    CHECK_R r8, 0x88
    CHECK_R r9, 0x99
    CHECK_R r10, 0xaa
    CHECK_R r11, 0xbb
    .purgem CHECK_R
    .macro CHECK_PAIR reg, lo, hi
    vmov r1, r2, \reg
    cmp r1, #\lo
    orrne r0, r0, #2
    cmp r2, #\hi
    orrne r0, r0, #2
    .endm
    CHECK_PAIR d8, 8, 24
    CHECK_PAIR d9, 9, 25
    CHECK_PAIR d10, 10, 26
    CHECK_PAIR d11, 11, 27
    CHECK_PAIR d12, 12, 28
    CHECK_PAIR d13, 13, 29
    CHECK_PAIR d14, 14, 30
    CHECK_PAIR d15, 15, 31
    .purgem CHECK_PAIR
    ldr r1, [sp]
    cmp r1, sp
    orrne r0, r0, #4
    tst r1, #7
    orrne r0, r0, #4
    vmrs r1, fpscr
    ldr r2, [sp, #4]
    bic r1, r1, #0x9f
    bic r2, r2, #0x9f
    cmp r1, r2
    orrne r0, r0, #8
    add sp, sp, #8
    vpop {d8-d15}
    add sp, sp, #4
    pop {r4-r11, pc}
.size CheckVec3Abi, .-CheckVec3Abi
.previous

.section .text.CheckVec4Abi,"ax",%progbits
.balign 4
.global CheckVec4Abi
.type CheckVec4Abi,%function
CheckVec4Abi:
    push {r4-r11, lr}
    sub sp, sp, #4
    vpush {d8-d15}
    sub sp, sp, #16
    mov ip, r0
    mov r0, r1
    mov r1, r2
    mov r2, r3
    ldr r3, [sp, #120]
    str r3, [sp, #8]
    mov lr, sp
    str lr, [sp]
    vmrs lr, fpscr
    str lr, [sp, #4]
    .macro SEED_PAIR reg, lo, hi
    mov r3, #\lo
    mov lr, #\hi
    vmov \reg, r3, lr
    .endm
    SEED_PAIR d8, 8, 24
    SEED_PAIR d9, 9, 25
    SEED_PAIR d10, 10, 26
    SEED_PAIR d11, 11, 27
    SEED_PAIR d12, 12, 28
    SEED_PAIR d13, 13, 29
    SEED_PAIR d14, 14, 30
    SEED_PAIR d15, 15, 31
    .purgem SEED_PAIR
    mov r4, #0x44
    mov r5, #0x55
    mov r6, #0x66
    mov r7, #0x77
    mov r8, #0x88
    mov r9, #0x99
    mov r10, #0xaa
    mov r11, #0xbb
    ldr r3, [sp, #8]
    blx ip
    mov r0, #0
    .macro CHECK_R reg, value
    cmp \reg, #\value
    orrne r0, r0, #1
    .endm
    CHECK_R r4, 0x44
    CHECK_R r5, 0x55
    CHECK_R r6, 0x66
    CHECK_R r7, 0x77
    CHECK_R r8, 0x88
    CHECK_R r9, 0x99
    CHECK_R r10, 0xaa
    CHECK_R r11, 0xbb
    .purgem CHECK_R
    .macro CHECK_PAIR reg, lo, hi
    vmov r1, r2, \reg
    cmp r1, #\lo
    orrne r0, r0, #2
    cmp r2, #\hi
    orrne r0, r0, #2
    .endm
    CHECK_PAIR d8, 8, 24
    CHECK_PAIR d9, 9, 25
    CHECK_PAIR d10, 10, 26
    CHECK_PAIR d11, 11, 27
    CHECK_PAIR d12, 12, 28
    CHECK_PAIR d13, 13, 29
    CHECK_PAIR d14, 14, 30
    CHECK_PAIR d15, 15, 31
    .purgem CHECK_PAIR
    ldr r1, [sp]
    cmp r1, sp
    orrne r0, r0, #4
    tst r1, #7
    orrne r0, r0, #4
    vmrs r1, fpscr
    ldr r2, [sp, #4]
    bic r1, r1, #0x9f
    bic r2, r2, #0x9f
    cmp r1, r2
    orrne r0, r0, #8
    add sp, sp, #16
    vpop {d8-d15}
    add sp, sp, #4
    pop {r4-r11, pc}
.size CheckVec4Abi, .-CheckVec4Abi
.previous
)");

static std::uint32_t seed = 0x6d2f91a3u;
static unsigned comparisons;
static std::uint32_t randomWord() {
    seed = seed * 1664525u + 1013904223u;
    return seed;
}
static bool nanBits(std::uint32_t value) { return (value & 0x7fffffffu) > 0x7f800000u; }
static float randomFloat() {
    constexpr std::uint32_t edge[]{
        0, 0x80000000, 1, 0x80000001, 0x007fffff, 0x807fffff,
        0x00800000, 0x80800000, 0x3f800000, 0xbf800000,
        0x3f800001, 0xbf800001, 0x7f7fffff, 0xff7fffff,
        0x7f800000, 0xff800000, 0x7fc00001, 0xffc12345, 0x7f800001
    };
    const auto word = randomWord();
    if ((word & 7u) == 0) return std::bit_cast<float>(edge[(word >> 3) % (sizeof(edge) / sizeof(edge[0]))]);
    if ((word & 7u) == 1) return float(int(word >> 8) % 65535 - 32767) / 256.0f;
    return std::bit_cast<float>(randomWord());
}
static bool sameWord(std::uint32_t expected, std::uint32_t actual) {
    return expected == actual || (nanBits(expected) && nanBits(actual));
}
static void fill(float* values, unsigned count) {
    for (unsigned i = 0; i < count; ++i) values[i] = randomFloat();
}
static bool checkSingle(void* function, void (*reference)(const Mtx, const Vec*, Vec*), bool useAbi) {
    alignas(8) float matrix[12], source[3];
    fill(matrix, 12);
    fill(source, 3);
    const Vec src{source[0], source[1], source[2]};
    alignas(8) Vec expected{}, actual{};
    reference(reinterpret_cast<const Mtx&>(matrix), &src, &expected);
    if (useAbi) {
        const auto abi = CheckVec3Abi(function, reinterpret_cast<const Mtx&>(matrix), &src, &actual);
        if (abi) { std::printf("single ABI failure mask=%u\n", abi); return false; }
    } else {
        reinterpret_cast<void (*)(const Mtx, const Vec*, Vec*)>(function)(
            reinterpret_cast<const Mtx&>(matrix), &src, &actual);
    }
    const auto* e = reinterpret_cast<const std::uint32_t*>(&expected);
    const auto* v = reinterpret_cast<const std::uint32_t*>(&actual);
    for (unsigned i = 0; i < 3; ++i) if (!sameWord(e[i], v[i])) {
        std::printf("single mismatch word=%u expected=%08lx actual=%08lx\n", i,
                    static_cast<unsigned long>(e[i]), static_cast<unsigned long>(v[i]));
        return false;
    }
    ++comparisons;
    return true;
}
using ArrayFn = void (*)(const void*, const Vec*, Vec*, unsigned);
static bool checkArray(void* function, void* reference, unsigned count, bool inPlace, bool useAbi) {
    alignas(8) float matrix[12];
    fill(matrix, 12);
    struct Guarded { std::uint32_t guard[4]; Vec values[16]; std::uint32_t tail[4]; } input{}, expected{}, actual{};
    for (auto& g : input.guard) g = randomWord();
    for (auto& g : input.tail) g = randomWord();
    for (unsigned i = 0; i < 4; ++i) {
        expected.guard[i] = actual.guard[i] = input.guard[i];
        expected.tail[i] = actual.tail[i] = input.tail[i];
    }
    for (auto& v : input.values) { v.x = randomFloat(); v.y = randomFloat(); v.z = randomFloat(); }
    const auto bytes = (sizeof(Vec) * count);
    // Expected: reference writes only the requested destination range.
    if (inPlace) {
        std::memcpy(expected.values, input.values, bytes);
        reinterpret_cast<ArrayFn>(reference)(matrix, expected.values, expected.values, count);
    } else {
        reinterpret_cast<ArrayFn>(reference)(matrix, input.values, expected.values, count);
    }
    if (inPlace) {
        std::memcpy(actual.values, input.values, bytes);
        if (useAbi) {
            const auto abi = CheckVec4Abi(function, reinterpret_cast<const Mtx&>(matrix),
                                          actual.values, actual.values, count);
            if (abi) { std::printf("array ABI failure mask=%u\n", abi); return false; }
        } else {
            reinterpret_cast<ArrayFn>(function)(matrix, actual.values, actual.values, count);
        }
    } else {
        if (useAbi) {
            const auto abi = CheckVec4Abi(function, reinterpret_cast<const Mtx&>(matrix),
                                          input.values, actual.values, count);
            if (abi) { std::printf("array ABI failure mask=%u\n", abi); return false; }
        } else {
            reinterpret_cast<ArrayFn>(function)(matrix, input.values, actual.values, count);
        }
    }
    const auto* e = reinterpret_cast<const std::uint32_t*>(expected.values);
    const auto* v = reinterpret_cast<const std::uint32_t*>(actual.values);
    for (unsigned i = 0; i < count * 3; ++i) if (!sameWord(e[i], v[i])) {
        std::printf("array mismatch index=%u expected=%08lx actual=%08lx count=%u\n", i,
                    static_cast<unsigned long>(e[i]), static_cast<unsigned long>(v[i]), count);
        return false;
    }
    for (unsigned i = 0; i < 4; ++i)
        if (actual.guard[i] != input.guard[i] || actual.tail[i] != input.tail[i]) {
            std::printf("array guard failure word=%u\n", i);
            return false;
        }
    ++comparisons;
    return true;
}
static bool checkRomArray0(void* function, bool useAbi) {
    alignas(8) float matrix[12], source[6];
    fill(matrix, 12); fill(source, 6);
    struct Guarded { std::uint32_t before[4]; Vec values[2]; std::uint32_t after[4]; } input{}, output{};
    for (auto& g : input.before) g = randomWord();
    for (auto& g : input.after) g = randomWord();
    for (unsigned i = 0; i < 4; ++i) {
        output.before[i] = input.before[i];
        output.after[i] = input.after[i];
    }
    for (auto& v : input.values) { v.x = randomFloat(); v.y = randomFloat(); v.z = randomFloat(); }
    if (useAbi) {
        const auto abi = CheckVec4Abi(function, reinterpret_cast<const Mtx&>(matrix),
                                      input.values, output.values, 0);
        if (abi) { std::printf("rom0 ABI failure mask=%u\n", abi); return false; }
    } else {
        C_MTXROMultVecArray(reinterpret_cast<const ROMtx&>(matrix), input.values, output.values, 0);
    }
    for (unsigned i = 0; i < 4; ++i)
        if (output.before[i] != input.before[i] || output.after[i] != input.after[i]) return false;
    ++comparisons;
    return true;
}

int main() {
    gfxInitDefault();
    consoleInit(GFX_TOP, nullptr);
    mkdir("sdmc:/3ds", 0777);
    mkdir("sdmc:/3ds/DuskLight", 0777);
    const char* path = "sdmc:/3ds/DuskLight/mtxvec-arm11.json";
    auto* report = std::fopen(path, "w");
    if (!report) { gfxExit(); return 2; }
    std::fputs("{\"status\":\"running\"}\n", report);
    std::fclose(report);
    bool passed = true;
    for (unsigned trial = 0; trial < 256 && passed; ++trial) {
        passed &= checkSingle(reinterpret_cast<void*>(C_MTXMultVec), DuskMtxMultVecReference, false);
        passed &= checkSingle(reinterpret_cast<void*>(C_MTXMultVecSR), DuskMtxMultVecSRReference, false);
        passed &= checkSingle(reinterpret_cast<void*>(DuskMtxMultVecArm11), DuskMtxMultVecReference, true);
        passed &= checkSingle(reinterpret_cast<void*>(DuskMtxMultVecSRArm11), DuskMtxMultVecSRReference, true);
    }
    for (unsigned trial = 0; trial < 128 && passed; ++trial) {
        for (unsigned count : {2u, 3u, 8u}) {
            for (bool inPlace : {false, true}) {
                passed &= checkArray(reinterpret_cast<void*>(C_MTXMultVecArray),
                                     reinterpret_cast<void*>(DuskMtxMultVecArrayReference), count, inPlace, false);
                passed &= checkArray(reinterpret_cast<void*>(C_MTXMultVecArraySR),
                                     reinterpret_cast<void*>(DuskMtxMultVecArraySRReference), count, inPlace, false);
                passed &= checkArray(reinterpret_cast<void*>(C_MTXROMultVecArray),
                                     reinterpret_cast<void*>(DuskMtxROMultVecArrayReference), count, inPlace, false);
                passed &= checkArray(reinterpret_cast<void*>(DuskMtxMultVecArrayArm11),
                                     reinterpret_cast<void*>(DuskMtxMultVecArrayReference), count, inPlace, true);
                passed &= checkArray(reinterpret_cast<void*>(DuskMtxMultVecArraySRArm11),
                                     reinterpret_cast<void*>(DuskMtxMultVecArraySRReference), count, inPlace, true);
                passed &= checkArray(reinterpret_cast<void*>(DuskMtxROMultVecArrayArm11),
                                     reinterpret_cast<void*>(DuskMtxROMultVecArrayReference), count, inPlace, true);
            }
        }
    }
    passed &= checkRomArray0(nullptr, false);
    passed &= checkRomArray0(reinterpret_cast<void*>(DuskMtxROMultVecArrayArm11), true);
    report = std::fopen(path, "w");
    if (!report) { gfxExit(); return 2; }
    std::fprintf(report,
        "{\"status\":\"%s\",\"comparisons\":%u,\"non_nan_bits\":\"exact\",\"nan\":\"classification only\",\"abi\":\"r4-r11,d8-d15,sp,fpscr control\"}\n",
        passed ? "pass" : "fail", comparisons);
    const bool written = std::fclose(report) == 0;
    std::printf("mtxvec ARM11 %s: %u comparisons\n", passed ? "PASS" : "FAIL", comparisons);
    for (unsigned frame = 0; frame < 120 && aptMainLoop(); ++frame) {
        gfxFlushBuffers(); gfxSwapBuffers(); gspWaitForVBlank();
    }
    gfxExit();
    return passed && written ? 0 : 1;
}
