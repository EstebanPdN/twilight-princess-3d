#pragma once
// Authored materials compiled into native PICA materials.
//
// The game's 2D panes (BLO MAT1), fonts, particles (JPA) and hand-made
// effects describe their look as the original combiner program and pixel
// operations: data that the asset or the game code fills in. The Mac
// converts every such program into native stages offline (look_bank.hpp);
// this file turns a converted program into a native Material once and
// answers the same handle for the same program afterwards (a cache keyed by
// the bytes). Nothing here plans a combiner; per draw only the lookup runs.
#include "contracts.hpp"
#include "look_bank.hpp"
namespace dusk::pica {
class Renderer;
// The authored combiner program, as data (look_bank.hpp).
using SourceCombiner = LookSource;
using SourceStage = LookStage;
// The authored pixel operations (the asset's PE block), as data.
struct SourcePixel {
    // Blend: type 0 none, 1 blend, 2 logic, 3 subtract; factors 0..7.
    std::uint8_t blendType=0,blendSource=1,blendDestination=0,logicOp=3;
    // Alpha test: compare0 ref0 op compare1 ref1 (compare 0..7, op and/or/xor/xnor).
    std::uint8_t alphaCompare0=7,alphaReference0=0,alphaOp=0,alphaCompare1=7,alphaReference1=0;
    // Depth: compare 0..7 (never, less, equal, lequal, greater, nequal, gequal, always).
    std::uint8_t depthCompare=3;
    bool depthTest=false,depthWrite=false;
    std::uint8_t cull=0; // 0 none, 1 front, 2 back, 3 all
    bool colorWrite=true,alphaWrite=false;
    // The draw supplies its fog (FlatDraw::fog): one combiner stage fewer.
    bool perDrawFog=false;
    std::uint8_t reserved[4]{};
    bool operator==(const SourcePixel&)const=default;
};
static_assert(sizeof(SourcePixel)==20);
// One compiled material: unit i samples authored map `maps[i]` through
// authored coordinate `coordinates[i]`.
struct CompiledSource {
    MaterialHandle material{};
    std::array<std::uint8_t,3> maps{},coordinates{};
    std::uint8_t units{};
    // The program reads the raster colour of channel 0 (RGB bit 0, alpha bit 1).
    std::uint8_t rasterRead{};
    // Draws nothing (cull all, or an alpha test that never passes).
    bool nothing{};
};
enum class SourceError:std::uint8_t {none,combiner,pixel,backend,full};
// A combiner program written for the PICA itself (the offline conversions:
// flat_programs.hpp, look_bank.hpp). Texture unit i of textureMask
// (contiguous from unit 0) samples map i through coordinate i. A stage
// constant byte may be bound to a draw parameter (Stage::constantBindings):
// the per-draw colours of the look.
struct NativeProgram {
    std::array<Stage,6> stages{};
    std::uint8_t stageCount=1,textureMask=0;
    bool perDrawFog=false;
    // Combiner buffer captures (Material::bufferRgbMask/bufferAlphaMask, the
    // converter's buffer_rgb_mask/buffer_alpha_mask) and its initial colour.
    std::uint8_t bufferRgbMask=0,bufferAlphaMask=0;
    std::uint32_t bufferColor=0;
};
// Owner thread of the renderer. Same bytes, same answer (no compile).
// The answer's material is good for the draws queued before the next look is
// asked for: ask before every draw or run of draws. beforeRenderer: called
// before a new look takes the slot of one this picture asked for (the caller
// drains its draw queue there); in a free slot, or in that of a look of an
// earlier picture, a new look needs no wait.
bool compileNative(Renderer&,const NativeProgram&,const SourcePixel&,CompiledSource&,SourceError* = nullptr,void (*beforeRenderer)() = nullptr);
// Every draw queued so far is drawn (game::beginFrame): no queued draw names
// a look until it is asked for again.
void looksDrawn();
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
// Every new look waits for the queued draws, as before Renderer::admitMaterial
// (flat-wait.txt, developer_script.cpp: the control of a whole run; at a
// standstill, where the A/B blocks run, no look is new). Owner thread.
inline bool newLooksWait{};
#else
constexpr bool newLooksWait=false;
#endif
// The cache's materials leave with the renderer's context (release).
void forgetCompiledSources();
// evicted: looks that gave their slot to a new one. waited: calls of
// beforeRenderer. reasons: refusals by cause (0..14 unused since the planner
// left the console), 15 stage/unit count, 16 pixel operations, 17 renderer.
struct SourceStatistics {unsigned long lookups,compiles,refused,evicted,waited;unsigned resident;unsigned long reasons[18];};
SourceStatistics sourceStatistics();
// The converted look of an authored program (look_bank.hpp): its native
// program (perDrawFog from the pixel operations), the parameters of its
// values, and the authored map and coordinate of each texture unit. False
// when no bank holds it.
bool lookProgram(const SourceCombiner&,const SourcePixel&,NativeProgram&,MaterialParameters&,
                 std::array<std::uint8_t,3>& maps,std::array<std::uint8_t,3>& coordinates,LookKey* missKey=nullptr);
// A program drawn before (a pane of the HUD, every picture): its answer from
// its own bytes, without the key, the banks and the native program. False
// when it is not known, or its material has left the cache; rememberLook
// keeps the answer compileNative just gave for it (maps and coordinates set).
bool recallLook(Renderer&,const SourceCombiner&,const SourcePixel&,CompiledSource&);
void rememberLook(const SourceCombiner&,const SourcePixel&,const CompiledSource&);
// The look compileNative or recallLook answered last, for a draw that is sent
// again as it was: askLook asks for it as they do, by its place in the cache.
// False: another look has the place since, or the cache was emptied.
struct LookPlace {std::uint32_t fill{};std::uint8_t entry{};};
LookPlace lastLook();
bool askLook(LookPlace);
// Fixed authored programs the 2D and effect code shares.
// One stage, the raster colour (PASSCLR).
SourceCombiner passColor();
// One stage, texture map 0 through coordinate 0, times the raster colour (MODULATE).
SourceCombiner modulateTexture();
// One stage, texture map 0 through coordinate 0 alone (REPLACE).
SourceCombiner replaceTexture();
// Standard 2D blending: source alpha over the destination, no depth, no cull.
SourcePixel blendedPixel();
}
