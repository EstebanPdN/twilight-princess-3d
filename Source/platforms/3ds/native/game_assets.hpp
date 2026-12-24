#pragma once
#include <span>
#include "../runtime/data_file.hpp"
#include "asset_pack.hpp"
#include "model_ranges.hpp"
#include "game_draw.hpp"
#include "entrance_models.hpp"
#include "ordon_entrance.hpp"
#if defined(DUSK_GAME_DIAGNOSTICS)
#include "warm_banks.hpp"
#include "transition_trim.hpp"
// True for a model whose .dna bank came with the image of a console test
// (a test route's own). Linked into those images only.
extern "C" bool duskChangedBank(const std::uint8_t* sha256) __attribute__((weak));
#endif
namespace dusk::pica {
namespace models {class Loader;struct Row;}
enum class GameAssetError {none,protocol,owner,identity,missing,io,allocation,pack,inputs,budget,backend,textureContext};
// Bounded main-render-thread resource factory. No original-file decoding and no
// GPU work at archive/worker load time. Paths use only a captured SHA256 key.
// All borrowed producer/user/instance storage must outlive its binding.
class GameAssets {
public:
    GameAssets()=default;GameAssets(const GameAssets&)=delete;GameAssets& operator=(const GameAssets&)=delete;
    // directory: the folder of the models' .dna banks; null: there is none,
    // every model is a ready one (play builds).
    bool initialize(Renderer&,GameDraw&,const char* directory);
    bool bind(const void* instance,const SourceIdentity&,GameSourceProducer,void* user,
              unsigned availableInputs,const FogParameters* stableEnvironment=nullptr);
    // Build a zero-reference reservation. No model address, producer or
    // actor is retained. A later real bind must still match all its inputs.
    bool prepare(const SourceIdentity&,unsigned byteLimit,const FogParameters* environment=nullptr);
    // Models the Mac made ready for the PICA (cooked_model.hpp), which are
    // placed and not loaded. Who has their bytes: `find` gives the sizes of
    // both parts, `read` fills them, from any thread. Unset, for a model it
    // does not have, and for the banks a console test brings with its image
    // (duskChangedBank), the model comes from its .dna bank.
    struct ReadyModels {
        bool(*find)(const std::array<std::uint8_t,32>& sha256,dusk::native::data::ModelParts&){};
        bool(*read)(const dusk::native::data::ModelParts&,void* cpu,void* gpu){};
    } readyModels;
    // A ready model already in memory: `cpu` from malloc and `gpu` linear
    // memory aligned to 128 bytes, cooked::linearBytes(cpu) of it, all it ever
    // takes. Resident without an instance, as after prepare(), until a bind of
    // the game's live fog finds it. True: both blocks are the store's. False
    // (error(); identity: it is resident already): both are still the caller's.
    bool adopt(const SourceIdentity&,std::span<std::byte> cpu,std::span<std::byte> gpu);
    // Who brings the ready models before they are drawn (model_loader.hpp): a
    // bind that comes first leaves its model out of the picture (readPending).
    // It alone says when one of its models leaves. Null: a bind reads them.
    models::Loader* loader{};
    // Pictures begun: advance()'s count.
    unsigned pictures()const{return clock;}
    bool forget(const void* instance);
    bool empty()const;
    GameAssetError error()const{return failure;}
    // bind() returned false because the model is still on its way (the loader,
    // or the reader thread of the .dna banks): left out of this picture only.
    bool readPending()const{return pendingRead;}
    Error admissionError()const{return admission;}
    unsigned residentAssets()const{return resident;}
    // Idle release. The game frees its heaps without destructors, so a model
    // that is no longer drawn is never forgotten by the game: advance() once
    // per picture, and evictIdle() forgets every instance not bound for at
    // least that many pictures (its asset unloads with the last reference;
    // the renderer frees the memory after the next completed frame). The
    // caller drains the draw queue first.
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
    void advance();
    void hintModel(const SourceIdentity&);
    void trimBeforeCollection(bool held);
    void trimAfterCollection();
    TransitionTrim trim;
    bool prefetchItems{};
    const UniformBinding* chainBinding(const SourceIdentity& source)const {
        for(auto* a:assets)if(a&&a->source==source&&a->model.chainMesh&&
            a->partCount==1&&a->uniformCount==1&&a->uniforms[0].paletteCount==1)
            return &a->uniforms[0];
        return nullptr;
    }
#else
    void advance(){++clock;}
#endif
#if defined(__3DS__)
    void entering(bool warming,ordon::Visit visit);
    EntranceModels entrance;
    unsigned warmStart{};
    std::uint64_t extraLoadTicks{};
    void noteEntrance(const SourceIdentity& s){entrance.note(s,clock);}
#endif
    unsigned evictIdle(unsigned pictures);
    // Unloads every kept model (no instance left). Called under memory
    // pressure, before a fresh load would be refused, and before shutdown.
    unsigned dropRetained();
    // The last ways to make room, with no idle model left to release: first
    // the models loaded in the next pictures may do without the images only a
    // texture pattern shows, then the resident ones give theirs back (memory
    // of the next picture, as evictIdle's). False: nothing more to give.
    // Never sooner: the budget is full at many room changes until the old
    // models go (74 of 617 stored runs), and a face loaded without its images
    // stays at rest for the whole visit.
    bool sparePatterns();
    unsigned retainedCount()const{return retainedAssets;}
    unsigned retainedHits{},retainedDrops{};
    bool retainModels=false; // Off (default: travel between the rooms of R_SP01 failed twice with it on, and no reuse was measured): the last forget unloads at once (the original contract).
    unsigned instanceCount()const{unsigned n=0;for(const auto& i:liveInstances())if(i.identity)++n;return n;}
    // This instance is already bound (bind takes its cached path: no file,
    // allocation or GPU resource is created).
    bool bound(const void* instance)const{return assetIndex.find(liveInstances(),instance,identityOf)!=nullptr;}
    // The model is here for these inputs and this fog: binding one more
    // instance to it reads no file and makes nothing on the GPU, so it may
    // happen while queued draws of it run on the other core.
    bool loaded(const SourceIdentity& source,unsigned inputs,const FogParameters* environment)const;
    // Called before a model is unloaded: the draws queued so far name it.
    void (*beforeUnload)(){};
    std::size_t metadataBytes()const;
    // Diagnostics, owner thread: the source of a bound instance (nullptr if none).
    const SourceIdentity* sourceOfInstance(const void* instance)const{for(const auto& i:liveInstances())if(i.identity==instance&&i.asset)return &i.asset->source;return nullptr;}
private:
    friend struct ModelCook;
    friend class models::Loader;
    bool acquire(const void*,const SourceIdentity&,GameSourceProducer,void*,unsigned,
                 const FogParameters*,unsigned reservationLimit);
#if defined(DUSK_GAME_DIAGNOSTICS)
    WarmBanks warm;
#endif
    // Model owns the resolved parts. Only producer bindings survive upload.
    struct Asset {
        SourceIdentity source{};
        Model model;
        UniformBinding* uniforms{}; // Tail storage in this asset's allocation, or a ready model's own tables.
        unsigned* shapes{};
        const FogParameters* environment{};
        std::size_t metadata{};
        unsigned requiredInputs{},partCount{},uniformCount{},references{};
        bool perDraw{};
        // Kept after its last instance went (retainedAt: clock then; 0 = not kept).
        std::uint32_t packBytes{},retainedAt{};
        models::Row* row{}; // The loader's; it stays without an instance too.
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
        unsigned residentBytes{};
#endif
    };
    static_assert(alignof(Asset)>=alignof(UniformBinding));
    static constexpr unsigned assetSlots=256; // Story step 30: 120 models.
    static constexpr std::size_t metadataLimit=2u<<20;
    static_assert(sizeof(Asset)*assetSlots<=metadataLimit/2);
    // A ready model on its way in: claim (owner thread) finds it and takes its
    // memory, readyModels.read may run on any thread, take (owner thread)
    // checks and adopts it. What it still holds at the end goes back.
    struct Incoming {
        dusk::native::data::ModelParts parts{};
        std::byte* cpu{};std::byte* gpu{};
        Incoming()=default;Incoming(const Incoming&)=delete;Incoming& operator=(const Incoming&)=delete;
        ~Incoming(){std::free(cpu);if(gpu)linearFree(gpu);}
    };
    bool claim(const SourceIdentity&,unsigned byteLimit,Incoming&); // 0: no limit.
    Asset* take(const SourceIdentity&,std::span<std::byte> cpu,std::span<std::byte> gpu,unsigned inputs,bool perDraw,bool published=false,unseen::Boxes* boxes=nullptr);
    // adopt() for the loader: the model has its row. published: `gpu` has left
    // the processor's cache. boxes: Model::boxPieces of it, taken with the model.
    Asset* admit(const SourceIdentity&,std::span<std::byte> cpu,std::span<std::byte> gpu,bool published,models::Row*,unseen::Boxes* boxes=nullptr);
    Asset* find(const SourceIdentity&)const; // Resident, or null.
    bool evict(Asset*); // With its instances: no draw of it may still be queued.
    // The renderer's slots that the models and `more` take, in percent of what
    // the 2D images, foliage, sky and effects leave them (these had 211 images,
    // 104 materials and 8 meshes in story step 30).
    unsigned slotsTaken(ModelResources more={})const;
    // Its .dna bank came with a console test's image, instead of the ready model.
    static bool banked(const SourceIdentity&);
    static bool fits(const Asset&,const FogParameters* environment); // The fog it was made for.
    struct Instance {const void* identity{};Asset* asset{};GameSourceProducer producer{};void* user{};unsigned inputs{};GameAssets* owner{};unsigned lastUse{};};
    static bool produce(const void*,unsigned,DrawUniforms&,void*) noexcept;
    static bool sceneSnapshot(DrawUniforms&,unsigned& why) noexcept; // Model plan bit 31 (game_assets.cpp).
    bool fail(GameAssetError e){failure=e;return false;}
    // Diagnostic (owner thread): the check that rejected the last bank and its source.
    bool failPack(unsigned line,const SourceIdentity& source){packLine=line;packSource=source;return fail(GameAssetError::pack);}
public:
    unsigned packLine{};SourceIdentity packSource{};
private:
    Renderer* renderer{};GameDraw* draw{};std::array<char,192> directory{};
    ModelRanges ranges;
    // Searches stop at instancesUsed, one past the highest slot in use.
    std::array<Asset*,assetSlots> assets{};std::array<Instance,512> instances{};unsigned instancesUsed{};
    std::span<Instance> liveInstances(){return {instances.data(),instancesUsed};}
    std::span<const Instance> liveInstances()const{return {instances.data(),instancesUsed};}
    Instance* recent{};
    static constexpr auto identityOf=[](const Instance& i){return i.identity;};
    instance_hints::Index assetIndex;
    Error admission{Error::none};
    // A small model whose last instance goes stays loaded (an item of Link's,
    // the lantern of Ordon houses: 114 KB prepared in a picture after every
    // stage change, 8-11 ms), oldest dropped first past these bounds.
    static constexpr std::uint32_t retainPackBytes=192u<<10,retainTotalBytes=1536u<<10;
    static constexpr unsigned retainMax=26; // 13 village hints plus 12 late props under the shared 3 MiB limit.
    unsigned retainedAssets{};std::uint32_t retainedBytes{};
    bool unloadAsset(Asset* asset);
    bool canRelease(unsigned pictures)const; // Something for dropRetained or evictIdle.
    // The last sparePatterns that helped, and how long loads then remember it
    // (the bank is read again on the reader thread first).
    unsigned sparedClock{0u-1000u};static constexpr unsigned sparedPictures=90;
    unsigned resident{},clock{};bool busy{},invalidated{},pendingRead{};GameAssetError failure=GameAssetError::none;
    // The picture (clock) in which a fresh model was refused for memory.
    // Mesh and image memory only comes back after the next completed frame,
    // so later fresh loads in the same picture are refused before their .dna
    // is read (F_SP109: 200 MB re-read in one 44 s picture without it).
    unsigned memoryRefusedClock{~0u};
public:
    unsigned memoryRefusals{};
    // First-use .dna reads on the reader thread (3DS; asset-read-sync.txt
    // turns them off): reads started, binds left pending, reads failed.
    unsigned readsStarted{},readsPending{},readsFailed{};
#if defined(DUSK_GAME_DIAGNOSTICS)
    // Game owner. Successful fresh admissions, including small loads below
    // the log threshold. Elapsed times exclude waiting for the SD reader.
    unsigned banksOpened{},bankBytes{},bankPrepareUs{},bankUploadUs{};
#endif
private:
    // The pictures of the last fresh .dna loads (a ring): a fresh model goes
    // to the reader thread unless burstLoads loads fell within burstPictures.
    static constexpr unsigned burstLoads=3,burstPictures=8,lateLoadPictures=60,largeReadBytes=512u<<10;
    std::array<unsigned,burstLoads> loadClocks{0u-1000u,0u-1000u,0u-1000u};unsigned loadAt{};
public:
    // Plan bit 31 draws that kept the bank's image (1 motion code, 2 normal
    // source, 3 UV source past TEX2, 4 no snapshot yet): owner thread only.
    static inline unsigned snapshotFallbacks{},lastSnapshotFallback{};
};
}
