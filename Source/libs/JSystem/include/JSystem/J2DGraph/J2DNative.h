#ifndef J2DNATIVE_H
#define J2DNATIVE_H
// Native PICA 2D (DUSK_PICA_GAME_DRAW builds): the panes, pictures, text and
// fills of J2D drawn by the native engine, with no GX call.
//
// The 2D port is game-side state the J2D contexts set (viewport, scissor,
// orthographic projection). A draw names its material as data: the authored
// combiner and pixel operations (from a J2DMaterial's blocks, or one of the
// fixed programs J2DPicture, the fonts and the fills use), its texture maps,
// texture-coordinate generators and colour channel. The CPU applies the
// position matrix, the colour channel and the coordinate generators to the
// few vertices of a 2D draw; the material compiles once (source_material.hpp)
// and the draw goes to the native queue (game::drawFlat).
#include <cstring>
#include "dolphin/types.h"
#include "dolphin/mtx.h"
#include "../../../../../platforms/3ds/native/source_material.hpp"
#include "../../../../../platforms/3ds/native/image_cache.hpp"
#include "../../../../../platforms/3ds/native/vertex_warp.hpp"
#include "../../../../../platforms/3ds/native/billboards.hpp"

class J2DMaterial;
class J2DPictureEx;
class JUTTexture;
class JUTPalette;
struct ResTIMG;

