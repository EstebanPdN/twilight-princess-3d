#ifndef J2DNATIVELOOK_H
#define J2DNATIVELOOK_H
// A hand-made draw's look and corners as data (DUSK_PICA_GAME_DRAW builds).
//
// The game's own draw code (2D windows, fonts, filters, effects, debug
// shapes) sets its look with GX calls just before a few vertices. A Look is
// that look written down: combiner stages, colour and konst registers, the
// colour channel, texture maps and coordinate generators, pixel operations.
// The native compiler turns it into a PICA material once (source_material.hpp,
// cached by its bytes); a Mesh collects the corners the original sent between
// GXBegin and GXEnd; the draw goes to the native queue through the 2D port
// (j2dnative::draw) or the published 3D camera (j2dnative::drawWorld).
// No graphics state is read or written: a draw states all it draws with.
//
// The methods take the GX enumerations so that a converted call reads like
// the original it replaces.
#if defined(DUSK_PICA_GAME_DRAW)
#include "JSystem/J2DGraph/J2DNative.h"
#include "dolphin/gx/GXEnum.h"
#include "dolphin/gx/GXStruct.h"
#include "JSystem/JUtility/JUTTexture.h"
#include "helpers/native_texobj.h"
#include <cstring>

namespace j2dnative {
struct Look {
    Program program;
    const dusk::pica::LinearFog* fog = nullptr;

    Look() { clear(); }
    // A fresh look: no stage, channel or map; one pass-colour... nothing set:
    // the pixel operations of a fresh SourcePixel (no blend, alpha always, no
    // depth, no cull).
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

