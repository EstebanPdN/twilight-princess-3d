#pragma once
#include "contracts.hpp"
#include "deform_map.hpp"
#if defined(DUSK_GAME_DIAGNOSTICS) || defined(DUSK_TEST_ORDERED_STRIP)
#include "strip_draw.hpp"
#endif
#if defined(DUSK_GAME_DIAGNOSTICS)
#include "spatial_visibility.hpp"
#include "vertex_visibility.hpp"
#include "distance_detail.hpp"
#endif
#include "fast_world.hpp"
#include "fog_mode.hpp"
#include "level_choice.hpp"
#include "light_rows.hpp"
#include "signed_sum.hpp"
#include "pica_direct.hpp"
#include "billboards.hpp"
#include "video_images.hpp"
#include "mesh_choice.hpp"
#include <citro3d.h>
#include <atomic>
#include <vector>

namespace dusk::pica {
// Diagnostic only (fill-probe.txt): every render target is scissored to its
// top-left 1/(n*n), so rasterisation, texturing and blending nearly vanish
// while vertex work stays. The GPU time difference measures fill. 0 = off.
inline unsigned fillProbe=0;
// Model::load sums the bytes of a bank's mesh or image once, not again for
// every part that draws it. The 114 parts of the restored spirit (45ce28590d76)
// share 8 images: 41.4 MB of sums over a 1 MB bank, at 14.7 ns a byte nearly all
// of its 624 ms (New 3DS). model-views.txt 0 sums them for every
// part, for an A/B.
// A checked view is borrowed only for one synchronous load of immutable bytes.
#if defined(DUSK_GAME_DIAGNOSTICS) || !defined(__3DS__)
inline bool reuseCheckedViews=true;
#else
inline constexpr bool reuseCheckedViews=true;
#endif
// Left free for what a picture may still ask for: the glow's surfaces, 43,520
// bytes, as much again and twice that for two eyes. Two eyes themselves have
// theirs from the start, the intermediate chain since the first copy.
constexpr std::size_t videoReserve=256u<<10;
constexpr bool videoFits(std::size_t bytes,std::size_t freeBytes) {
    return bytes && bytes%16==0 && freeBytes>=videoReserve && bytes<=freeBytes-videoReserve;
}
constexpr unsigned halfBytes(GPU_TEXCOLOR format) {
    switch(format){
    case GPU_RGBA8: return 8;
    case GPU_RGB8: return 6;
    case GPU_RGBA5551: case GPU_RGB565: case GPU_RGBA4: case GPU_LA8: case GPU_HILO8: return 4;
    case GPU_L8: case GPU_A8: case GPU_LA4: case GPU_ETC1A4: return 2;
    default: return 1;
    }
}
// 3dbrew's pitfall: a four-bit image in VRAM read by unit 1.
constexpr bool unitReadsVideo(unsigned unit,GPU_TEXCOLOR format) {
    return unit!=1 || (format!=GPU_ETC1 && format!=GPU_L4 && format!=GPU_A4);
}
// Native mesh triangle order (Model::load, runtime/vertex_order.hpp): a mesh
// that every part draws opaque with depth test and depth writes gets its
// triangles in an order that misses the PICA's vertex store less (same
// triangles, same winding, no vertex renumbered). The packs keep the order of
// the game's strips. native-order-off.txt turns it off for an A/B.
inline bool orderedMeshes=true;
// Game thread only: set while game_assets.cpp prepares a lone late asset (read
// by the reader thread, more than lateLoadPictures after the load before it).
// That load happens in a picture of an open room, and ordering costs ~1.5 ms a
// mesh on the console (Ordon houses: a 114 KB pack took 9.2 ms to load, 5.9
// without the order), so such a mesh keeps the pack's order.
inline bool orderPaused=false;
struct MeshOrderTotals {std::uint32_t all{},kept{},failed{},meshes{},ordered{},missesBefore{},missesAfter{},indices{};std::uint64_t ticks{};};
inline MeshOrderTotals meshOrderTotals; // game thread (Model::load) only
namespace visibility {struct Box;}
namespace cooked {struct Ready;}
// The first uniform row of the projection the draw being issued applies
// (rows x, y, z, w follow), -1 outside a renderer draw: the GPU guard's
// stereo copy (runtime/gpu_canary_ctru.cpp) shifts the left eye's y row.
// Per thread: each drawing thread issues its own draws.
inline thread_local int stereoProjectionRow=-1;
struct Limits {
    std::size_t meshBytes=4<<20,textureBytes=4<<20,transientBytes=256<<10;
    unsigned drawsPerFrame=64;
    // Caller must initialize Citro3D with at least this command-buffer size.
    std::size_t commandBytes=512<<10;
    // Optional owner-thread completion and reclaim. Called only at a draw
    // boundary if the open Citro3D command span is too short.
    bool (*ensureWords)(std::uint32_t){};
    bool (*reserveCapture)(){};
    // Direct command words (pica_direct.hpp): the renderer sends the groups it
    // changed itself, register by register, instead of Citro3D's whole-group
    // emission. Off: every draw goes through C3D_DrawElements as before
    // (SD switch native-direct-off.txt, native/game_draw.cpp).
    bool directCommands=true;
    // Optional submission of completed draws. This runs before the next
    // packet changes any state or takes a pointer into the command span.
    bool (*prepareDraw)(){};
    // Counts a draw that needs neither a new command list nor more room for
    // its words; false (and nothing counted) when it does: prepareDraw then.
    bool (*countDraw)(){};
};
struct Statistics {
    std::uint64_t frames{},draws{},triangles{},rigidDraws{},weightedDraws{},uvDraws{},projectiveDraws{};
    unsigned frameDraws{};
    std::uint64_t fogPasses{},fogTriangles{},fogDropped{};
    // Draws whose lights went one by one with more than six of them.
    std::uint64_t lightsDropped{};
    // Intermediate chains composed, and refused (no buffer, wrong target).
    std::uint64_t intermediateChains{},intermediateRefused{};
    // Images with a copy in VRAM now, their bytes, and the ones there was no room for.
    unsigned videoImages{},videoRefused{};std::size_t videoBytes{};
    // The meshes' copies (their vertices and their lists apart), and how often
    // one that was to have one found no gap in their place.
    unsigned videoMeshes{},videoMeshRefused{};std::size_t videoMeshBytes{};
    std::size_t meshBytes{},textureBytes{},transientBytes{};
    // Storage savings must not postpone the old-room eviction threshold.
    // Includes all resident and retired meshes until the GPU frame completes.
    std::size_t meshBytesBeforePacking{};
    float previousGpuMilliseconds{},previousCpuMilliseconds{};
};
// Exclusive Citro3D owner, allocated at a stable address for its entire context
// lifetime. No calls from a worker, no interleaved legacy renderer or C3D calls.
// GameDraw is the explicit shared-game-frame adapter: its platform caller owns
// prior-work completion and invalidates the transitional backend state after
// each native model dispatch. Arbitrary interleaved public draws remain forbidden.
// initialize AFTER C3D_Init; releaseAfterContextDestroyed AFTER C3D_Fini.
// Targets are native caller-owned objects, retained through GPU completion.
// Draws and what of them was kept from earlier ones (Renderer::setKeptDraws).
struct KeptCounts {
    unsigned draws{},states{},rows{},rests{},checks{},wrong{},quick{},hints{};
    // Draws that did not go the short way (Renderer::quick), by the first
    // reason: no known rest, another program, another number of matrices or
    // images, another rest, rows written since, refused or odd values, what
    // the direct path waits for, words Citro3D holds back, an image, a state
    // not met before, a state changed since, room.
    std::array<unsigned,12> not_{};
};
class Renderer {
public:
    // Fresh vacant-slot uploads inside an open frame (the 2D/effect caches).
    // The caller has drained the draw queue first: no queued draw runs.
    class AdmitFresh {
        Renderer& renderer;bool was;
    public:
        explicit AdmitFresh(Renderer& r):renderer(r),was(r.admittingFreshAsset){r.admittingFreshAsset=true;}
        ~AdmitFresh(){renderer.admittingFreshAsset=was;}
        AdmitFresh(const AdmitFresh&)=delete;AdmitFresh& operator=(const AdmitFresh&)=delete;
    };
    Renderer()=default;
    Renderer(const Renderer&)=delete;
    Renderer& operator=(const Renderer&)=delete;
    bool initialize(const Limits&);
    bool begin(C3D_RenderTarget*); // NONBLOCK: busy returns without recycling.
    bool target(C3D_RenderTarget*); // Full target viewport/scissor, no implicit clear.
    bool clear(std::uint32_t color,std::uint32_t depth,bool colorBuffer=true,bool depthBuffer=true);
    bool scissor(unsigned left,unsigned top,unsigned right,unsigned bottom);
    // Drawing side: the pixel override the next draws take (pixelOverride).
    void setShapeOpacity(std::uint8_t value){opacity=value;}
    void setPixelOverride(unsigned value){pixelOverride=pixelOverrideOf(value);}
    bool end();
    bool releaseAfterContextDestroyed(); // Does not wait or destroy Citro3D.
    MeshHandle createMesh(std::span<const Vertex>,std::span<const std::uint16_t>);
    MeshHandle createMeshBytes(std::span<const std::byte> nativeVertices,std::span<const std::byte> nativeIndices);
    // immutable: nobody rewrites its bytes, so it may get a copy in VRAM (VideoImages).
    TextureHandle createTexture(const TextureInfo&,std::span<const std::byte> nativeTiledMipChain,bool immutable=false);
    // The same while queued draws may be running on the other thread (a new
    // image, image_cache.cpp): `fill` writes the native tiled mip chain where
    // the PICA reads it, and it has left the data cache before the handle
    // comes back. A slot or memory released in a picture stays taken until
    // the next one begins (collect), so no queued draw names what this takes.
    // It writes that slot and the textures' byte count alone: error(),
    // resourceFailure() and the pass belong to the drawing side. Refused:
    // another thread, no free slot, the budget, no memory, false from `fill`.
    TextureHandle admitTexture(const TextureInfo&,bool (*fill)(void* context,std::span<std::byte> texels),void* context);
    // The storage of a texture the owner rewrites in place (CPU-painted
    // images): the native tiled texels and their size, or null. Owner thread.
    void* textureStorage(TextureHandle,std::size_t& bytes);
    // VRAM a picture with one eye leaves alone, for the images' copies (VideoLoan).
    // The pair and the left copy of the frame live as long as this renderer.
    void lendVideo(void* memory,std::size_t bytes){loan.lend(memory,bytes);}
    MaterialHandle createMaterial(const Material&);
    // The same while queued draws may be running on the other thread (a new
    // look, source_material.cpp): a free slot, or `old`'s slot filled again,
    // whose handle ends there and which no queued draw may still name. It
    // writes that slot alone: error(), resourceFailure() and the pass belong
    // to the drawing side. Refused: another thread, no free slot, a material
    // with a fog table (the drawing side knows a table by its address).
    MaterialHandle admitMaterial(const Material&,MaterialHandle old={});
    // A ready model whose GPU part lies in `gpu` (linear memory, 128-byte
    // aligned): its meshes, images and materials take slots that point into
    // the block, and their handles go into the model's tables. The block's own
    // handle frees it, like theirs, once the GPU has finished the frame. All
    // or nothing: after a refusal the caller still owns `gpu`. published: its
    // bytes have left the processor's cache already.
    BlockHandle adopt(const cooked::Ready&,std::byte* gpu,bool published=false);
    bool release(MeshHandle);
    bool release(TextureHandle);
    bool release(MaterialHandle);
    bool release(BlockHandle);
    bool draw(MeshHandle,MaterialHandle,const std::array<TextureHandle,3>&,const DrawUniforms&);
    bool drawTransient(std::span<const Vertex>,std::span<const std::uint16_t>,MaterialHandle,const std::array<TextureHandle,3>&,const DrawUniforms&);
    // The same in parts, one draw each: their colours are written into the uniforms.
    bool drawTransient(std::span<const Vertex>,std::span<const std::uint16_t>,MaterialHandle,const std::array<TextureHandle,3>&,DrawUniforms&,std::span<const FlatPart>);
    // The same with `vertices` and `indices` written by `fill` straight into
    // the transient buffer (no copy), then checked as drawTransient checks
    // them. False from `fill`: refused (Error::invalidAsset), nothing drawn.
    bool drawTransientFilled(unsigned vertices,unsigned indices,MaterialHandle,const std::array<TextureHandle,3>&,const DrawUniforms&,
                             bool (*fill)(void*,Vertex*,std::uint16_t*),void* context);
    // Camera-facing quads built by the vertex unit (billboards.hpp,
    // billboard.v.pica): each record copied four times into the transient
    // buffer, the corner numbers and triangle indices from static streams.
    // billboardsPlain: the draw is one the billboard program reproduces
    // (what the plain rigid program would draw: unlit, identity palette, no
    // fog, projection, motion, warp or coordinate transform); otherwise the
    // caller expands the corners (drawTransientFilled). drawBillboards
    // checks every record (billboards::valid) before anything is drawn.
    bool billboardsPlain(MaterialHandle,const DrawUniforms&);
    bool drawBillboards(const BillboardFrame&,const std::byte* quads,unsigned count,MaterialHandle,const std::array<TextureHandle,3>&,const DrawUniforms&);
    // Publishing transient bytes to the GPU (GSPGPU_FlushDataCache, a
    // request to the GSP module: 16 µs for 256 B on the New 3DS).
    // Direct: each draw flushes what it wrote (drawTransient, the billboard
    // and filled draws, compacted indices, warp streams). Deferred (every
    // build unless one-flush-off.txt; A/B "drawflush" is the
    // direct control): a draw only marks its bytes, and publishPending
    // flushes everything marked in one request before the command list that
    // holds those draws reaches the GPU queue (GX_ProcessCommandList's
    // wrapper, gpu_sync_ctru.cpp). The flag may change between draws; marks
    // left by deferred draws are published by the next list either way.
    void setDeferredPublish(bool on){deferredPublish.store(on,std::memory_order_relaxed);}
    // Reuse of what the draws before left (KeptState): 0 off, 1 on, 2 make
    // everything again and count what would have differed. Before any draw.
    bool setKeptDraws(unsigned mode);
    static inline KeptCounts keptCounts{};
    static inline std::atomic<std::uint8_t> keptWanted{}; // Taken by begin().
    // uniformsRefusal, or its answer for a record like the one before.
    unsigned refusalOf(const DrawUniforms&,unsigned highestBone);
    void forgetRest(){restCount=0;}
    // Compare only: the record's bytes are those checked under this number.
    void checkRest(const DrawUniforms&,std::uint32_t checked);
    bool publishPending();
    // Cache flush requests for transient bytes and their KiB since the last call.
    void takePublishCounts(unsigned& flushes,unsigned& kib){
        flushes=publishFlushes.exchange(0,std::memory_order_relaxed);
        kib=unsigned(publishBytes.exchange(0,std::memory_order_relaxed)>>10);
    }
    // A colour image the GPU both renders into and samples (the shadow
    // image). Outside an open frame. VRAM only: a fill clears it. GPU_RGBA8 or
    // GPU_RGBA4, which are the same colour buffer formats too.
    TextureHandle createRenderTexture(unsigned width,unsigned height,C3D_RenderTarget*& target,GPU_TEXCOLOR format=GPU_RGBA8);
    // Shadow casters. While a caster slot is set (GameDraw, around a caster's
    // parts) every part drawn is remembered with its bone rows; drawCasters
    // draws the remembered parts with `white` into their slot's tile of
    // `image` (cleared first) and forgets them. The caller targets its pass
    // again afterwards. Forgotten at every frame start too.
    bool drawCasters(C3D_RenderTarget* image,std::span<const ShadowTile> tiles,MaterialHandle white,bool fast=true);
#if defined(DUSK_TEST_ZERO_UV)
    void testCasterSlot(std::uint8_t slot){casterSlot=slot;}
    // What only a model brings: motion samples, and a sampler table (its draws leave boxes out).
    MeshHandle testMotionMesh(std::span<const Vertex> v,std::span<const std::uint16_t> ix,unsigned motionWidth,std::span<const std::byte> samples){
        GeometryInfo info;if(!inspectGeometry(v,ix,info))return {};
        info.motionWidth=motionWidth;return uploadMesh(std::as_bytes(v),std::as_bytes(ix),info,samples);
    }
    bool testModelDraw(MeshHandle m,MaterialHandle p,const std::array<TextureHandle,3>& t,const DrawUniforms& u){
        const Samplers prepared{};return drawBound(m,p,t,u,&prepared);
    }
    // A part of a model as Model::submitPart draws it.
    bool testModelPart(std::uint32_t instance,MeshHandle mesh,MaterialHandle material,const std::array<TextureHandle,3>& textures,const DrawUniforms& u){
        const std::array<Sampler,3> samplers{};
        modelInstance=instance;const bool drawn=drawBound(mesh,material,textures,u,&samplers);modelInstance=0;return drawn;
    }
    // GameDraw::drawnRest: a record whose checked bytes the drawing side knows by number.
    std::uint32_t testRestOf(const DrawUniforms& u)const{return restOf(u);}
    void testRest(const DrawUniforms& u,std::uint32_t checked){if(keptDraws==1)restHint={&u,checked};else if(keptDraws)checkRest(u,checked);}
    void testRestDone(){restHint={};}
    MeshHandle testLevels(std::span<const std::byte> v,std::span<const std::byte> ix,const GeometryInfo& info,std::span<const std::byte> levels){return uploadMesh(v,ix,info,{},levels);}
#endif
    // Frame snapshot (the GX frame copy): the colour of `source` goes to a
    // linear scratch texture through the transfer engine, then `quads` (clip
    // corners, scratch coordinates) draw it into `image` with `copy` (one
    // unit, replace; sampled nearest). The caller sets its target again.
    TextureHandle createScratchTexture(unsigned w,unsigned h);
    bool drawSnapshot(C3D_RenderTarget* source,C3D_RenderTarget* image,TextureHandle scratch,MaterialHandle copy,
                      std::span<const Vertex> v,std::span<const std::uint16_t> ix,void* otherEye=nullptr);
    // The snapshot image model parts sample on unit 0 when their uniforms
    // ask for it (DrawUniforms::sceneSnapshot; Model::submitPart). Set once
    // by its owner before the first frame; read by the drawing side.
    void setSceneSnapshot(TextureHandle image,TextureHandle scratch={}){sceneSnapshotImage=image;depthScratch=scratch;}
    // Counted on the drawing side, read and reset by any thread (reports).
    // indices: what the drawn parts submitted; whole: what their whole meshes have.
    // lost: parts and tiles left out for a number the PICA does not take.
    struct CasterStatistics {unsigned remembered,drawn,overflow;unsigned long long replayTicks;unsigned replayCore,indices,whole,lost;};
    // Indirect warps (DrawUniforms::warps): draws and vertices given their
    // per-vertex warp, and draws with a warp left out, by WarpRefusal.
    struct WarpStatistics {unsigned long long draws,vertices;std::array<unsigned,unsigned(WarpRefusal::count)> refused;};
    WarpStatistics takeWarpStatistics(){
        WarpStatistics s{warpStats.draws.exchange(0,std::memory_order_relaxed),warpStats.vertices.exchange(0,std::memory_order_relaxed),{}};
        for(unsigned n=0;n<s.refused.size();++n)s.refused[n]=warpStats.refused[n].exchange(0,std::memory_order_relaxed);
        return s;
    }
    // Deformed draws (deformStream) and their vertices, and draws of a model
    // the game deforms left at rest: no map in its bank, or no stream.
    struct DeformStatistics {unsigned long long draws,vertices;unsigned atRest;};
    DeformStatistics takeDeformStatistics(){
        return {deformStats.draws.exchange(0,std::memory_order_relaxed),deformStats.vertices.exchange(0,std::memory_order_relaxed),
                deformStats.atRest.exchange(0,std::memory_order_relaxed)};
    }
    // signed_sum.hpp: stages that added a live register below zero with its
    // sign, and stages that could not (it added 0 there).
    struct SignedStatistics {unsigned long long stages,kept;};
    SignedStatistics takeSignedStatistics(){
        return {signedStats.stages.exchange(0,std::memory_order_relaxed),signedStats.kept.exchange(0,std::memory_order_relaxed)};
    }
    // Draws of a texture a pattern (BTP) shows instead of the one at rest,
    // and draws left at rest: the bank has no such number, or no room for it.
    struct PatternStatistics {unsigned long long draws;unsigned atRest;};
    PatternStatistics takePatternStatistics(){
        return {patternStats.draws.exchange(0,std::memory_order_relaxed),patternStats.atRest.exchange(0,std::memory_order_relaxed)};
    }
    CasterStatistics takeCasterStatistics(){
        return {casterStats.remembered.exchange(0,std::memory_order_relaxed),casterStats.drawn.exchange(0,std::memory_order_relaxed),
                casterStats.overflow.exchange(0,std::memory_order_relaxed),
                casterStats.replayTicks.exchange(0,std::memory_order_relaxed),casterStats.replayCore.load(std::memory_order_relaxed),
                casterStats.indices.exchange(0,std::memory_order_relaxed),casterStats.whole.exchange(0,std::memory_order_relaxed),
                casterStats.lost.exchange(0,std::memory_order_relaxed)};
    }
    Error error()const{return failure;}
    bool frameActive()const{return open;}
    std::uint64_t stateVersion()const{return stateSerial;}
    // The scissor box the last scissor() set, while it holds (target() clears it).
    bool scissorIs(unsigned left,unsigned top,unsigned right,unsigned bottom)const{
        return scissored&&scissorBox==std::array<unsigned,4>{left,top,right,bottom};
    }
    const Statistics& statistics()const{return stats;} struct ImageShare {std::array<std::size_t,9> placed{},left{},away{};std::size_t largestLeft{};unsigned crowded{};}; ImageShare imageShare()const; // KB of images by need: with a copy, without, and out of sight.
    const char* resourceFailure()const{return exhausted;}
    const Limits& limitsInUse()const{return limits;}
    void setModelLimits(std::size_t meshBytes,std::size_t textureBytes){limits.meshBytes=meshBytes;limits.textureBytes=textureBytes;}
    // The meshes the last choice looked at, the best first (owner thread).
    std::span<const MeshPiece> chosenMeshes()const{return meshPieces;}
    // Direct command words since the last call (drawing side counts them;
    // published at each pass start; read by any thread).
    struct DirectStatistics {
        std::array<std::uint64_t,direct::groups> words{},full{},delta{};
        std::uint64_t draws{},flushes{},fallbacks{},matrixRows{},recordBytes{},largeDraws{};
        bool on{};
    };
    DirectStatistics takeDirectStatistics();
    // Drawing side: a queued record of this size is about to be drawn.
    void countRecord(std::size_t bytes){directCounts.recordBytes+=bytes;}
private:
    friend class InstanceBatch;
    friend class Model;
    friend class Scene;
    friend class GameDraw;
    friend class GameAssets;
    friend struct ModelCook; // The Mac's cooker and its test (model_cook.hpp).
    friend struct RendererLoan;
    enum class Copy:std::uint8_t {never,undrawn,queued,made,refused};
    struct Mesh {
        void* data{}; GeometryInfo info{}; visibility::Box* bounds{};
#if defined(DUSK_GAME_DIAGNOSTICS) || defined(DUSK_TEST_ORDERED_STRIP)
        strips::View alternate{};
#endif
        bool fine{}; // 24-index boxes follow the 96-index ones in bounds.
        // Model-space sphere around every vertex of a mesh with bounds
        // (centre, radius; a negative radius when there is none).
        std::array<float,4> sphere{0,0,0,-1};
#if defined(DUSK_GAME_DIAGNOSTICS)
        MeshHandle linkSource{};
        void* spatial{};
        const detail::Recipe* detailMap{};
#endif
        // Copies in VRAM of its parts (MeshPart, videoMeshes);
        // `data` stays the linear bytes.
        std::array<void*,meshParts> video{};
    };
    std::size_t extraBoundsBytes{};
    // The sphere of the rigid mesh drawBound passes to emit, else null.
    const std::array<float,4>* drawSphere{};
#if defined(DUSK_GAME_DIAGNOSTICS)
    std::size_t spatialBytes{};
    visibility::Clusters::Selection spatialSelection{};
    visibility::VertexVisibility clipSelection{};
    detail::Selection detailSelection{};
#endif
    void freeBounds(Mesh& mesh);
    struct Texture {
        C3D_Tex value{};std::size_t bytes{};
        // The other place of an image with a copy: the linear bytes while
        // value.data is the copy, the copy while draws read the linear ones.
        void* other{};Copy copy=Copy::never;
        std::uint32_t drawn{}; // The last picture that drew it (stats.frames).
        std::uint8_t need{}; // Of the draw that asked for the copy (imageNeed).
        bool crowded{}; // Others made way and it found no room even so.
    };
    // Images drawn for the first time in the last picture (emit), copied at
    // the start of the next: no list of it exists yet, so the copies run
    // before the first that reads them.
    static constexpr unsigned copiesAPicture=8;
    static constexpr std::size_t copyBytesAPicture=256u<<10;
    std::array<TextureHandle,64> copyQueue{};
    unsigned copiesQueued{};
    bool copiesRead{},copyRefused{},copyFreed{},copiesByNeed{true},copyGaps{};unsigned gapsClosed{};
    static void* linearBytes(const Texture&);
    void makeCopies(); // The last picture's lists are done and this one has none.
    bool placeCopy(Texture&);
    void dropCopy(Texture&); // Same moment.
    void dropCopies(); // All of them out; each asks again when it is drawn.
    bool makeRoom(Texture&);std::vector<std::pair<std::uintptr_t,Texture*>> copiesByAddress();void closeGaps();void sortQueue(); // Those that need theirs less make way.
    // Out of sight for two seconds or more.
    bool resting(const Texture& t)const{return std::uint32_t(stats.frames)-t.drawn>=60;}
    bool copyAcross(const void* linear,void* video,std::size_t bytes); // By the transfer engine.
    // An image nobody has drawn for so many pictures gives its copy up once
    // another finds no room (makeCopies).
    static constexpr unsigned copyRest=128,copySearch=64;
    unsigned refusedPictures{};
    // The meshes' copies: every meshChoicePeriod pictures their place is
    // shared out again by what was drawn since, and filled as the images are.
    // The copies that lost it stay until the memory is needed.
    std::array<MeshUse,1023> meshUse{}; // By slot; the drawing side counts.
    std::vector<MeshPiece> meshPieces; // Of the last choice, the best first.
    std::size_t nextPiece{},lastPiece{};
    VideoLoan meshPlace;void* meshMemory{};std::size_t meshRoom{},meshAsked{};
    unsigned meshPictures{},meshChoices{};
    bool meshPlaceAsked{},meshGaps{};
    VideoMeshes meshLevel{}; // This picture's.
    void shareMeshes(); // At the same moment as makeCopies.
    void chooseMeshes();
    void placeMeshes();
    bool dropPiece(); // The copy worth least of those not wanted.
    void dropPart(unsigned slot,MeshPart);
    void dropParts(unsigned slot);
    // The resident mesh being drawn: where the PICA finds its bytes, and the
    // count of what it reads of them. Everything else (transient lists,
    // streams, motion samples) stays where it is.
    struct Drawn {
        MeshUse* use{};std::uintptr_t from{};
        std::array<std::uint32_t,meshParts> end{}; // Of each part: one lies behind the other.
        std::array<const std::byte*,meshParts> video{};
    } drawnMesh;
    // The part of the drawn mesh that an address lies in; meshParts: it is not the mesh's.
    unsigned drawnPart(const void* p)const{
        const auto at=reinterpret_cast<std::uintptr_t>(p)-drawnMesh.from;
        unsigned part=0;while(part<meshParts&&at>=drawnMesh.end[part])++part;
        return part;
    }
    template<class T> const T* seenByPica(const T* p)const{
        const unsigned part=drawnPart(p);if(part==meshParts)return p;
        const auto at=reinterpret_cast<std::uintptr_t>(p)-drawnMesh.from-(part?drawnMesh.end[part-1]:0);
        const auto* copy=drawnMesh.video[part];
        return copy?reinterpret_cast<const T*>(copy+at):p;
    }
    struct DrawnMesh { // One draw of a resident mesh.
        Renderer& r;
        DrawnMesh(Renderer&,const Mesh&,MeshHandle);
        ~DrawnMesh(){r.drawnMesh={};}
    };
    void giveCopy(void*); // The memory of a copy, to where it came from.
    VideoLoan loan;bool twoEyes{}; // This picture draws both eyes: nothing of the loan is in use.
    C3D_RenderTarget* makeChainTarget();
    // The compiled environments and fog table own all static operations.
    // Keep only dynamic component selectors and the fixed draw controls.
    struct DrawState {
        struct Parameters {std::uint32_t constant{};std::array<std::uint8_t,4> constantBindings{};};
        std::array<Parameters,6> stages{};
        unsigned stageCount{},textureMask{};
        Blend blend{};BlendState customBlend{};Cull cull{};
        Compare depth{},alpha{};
        bool depthTest{},depthWrite{},colorWrite{},alphaWrite{};
        std::uint8_t alphaReference{},bufferRgbMask{},bufferAlphaMask{};
        std::uint32_t bufferColor{};
        bool perDrawFog{},fog{},fogDepthFlip{};
        bool fogBlack{},laterPass{},alphaTestDepthOnly{};
        Route route{};
        std::uint32_t fogColor{};
        void prepare(const Material& m){route=m.route;
            stageCount=m.stageCount;textureMask=m.textureMask;blend=m.blend;customBlend=m.customBlend;
            cull=m.cull;depth=m.depth;alpha=m.alpha;depthTest=m.depthTest;depthWrite=m.depthWrite;
            colorWrite=m.colorWrite;alphaWrite=m.alphaWrite;alphaReference=m.alphaReference;
            bufferRgbMask=m.bufferRgbMask;bufferAlphaMask=m.bufferAlphaMask;bufferColor=m.bufferColor;
            perDrawFog=m.perDrawFog;fog=m.fog;fogDepthFlip=m.fogDepthFlip;fogColor=m.fogColor;
            fogBlack=m.fogBlack;laterPass=m.laterPass;alphaTestDepthOnly=m.alphaTestDepthOnly;
            for(unsigned i=0;i<stageCount;++i)stages[i]={m.stages[i].constant,m.stages[i].constantBindings};
        }
    };
    struct Prepared {std::uint32_t serial{};DrawState state{};std::array<C3D_TexEnv,6> env{};C3D_FogLut fog{};std::uint8_t parameterMask{},parameterStages{};FogRoute fogRoute{};
        std::array<SignedStage,6> added{};}; // signed_sum.hpp
    // borrowed: the payload's bytes lie in a ready model's block.
    template<class T> struct Slot {T payload{};std::uint32_t generation=1;bool live{},retired{},borrowed{};};
    const char* exhausted="Resource limit";
    TextureHandle sceneSnapshotImage{},depthScratch{}; // setSceneSnapshot
    // IDs are private to this renderer, never stored in the converted banks.
    // Enough for a cutscene's models in memory beside the room's: story step
    // 30 has 705 meshes, 303 materials and 279 images.
    static constexpr unsigned slotBits=10,slotMask=(1u<<slotBits)-1;
    static_assert(std::tuple_size_v<decltype(meshUse)> ==slotMask);
    std::array<Slot<Mesh>,slotMask> meshes{};
    std::array<Slot<Texture>,slotMask> textures{};
    static_assert(sizeof(Prepared)<=sizeof(Material));
    std::array<Slot<Prepared>,512> materials{};
    std::array<Slot<void*>,256> blocks{};
    template<class T,std::size_t N> static Slot<T>* lookup(std::array<Slot<T>,N>& pool,std::uint32_t h){
        static_assert(N<=slotMask);unsigned i=(h&slotMask);if(!i||i>N)return nullptr;
        auto& s=pool[i-1];return s.live&&s.generation==(h>>slotBits)?&s:nullptr;
    }
    template<class T,std::size_t N> static int vacant(const std::array<Slot<T>,N>& pool,unsigned first=0){
        for(unsigned i=first;i<N;++i)
            if(!pool[i].live&&!pool[i].retired&&pool[i].generation<(0xffffffffu>>slotBits))return int(i);
        return -1;
    }
    template<class T> static std::uint32_t token(const Slot<T>& s,unsigned i){return s.generation<<slotBits|(i+1);}
    template<class T> static void recycle(Slot<T>& s){s.payload={};s.retired=s.borrowed=false;++s.generation;}
    template<class T,std::size_t N> bool retire(std::array<Slot<T>,N>& pool,std::uint32_t handle){
        if(!owner())return false;
        auto* s=lookup(pool,handle);if(!s)return fail(Error::invalidHandle);
        s->live=false;s->retired=toCollect=true;return true;
    }
    bool toCollect{}; // Something was retired since the last collect.
    bool owner();bool writable();bool fail(Error e){failure=e;return false;}
    void collect();
    static void compile(Prepared&,const Material&);
    void discardShaders();
    MeshHandle uploadMesh(std::span<const std::byte>,std::span<const std::byte>,const GeometryInfo&,std::span<const std::byte> motion={},std::span<const std::byte> levels={});
    using Samplers=std::array<Sampler,3>;
    bool drawBound(MeshHandle,MaterialHandle,const std::array<TextureHandle,3>&,const DrawUniforms&,const Samplers*,const DeformStream* = nullptr);
    bool emit(const Vertex*,const std::uint16_t*,const GeometryInfo&,Prepared&,const std::array<TextureHandle,3>&,const DrawUniforms&,const Samplers* = nullptr,
              const DeformStream* = nullptr);
    bool emitRanges(const Vertex*,const std::uint16_t*,const GeometryInfo&,Prepared&,const std::array<TextureHandle,3>&,const DrawUniforms&,const Samplers*,
                    const DeformStream*,const SingleRows&);
    // How emitRanges cut the meshes it drew last, by their indices. Drawing
    // side only, forgotten when a mesh is freed.
    struct Cut {const std::uint16_t* indices{};unsigned length{};SingleRows rows{};std::uint8_t count{};std::array<MatrixRange,6> ranges{};};
    std::array<Cut,64> cuts{};
    unsigned nextCut{};
    // emit with `dissolve` over the material.
    bool emitDissolving(const Vertex*,const std::uint16_t*,const GeometryInfo&,const Prepared&,const std::array<TextureHandle,3>&,const DrawUniforms&,const Samplers&,
                        const DeformStream*);
    // The positions (and normals) of one mesh of a model the game deforms,
    // read from the game's arrays into the transient arena once a picture:
    // a depth-only pass, the colour pass and the shadow share the stream.
    // Null, counted: this picture draws the mesh at rest.
    const DeformStream* deformStream(DeformedMesh*,const DeformedArrays&);
    // A warped draw's per-vertex coordinates (DrawUniforms::warps), written
    // to the transient arena: the stream replaces one free UV input per
    // warped unit, whose transform becomes the identity of that input.
    // False: the draw goes without its warps (counted by reason).
    // projectedInput: 1 + the UV input holding unit 0's offset when unit 0
    // is projected (the vertex program adds it times Q; u94.w), else 0. Also
    // without a warp, for ProjectiveTransform::ownUv.
    struct WarpStream {const float* data{};unsigned count{},projectedInput{};std::uint64_t vertexOrder{},streamOrder{};unsigned mask{};};
    bool warpStream(const Vertex*,const GeometryInfo&,unsigned textureMask,bool projected,const DrawUniforms&,
                    std::array<UvTransform,3>& transforms,WarpStream&);
    // What this renderer last handed to Citro3D inside the current pass.
    // emit skips every setter whose value is already in the context, so the
    // next draw flushes only what changed. Forgotten at every target() (the
    // start of each native pass: other code may have used Citro3D or written
    // registers between passes) and after anything that may reload state.
    struct Applied {
        struct Fragment {
            std::uint32_t cull,depthTest,depthFunc,writeMask,alphaTest,alphaFunc,alphaReference;
            std::uint32_t blend[6],blendColor;
            std::uint32_t earlyDepth; // 0 off, else 1 + GPU_EARLYDEPTHFUNC (diagnostic A/B "early" only)
            bool operator==(const Fragment&)const=default;
        };
        struct Combiner {
            std::uint32_t rgbMask,alphaMask,color,fogMode,fogFlip,fogColor;
            bool operator==(const Combiner&)const=default;
        };
        bool fixed{},fragmentValid{},combinerValid{};
        int attributes=-1,variant=-1;
        const void* buffer{};const void* samples{};
        const C3D_FogLut* fogTable{};
        Fragment fragment{};Combiner combiner{};
        unsigned textureValid{},environmentValid{};
        std::array<C3D_Tex,3> textures{};std::array<const C3D_Tex*,3> texturePointers{};
        std::array<C3D_TexEnv,6> environments{};
        std::array<std::uint8_t,6> unitsRead{}; // The texture units each of them names.
        std::array<std::uint32_t,3> rowValid{};
        std::array<Row,96> rows{};
        // The fast world program's bool uniforms and loop counter i0
        // set since the last forgetApplied (their values are in Citro3D's
        // copies; setFastWorld).
        bool boolsValid{},loopValid{};
    };
    Applied applied{};
    // Kept draws (setKeptDraws). Most draws of a picture leave the
    // PICA as the same draw of the picture before left it, or read the same
    // lights and fog as the draw before them. Making that again costs the Old
    // 3DS more than anything else in a draw: its code and data do not fit in
    // 16 KB of cache each.
    // KeptState: the fragment state, texture units and combiner stages of a
    // material with its images (directShadow after its draw), beside all that
    // decided them. The words of a hit go out as differences (replayState);
    // Citro3D's copies then hold older values, so what `applied` says of a
    // group that changed is forgotten and the next ordinary draw sets it whole.
    struct KeptState {
        const Prepared* material{};std::uint32_t serial{};
        std::array<std::uint32_t,3> images{};
        std::array<const void*,3> data{};const void* other{};
        std::array<std::uint32_t,3> param{},lod{};
        Samplers samplers{};MaterialParameters parameters{};
        std::uint8_t fog{},cull{},pixels{},textures{};
        bool valid{};
        std::uint8_t fogStage{}; // 6: none.
        direct::EffectWords effect{};
        std::array<direct::UnitWords,3> units{};std::array<direct::StageWords,6> stages{};
        std::uint32_t texConfig{},texShadow{};
    };
    static constexpr unsigned keptStates=512,looseStates=64; // The flat draws' behind the models'.
    KeptState* states{};
    const KeptState* replay{};std::uint32_t replayFog{};
    std::uint8_t keptDraws{}; // 0 off, 1 on, 2 compare only.
    KeptState* keptState(const Prepared&,const std::array<TextureHandle,3>&,const MaterialParameters* loose);
    // A flat draw's own samplers when they stand for all its images and are
    // checked: it is then drawn as a model's part, with the short way of one
    // like it before. Null: as ever.
    const Samplers* looseSamplers(const Prepared&,const std::array<TextureHandle,3>&,const DrawUniforms&);
    bool sameState(const KeptState&,const Prepared&,const std::array<TextureHandle,3>&,const std::array<C3D_Tex*,3>&,const void* other,const Samplers&,
                   const DrawUniforms&,unsigned fog)const;
    void keepState(KeptState&,const Prepared&,const std::array<TextureHandle,3>&,const std::array<C3D_Tex*,3>&,const void* other,const Samplers&,
                   const DrawUniforms&,unsigned fog,unsigned fogStage);
    void replayState(direct::Span&);
    // The short way of a draw whose material, images, lights and fog are all
    // as they were kept. False: not one of those, nothing was changed.
    bool quick(const Vertex*,const std::uint16_t*,const GeometryInfo&,Prepared&,const std::array<TextureHandle,3>&,const DrawUniforms&,const Samplers&);
    bool leftSame(const KeptState&)const;
    // KeptRest: what a DrawUniforms holds beside its matrices, its material's
    // parameters and its samplers, checked once (refusalOf); the slots of the
    // record drawn now that hold the same, by their address.
    static constexpr std::size_t restBegin=offsetof(DrawUniforms,viewProjection),restPoints=offsetof(DrawUniforms,points),
        restAfter=offsetof(DrawUniforms,linearFog),restEnd=offsetof(DrawUniforms,material);
    struct KeptRest {std::array<std::uint32_t,(restEnd-restBegin)/4> words{};unsigned points{};NormalForm form{};std::uint32_t id{};} rest{};
    std::uint32_t restIds{};
    // A record whose drawing side knows its number (GameDraw::drawnRest).
    std::pair<const DrawUniforms*,std::uint32_t> restHint{};
    std::array<std::pair<const DrawUniforms*,std::uint32_t>,8> restKnown{};unsigned restCount{};
    std::uint32_t restOf(const DrawUniforms& u)const{for(unsigned n=0;n<restCount;++n)if(restKnown[n].first==&u)return restKnown[n].second;return 0;}
    // KeptRows: the last draw whose uniform rows came from nothing else than
    // that and its matrices. The next with the same sends its matrices alone.
    struct KeptRows {
        std::uint32_t rest{},serial{};unsigned matrices{};int variant=-1;unsigned textures{},count{};
        FogRoute fog{};NormalForm form{};bool rigid{},uv{},normals{},posed{};
    } keptRows{};
    std::uint32_t rowSerial{}; // Every row written and every program bound.
    // Intermediate chains (Route, drawBound): the 240x400 RGBA8 colour buffer
    // the passes draw into (its depth buffer is the main target's, borrowed
    // read-only for the chain), the 256x512 texture the composite samples
    // (a transfer-engine copy, as the frame snapshot) and the main target the
    // chain returns to. Created at the first chain; drawing side only.
    C3D_RenderTarget* chainTarget{};TextureHandle chainTexture{};C3D_RenderTarget* chainMain{};
    bool chainOpen{};
    // The scissor set since the last target() (scissor()), kept across the
    // chain's target switches.
    std::array<unsigned,4> scissorBox{};bool scissored{};
    bool retarget(C3D_RenderTarget*);
    bool beginChain();
    bool composeChain(DrawUniforms&,std::array<TextureHandle,3>&);
    // Remembered caster parts (drawCasters); drawing side only.
    struct CasterPart {MeshHandle mesh{};std::uint16_t firstRow{};std::uint8_t bones{},slot{};DeformStream deformed{};
        std::uint32_t poseInstance{},poseShape{};};
    std::uint8_t casterSlot{};
    // Drawing side: which model the parts drawn now are of, for the lists of
    // fewer triangles it takes; 0: it is drawn whole.
    std::uint32_t modelInstance{};
    level_choice::Memory levelMemory{};
    // The list a mesh of that model is drawn with in this picture, by its run
    // (level_map.hpp), or null: whole.
    const Level* pictureLevel(MeshHandle,const std::byte* run,const DrawUniforms&);
    // Drawing side: 0, or 1 + a Cull every model part takes instead of its
    // material's (a reflected camera's forced cull; game::setShapeCull).
    std::uint8_t cullOverride{};
    // Drawing side: the PixelOverride every model part takes
    // (game::setShapePixel).
    std::uint8_t opacity{255},eyePattern{};
    std::uint8_t pixelOverride{};
    // Drawing side: what the model parts dissolve by, or null
    // (game::setShapeDissolve).
    const Dissolve* dissolve{};
    unsigned casterCount{},casterRowCount{};
    std::array<CasterPart,256> casterParts{};
    std::array<Row,4096> casterRows{};
    struct {std::atomic<unsigned> remembered{},drawn{},overflow{};std::atomic<unsigned long long> replayTicks{};std::atomic<unsigned> replayCore{},indices{},whole{},lost{};} casterStats;
    struct {std::atomic<unsigned long long> draws{},vertices{};std::array<std::atomic<unsigned>,unsigned(WarpRefusal::count)> refused{};} warpStats;
    struct {std::atomic<unsigned long long> draws{},vertices{};std::atomic<unsigned> atRest{};} deformStats;
    struct {std::atomic<unsigned long long> stages{},kept{};} signedStats;
    struct {std::atomic<unsigned long long> draws{};std::atomic<unsigned> atRest{};} patternStats;
    DrawUniforms casterUniforms{};
    void rememberCaster(MeshHandle,const DrawUniforms&,const DeformStream*);
    bool emitCaster(const Vertex*,const std::uint16_t*,const GeometryInfo&,const DrawUniforms&);
    void forgetApplied(){applied.fixed=applied.fragmentValid=applied.combinerValid=false;applied.attributes=applied.variant=-1;
        applied.buffer=applied.samples=nullptr;applied.fogTable=nullptr;applied.textureValid=applied.environmentValid=0;applied.rowValid={};
        applied.boolsValid=applied.loopValid=false;
        ++rowSerial;directShadow.forget();directRows={};publishDirect();}
    // Direct commands (Limits::directCommands, checked at initialize): what
    // this renderer last sent of the groups it sends itself, the uniform rows
    // set since the last draw (bit n of word n/32), the drawing side's counts
    // and the draws checked against Citro3D's context (the first ones).
    bool direct{},directRecognised{};unsigned directChecks{};
    direct::Shadow directShadow{};
    // What binding the current target turned on (C3Di_FrameBufBind).
    direct::AccessWords boundAccess{15,15,3,3};
    std::array<std::uint32_t,3> directRows{};
    // The fast world program (slot fastWorldSlot, every build since 107): its bool
    // and loop uniforms from the draw's rows (fast_world.hpp), set before
    // each of its draws. Direct: the words wait for the next draw (directBools,
    // directLoop) while Citro3D's copies already hold them.
    void setFastWorld(unsigned location,bool motion,NormalForm form,const fast_world::Quad& quad,bool pair);
    bool directBools{},directLoop{};DVLB_s* straightBinary{};int straightWanted{-1};direct::CodeState straightNow{};direct::SharedCode straightCode{};direct::CodeState sendProgram(direct::Span& s);void leaveStraight();bool loadStraight(); // The straight programs, by place: the next draw's and what the PICA has; -1: Citro3D's.
    direct::Statistics directCounts{};
    std::uint64_t directFallbacks{};
    struct {std::array<std::atomic<std::uint64_t>,3*direct::groups+6> values{};} directPublished;
    void publishDirect();
    // A uniform row of the bound program: Citro3D's setter, or (direct) the
    // row kept in Citro3D's array and sent with the next draw.
    void setRow(unsigned at,const Row& x);
    // The indexed triangle draw of emit/emitCaster: C3D_DrawElements, or the
    // direct path (directDraw). False: the direct path refused this draw and
    // Citro3D could not take it either (no draw went out).
    bool drawIndexed(unsigned count,const std::uint16_t* indices);void countProgram(unsigned count,const std::uint16_t* indices)const;
#if defined(DUSK_GAME_DIAGNOSTICS) || defined(DUSK_TEST_ORDERED_STRIP)
    strips::View activeStrip{};
    bool stripDrawing{};
    GPU_Primitive_t primitiveMode()const{return stripDrawing?GPU_TRIANGLE_STRIP:GPU_TRIANGLES;}
#else
    static constexpr GPU_Primitive_t primitiveMode(){return GPU_TRIANGLES;}
#endif
    bool directDraw(unsigned count,const std::uint16_t* indices);
    void directFallback(unsigned count,const std::uint16_t* indices);
    Limits limits{};Statistics stats{};Error failure=Error::none;
    const void* ownerTls{};
    // The thread that runs a queued native draw (GameDraw::runQueued) while it
    // holds the GPU loan of the second-core queue (runtime/gx_worker.hpp: one
    // thread at a time owns the GPU and Citro3D). Set and cleared by that
    // thread around the draw; the owner thread never uses the renderer while
    // a queued draw may run (it syncs the queue first).
    std::atomic<const void*> borrowerTls{};
    bool admittingFreshAsset{}; // Only GameAssets can enter this scope between shape submissions.
    bool ready{},open{},emitted{},hasDepth{},passEmitted{};
    C3D_RenderTarget* activeTarget{};
    unsigned width{},height{};
    std::uint64_t stateSerial{};
    std::byte* transient{};
    // Deferred publication (setDeferredPublish): the marked byte range of
    // `transient`, empty when begin > end. Written by the thread that draws
    // and taken by the thread that hands a list to the GPU (the same thread:
    // the GPU's owner); atomics keep a crossing harmless.
    std::atomic<bool> deferredPublish{};
    std::atomic<std::uint32_t> pendingBegin{~0u},pendingEnd{0};
    std::atomic<std::uint32_t> publishFlushes{};
    std::atomic<std::uint64_t> publishBytes{};
    bool publish(void* data,std::size_t bytes);
    const std::byte* placeTransient(std::span<const Vertex>,std::span<const std::uint16_t>,const DrawUniforms&,GeometryInfo&);
    C3D_Tex unusedSampler{}; // Fog ramp. Never replaces a missing model texture.
    std::array<C3D_Tex,3> samplerViews{}; // Borrowed per-unit views; never separately delete shared pixels.
#if defined(DUSK_GAME_DIAGNOSTICS)
    static constexpr unsigned programCount=21,fastWorldSlot=17,billboardSlot=18,fogTableSlot=19,eachLightSlot=20;
    // The fast world program, or the control of an A/B of it: one reads GX's
    // fog table, the other takes every light on its own.
    static constexpr bool fastWorldProgram(unsigned slot){return slot==fastWorldSlot||slot==fogTableSlot||slot==eachLightSlot;}
    static constexpr bool closedFog(unsigned slot){return slot==fastWorldSlot||slot==eachLightSlot;}
    static constexpr bool pairedLights(unsigned slot){return slot==fastWorldSlot||slot==fogTableSlot;}
#else
    static constexpr unsigned programCount=7,fastWorldSlot=5,billboardSlot=6;
    static constexpr bool fastWorldProgram(unsigned slot){return slot==fastWorldSlot;}
    static constexpr bool closedFog(unsigned slot){return slot==fastWorldSlot;}
    static constexpr bool pairedLights(unsigned slot){return slot==fastWorldSlot;}
#endif
    std::array<DVLB_s*,programCount> binaries{};
    std::array<shaderProgram_s,programCount> programs{};
    std::array<bool,programCount> programInitialized{};
    std::array<int,programCount> uniformLocations{-1,-1,-1,-1,-1,-1,-1};
    // Static streams of drawBillboards, past the transient budget in the same
    // allocation: corner numbers (k, 0, 0, 0) of maxBillboards quads and their
    // triangles (4q, 4q+1, 4q+2, 4q, 4q+2, 4q+3, as expand writes them).
    static constexpr std::size_t boardCornerBytes=4u*4u*maxBillboards,boardIndexBytes=6u*2u*maxBillboards;
    const std::byte* boardCorners{};
    const std::uint16_t* boardIndices{};
    const BillboardFrame* boardFrame{}; // During drawBillboards' emit only.
};
}