namespace j2dnative {
// The port (J2DGrafContext::setPort, J2DOrthoGraph::setPort, setScissor).
void setViewport(f32 x, f32 y, f32 width, f32 height);
void setScissor(f32 x, f32 y, f32 width, f32 height);
void setProjection(const f32 (*projection)[4]);
// Begin of a 2D frame part (J2DScreen/J2DGrafContext own it): forget the port.
void resetPort();
void getScissor(f32 out[4]);
// The position matrix the next draw without one of its own uses (what the
// contexts and J2DPicture leave loaded).
void setPosition(const f32 (*position)[4]);
const f32 (*position())[4];
// The cull mode the next draw without its own inherits (GXSetCullMode, materials).
void noteCull(u8 cull);
u8 cull();

enum class Primitive : u8 { quads, triangleStrip, triangleFan, triangles, lines, lineStrip };
struct Corner {
    f32 x, y, z;
    u32 color;  // RGBA as JUtility::TColor packs it (red in the high byte)
    f32 s, t;   // texture coordinate (TEX0)
};
struct Map {
    const ResTIMG* image;
    const JUTPalette* palette;  // a palette not embedded in the image (null: embedded)
    u8 wrapS, wrapT, minFilter, magFilter;
    bool captured;              // a framebuffer copy (no CPU pixels)
    // Texels without a header (font pages): used when `image` is null.
    const void* raw;
    u16 rawFormat, rawWidth, rawHeight;
    bool rawMutable;
    // The palette indexed raw texels sample (GXLoadTlut; null: none).
    const void* rawPalette;
    u16 rawPaletteCount;
    u8 rawPaletteFormat;
};
struct Generator {
    u8 type;    // 0 MTX3x4, 1 MTX2x4
    u8 source;  // 0 position, 4.. TEX0..
    const f32 (*matrix)[4];  // null: identity
};
// An indirect stage drawn as the GX build drew it (native/vertex_warp.hpp):
// the stage's coordinate moves at each vertex by the matrix times the warp
// image sampled there. The combiner holds the stage without its indirect bit.
struct Warp {
    dusk::pica::warp::Effect effect;
    u8 sourceMap, sourceCoordinate;
};
struct Program {
    dusk::pica::SourceCombiner combiner;
    // A look converted offline (native/flat_programs.hpp): when set, it is
    // drawn instead of `combiner` (whose texgenCount still names the
    // coordinates), with `parameters` as the draw's colours.
    const dusk::pica::NativeProgram* native = NULL;
    dusk::pica::MaterialParameters parameters{};
    dusk::pica::SourcePixel pixel;
    Map maps[8];
    Generator generators[8];
    u8 mapCount;
    // Colour channel 0: material colour or vertex colour, per RGB and alpha.
    u8 channels;  // 0: raster colour is zero
    bool vertexRgb, vertexAlpha;
    u32 materialColor;  // RGBA, red high (JUtility::TColor)
    // Indirect stages (fromMaterial): stageWarp[stage] = 1 + index in warps.
    Warp warps[4];
    u8 stageWarp[16] = {};
    u8 warpCount = 0;
    bool skyAtInfinity = false;  // Camera-relative stars, independent of the authored sphere radius.
};
// A program from a J2DMaterial's blocks. False: nothing to draw (invisible)
// or a block this build does not draw (counted, reported).
bool fromMaterial(J2DMaterial& material, Program& out);
// The fixed program of J2DPicture's direct draw (setTevMode).
void fromPicture(Program& out, JUTTexture* const* textures, u8 count, u32 blendColor, u32 blendAlpha, u32 black,
                 u32 white, bool colorStage, u8 cull);
// The untextured fill of the contexts (PASSCLR with blending).
void fromFill(Program& out, u8 blendType, u8 sourceFactor, u8 destinationFactor, u8 logicOp);
// A JUTTexture as a map.
void mapOf(const JUTTexture& texture, Map& out);
// A map as a native texture view and its sampler (the image converts once).
// False: no image, a framebuffer copy, or a conversion the cache refused.
// intensity: images::acquire's.
bool bindMap(const Map& map, dusk::pica::images::View& view, dusk::pica::Sampler& sampler, bool intensity = false);

// Draws `count` corners through `position` (3x4) and the current port.
bool draw(const Program& program, const f32 (*position)[4], const Corner* corners, u32 count, Primitive primitive);
// A run of quads that differ only in their place and colour (the glow behind
// each letter of a text window), sent as one draw in the order they came. The
// first quad drawn after beginRun is resolved as any other (material, images,
// port) and held; runQuad adds the next ones: `color` per corner in that
// quad's order, `materialColor` as its program's. endRun sends them. Nothing
// else may change what the first one read before endRun.
void beginRun();
void endRun();
bool runHeld();  // a quad is held: runQuad has a look to add to
void runQuad(const f32 (*position)[4], const u32 (&color)[4], u32 materialColor);
// A picture pane mostly reads what it read in the picture before: its draw is
// kept with those bytes and sent again while they are the same. They are
// compared by value, so nobody has to say that something changed. The look and
// the images are still asked for in every picture. J2DPictureEx::drawSelf:
// repeatPicture sends the kept draw; false: the pane draws itself, then calls
// keepPicture. `place`: the pane's number among the kept ones.
bool repeatPicture(J2DPictureEx& pane, J2DMaterial& material, u8& place, const f32 (*context)[4]);
void keepPicture(J2DPictureEx& pane, J2DMaterial& material, const f32 (*context)[4]);
// What such a draw reads (J2DPictureEx::drawnFrom, then its material), block
// after block, what changes most often first: compared with what the kept draw
// was made from, or stored for the next picture.
class KeptReads {
public:
    KeptReads(u32* kept, u32 words, bool store) : mAt(kept), mEnd(kept + words), mStore(store) {}
    // False: not the kept words, or no room for them.
    bool operator()(const void* now, u32 words) {
        if (words > u32(mEnd - mAt)) {
            return false;
        }
        u32* const kept = mAt;
        mAt += words;
        if (mStore) {
            std::memcpy(kept, now, words * 4);
            return true;
        }
        u32 different = 0;
        for (u32 i = 0; i < words; i++) {
            u32 word;
            std::memcpy(&word, static_cast<const u8*>(now) + i * 4, 4);  // some blocks start at half a word
            different |= word ^ kept[i];
        }
        return different == 0;
    }

private:
    u32* mAt;
    u32* const mEnd;
    const bool mStore;
};
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
// 0: as shipped; 1: every picture pane is made anew (the control); 2: those
// that would be sent again are made too, and compared. Since startup: sent
// again, made, different.
void setKeptPictures(unsigned way);
void keptPictures(unsigned (&totals)[3]);
void setQuadRuns(bool on);  // A/B control (diagnostics): off, every quad is a draw of its own
// J2DPane::draw. 0: as shipped, only what moved is placed again; 1: the whole
// tree is, at every draw (the control); 2: as shipped, and then every place is
// worked out again and compared. Panes visited, placed, drawn, compared and
// different since the last call.
void setPaneWalk(unsigned way);
void takePaneWalk(unsigned (&counts)[5]);
void paneChecks(unsigned& compared, unsigned& different);  // the last two since startup
#endif
// The same for world effects drawn in the published 3D camera: `view` (3x4)
// takes the corners to view space. A program with pixel.perDrawFog takes
// `fog` (the effect's fog, as the original's GXSetFog left it).
bool drawWorld(const Program& program, const f32 (*view)[4], const Corner* corners, u32 count, Primitive primitive,
               const dusk::pica::LinearFog* fog = NULL);
// The same over triangles the caller lists (`indexCount` indices into
// `corners`, three per triangle, in the authored winding): shared corners
// are built once. False also for an index past `count` (badGeometry).
bool drawWorldIndexed(const Program& program, const f32 (*view)[4], const Corner* corners, u32 count,
                      const u16* indices, u32 indexCount, const dusk::pica::LinearFog* fog = NULL);
// Camera-facing quads (native/billboards.hpp) in the published 3D camera:
// each quad's centre already in view space; corner k at
// centre + size * (sx * axisX + sy * axisY) + skew * sk * axisY
// + turn * st * axisZ with (sx, sy, sk, st) = corner[k] (null: the mist's
// (-1, +1), (+1, +1), (+1, -1), (-1, -1), no lean, no turn), texture corner
// st[k] (TEX0). The picture drawWorld gives for the same corners, for a
// program whose channel is the vertex colour (RGB and alpha) and whose
// coordinates come from TEX0 through the identity, without warps. False: not
// drawn and not counted (the caller draws the corners through drawWorld
// instead).
bool drawWorldBillboards(const Program& program, const f32* axisX, const f32* axisY, const f32* axisZ,
                         const f32 (*st)[2], const f32 (*corner)[4], const dusk::pica::Billboard* quads, u32 count,
                         const dusk::pica::LinearFog* fog = NULL);
// The same through a projection of the caller's own (GXSetProjection, 4x4)
// over `viewport` (x, y, width, height, near, far) and `scissor` (x, y,
// width, height), game framebuffer coordinates. Neither the port nor the 3D
// camera change (no camera invalidation in the middle of a world list).
bool drawProjected(const Program& program, const f32 (*projection)[4], const f32* viewport, const f32* scissor,
                   const f32 (*position)[4], const Corner* corners, u32 count, Primitive primitive);

// Text: the program glyph runs draw with (map 0 is the font page). The font's
// own setGX (JUTResFont) or a text box material (J2DTextBoxEx) sets it.
void setTextFont(u32 black, u32 white);
void setTextProgram(const Program& program);

// Diagnostics: draws refused by reason since startup.
struct Statistics {
    u32 drawn, invisible, combinerRefused, pixelRefused, imageRefused, queueRefused, indirect, noPort, textRuns, textRefused, badGeometry;
};
const Statistics& statistics();
// True in builds that draw 2D natively and after the native engine started.
bool enabled();
// Startup: false keeps the 2D on the translated path (SD switch native-2d-off.txt).
void setEnabled(bool on);
}  // namespace j2dnative

#endif
