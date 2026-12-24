#pragma once
#include <array>
#include <atomic>
#include <cstdint>

namespace dusk::pica::profile {
// A held camera, one total per model. On the draw lane the queue grants
// exclusive ownership to either the worker or the game thread. Only the
// game thread begins or ends a sample, after the queue joins. No references
// to models, no per-draw logging or allocation. Treat overflow as incomplete.
struct Row {
    std::uint64_t source{};
    std::uint32_t submitted{}, calls{}, triangles{}, lit{}, points{}, fog{}, rigid{}, unlit{};
    std::uint64_t lightTerms{},spotTerms{},unitTerms{},heavy{};
};
// What one kind of queued record drew (QueuedKind's numbers).
struct Kind {std::uint32_t records{},calls{},triangles{};};
struct Profile {
    static constexpr unsigned capacity=256;
    std::array<Row,capacity> rows{};
    std::array<Kind,10> kinds{};
    unsigned missed{},frames{};
    bool active{};
    void begin() {
        rows.fill({});
        kinds.fill({});
        missed=frames=0;
        active=true;
    }
    void picture() { if(active) ++frames; }
    void end() { active=false; }
    void add(std::uint64_t source,unsigned calls,unsigned triangles,bool lit,
             unsigned points,bool fog,bool rigid,unsigned spots=0,unsigned units=0) {
        if(!active) return;
        const unsigned hash=unsigned(source^(source>>32));
        for(unsigned i=0;i<capacity;++i) {
            auto& r=rows[(hash+i)%capacity];
            if(r.submitted&&r.source!=source) continue;
            r.source=source;
            ++r.submitted;
            r.calls+=calls;
            r.triangles+=triangles;
            if(lit)r.lit+=triangles;else r.unlit+=triangles;
            if(points)r.points+=triangles;
            r.lightTerms+=points*triangles;
            r.spotTerms+=spots*triangles;
            r.unitTerms+=units*triangles;
            if(points>2)r.heavy+=triangles;
            if(fog)r.fog+=triangles;
            if(rigid)r.rigid+=triangles;
            return;
        }
        ++missed;
    }
};
inline Profile held;
#if defined(DUSK_GAME_DIAGNOSTICS)
// One queued record: what the renderer's totals grew by while it ran.
template<class Statistics>
struct KindSpan {
    const Statistics& now;
    unsigned kind;
    std::uint64_t calls,triangles;
    KindSpan(unsigned k,const Statistics& s) : now(s),kind(held.active?k:0),calls(s.draws),triangles(s.triangles) {}
    ~KindSpan() {
        if(!kind||kind>=held.kinds.size())return;
        auto& k=held.kinds[kind];
        ++k.records;k.calls+=unsigned(now.draws-calls);k.triangles+=unsigned(now.triangles-triangles);
    }
    KindSpan(const KindSpan&)=delete;
    KindSpan& operator=(const KindSpan&)=delete;
};
#endif
// Set between pictures by the diagnostic controller. Both alternatives
// require a mesh validated as entirely single-weight on its first bone.
// Every build draws rigid meshes with the compact programs;
// A/B "fullrigid" restores the original rigid programs in B (DLLONG counts
// the draws that used them: slots 1, 3 and 10).
inline std::atomic<bool> compactRigid{true};
inline unsigned shortCalls{},shortWorld{},shortIndices{},longCalls{},longIndices{};
// A/B "fastworld": B draws with the fast rigid world program what would go
// through slot 8 (bool and loop uniforms in place of its draw-constant
// compares, identical outputs: native/fast_world.hpp). The renderer owner
// counts those draws and their indices (DLFAST per block).
inline std::atomic<bool> fastWorld{true};
inline unsigned fastCalls{},fastIndices{};
// Every build takes a draw's lights four at once where that costs less
// (native/light_rows.hpp packLights). A/B "singlelights": B takes all of them
// one by one as before, a seventh left out. The renderer owner counts the
// draws, their indices, the terms of lights beyond the four and the meshes it
// had to cut for them (DLQUAD per block).
inline std::atomic<bool> lightQuad{true};
inline unsigned quadDraws{},quadIndices{},quadSingles{},quadCuts{};
// The fast world program takes radial fog in closed form (native/fast_world.hpp
// fogSpread). A/B "fogtable": B's copy of the program reads GX's ten numbers as
// before. The renderer owner counts the draws in closed form and their indices
// (DLRADIAL per block).
inline std::atomic<bool> fogTable{};
inline unsigned closedFogDraws{},closedFogIndices{};
// One or two lights without a cone go together, a lane each (Tools/3ds/
// fast_world.py pair). A/B "eachlight": B's copy of the program takes each on
// its own as before. The renderer owner counts the draws that go together and
// their indices (DLPLAIN per block).
inline std::atomic<bool> eachLight{};
inline unsigned pairDraws{},pairIndices{};
// A refraction's coordinates are worked out for all the vertices of a draw in
// one run (native/warp_run.hpp). A/B "warprun": B goes vertex by vertex as
// before. The renderer owner counts the warps that took the run, their vertices
// and those the run handed back (DLWARP per block).
inline std::atomic<bool> warpRun{true};
inline unsigned warpRunDraws{},warpRunVertices{},warpRunBack{};
inline std::atomic<bool> casterProgram{};
inline std::atomic<unsigned> casterCalls{},casterIndices{};
// A/B "casterlevels", "castertexel": the shadow casters' parts, the indices they
// drew and those of their whole meshes (DLCASTLEVEL per block).
inline std::atomic<unsigned> casterParts{},casterDrawn{},casterWhole{};
// A/B "meshlevels": the parts of the picture drawn with a list of fewer
// triangles, their indices and those of the whole meshes, the models (and
// meshes that go alone) that took another list than in the picture before, and
// those that came back by more than one (DLLEVELS per block).
inline std::atomic<unsigned> levelParts{},levelDrawn{},levelWhole{},levelSteps{},levelLeaps{};
// The regular build always selects 24-index blocks where a mesh has them
// and the program with the cone term only for spot lights. The diagnostic
// build starts the same way. The A/B switches coarse and spotall restore
// the former paths as B.
inline std::atomic<bool> fineBounds{true};
// Candidate: the visibility boxes also test clip w = 0 (A/B "behind").
inline std::atomic<bool> eyePlane{};
// Candidate: a light's distance factor fixed per rigid draw within
// light_bound.hpp's tolerance (A/B "falloff"). Light terms (indices per
// point light) the renderer owner examined and fixed.
inline std::atomic<bool> fixedFalloff{};
inline unsigned falloffTerms{},falloffFixed{};
// A/B "parts": B blocks time the game thread's share of each native shape
// (J3DNativePass shapes and loose shapes, the producer, its palette copy,
// packing, the queue push, shapes drawn directly). The game thread alone
// switches, writes and reads these. abFinishBlock reports them as DLPARTS
// and clears them. A blocks measure what the clock reads cost.
// Also: the queue call of each shape (J3DNativePass submit),
// prepareQueued, and the producer's laps after the palette (setup: camera,
// material checks and motion; lights; fog; tail: registers, colours and
// coordinates; warp: the indirect warp scan up to the return).
// Also the particles and the 2D panes (DLFXPARTS): the
// batched particle lists (JPAResource.cpp native_draw_particle_batch, with
// their per-particle functions), the quads they emit (JPABaseShape.cpp
// emit_batch_quad, its corners included), the flat draws they send
// (JPANative.cpp submit, partly inside the quads), and the 2D flat draws
// (J2DNative.cpp drawPass: program, images, corners and the draw); counts
// of lists, particles by base shape type (child lists last), particle
// corners, 2D draws and their corners.
// `unseen`: the test that leaves out what is not in view (game_draw.cpp
// outOfView), part of queue.
struct PaintParts {
    std::uint64_t shape{},producer{},palette{},pack{},push{},direct{};
    std::uint64_t queue{},prepare{},setup{},lights{},fog{},tail{},warp{},unseen{};
    std::uint64_t jpaBatch{},jpaQuad{},jpaSubmit{},j2dDraw{};
    unsigned shapes{},slots{},directShapes{},pictures{};
    unsigned jpaLists{},jpaParticles{},jpaVertices{},j2dDraws{},j2dCorners{};
    std::array<unsigned,12> jpaShapes{};
};
inline bool paintTimers{};
inline PaintParts paintParts{};
// A/B "weather": every block times the weather packets on the game thread
// (d_kankyo_wether.cpp: snow, rain, housi, dark mist, clouds, sky, mud and
// odour) and counts the effect quads they send (KyrNativeQuads,
// KyrNativeBillboards) and their draws. B runs the candidate
// (weatherCandidate; none at the moment). Kept in every build since: the
// snow cull, the in-place flat draws with 384 corners,
// the dark mist as billboards, the snow flakes
// as leaning billboards, the housi's one rotation per quad
// and the snow cull from the billboard (d_kankyo_rain.cpp
// KyrNativeBillboards, native/billboards.hpp). DLWEATHERAB per block.
// A/B "weatherwork": B goes back to the former work (weatherFormer, the
// control) of the spores' tick and drawing (housi) and of the clouds.
// DLSPORES per block: `made` counts what took the new ways,
// weatherSporeTick times the ticks.
// Game thread only.
enum WeatherPart : unsigned {weatherSnow,weatherRain,weatherHousi,weatherDark,weatherClouds,weatherSky,weatherOther,weatherSporeTick,weatherParts};
struct WeatherTimes {
    std::array<std::uint64_t,weatherParts> ticks{};
    std::array<unsigned,weatherParts> calls{};
    unsigned quads{},draws{},culled{},pictures{};
    // Quads that went through the candidate's own code (B only): the proof
    // that B ran it when the draws do not change.
    unsigned trial{};
    unsigned made{};
    // Ticks inside KyrNativeQuads::flush and KyrNativeBillboards::flush (the
    // flat draw: material, corners or quads, record and push), part of the
    // packets' ticks above.
    std::uint64_t flush{};
    // The dark mist's two passes (dKyr_evil_draw without its second pass,
    // dKyr_evil_draw2), the flat-draw ticks inside each, and the runs of one
    // C1 colour the first pass splits its batches into (DLMIST).
    std::uint64_t evilFirst{},evilSecond{},evilFlushFirst{},evilFlushSecond{};
    unsigned evilRuns{},evilFirstQuads{},evilSecondQuads{};
};
// Weather quads a refused group left out (no picture can show them) and the
// ones it had to draw as corners, since the start. Game thread only.
struct WeatherRefusals {unsigned leftOut{},asCorners{};};
inline WeatherRefusals weatherRefusals{};
inline bool weatherTimers{};
inline bool weatherCandidate{};
inline bool weatherFormer{};
inline WeatherTimes weatherTimes{};
// A/B "particlework": B calculates every particle of JParticle the former way
// (JPAResource::nativeCalcParticles), the control. DLPARTICLES per block: the
// particles calculated in one loop, the ticks and their time
// (JPAEmitterManager::calc). Game thread only.
struct ParticleTicks {
    bool on{};
    unsigned made{},ticks{};
    std::uint64_t time{};
};
inline bool particlesFormer{};
inline ParticleTicks particleTicks{};
// The drawing of JParticle's particles in the world, for the A/B
// "particleparts" (DLFXDRAWS per block): records queued, the GPU draws in
// them, and the time of all of it (JPAEmitterManager::draw). Game thread only.
struct ParticleDraws {
    bool on{};
    unsigned records{},draws{};
    std::uint64_t time{};
};
inline ParticleDraws particleDraws{};
// Game thread only. "rowbits" measures the common-range palette cleanup.
inline bool rowBits{};
inline unsigned rowCalls{},rowFast{};
// Draws that reach the visibility boxes and those the boxes leave empty
// (their indices too): the producer and packing of an empty draw were
// spent for nothing. The renderer owner adds to them; the game thread
// clears and reports them with DLPARTS after the frame-end join. `kept`
// counts the indices the boxes leave (DLEYES).
struct CullParts { unsigned draws{},empty{},indices{},emptyIndices{},kept{}; };
inline CullParts cullParts{};
// Every build boxes the draws of a stereo picture against both eyes
// (mesh_visibility.hpp EyePair). A/B "eyeboxes": B draws them whole, as
// before (the control; no effect with the 3D slider down).
inline std::atomic<bool> eyeBoxes{true};
inline bool buildSpatial{};
inline std::atomic<bool> spatial{};
inline std::atomic<bool> vertexClip{};
// Cumulative draw-owner counters, sampled after the command queue joins.
inline unsigned detailDraws{},detailMoved{},detailSaved{};
inline std::atomic<bool> skipLighting{};
inline std::atomic<bool> pointProgram{true};
inline std::atomic<bool> pairedLights{};
inline unsigned pairedCalls{},pairedLit{};
// Boot controls for end-to-end trials. Program counts are written only by
// the renderer owner, read at shutdown after the draw queue is drained.
inline int bootLights=-1,bootPass=-1;
inline unsigned pointDraws{};
// Only the main game thread traverses J3D draw buffers and changes the
// current diagnostic comparison at the end of a picture. On, as in the
// player's build (scene-pass.txt 0 is the control): off, every material
// packet closes its own pass, one more record each.
inline bool continuousPass{true};
inline unsigned continuedPackets{};
inline std::atomic<bool> distanceProgram{};
inline unsigned distanceDraws{},distanceIndices{};
template<class Uniforms>
inline bool distanceEligible(const Uniforms& u) {
    if(!u.lit || u.motionWidth || u.pointCount<2 || u.pointCount>6)return false; // Its rows hold six.
    for(unsigned i=0;i<u.pointCount;++i){
        const auto& l=u.points[i];
        // The ordinary shader skips the reciprocal on the unit path.
        if(l.spot() || l.falloff==std::array<float,3>{1.f,0.f,0.f})return false;
    }
    return true;
}
inline std::atomic<bool> keepProgram{};
inline unsigned programBinds{},avoidedBinds{};
// Standard pairs 0/1, 2/3 and 4/5 have progressively wider interfaces.
// Even IDs process all four weights. An odd ID can only process a mesh
// already proven rigid. The separate motion stream is never eligible.
constexpr unsigned reuseProgram(unsigned requested,int previous,unsigned indices,bool motion){
    if(motion||indices>384||requested>=6||unsigned(previous)>=6)return requested;
    if((previous&1)&&!(requested&1))return requested;
    if(unsigned(previous)/2<requested/2)return requested;
    return unsigned(previous);
}
// Diagnostic probes only. Keep the requested level bounds for a one-level
// bias. The second experiment locks to the finest permitted level. `soft`
// samples one level coarser (lower texture detail: the A/B "soft").
enum class MipProbe:unsigned { normal,sharp,finest,soft };
inline std::atomic<MipProbe> mipProbe{};
struct MipWindow {int bias;unsigned last;};
constexpr MipWindow mipWindow(int bias,unsigned first,unsigned last,MipProbe mode){
    if(first==last||mode==MipProbe::normal)return {bias,last};
    if(mode==MipProbe::finest)return {bias,first};
    if(mode==MipProbe::soft)return {bias>3839?4095:bias+256,last};
    return {bias< -3840?-4096:bias-256,last};
}
// A/B "soft": every block counts the indices drawn with each texture unit's
// storage format (GPU_TEXCOLOR 0..13), without (even slot) and with (odd)
// mip levels, and the samplers the soft window moved (DLTEXAB per block).
// The renderer's thread adds, the game thread reads at the block's end.
struct TextureCensus {
    std::array<std::atomic<std::uint32_t>,28> indices{};
    std::atomic<std::uint32_t> softened{};
    std::atomic<bool> on{};
    unsigned pictures{};
    void reset(){for(auto& n:indices)n.store(0,std::memory_order_relaxed);softened.store(0,std::memory_order_relaxed);pictures=0;}
};
inline TextureCensus textureCensus;
// A/B "early": B turns on the PICA's early depth test (GPUREG_EARLYDEPTH_*,
// rejects hidden fragments before the texture units; Azahar does not model
// it) for main-pass draws that are opaque, test and write depth with >= or >
// and have no alpha test. Every other draw keeps it off. `candidates` counts
// those draws in every block, `enabled` the ones B drew with it (DLEARLY).
struct EarlyDepthProbe {
    std::atomic<bool> on{};
    std::atomic<std::uint32_t> candidates{},enabled{};
    void reset(){candidates.store(0,std::memory_order_relaxed);enabled.store(0,std::memory_order_relaxed);}
};
inline EarlyDepthProbe earlyDepth;
// What a draw reads and writes of the picture (pica_direct.hpp accessWords).
// A/B "fbdepth": B keeps no depth a draw did not write and reads none it does
// not test; "fbcolor": B does not read the colour a draw replaces; "fbaccess":
// both. The pictures must be the same. Every block counts the draws and
// indices of each class and the writes of the four registers (DLACCESS).
struct FrameAccess {
    std::atomic<bool> on{};
    std::atomic<std::uint32_t> changes{},draws{},indices{},depthKept{},depthKeptIndices{},colorUnread{},colorUnreadIndices{};
    void reset(){for(auto* x:{&changes,&draws,&indices,&depthKept,&depthKeptIndices,&colorUnread,&colorUnreadIndices})x->store(0,std::memory_order_relaxed);}
};
inline FrameAccess frameAccess;
template<class Words> inline void countAccess(bool changed,const Words& wanted,const Words& bound,unsigned indices){
    auto& a=frameAccess;if(!a.on.load(std::memory_order_relaxed))return;
    const auto add=[](std::atomic<std::uint32_t>& x,std::uint32_t n){x.fetch_add(n,std::memory_order_relaxed);};
    add(a.draws,1);add(a.indices,indices);if(changed)add(a.changes,1);
    if(wanted[3]!=bound[3]){add(a.depthKept,1);add(a.depthKeptIndices,indices);}
    if(wanted[0]!=bound[0]){add(a.colorUnread,1);add(a.colorUnreadIndices,indices);}
}
// A/B "vramimages": B reads the images' copies in VRAM (renderer.hpp
// VideoImages), A the linear ones while the copies stand. Every block counts
// the units a draw reads and those read from VRAM, and their indices (DLVIDEO).
struct VideoCensus {
    std::atomic<bool> on{};
    std::atomic<std::uint32_t> units{},video{},indices{},videoIndices{};
    void reset(){for(auto* x:{&units,&video,&indices,&videoIndices})x->store(0,std::memory_order_relaxed);}
};
inline VideoCensus videoCensus;
// A/B "vrammeshes" and "vramlists", the same for the meshes' copies: indexed
// draws, those whose vertices are read from VRAM, their indices, and the
// indices themselves read from there (DLVMESH).
struct MeshCensus {
    std::atomic<bool> on{};
    std::atomic<std::uint32_t> draws{},video{},indices{},videoIndices{},videoLists{};
    void reset(){for(auto* x:{&draws,&video,&indices,&videoIndices,&videoLists})x->store(0,std::memory_order_relaxed);}
};
inline MeshCensus meshCensus;
// Texture filtering on main-pass units with mip levels (renderer.cpp): every
// build reads one level where the material blends two (A/B
// "bilinear"). A/B "trilinear": B restores the blend of two levels (the
// control); "point": B reads one texel (a cost probe). Every block counts the
// indices those units read, the ones whose material blends two levels, and
// the units B changed (DLFILTER).
enum class FilterProbe:unsigned { normal,trilinear,point };
struct FilterCensus {
    std::atomic<FilterProbe> mode{};
    std::atomic<bool> on{};
    std::atomic<std::uint32_t> trilinear{},indices{},changed{};
    void reset(){trilinear.store(0,std::memory_order_relaxed);indices.store(0,std::memory_order_relaxed);changed.store(0,std::memory_order_relaxed);}
};
inline FilterCensus filterCensus;
// The images every build reads with two levels all the same (Filter::blended,
// light beams). A/B "beamlevels": B reads one (the control). "nobeams": B
// leaves their draws out (a cost probe). "emptytest": B drops their pixels of
// alpha 0, which add nothing, before the blend. Units or draws B changed, and
// the indices of all of them (DLBEAMS).
enum class BeamProbe:unsigned { none,single,left,tested };
struct BeamCensus {
    std::atomic<bool> on{};
    std::atomic<BeamProbe> probe{};
    std::atomic<std::uint32_t> changed{},indices{};
    void reset(){changed.store(0,std::memory_order_relaxed);indices.store(0,std::memory_order_relaxed);}
};
inline BeamCensus beamCensus;
}
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(__3DS__)
namespace dusk::native { std::uint64_t gxProfileTick(); }
namespace dusk::pica::profile {
// Adds the scope's ticks to one PaintParts total while paintTimers is on.
// Off, it is one load and a branch.
struct PaintSpan {
    std::uint64_t* total;
    std::uint64_t start;
    explicit PaintSpan(std::uint64_t& t)
        : total(paintTimers ? &t : nullptr), start(total ? dusk::native::gxProfileTick() : 0) {}
    ~PaintSpan() { if(total) *total += dusk::native::gxProfileTick() - start; }
    PaintSpan(const PaintSpan&) = delete;
    PaintSpan& operator=(const PaintSpan&) = delete;
};
// Consecutive laps of one function: each lap adds the ticks since the
// previous one (or the start) to its part. An early return loses the rest.
struct PaintLaps {
    bool on;
    std::uint64_t last;
    PaintLaps() : on(paintTimers), last(on ? dusk::native::gxProfileTick() : 0) {}
    void lap(std::uint64_t& part) {
        if (!on) return;
        const std::uint64_t now = dusk::native::gxProfileTick();
        part += now - last;
        last = now;
    }
};
// A/B "parts": the drawing side's parts of each model draw,
// on whichever thread draws queued records (the GX worker nearly always):
// unpack (the record's slots), validate (Model::drawSelected's checks),
// visible (drawBound up to emit: lookups and the visibility boxes), enter
// (emit up to its command words), check (validation, captures, attributes
// and buffers), uniforms (program bind and rows), textures, combiner
// (stages, units, fragment state) and draw (the index submission and a
// second fog pass). Relaxed atomics: the game thread reads block totals.
// Also the direct draw's own parts (renderer.cpp
// directDraw): flush (Citro3D's context update when other state is
// pending), groups (the changed state groups sent directly), send (rows
// and the fast program's words) and issue (the guarded index draw); and
// counts: draws flushed, program binds between two world programs,
// between two plain programs and across.
struct EmitParts {
    std::atomic<std::uint64_t> unpack{},validate{},visible{},enter{},check{},uniforms{},textures{},combiner{},draw{};
    std::atomic<std::uint64_t> flush{},groups{},send{},issue{};
    // Issue's parts: the guard before the packet, the packet
    // (C3D_DrawElements's words), the guard after it (its command parse).
    std::atomic<std::uint64_t> guardIn{},packet{},guardOut{};
    std::atomic<std::uint32_t> emits{},flushes{},bindsWorld{},bindsPlain{},bindsAcross{};
    // Why a direct draw flushed (one count per cause present):
    // attributes, target (frame buffer, viewport, scissor), program,
    // combiner buffer, light environment, shader code, fog table, other
    // flags, cube map, fixed attributes, bool or integer uniforms, rows.
    static constexpr unsigned whyCount=12;
    std::array<std::atomic<std::uint32_t>,whyCount> why{};
    void reset(){
        for(auto* t:{&unpack,&validate,&visible,&enter,&check,&uniforms,&textures,&combiner,&draw,&flush,&groups,&send,&issue,
                     &guardIn,&packet,&guardOut})
            t->store(0,std::memory_order_relaxed);
        for(auto* c:{&emits,&flushes,&bindsWorld,&bindsPlain,&bindsAcross})c->store(0,std::memory_order_relaxed);
        for(auto& c:why)c.store(0,std::memory_order_relaxed);
    }
    void count(unsigned mask){
        for(unsigned n=0;n<whyCount;++n)if(mask>>n&1u)why[n].fetch_add(1,std::memory_order_relaxed);
    }
};
inline std::atomic<bool> emitTimers{};
inline EmitParts emitParts{};
struct EmitLaps {
    bool on;
    std::uint64_t last;
    EmitLaps() : on(emitTimers.load(std::memory_order_relaxed)), last(on ? dusk::native::gxProfileTick() : 0) {}
    void lap(std::atomic<std::uint64_t>& part) {
        if (!on) return;
        const std::uint64_t now = dusk::native::gxProfileTick();
        part.fetch_add(now - last, std::memory_order_relaxed);
        last = now;
    }
};
}
#define DUSK_PAINT_SPAN(var, part) ::dusk::pica::profile::PaintSpan var(::dusk::pica::profile::paintParts.part)
#define DUSK_PAINT_LAPS(var) ::dusk::pica::profile::PaintLaps var
#define DUSK_PAINT_LAP(var, part) var.lap(::dusk::pica::profile::paintParts.part)
#define DUSK_EMIT_LAPS(var) ::dusk::pica::profile::EmitLaps var
// Counts kept while paintTimers is on: the statements see `parts`.
#define DUSK_PAINT_COUNT(...) \
    do { if (::dusk::pica::profile::paintTimers) { auto& parts = ::dusk::pica::profile::paintParts; __VA_ARGS__; } } while (0)
#define DUSK_EMIT_LAP(var, part) var.lap(::dusk::pica::profile::emitParts.part)
#define DUSK_EMIT_COUNT(part) \
    do { if (::dusk::pica::profile::emitTimers.load(std::memory_order_relaxed)) \
        ::dusk::pica::profile::emitParts.part.fetch_add(1, std::memory_order_relaxed); } while (0)
#define DUSK_EMIT_WHY(mask) \
    do { if (::dusk::pica::profile::emitTimers.load(std::memory_order_relaxed)) \
        ::dusk::pica::profile::emitParts.count(mask); } while (0)
#else
#define DUSK_PAINT_SPAN(var, part)
#define DUSK_PAINT_LAPS(var)
#define DUSK_PAINT_COUNT(...) ((void)0)
#define DUSK_PAINT_LAP(var, part) ((void)0)
#define DUSK_EMIT_LAPS(var)
#define DUSK_EMIT_LAP(var, part) ((void)0)
#define DUSK_EMIT_COUNT(part) ((void)0)
#define DUSK_EMIT_WHY(mask) ((void)0)
#endif
