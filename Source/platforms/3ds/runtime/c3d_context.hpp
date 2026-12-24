#pragma once
// Citro3D 1.7.1's whole context (source/internal.h C3D_Context) as the
// prebuilt library lays it out, for the native renderer's direct commands
// (native/pica_direct.hpp, renderer.cpp directDraw): it reads what Citro3D's
// setters stored and clears the flags of the groups it sent itself.
//
// The library is built with short enums: GPU_CULLMODE, GPU_EARLYDEPTHFUNC and
// GPU_LOGICOP are one byte there (runtime/ctru_abi.hpp), so they are u8 here.
// The frame buffer is kept as bytes (only ctru_abi.hpp may name its fields).
// The total must be the library's symbol size (arm-none-eabi-nm -S
// libcitro3d.a: __C3D_Context 0x2d0); a library that does not match leaves
// direct commands off at run time (directContextUsable).
//
// The symbol is bound under another name (asm label), so this header never
// conflicts with runtime/tape_context.hpp's declaration of its head.
#include <3ds.h>
#include <citro3d.h>
#include <cstddef>

namespace dusk::native::c3d {
struct Effect {
    u32 fragOpMode, fragOpShadow;
    u32 zScale, zOffset;
    u8 cullMode;       // GPU_CULLMODE
    bool zBuffer, earlyDepth;
    u8 earlyDepthFunc; // GPU_EARLYDEPTHFUNC
    u32 earlyDepthRef;
    u32 alphaTest;
    u32 stencilMode, stencilOp;
    u32 depthTest;
    u32 blendClr;
    u32 alphaBlend;
    u8 clrLogicOp;     // GPU_LOGICOP
};
struct Context {
    gxCmdQueue_s gxQueue;
    u32* cmdBuf;
    size_t cmdBufSize;
    float cmdBufUsage;
    u32 flags;
    shaderProgram_s* program;
    C3D_AttrInfo attrInfo;
    C3D_BufInfo bufInfo;
    Effect effect;
    void* lightEnv;
    u32 texConfig;
    u32 texShadow;
    C3D_Tex* tex[3];
    C3D_TexEnv texEnv[6];
    u32 texEnvBuf, texEnvBufClr;
    u32 fogClr;
    C3D_FogLut* fogLut;
    u16 gasAttn, gasAccMax;
    u32 gasLightXY, gasLightZ, gasLightZColor;
    u32 gasDeltaZAndFlags;
    void* gasLut;
    void* procTex;
    void* procTexLut[3];
    void* procTexColorLut;
    u8 frameBuf[16];
    u32 viewport[5];
    u32 scissor[3];
    u16 fixedAttribDirty, fixedAttribEverDirty;
    C3D_FVec fixedAttribs[12];
};
static_assert(sizeof(Effect) == 52 && offsetof(Effect, cullMode) == 16 && offsetof(Effect, earlyDepthRef) == 20 &&
              offsetof(Effect, depthTest) == 36 && offsetof(Effect, alphaBlend) == 44 && offsetof(Effect, clrLogicOp) == 48);
static_assert(sizeof(gxCmdQueue_s) == 20 && sizeof(C3D_AttrInfo) == 24 && sizeof(C3D_BufInfo) == 152 && sizeof(C3D_TexEnv) == 20);
static_assert(offsetof(Context, flags) == 32 && offsetof(Context, attrInfo) == 40 && offsetof(Context, bufInfo) == 64 &&
              offsetof(Context, effect) == 216 && offsetof(Context, lightEnv) == 268 && offsetof(Context, texConfig) == 272 &&
              offsetof(Context, tex) == 280 && offsetof(Context, texEnv) == 292 && offsetof(Context, texEnvBuf) == 412 &&
              offsetof(Context, frameBuf) == 472 && offsetof(Context, fixedAttribDirty) == 520 && sizeof(Context) == 0x2d0);
// C3DiF_* (internal.h).
inline constexpr u32 flagActive = BIT(0), flagDrawUsed = BIT(1), flagBufInfo = BIT(3), flagEffect = BIT(4), flagFrameBuf = BIT(5),
                     flagProgram = BIT(8), flagLightEnv = BIT(10), flagVshCode = BIT(11), flagTexStatus = BIT(14),
                     flagFogLut = BIT(17), flagTexAll = 7u << 23, flagTexEnvAll = 0x3fu << 26;
inline constexpr u32 flagTex(unsigned n) { return BIT(23 + n); }
inline constexpr u32 flagTexEnv(unsigned n) { return BIT(26 + n); }
}
extern "C" {
extern dusk::native::c3d::Context duskCitro3dContext __asm__("__C3D_Context");
void C3Di_UpdateContext(void);
}
namespace dusk::native::c3d {
inline Context& context() { return duskCitro3dContext; }
// The symbol really is Citro3D's active context (checked once, owner thread,
// before the first direct draw): active, its command buffer the one libctru
// writes, its queue bound, the vertex buffer base Citro3D's own.
// Which of contextRecognised's conditions fail (bit 0 not active, 1 no
// command buffer or under 8 KiB, 2 libctru writes another buffer, 3 no
// queue, 4 another vertex buffer base), for the log.
inline unsigned contextRefusal() {
    const auto& c = context();
    u32* buffer{};
    u32 size{}, offset{};
    GPUCMD_GetBuffer(&buffer, &size, &offset);
    unsigned why = 0;
    if (!(c.flags & flagActive)) why |= 1;
    if (!c.cmdBuf || c.cmdBufSize < 8192) why |= 2;
    if (!buffer || !c.cmdBuf || buffer < c.cmdBuf || buffer >= c.cmdBuf + c.cmdBufSize) why |= 4;
    if (!c.gxQueue.entries || !c.gxQueue.maxEntries) why |= 8;
    if (!(c.bufInfo.base_paddr == 0 || c.bufInfo.base_paddr == 0x18000000u)) why |= 16;
    return why;
}
inline bool contextRecognised() {
    const auto& c = context();
    u32* buffer{};
    u32 size{}, offset{};
    GPUCMD_GetBuffer(&buffer, &size, &offset);
    return (c.flags & flagActive) && c.cmdBuf && c.cmdBufSize >= 8192 && buffer && buffer >= c.cmdBuf &&
           buffer < c.cmdBuf + c.cmdBufSize && c.gxQueue.entries && c.gxQueue.maxEntries &&
           (c.bufInfo.base_paddr == 0 || c.bufInfo.base_paddr == 0x18000000u);
}
}
