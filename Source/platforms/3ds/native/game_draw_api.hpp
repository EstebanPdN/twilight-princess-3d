#pragma once
#include "game_source.hpp"
#include "camera.hpp"
#include "source_material.hpp"
#include "image_cache.hpp"
#include "billboards.hpp"
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
// Game-facing boundary: no SDK/source-platform graphics types or command data.
namespace dusk::pica {
struct LineFrame;
// The kind of a queued native record (game_draw.hpp QueuedHead). 8 is the
// bloom job's place among them where the drawing thread's work is timed
// (DrawWorkerTimes).
enum class QueuedKind:std::uint32_t{model=1,foliage=2,flat=3,casters=4,snapshot=5,clouds=6,billboards=7,lines=9};
}
namespace dusk::pica::game {
// The game's log for the engine's rare diagnostic lines (main.cpp sets it;
// host tests leave it empty).
inline void (*logLine)(const char* text)=nullptr;
// Test switch texture-budget-test.txt: 32 MB of model images (uncompressed
// banks in the emulator); set before the renderer starts. Never shipped.
inline bool textureBudgetTest=false;
bool initialize(void* nativeTarget); // After Citro3D init; stable native target.
// The models of data.twilight, once it is open, are the ones drawn. Null, or
// why not: their layout is another version's.
const char* useReadyModels();
bool beginFrame();
#if defined(__3DS__)
void prepareEntrance(bool warming,const char* stage,int room,int point,int layer);
#endif
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
void reportEntrance();
#endif
bool endFrame();
bool frameActive();
unsigned pictureNumber(); // one more at every beginFrame
// Owner thread, once the queued draws have joined. The renderer reports
// physical model passes; the last shape's part count is not a frame count.
struct FrameCounters {
    std::uint64_t triangles{}, droppedFog{}, refusedChains{};
    unsigned draws{}, meshBytes{}, textureBytes{}, omitted{}, pending{}, deferred{};
#if defined(DUSK_GAME_DIAGNOSTICS)
    unsigned banksOpened{},bankBytes{},bankPrepareUs{},bankUploadUs{};
    unsigned videoImages{},videoBytes{},videoRefused{}; // copies in VRAM (renderer.hpp VideoImages)
    unsigned videoMeshes{},videoMeshBytes{},videoMeshRefused{}; // the same of meshes
#endif
};
inline unsigned omittedShapes{};
// What a model without a usable native asset does (missing, unreadable,
// damaged, or without room in memory). False, the game people play: its shapes
// are left out, counted above and logged once per model, and the game goes on.
// True: the game stops at the first one, so a gap in the conversion cannot go
// unnoticed. That is every diagnostic build (native-missing-skip.txt turns it
// off there, but for the memory) and every test route.
extern bool unusableModelStops;
// Names a model on the lower screen and in the log at its first shape left
// out, for whatever reason (J3DModelData; companion_game.cpp sets it).
inline void (*modelLeftOut)(const void* modelData)=nullptr;
FrameCounters frameCounters();
bool target(void* nativeTarget);
// Explicit high-level camera publication. Only the retained main display target
// is admitted yet. Projection is authored clip [-W,0], not a command/register.
bool publishCamera(void* nativeTarget,const Matrix&,const CameraRegion&);
// Cross-thread notification only. The render owner publishes camera data.
void notifyCameraChange() noexcept;
void invalidateCamera(); // Unconverted pass/state changes invalidate, never translate.
bool applyCamera(DrawUniforms&); // Pure parameter copy; no SDK calls.
bool clear(unsigned char r,unsigned char g,unsigned char b,unsigned char a);
bool drawShape(const void* gameModel,unsigned shape);
// Source-identified automatic factory; missing producer inputs refuse before
// native GPU allocation. No source command decoding or legacy fallback.
bool drawSourceShape(const void* gameModel,unsigned shape,const SourceIdentity&,
                     GameSourceProducer,void* user,unsigned availableInputs);
void forget(const void* gameModel); // Game model destruction; idempotent.
// Owner thread, around a run of shapes in their own pass (a reflected
// camera's, d_a_mirror.cpp; the portal in the black stone,
// d_a_obj_mirror_chain.cpp): `scissor` (game framebuffer region, within the
// camera's) replaces the camera's scissor for the shapes drawn or queued
// next; null restores it. Set it before the run's pass begins (the queue
// applies a pass's scissor at its first record). A region without a pixel in
// the camera's leaves those shapes out (shapesClippedAway, read by
// J3DNativePass::shape). False: refused, the camera's scissor.
bool setShapeScissor(const CameraRegion* scissor);
inline bool shapesClippedAway{};
// 0: every shape part takes its material's cull; 1 + Cull: that one instead.
void setShapeCull(unsigned value);
// The pixel operations of the shapes drawn or queued next (PixelOverride).
// A model's joint depth pass (mDoExt_invJntPacket): 0 the material's own; 1
// depth only (no colour or alpha update, no blend, depth LEQUAL with update;
// the material's alpha test and cull kept); 2 as 1 with the alpha test off
// and back faces culled (GX_CULL_BACK). Later passes of a split material
// (equal depth, no depth update) draw nothing; an intermediate chain still
// fills its target and only its composite takes the override. 3: the shape
// had no depth pass because all of it has alpha 1 (solidAlpha); its colour
// draw replaces the picture and writes depth. That one and those above it: a
// blend and a depth write of the colour pass (writtenPixels).
void setShapePixel(unsigned value);
// Whether one value decides the alpha of all of a bound shape and its colour
// draw at alpha 1 gives the picture a depth pass before it would give: 0 no;
// opaqueAlpha: it is 1; else the parameter component that is the alpha
// (Stage::constantBindings selector). Owner thread.
std::uint8_t solidAlpha(const void* gameModel,unsigned shape);
// Game-thread shape state, captured by value before queue publication.
void setShapeAppearance(unsigned opacity, unsigned eyePattern);
// The vertex arrays of the shapes drawn or queued next, for a model the game
// deforms; default: at rest. Only the pointers are captured: the arrays must
// stand until the queue has drawn the shapes (J3DModel::calc syncs it).
void setShapeDeform(const DeformedArrays& arrays);
// The shapes drawn or queued next dissolve by an original image (its header,
// not padded) that `matrix`, three rows, lays over their posed positions: a
// last stage of the material as d_resorce.cpp addWarpMaterial adds it
// (contracts.hpp Dissolve). Owner thread, between two shapes: an image not
// resident yet drains the queue. Null image: whole. False: whole.
bool setShapeDissolve(const void* image,const float (*matrix)[4]=nullptr);
// Queued native shapes (the platform's second-core queue keeps them in the
// order the game issued its draws; runtime/gx_worker.hpp). setDrawQueue
// installs the push (false: not accepted now) and the sync that hands the
// GPU back to the owner thread. With a queue installed, beginFrame, endFrame
// and releaseAfterContextDestroyed sync first, and so does whatever gives
// back something a record names: a model that is unloaded (GameAssets::
// beforeUnload; forgetting an instance alone does not, no record names it)
// and a painted image. `borrowed`, when given, is called after each record
// that reads the game's own memory, with that memory [from,to): a deformed
// model's arrays (setShapeDeform), the images of a refraction (UnitWarp).
void setDrawQueue(bool (*push)(const void* record,std::size_t bytes),void (*sync)(),void (*borrowed)(const void* from,const void* to)=nullptr);
// Owner thread, at the start of a sequence of native shapes on `nativeTarget`:
// true when its shapes may be queued (a queue, the main target, a camera).
bool beginQueuedPass(void* nativeTarget);
void endQueuedPass();
// What the records of one queued pass share: the camera, and the pass's number
// (never zero, another at each).
struct PassView {
    const Matrix* rows{};
    float canvasWidth{},viewportWidth{};
    std::uint32_t pass{};
    // Where ShapePose::plain leaves the number of what the slot holds beside
    // its matrices and its material's parameters: the same number, the same
    // bytes, with every other section and number of the record at its default.
    // 0: a slot without one.
    std::uint32_t* rest{};
};
enum class Queued:unsigned char{queued,direct,failed};
// direct: not queued, nothing drawn; the caller syncs and uses drawSourceShape
// (a model to admit, a record too large, a queue that does not accept now).
// `others`: more models of the same data, drawn after gameModel in this order
// with everything but the matrices as gameModel has it: an instance batch, one
// record (m_Do_ext.cpp mDoExt_nativeInstancesUpdateDL). Only `queued` means
// drawn then: on any other result nothing is, and each model goes on its own.
// `pose`: where the producer finds a model's matrices; what no pixel of the
// picture can show is then not recorded (shape_bounds.hpp). Null: all of it is.
struct ShapePose {
    // Before a slot's matrices: `base` leads from them to view space, null
    // when they do so themselves. False: record the slot's pieces.
    bool (*open)(const void* gameModel,const UniformBinding& slot,const float (*&base)[4]) noexcept;
    // The three rows of a palette entry (UniformBinding::palette); null: unknown.
    const float (*(*matrix)(const void* gameModel,unsigned id) noexcept)[4];
    // A slot's parameters written at `at` (room for packed::maxBytes) byte for
    // byte as the producer and packed::pack leave them; `matrices`: as
    // packMatrices does (a slot that repeats the one before, another model of
    // a batch). Their end; null: this slot is the producer's.
    std::byte* (*plain)(const void* gameModel,const UniformBinding& slot,const PassView&,std::byte* at,bool matrices) noexcept{};
};
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
// The records ShapePose::plain writes. mode 0: none, the control; 1: every
// build's way; 2: the producer's record travels and the plain one is compared
// with it (plain-records.txt, A/B "plainrecords"). Records of shapes, those
// written plain, compared and different. Game thread only.
struct PlainRecords {unsigned mode{1},boot{1},records{},plain{},verified{},different{};};
extern PlainRecords plainRecords;
#endif
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
// queueSourceShape's: shapes asked for, and those that followed another of
// their model in the pass, whose binding was not looked for again. Off: it is,
// as before 2026-12-22 (A/B "boundonce"). Game thread only.
struct BoundOnce {bool on{true};unsigned shapes{},known{};};
extern BoundOnce boundOnce;
#endif
Queued queueSourceShape(const void* gameModel,unsigned shape,const SourceIdentity&,
                        GameSourceProducer,void* user,unsigned availableInputs,
                        std::span<const void* const> others={},const ShapePose* pose=nullptr);
// Why shapes were not queued (owner thread; reports only).
// boundHere: instances bound without the GPU on their way into the queue.
struct QueueStatistics {unsigned long queued,notBound,tooLarge,refusedPush,noPass,refusedPasses,boundHere;};
const QueueStatistics& queueStatistics();
void refusedQueuedPass(); // J3DNativePass: the platform did not open a queued run.
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
void setBindInQueue(bool on); // False: the direct path binds every new instance (diagnostic A/B "overlapsync").
#endif
// Owner thread: everything queued so far is drawn (the queue's sync).
void syncQueued();
// queueSourceShape after its binding (an instance bound to a model).
Queued queueShape(const void* gameModel,unsigned shape,std::span<const void* const> others={},const ShapePose* pose=nullptr);
// Native modules that draw through their own code (foliage.cpp): true while
// a queued pass is open; queueRecord copies `body` and the parameters into
// one record of that kind (drawn by the module's drawQueued). False: refused
// (failure() says why); a record the queue does not take is drawn here,
// after everything queued.
bool queuing();
bool queueRecord(QueuedKind kind,const void* body,std::size_t bodyBytes,const DrawUniforms&);
// The thread that holds the GPU, in queue order, with its current target.
// nullptr on success, else why the record could not be drawn.
const char* runQueued(const void* record,std::size_t bytes,void* nativeTarget);
// The queue's runner: as runQueued, but a draw the renderer refused (a corner
// that is no place, the picture's vertices or draws used up) is left out of
// this picture and counted (leftOut). What is wrong with the queue, the frame
// or a resource still ends the game.
const char* runQueuedOrLeaveOut(const void* record,std::size_t bytes,void* nativeTarget);
// Flat draws: geometry the game makes every picture (2D panes, text,
// particles, effects), already in the space of the camera rows given here
// (the CPU applied the per-draw matrix, colour and texture-coordinate
// transforms). Owner thread. Queued in order with every other queued draw
// when the platform's queue is on; otherwise drawn here (flat hooks).
struct FlatDraw {
    MaterialHandle material{};
    std::array<TextureHandle,3> textures{};
    std::array<Sampler,3> samplers{};
    std::uint8_t samplerMask{};
    // Unit 0's coordinates are places in the picture, a projection divided at
    // each corner: straight on the screen, where others are straight on the
    // surface. At one depth the two are the same (drawBillboards, drawLines:
    // not read).
    bool screenUv{};
    bool skyAtInfinity{};
    std::array<std::uint16_t,4> scissor{}; // physical left, top, right, bottom
    Matrix viewProjection{};
    // The draw's parameter colours (Stage::constantBindings) and, for a
    // material with perDrawFog, its fog (supplied set).
    MaterialParameters parameters{};
    LinearFog fog{};
    // None, or the draw in parts (at most maxFlatParts, together every index):
    // the GPU draws one after the other, all with the state above but for the
    // first parameter colour, which each has its own of.
    std::span<const FlatPart> parts{};
};
bool drawFlat(const FlatDraw&,std::span<const Vertex>,std::span<const std::uint16_t>);
// One unlit quad per owner, in the same camera space as a flat draw.
// An owner may change its index between pictures.
bool drawGroundMarks(const FlatDraw&,std::span<const Vertex>,std::span<const std::uint16_t>,
                     std::span<const std::uint32_t> owners);
// The same draw with its `count` vertices written in place by `fill` (no
// scratch copy; the queue's ring itself when there is room). `fill` must not
// queue, sync or draw; false from it leaves nothing queued and is returned
// (the caller counts why). flatInPlace: whether flat producers use it.
// settled: `fill` itself writes a zero for every position and coordinate
// under 2^-62 (settleFlat), so the vertices are not read back to do it.
bool flatInPlace();
bool drawFlatFilled(const FlatDraw&,std::size_t count,std::span<const std::uint16_t> indices,
                    bool (*fill)(void*,Vertex*),void* context,bool settled=false);
template<class Fill> bool drawFlatWith(const FlatDraw& d,std::size_t count,std::span<const std::uint16_t> indices,Fill& fill,
                                       bool settled=false){
    return drawFlatFilled(d,count,indices,[](void* c,Vertex* out){return (*static_cast<Fill*>(c))(out);},&fill,settled);
}
// The GPU's 24-bit floats hold no magnitude under 2^-62 and the renderer
// refuses one as a word: zero instead (a zero keeps its sign).
inline float settleFlat(float v){
    const auto bits=std::bit_cast<std::uint32_t>(v);
    return std::bit_cast<float>((bits&0x7fffffffu)-1u<0x207fffffu?0u:bits);
}
// Camera-facing quads (billboards.hpp) as one flat draw: a compact record per
// quad; the thread that holds the GPU writes the corners. `frame` must have
// passed billboards::prepare. False: refused (a quad outside the renderer's
// bounds, too many quads, or no frame open), nothing drawn or queued.
bool drawBillboards(const FlatDraw&,const BillboardFrame& frame,std::span<const Billboard> quads);
// The lines of one material (lines.hpp) as one flat draw: a record of the
// frame and its points (linestrips::pointBytes), which `fill` writes in place, the
// queue's ring itself when there is room; the thread that holds the GPU makes
// their vertices. `fill` must not queue, sync or draw. False: refused (a frame
// linestrips::valid refuses, or no frame open), nothing drawn or queued.
bool drawLines(const FlatDraw&,const LineFrame& frame,void (*fill)(void*,std::byte*),void* context);
// The game renderer's compiled authored materials and converted images
// (source_material.hpp, image_cache.hpp). Owner thread.
// An authored program through the look banks (look_bank.hpp): `parameters`
// receives its values for FlatDraw::parameters. A program no bank holds is
// refused (SourceError::combiner) and its key logged once (logLine).
bool compileFlatLook(const SourceCombiner&,const SourcePixel&,CompiledSource&,MaterialParameters& parameters,SourceError* = nullptr);
bool compileFlatNative(const NativeProgram&,const SourcePixel&,CompiledSource&,SourceError* = nullptr);
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
void setFlatRecall(unsigned mode);  // Recall::mode (image_cache.hpp)
void takeFlatRecall(unsigned& looks,unsigned& images,unsigned& different);
#endif
bool flatImage(const void* header,images::View&,const images::Palette* = nullptr,bool mutablePixels=false,bool intensity=false);
// Which part of an image flatImage gave can show (images::reach).
const Reach* flatReach(const images::View&);
// Indexed (C4/C8/C14X2) texels: `palette` names the palette they index.
bool flatRawImage(const void* texels,unsigned format,unsigned width,unsigned height,images::View&,bool mutablePixels=false,
                  const images::Palette* palette=nullptr);
// Also drops a painted image (writeFlatIndexedImage) of that identity.
void forgetFlatImage(const void* identity);
// CPU-painted image (the map's offscreen render, d_map_path.cpp): `identity`
// (an image header: at least 32 readable bytes, compared on every lookup so a
// reused address is not mistaken for the painting) becomes, for flat draws (flatImage), a width x height RGBA8 image whose
// texel (x,y) is lut[indices[y*stride+x]] (row 0: the authored top row; lut
// entries 0xRRGGBBAA). The first call creates the texture (drains the queue);
// later calls rewrite it in place. Owner thread, inside a frame, before the
// frame's draws that sample it: every draw of the frame sees the last write.
// At most 8 images (reserved or painted), each at most 1024x1024. False: not painted (the image
// keeps its previous pixels, or has none).
bool writeFlatIndexedImage(const void* identity,unsigned width,unsigned height,const std::uint8_t* indices,std::size_t stride,
                           const std::uint32_t* lut);
// The identity will be painted: until its first write, flat draws get no
// image for it (the authored buffer behind the header is not decoded).
bool reserveFlatImage(const void* identity);
bool isFlatPainted(const void* identity);
// Camera rows and the physical scissor of a flat pass (no GPU state):
// projection in the authored clip convention, viewport and scissor regions
// in the game's framebuffer coordinates.
bool prepareFlat(const Matrix& projection,const CameraRegion& viewport,const CameraRegion& scissor,FlatDraw&);
// The published world camera (publishCamera) as a flat pass: geometry in its
// view space (effects the CPU transformed), its viewport and scissor, and the
// canvas widths a radial fog needs. False without a camera for the main target.
bool prepareFlatCamera(FlatDraw&);
// sync: hands the GPU to this thread (everything queued is drawn first).
// drewHere: this thread drew natively (the platform's other renderer forgets
// its applied state). target: the platform's current render target.
void setFlatHooks(void (*sync)(),void (*drewHere)(),void* (*target)());
// The drawing side's renderer forgets what it applied: something else used
// the GPU context since its last record (the platform calls it).
void resumeQueued();
// Shadows (d_drawlist.cpp). The shapes drawn or queued while a caster slot
// is set (1..8; 0: none) are remembered with their bones; drawShadowCasters
// then draws them white into their slot's tile (tiles[slot-1]) of the shadow
// image, cleared first, in queue order after them. Receivers sample the
// image (shadowImage, shadowImageWidth x shadowImageHeight RGBA4, v up).
constexpr unsigned shadowImageWidth=256,shadowImageHeight=256;
void setShadowCaster(unsigned slot);
// Startup only: false leaves model shadows out (A/B of their cost).
void setShadowReplay(bool on);
// A/B switch: every shadow caster through the full emit() (caster-fast-off.txt).
void setCasterFastPath(bool on);
// A/B switch: the full emit() for the first `records` caster passes, then the fast path.
void setCasterFastLate(unsigned records);
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
// A/B switch "draft": queued model records are written in place in the draw
// queue (true) or in the producer's record and copied by the push (false).
// Counts since the last call: records written in place, copied, refused.
void setDrawDraft(bool on);
void takeDrawDraftCounts(unsigned& direct,unsigned& copied,unsigned& failed);
// A/B "wholeslots": a parameter slot that repeats the one before it is queued
// as its matrices (true, every build) or whole (false, the control). Counts
// since the last call: slots queued each way.
void setRepeatedSlots(bool on);
void takeSlotCounts(unsigned& repeated,unsigned& whole);
#endif
// Every build: a record of another pass keeps the target the
// drawing side set while nothing else drew in between (game_draw.cpp
// enterQueued). SD switch keep-target-off.txt and the diagnostic A/B
// "loosetarget" set the target again at every pass change (the control).
void setKeepTarget(bool on);
// What a draw left in the PICA is kept for the next like it (renderer.hpp
// setKeptDraws; kept-draws.txt). From the next picture on.
void setKeptDraws(unsigned mode);
struct KeptDraws {unsigned draws,states,rows,rests,checks,wrong,quick,hints,not_[12];}; // renderer.hpp KeptCounts
KeptDraws takeKeptDraws();
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
// The records that kept the target since the last call.
unsigned takeKeptTargets();
#endif
// Billboard records whose draw the billboard program reproduces are drawn
// by the vertex unit from their records (Renderer::drawBillboards) instead
// of four expanded corners: on in every build; off expands
// them on the CPU (boards-off.txt, diagnostic A/B "expandboards").
void setVertexBoards(bool on);
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
// Quads drawn each way since the last call.
void takeBoardCounts(unsigned& built,unsigned& expanded);
#endif
// Transient bytes (flat draws, billboards, compacted indices, warp streams)
// published to the GPU once per command list instead of once per draw
// (Renderer::publishPending; every build unless
// one-flush-off.txt, main.cpp; diagnostic A/B "drawflush" is the per-draw
// control). publishPendingTransient is the hook gpu_sync runs before each list.
void publishPendingTransient();
void setDeferredPublish(bool on);
// Cache flush requests for transient bytes and their KiB since the last call.
void takePublishCounts(unsigned& flushes,unsigned& kib);
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
// Queue drains before image or look cache misses (flatDrain) and their ticks, so far.
void flatDrainCounts(unsigned& drains,unsigned long long& ticks);
// What the flat draws asked for the first time since the last call: looks,
// those that took an older one's slot and those that waited for the queued
// draws (looksHeld: looks in the cache now); images, the waits for new ones
// and for changed bytes, and those refused beside the queued draws. drainsLeft:
// the drains that found draws the worker had not made.
struct FlatNews {
    unsigned looks,looksReplaced,looksWaited,looksHeld,images,imagesWaited,imagesRefused,drains,drainsLeft;
    unsigned long long drainTicks;
};
FlatNews takeFlatNews();
#endif
bool drawShadowCasters(std::span<const ShadowTile> tiles);
TextureHandle shadowImage(); // Empty: no shadow image (VRAM refused).
// Frame snapshot: the native GX frame copy (m_Do_graphic retry_captue_frame).
// `identity` (the copy image's ResTIMG) becomes, for flat draws, a
// width x height RGBA8 image in GX orientation, refreshed in queue order: the
// source rectangle (logical EFB units of a canvasWidth x canvasHeight canvas)
// sampled at LCD resolution for the standard 304 x 224 logical copy.
// Rectangles and offsets are always expressed in logical image units.
// firstRow: destination row of the rectangle's top (a viewport above the
// canvas); imageWidth x imageHeight: the copy image's own extent. A picture
// asks for several, told apart by their order in it: each is taken while
// something read that one in its last 30 requests. One left out (false) is
// taken by its first reader in the same picture, or never.
struct SnapshotCopy {float left{},top{},sourceWidth{},sourceHeight{},canvasWidth{},canvasHeight{};
                     unsigned width{},height{},firstRow{},imageWidth{},imageHeight{};};
// A transition consumes the copy on a later picture, even when no effect
// sampled it in the scene that is about to disappear.
bool takeSnapshot(const void* identity,const SnapshotCopy& copy,bool immediate=false);
// The image is the snapshot's copy image (flat draws may bind it).
bool isSnapshot(const void* identity);
// Model parts that project the game's frame copy (model plan bit 31): the
// snapshot image's extent in its 512x256 storage (GX coordinate s * scaleU,
// 1 - t * scaleV, as flat draws read it). Counts as a read; false while the
// copy is left out (queueShape takes it then and asks again; otherwise the part
// is not drawn).
bool sceneSnapshotScale(float& scaleU,float& scaleV);
struct SnapshotStatistics {unsigned long taken,refused,skipped;};
SnapshotStatistics snapshotStatistics();
// Caster parts remembered and drawn since the last call, those the full store did
// not take (overflow), and parts and tiles left out for a number the PICA does
// not take (lost).
// replayTicks: system ticks the caster replays took; replayCore: the core of the last one.
// indices: what the drawn parts submitted; whole: what their whole meshes have.
void takeShadowStatistics(unsigned& remembered,unsigned& drawn,unsigned& overflow,unsigned long long& replayTicks,unsigned& replayCore,
                          unsigned& indices,unsigned& whole,unsigned& lost);
// Indirect warps drawn per vertex since the last call: draws, vertices, and
// draws that had a warp left out, by WarpRefusal (contracts.hpp).
struct WarpStatistics {unsigned long long draws,vertices;std::array<unsigned,unsigned(WarpRefusal::count)> refused;};
WarpStatistics takeWarpStatistics();
// Draws of the shapes the game deforms and their vertices since the last call,
// and the draws left at rest (a bank without a deform map, or no room).
struct DeformStatistics {unsigned long long draws,vertices;unsigned atRest;};
DeformStatistics takeDeformStatistics();
// Combiner stages that added a live colour register below zero with its sign
// since the last call, and those that could not (native/signed_sum.hpp).
struct SignedStatistics {unsigned long long stages,kept;};
SignedStatistics takeSignedStatistics();
// Draws of a texture a pattern (BTP) shows instead of the one at rest since the
// last call, and those left at rest: a number the bank does not have, or an
// image without room (native/pattern_map.hpp).
struct PatternStatistics {unsigned long long draws;unsigned atRest;};
PatternStatistics takePatternStatistics();
// Direct command words (native/pica_direct.hpp) since the last call, by
// group (buffers, fragment operations, texture units, TEV stages, uniform
// rows, draw packets): words sent, groups sent whole, groups sent as their
// changed registers; draws, draws where Citro3D flushed other state first,
// draws handed back to Citro3D; on: the direct path is in use.
// matrixRows: palette rows among the uniform rows; recordBytes: the queued
// records drawn; largeDraws: draws of 9 to 16 matrices.
struct DirectStatistics {std::array<unsigned long long,6> words,full,delta;unsigned long long draws,flushes,fallbacks,matrixRows,recordBytes,largeDraws;bool on;};
DirectStatistics takeDirectStatistics();
#if defined(DUSK_GAME_DIAGNOSTICS)
// The meshes' copies in VRAM, and the hundredths of the indices drawn lately
// whose vertices, and whose lists, a place of each size would hold.
struct MeshPlaceReport {
    static constexpr std::array<unsigned,6> sizes{256,512,1024,1536,2048,3072}; // KB
    unsigned parts,kb,gaps;std::array<std::array<unsigned,2>,sizes.size()> held;
};
MeshPlaceReport meshPlaceReport();
#endif
// A layer of clouds, a blade of grass or a flower whose draw was refused: left
// out of this picture and counted, no reason to end the game (test 118: an
// event sent the camera away and the clouds of D_MN07 R15 ended it). Called on
// both sides of the queue (runQueuedOrLeaveOut).
void leftOut(const char* what); void reportImages(); // reportImages: one line of the log, who has the images' place in VRAM.
unsigned drawsLeftOut();
struct FlatStatistics {unsigned long queued,local,refused,vertices;};
const FlatStatistics& flatStatistics();
const char* failure();
// The last draw failed only because its parameter producer refused the shape
// (refusal 3): the shape can be left out without harm to the frame.
// A direct draw's producer refused its shape (or an invalid asset with no
// refusal code) before anything was submitted, the assets themselves fine:
// the refusal code plus one, or 0 when the failure is anything else. Also
// 0x1000 + GameAssetError for a model without a usable asset, while those do
// not stop the game (unusableModelStops).
unsigned refusedBeforeSubmit();
unsigned submittedParts();
bool releaseAfterContextDestroyed();
}