    // ---- combiner -------------------------------------------------------
    // GXSetNumTevStages / GXSetNumTexGens / GXSetNumChans.
    void stages(u8 count) { program.combiner.stageCount = count; }
    // Every coordinate from TEX0 through the identity (GX_TG_MTX2x4,
    // GX_TG_TEX0, GX_IDENTITY); texgen() sets one otherwise.
    void texgens(u8 count) {
        program.combiner.texgenCount = count;
        for (u8 i = 0; i < count && i < 8; i++) {
            program.generators[i] = {1, 4, NULL};
        }
    }
    // GXSetTexCoordGen(coord, type, source, matrix): type GX_TG_MTX3x4 or
    // GX_TG_MTX2x4; source GX_TG_POS or GX_TG_TEX0..; matrix the rows loaded
    // for it (GXLoadTexMtxImm), null for GX_IDENTITY. The rows must stay
    // valid until the draw.
    void texgen(u8 coord, u32 type, u32 source, const f32 (*matrix)[4]) {
        Generator& g = program.generators[coord];
        g.type = type == GX_TG_MTX3x4 ? 0 : 1;
        g.source = source == GX_TG_POS ? 0 : u8(4 + (source - GX_TG_TEX0));
        g.matrix = matrix;
        if (program.combiner.texgenCount <= coord) {
            program.combiner.texgenCount = u8(coord + 1);
        }
    }
    void noChannel() {
        program.combiner.channelCount = 0;
        program.channels = 0;
    }
    // GXSetChanCtrl of COLOR0A0 without lighting: each of RGB and alpha from
    // the vertex (GX_SRC_VTX) or the material register (GX_SRC_REG).
    void channel(bool vertexRgb, bool vertexAlpha, GXColor material = {255, 255, 255, 255}) {
        program.combiner.channelCount = 1;
        program.channels = 1;
        program.vertexRgb = vertexRgb;
        program.vertexAlpha = vertexAlpha;
        materialColor(material);
    }
    // GXSetChanMatColor.
    void materialColor(GXColor c) {
        program.materialColor = (u32(c.r) << 24) | (u32(c.g) << 16) | (u32(c.b) << 8) | c.a;
    }
    // GXSetTevOrder.
    void order(u8 stage, u8 coord, u8 map, u8 chan) {
        auto& s = program.combiner.stages[stage];
        s.textureEnabled = map < 8;
        s.texture = map < 8 ? map : 0;
        s.coordinate = coord < 8 ? coord : 0;
        static const u8 raster[9] = {0, 1, 0, 1, 0, 1, 7, 5, 6};
        s.raster = chan < 9 ? raster[chan] : 7;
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
    // Add, no bias, scale 1, into PREV.
    void add(u8 stage, bool clamp = true) {
        colorOp(stage, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, clamp, GX_TEVPREV);
        alphaOp(stage, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, clamp, GX_TEVPREV);
    }
    // GXSetTevOp: the GX presets. Stage 0 reads the raster colour where the
    // others read the previous stage.
    void tevOp(u8 stage, u32 mode) {
        const u8 c = stage == 0 ? GX_CC_RASC : GX_CC_CPREV;
        const u8 a = stage == 0 ? GX_CA_RASA : GX_CA_APREV;
        switch (mode) {
        case GX_MODULATE:
            colorIn(stage, GX_CC_ZERO, GX_CC_TEXC, c, GX_CC_ZERO);
            alphaIn(stage, GX_CA_ZERO, GX_CA_TEXA, a, GX_CA_ZERO);
            break;
        case GX_DECAL:
            colorIn(stage, c, GX_CC_TEXC, GX_CC_TEXA, GX_CC_ZERO);
            alphaIn(stage, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, a);
            break;
        case GX_BLEND:
            colorIn(stage, c, GX_CC_ONE, GX_CC_TEXC, GX_CC_ZERO);
            alphaIn(stage, GX_CA_ZERO, GX_CA_TEXA, a, GX_CA_ZERO);
            break;
        case GX_REPLACE:
            colorIn(stage, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_TEXC);
            alphaIn(stage, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_TEXA);
            break;
        default:  // GX_PASSCLR
            colorIn(stage, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, c);
            alphaIn(stage, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, a);
            break;
        }
        add(stage, true);
    }
    // GXSetTevColor / GXSetTevColorS10 (GX_TEVPREV..GX_TEVREG2).
    void color(u8 reg, GXColor c) {
        program.combiner.colors[reg] = {s16(c.r), s16(c.g), s16(c.b), s16(c.a)};
        program.combiner.colorValid |= u8(1u << reg);
    }
    void colorS10(u8 reg, GXColorS10 c) {
        program.combiner.colors[reg] = {c.r, c.g, c.b, c.a};
        program.combiner.colorValid |= u8(1u << reg);
    }
    // GXSetTevKColor / GXSetTevKColorSel / GXSetTevKAlphaSel.
    void konst(u8 id, GXColor c) {
        program.combiner.konst[id] = {c.r, c.g, c.b, c.a};
        program.combiner.konstValid |= u8(1u << id);
    }
    void konstColorSel(u8 stage, u8 selection) { program.combiner.stages[stage].konstColor = selection; }
    void konstAlphaSel(u8 stage, u8 selection) { program.combiner.stages[stage].konstAlpha = selection; }
    // GXSetTevSwapModeTable / GXSetTevSwapMode.
    void swapTable(u8 table, u8 r, u8 g, u8 b, u8 a) {
        program.combiner.swaps[table] = {r, g, b, a};
        program.combiner.swapValid |= u8(1u << table);
    }
    void swapMode(u8 stage, u8 rasterTable, u8 textureTable) {
        program.combiner.stages[stage].rasterSwap = rasterTable;
        program.combiner.stages[stage].textureSwap = textureTable;
    }

    // ---- texture maps -----------------------------------------------------
    // GXLoadTexObj of a BTI image with its own wrap and filters.
    void map(u8 id, const ResTIMG* image) {
        Map& m = slot(id);
        if (image == nullptr) {
            return;
        }
        m.image = image;
        m.wrapS = image->wrapS;
        m.wrapT = image->wrapT;
        m.minFilter = image->minFilter;
        m.magFilter = image->magFilter;
    }
    // JUTTexture::load: the texture's image, palette, wrap and filters.
    void map(u8 id, const JUTTexture& texture) { mapOf(texture, slot(id)); }
    // GXLoadTexObj of a texture record (dtexobj descriptor: raw texels).
    void map(u8 id, const GXTexObj* object) {
        Map& m = slot(id);
        const auto* d = dtexobj::desc(object);
        if (!dtexobj::valid(object)) {
            return;
        }
        m.raw = d->image;
        m.rawFormat = d->format;
        m.rawWidth = d->width;
        m.rawHeight = d->height;
        m.wrapS = d->wrapS;
        m.wrapT = d->wrapT;
        m.minFilter = d->minFilter;
        m.magFilter = d->magFilter;
    }
    // A map whose texels the CPU rewrites (a dynamic image): re-read each use.
    void mutableMap(u8 id) { program.maps[id].rawMutable = true; }
    // GXLoadTlut of the palette an indexed record's texels sample (after map).
    void palette(u8 id, const GXTlutObj* tlut) {
        const auto* d = reinterpret_cast<const dtexobj::TlutDesc*>(tlut);
        Map& m = program.maps[id];
        m.rawPalette = d->palette;
        m.rawPaletteCount = d->entries;
        m.rawPaletteFormat = d->format;
    }

    // ---- pixel operations ---------------------------------------------------
    // GXSetBlendMode / GXSetAlphaCompare / GXSetZMode / GXSetCullMode /
    // GXSetColorUpdate / GXSetAlphaUpdate.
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
    // The pixel operations the 2D contexts leave for panes: blending on,
    // alpha GREATER 0 OR GREATER 0, the port's cull mode.
    void panePixel() {
        program.pixel = dusk::pica::blendedPixel();
        alphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
        cull(j2dnative::cull());
    }
    void colorUpdate(bool on) { program.pixel.colorWrite = on; }
    void alphaUpdate(bool on) { program.pixel.alphaWrite = on; }
    // GXSetFog: none, or the fog a world draw takes.
    void noFog() {
        program.pixel.perDrawFog = false;
        fog = nullptr;
    }
    void withFog(const dusk::pica::LinearFog* f) {
        program.pixel.perDrawFog = f != nullptr;
        fog = f;
    }

private:
    Map& slot(u8 id) {
        Map& m = program.maps[id];
        std::memset(&m, 0, sizeof(m));
        if (program.mapCount <= id) {
            program.mapCount = u8(id + 1);
        }
        return m;
    }
};

// The corners between GXBegin and GXEnd: pos() starts a corner, colour and
// texture coordinate fill it (GX sends them in that order per vertex).
template <u32 N>
struct Mesh {
    Corner corners[N];
    u32 count = 0;
    bool overflow = false;
    void pos(f32 x, f32 y, f32 z = 0.0f) {
        if (count == N) {
            overflow = true;
            return;
        }
        Corner& c = corners[count++];
        c.x = x;
        c.y = y;
        c.z = z;
        c.color = 0xffffffff;
        c.s = c.t = 0.0f;
    }
    void color(u32 rgba) {
        if (count) corners[count - 1].color = rgba;
    }
    void color(GXColor c) { color((u32(c.r) << 24) | (u32(c.g) << 16) | (u32(c.b) << 8) | c.a); }
    void st(f32 s, f32 t) {
        if (count) {
            corners[count - 1].s = s;
            corners[count - 1].t = t;
        }
    }
    void clear() {
        count = 0;
        overflow = false;
    }
    // Through the 2D port with this position matrix (GX_PNMTX0).
    bool draw(const Look& look, const f32 (*position)[4], Primitive primitive) const {
        return !overflow && j2dnative::draw(look.program, position, corners, count, primitive);
    }
    // Through the published 3D camera with this view matrix.
    bool drawWorld(const Look& look, const f32 (*view)[4], Primitive primitive) const {
        return !overflow && j2dnative::drawWorld(look.program, view, corners, count, primitive, look.fog);
    }
};
}  // namespace j2dnative
#endif
#endif
