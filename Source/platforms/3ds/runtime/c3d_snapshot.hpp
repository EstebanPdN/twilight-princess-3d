#pragma once
// Citro3D's state at one moment, and the PICA words that set all of it: the
// GPU guard (gpu_canary_ctru.cpp) reads a picture's command words only when
// something asks for them, and then needs the registers they started from.
//
// Between two draws each group of registers is what the context holds, or it
// waits to be sent: Citro3D's flags and dirty rows, native/renderer.cpp's
// directRows, directBools and directLoop. Whatever waits goes out before the
// next draw's trigger (C3Di_UpdateContext, directDraw), and no setter leaves
// the context behind (native/pica_direct.hpp: "Citro3D stays the owner of
// every value"). So these words followed by the words sent since `take` leave
// at every draw the registers that draw ran with.
//
// Not covered, as Citro3D keeps no copy: the fog table's port (0xe6, 0xe8),
// fixed attributes (0x232-0x235), the flush, invalidate and finalize triggers
// and the registers of a draw's own packet. None is in a draw signature but
// the packet's 0x25e, which every packet writes.
#include "c3d_context.hpp"
#include <cstring>

// Citro3D 1.7.1 source/internal.h: each writes the whole group it is given
// with GPUCMD and touches neither the context nor its flags. The frame buffer
// and the effect are the library's layouts (c3d_context.hpp), hence void*.
extern "C" {
void C3Di_FrameBufBind(void* frameBuffer);
void C3Di_AttrInfoBind(C3D_AttrInfo* info);
void C3Di_BufInfoBind(C3D_BufInfo* info);
void C3Di_EffectBind(void* effect);
void C3Di_SetTex(int unit, C3D_Tex* texture);
void C3Di_TexEnvBind(int stage, C3D_TexEnv* environment);
}

namespace dusk::native::c3d {
struct Snapshot {
    Context state;
    // By value: a texture object may be reused for another image, or freed.
    C3D_Tex textures[3];
    C3D_FVec rows[C3D_FVUNIF_COUNT]; // w, z, y, x: the words of a float32 row
    C3D_IVec loops[C3D_IVUNIF_COUNT];
    u16 bools;

    void take() {
        state = context();
        for (unsigned n = 0; n < 3; ++n)
            if (state.tex[n]) textures[n] = *state.tex[n];
        std::memcpy(rows, C3D_FVUnif[GPU_VERTEX_SHADER], sizeof(rows));
        std::memcpy(loops, C3D_IVUnif[GPU_VERTEX_SHADER], sizeof(loops));
        bools = C3D_BoolUnifs[GPU_VERTEX_SHADER];
    }
    // Everything but the rows, in C3Di_UpdateContext's order, into the command
    // buffer the caller set. The program's constants lie over the rows since
    // the draw after its bind. A bind that still waits brings them with its
    // own words, or never when another replaces it first.
    static constexpr unsigned wordCapacity = 4096;
    void send() {
        C3Di_FrameBufBind(&state.frameBuf);
        GPUCMD_AddIncrementalWrites(GPUREG_VIEWPORT_WIDTH, state.viewport, 4);
        GPUCMD_AddWrite(GPUREG_VIEWPORT_XY, state.viewport[4]);
        GPUCMD_AddIncrementalWrites(GPUREG_SCISSORTEST_MODE, state.scissor, 3);
        if (state.program) shaderProgramConfigure(state.program, true, false);
        C3Di_AttrInfoBind(&state.attrInfo);
        C3Di_BufInfoBind(&state.bufInfo);
        C3Di_EffectBind(&state.effect);
        u32 units = 0;
        for (int n = 0; n < 3; ++n)
            if (state.tex[n]) {
                units |= BIT(n);
                C3Di_SetTex(n, &textures[n]);
            }
        GPUCMD_AddMaskedWrite(GPUREG_TEXUNIT_CONFIG, 0xB, (state.texConfig & ~7u) | units);
        GPUCMD_AddMaskedWrite(GPUREG_TEXUNIT_CONFIG, 0x4, BIT(16));
        GPUCMD_AddWrite(GPUREG_TEXUNIT0_SHADOW, state.texShadow);
        GPUCMD_AddMaskedWrite(GPUREG_TEXENV_UPDATE_BUFFER, 0x7, state.texEnvBuf);
        GPUCMD_AddWrite(GPUREG_TEXENV_BUFFER_COLOR, state.texEnvBufClr);
        GPUCMD_AddWrite(GPUREG_FOG_COLOR, state.fogClr);
        for (int n = 0; n < 6; ++n) C3Di_TexEnvBind(n, &state.texEnv[n]);
        GPUCMD_AddWrite(GPUREG_LIGHTING_ENABLE0, state.lightEnv ? 1 : 0);
        GPUCMD_AddWrite(GPUREG_LIGHTING_ENABLE1, state.lightEnv ? 0 : 1);
        GPUCMD_AddIncrementalWrites(GPUREG_VSH_INTUNIFORM_I0, loops, C3D_IVUNIF_COUNT);
        GPUCMD_AddWrite(GPUREG_VSH_BOOLUNIFORM, 0x7FFF0000 | bools);
        if (state.program && !(state.flags & flagProgram))
            for (unsigned n = 0; n < state.program->vertexShader->numFloat24Uniforms; ++n)
                GPUCMD_AddIncrementalWrites(GPUREG_VSH_FLOATUNIFORM_CONFIG,
                                            reinterpret_cast<const u32*>(&state.program->vertexShader->float24Uniforms[n]), 4);
    }
};
}
