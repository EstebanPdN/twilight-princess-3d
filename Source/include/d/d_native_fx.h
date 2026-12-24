#ifndef D_NATIVE_FX_H
#define D_NATIVE_FX_H
// Hand-made world effects (sun, moon, lens flare, weather) drawn by the
// native PICA engine (DUSK_PICA_GAME_DRAW builds).
//
// The original effect code sets its look with GX calls just before its few
// quads. Here the same look is written down as data: the effect's combiner
// stages, colour registers, texture maps and pixel operations go into a
// j2dnative::Program, the native compiler turns it into a PICA material once
// (source_material.hpp, cached by its bytes), and the quads go to the native
// queue in the published 3D camera (j2dnative::drawWorld). No graphics state
// is read or written: an effect states everything it draws with.
#if defined(DUSK_PICA_GAME_DRAW)
#include "JSystem/J2DGraph/J2DNative.h"
#include "JSystem/JUtility/JUTTexture.h"
#include "dolphin/gx.h"
#include "SSystem/SComponent/c_xyz.h"
#include <cstring>

namespace dnativefx {
struct Effect {
    j2dnative::Program program;
    const f32 (*view)[4] = nullptr;
    const dusk::pica::LinearFog* fog = nullptr;

    // Nothing set: no stage, no channel, no map; pixel operations of a
    // fresh SourcePixel (no blend, alpha always, no depth, no cull).
    Effect() { clear(); }
    void clear() {
        std::memset(&program, 0, sizeof(program));
        auto& c = program.combiner;
        c.swaps = {{{0, 1, 2, 3}, {0, 1, 2, 3}, {0, 1, 2, 3}, {0, 1, 2, 3}}};
        c.swapValid = 15;
        program.materialColor = 0xffffffff;
        program.pixel = dusk::pica::SourcePixel{};
        program.pixel.alphaWrite = false;
        fog = nullptr;
    }
    // GXSetNumTevStages / GXSetNumTexGens (every coordinate from TEX0 through
    // the identity: the effects' GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY).
    void stages(u8 count) { program.combiner.stageCount = count; }
    void texgens(u8 count) {
        program.combiner.texgenCount = count;
        for (u8 i = 0; i < count && i < 8; i++) {
            program.generators[i] = {1, 4, NULL};
        }
    }
    // GXSetNumChans + GXSetChanCtrl of channel 0: none, the material colour
    // register, or the vertex colour (per RGB and alpha).
    void noChannel() {
        program.combiner.channelCount = 0;
        program.channels = 0;
    }
    void channel(bool vertexRgb, bool vertexAlpha, GXColor material) {
        program.combiner.channelCount = 1;
        program.channels = 1;
        program.vertexRgb = vertexRgb;
        program.vertexAlpha = vertexAlpha;
        program.materialColor = (u32(material.r) << 24) | (u32(material.g) << 16) | (u32(material.b) << 8) | material.a;
    }
    // GXSetTevOrder.
    void order(u8 stage, u8 coord, u8 map, u8 chan) {
        auto& s = program.combiner.stages[stage];
        s.textureEnabled = map < 8;
        s.texture = map < 8 ? map : 0;
        s.coordinate = coord < 8 ? coord : 0;
        static const u8 raster[9] = {0, 1, 0, 1, 0, 1, 7, 5, 6};
        s.raster = chan < 9 ? raster[chan] : 7;
        s.rasterSwap = 0;
        s.textureSwap = 0;
    }
    // GXSetTevColorIn / GXSetTevAlphaIn / GXSetTevColorOp / GXSetTevAlphaOp.
    void colorIn(u8 stage, u8 a, u8 b, u8 c, u8 d) { program.combiner.stages[stage].color = {a, b, c, d}; }
    void alphaIn(u8 stage, u8 a, u8 b, u8 c, u8 d) { program.combiner.stages[stage].alpha = {a, b, c, d}; }
    void colorOp(u8 stage, u8 op, u8 bias, u8 scale, bool clamp, u8 out) {
        program.combiner.stages[stage].colorOp = {op, bias, scale, u8(clamp), out};
    }
    void alphaOp(u8 stage, u8 op, u8 bias, u8 scale, bool clamp, u8 out) {
        program.combiner.stages[stage].alphaOp = {op, bias, scale, u8(clamp), out};
    }
    // The common case: add, no bias, scale 1, into PREV.
    void add(u8 stage, bool clamp) {
        colorOp(stage, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, clamp, GX_TEVPREV);
        alphaOp(stage, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, clamp, GX_TEVPREV);
    }
    // GXSetTevColor / GXSetTevColorS10 (register GX_TEVPREV..GX_TEVREG2).
    void color(u8 reg, GXColor c) {
        program.combiner.colors[reg] = {s16(c.r), s16(c.g), s16(c.b), s16(c.a)};
        program.combiner.colorValid |= u8(1u << reg);
    }
    void colorS10(u8 reg, GXColorS10 c) {
        program.combiner.colors[reg] = {c.r, c.g, c.b, c.a};
        program.combiner.colorValid |= u8(1u << reg);
    }
    // GXLoadTexObj of a BTI image with its own wrap and filters
    // (dKyr_set_btitex_common).
    void map(u8 id, const ResTIMG* image) {
        j2dnative::Map& m = program.maps[id];
        std::memset(&m, 0, sizeof(m));
        m.image = image;
        if (image != NULL) {
            m.wrapS = image->wrapS;
            m.wrapT = image->wrapT;
            m.minFilter = image->minFilter;
            m.magFilter = image->magFilter;
        }
        if (program.mapCount <= id) {
            program.mapCount = u8(id + 1);
        }
    }
    // GXSetBlendMode / GXSetAlphaCompare / GXSetZMode / GXSetCullMode.
    void blend(u8 type, u8 source, u8 destination, u8 logic) {
        program.pixel.blendType = type;
        program.pixel.blendSource = source;
        program.pixel.blendDestination = destination;
        program.pixel.logicOp = logic;
    }
    void alphaCompare(u8 compare0, u8 reference0, u8 op, u8 compare1, u8 reference1) {
        program.pixel.alphaCompare0 = compare0;
        program.pixel.alphaReference0 = reference0;
        program.pixel.alphaOp = op;
        program.pixel.alphaCompare1 = compare1;
        program.pixel.alphaReference1 = reference1;
    }
    void zmode(bool test, u8 compare, bool update) {
        program.pixel.depthTest = test;
        program.pixel.depthCompare = compare;
        program.pixel.depthWrite = update;
    }
    void cull(u8 mode) { program.pixel.cull = mode; }
    // GXSetFog: none, or the fog the effect draws with.
    void noFog() {
        program.pixel.perDrawFog = false;
        fog = nullptr;
    }
    void withFog(const dusk::pica::LinearFog* effectFog) {
        program.pixel.perDrawFog = effectFog != nullptr;
        fog = effectFog;
    }
    // GXLoadPosMtxImm(view, GX_PNMTX0): the corners' view transform.
    void position(const f32 (*matrix)[4]) { view = matrix; }

    bool draw(const j2dnative::Corner* corners, u32 count, j2dnative::Primitive primitive) const {
        return view != nullptr && j2dnative::drawWorld(program, view, corners, count, primitive, fog);
    }
    // A quad with the effects' fixed-point coordinates (GXTexCoord2s16, 8
    // fraction bits) and one vertex colour for all four corners.
    bool quad(const cXyz* pos, s16 s0, s16 t0, s16 s1, s16 t1, u32 rgba = 0xffffffff) const {
        const f32 a = s0 / 256.0f, b = t0 / 256.0f, c = s1 / 256.0f, d = t1 / 256.0f;
        const j2dnative::Corner corners[4] = {
            {pos[0].x, pos[0].y, pos[0].z, rgba, a, b},
            {pos[1].x, pos[1].y, pos[1].z, rgba, c, b},
            {pos[2].x, pos[2].y, pos[2].z, rgba, c, d},
            {pos[3].x, pos[3].y, pos[3].z, rgba, a, d},
        };
        return draw(corners, 4, j2dnative::Primitive::quads);
    }
};
}  // namespace dnativefx
#endif
#endif
