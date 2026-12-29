#include "game_assets.hpp"
#include "model_loader.hpp"
#include "face_patterns.hpp"
#include "face_light.hpp"
#include "prefetch.hpp"
#include "billboard_axis.hpp"
#include "joint_table.hpp"
#if defined(DUSK_GAME_DIAGNOSTICS)
#include "chain_draw.hpp"
#include "zero_uv.hpp"
#include "split_bounds.hpp"
#include "shape_material.hpp"
#include "queued_normals.hpp"
#include "light_history.hpp"
#include "edge_planes.hpp"
#include "temporal_visibility.hpp"
#include "../runtime/environment_sample.hpp"
#endif
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <algorithm>
#if defined(__3DS__)
#include <3ds.h>
extern "C" u32 __ctru_linear_heap_size;
extern "C" void OSReport(const char*,...);
#include <atomic>
#endif
namespace dusk::pica {
namespace {
struct Bytes {std::byte* value{};bool owned=true;~Bytes(){if(owned)std::free(value);}};
#if defined(__3DS__)
// First-use .dna reads. Opening and reading a bank on
// the console's SD took 45-60 ms inside the picture that first drew the model
// (Ordon houses: 85 ms at the first lock-on; the village 240-470 ms). The
// reader thread, above the game thread on its core (its calls wait in the FS
// service, not on the CPU), opens and reads it with libc, so the forge
// route's fopen wrapper still serves it; the game thread only starts the read
// and later checks the pack and creates its GPU resources, as before. The
// old demand path omitted the model until the read finished. Only use that
// path in explicit diagnostics. Ordinary first use must show the model in
// this picture, even if its bank is not yet resident.
namespace reader {
enum : std::uint8_t {idle,queued,done};
struct Slot {
    std::atomic<std::uint8_t> state{idle};
    // Game thread before `queued`, reader after.
    std::array<char,272> path{};std::array<std::uint8_t,32> key{};unsigned since{};
    ModelRange range{};
    // Reader before `done`, game thread after.
    std::byte* bytes{};long size{};int error{};bool checked{};
};
std::atomic<const void*> hintOwner{};
GameAssets* hintStore{};
constexpr unsigned slotCount=8;
// A read its model never came back for gives its memory back.
constexpr unsigned uncollectedPictures=120;
#if defined(DUSK_GAME_DIAGNOSTICS)
// Never take a demand slot away from a visible object. The reader visits
// demand slots before the speculative tail on each wakeup.
Slot slots[slotCount+prefetch::capacity];

bool speculative(const Slot& slot){return &slot>=slots+slotCount;}
#else
Slot slots[slotCount];
bool speculative(const Slot&){return false;}
#endif
LightEvent kick;
bool tried=false,on=false;
void main(void*){
    for(;;){
        LightEvent_Wait(&kick);
        for(auto& s:slots){
            if(s.state.load(std::memory_order_acquire)!=queued)continue;
            s.bytes=nullptr;s.size=0;s.error=0;s.checked=false;
            if(ModelFile f{s.path.data(),s.range}){
                const long n=f.size();
                if(speculative(s)&&n>long(prefetch::maxBytes)){
                    s.error=EFBIG;
                }else if(n>=128&&std::uint64_t(n)<=AssetPack::maxBytes){
                    auto* b=static_cast<std::byte*>(std::malloc(std::size_t(n)));
                    if(b&&f.read(b,std::size_t(n))){
                        // The whole-file CRC here, not in the picture that prepares the
                        // model (1.8 ms for the 114 KB lantern, 27 ms for a 1.8 MB pack).
                        s.bytes=b;s.size=n;s.checked=AssetPack::checksumMatches({b,std::size_t(n)});
                    }
                    else{std::free(b);s.error=b?EIO:ENOMEM;}
                }else s.error=EIO;
            }else s.error=errno?errno:EIO;
            s.state.store(done,std::memory_order_release);
        }
    }
}
bool start(){
    if(tried)return on;
    tried=true;
    if(std::FILE* sync=std::fopen("sdmc:/3ds/zeldatp/asset-read-sync.txt","rb")){std::fclose(sync);return on=false;}
#if defined(DUSK_GAME_DIAGNOSTICS)
    // Explicit reader experiments only. A stale SD file cannot affect play.
    auto* async=std::fopen("sdmc:/3ds/zeldatp/asset-read-async.txt","rb");
    if(!async)return false;
    std::fclose(async);
#else
    return false;
#endif
    LightEvent_Init(&kick,RESET_ONESHOT);
    s32 priority=0x30;svcGetThreadPriority(&priority,CUR_THREAD_HANDLE);
    // Above the game thread (below it, a read waited for the
    // game thread's idle moments and a model was left out ~24 draws): it
    // spends its time waiting in the FS service and only copies when the
    // data arrives. Detached: the process ends it.
    on=threadCreate(main,nullptr,16*1024,priority>0x18?priority-1:priority,-2,true)!=nullptr;
    return on;
}
}
#endif
}
#if defined(__3DS__)
void prefetch::hint(const SourceIdentity& source) {
    if(reader::hintOwner.load(std::memory_order_acquire)!=getThreadLocalStorage())return;
    auto& store=*reader::hintStore;
    if(store.loader){store.loader->created(source);return;}
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(store.entrance.requested||(store.prefetchItems&&prefetch::candidate(source)))
        store.hintModel(source);
#else
    store.noteEntrance(source);
#endif
}
#endif
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
void GameAssets::advance() {
    ++clock;
    // Reclaim speculative reads even if gameplay stops asking for new assets.
    for(unsigned i=reader::slotCount;i<std::size(reader::slots);++i) {
        auto& s=reader::slots[i];
        if(s.state.load(std::memory_order_acquire)==reader::done && clock-s.since>prefetch::lifetime){
            std::free(s.bytes);
            s.bytes=nullptr;
            s.state.store(reader::idle,std::memory_order_release);
        }
    }
}

void GameAssets::hintModel(const SourceIdentity& source) {
    if(busy||!renderer||warm.find(source).data)return;
    entrance.note(source,clock);
    if(!prefetchItems||!prefetch::candidate(source))return;
    for(auto* a:assets)if(a && a->source==source)return;
    reader::Slot* offer=nullptr;
    for(auto& s:reader::slots){
        const auto state=s.state.load(std::memory_order_acquire);
        if(state!=reader::idle && s.key==source.sha256)return;
        if(state==reader::idle && reader::speculative(s) && !offer)offer=&s;
    }
    if(!offer||!reader::start())return;
    constexpr char digits[]="0123456789abcdef";
    const auto root=std::strlen(directory.data());
    if(!root||root+70>offer->path.size())return;
    std::memcpy(offer->path.data(),directory.data(),root);
    unsigned at=unsigned(root);
    if(offer->path[at-1]!='/')offer->path[at++]='/';
    for(auto b:source.sha256){offer->path[at++]=digits[b>>4];offer->path[at++]=digits[b&15];}
    std::memcpy(offer->path.data()+at,".dna",5);
    offer->key=source.sha256;
    offer->range=ranges.lookup(source.sha256);
    offer->since=clock;
    offer->state.store(reader::queued,std::memory_order_release);
    LightEvent_Signal(&reader::kick);
    ++readsStarted;
    OSReport("DLHINT %u %.16s scheduled\n",clock,offer->path.data()+at-64);
}
void GameAssets::trimBeforeCollection(bool held){
    // The prior queue has drained. Retire references before the renderer
    // collects this picture's buffers, not after the next model upload.
    if(trim.requested && renderer && renderer->owner() && !busy && !retainModels){
        const auto free=held?linearSpaceFree():0;
        const unsigned prior=trim.pressured;
        const unsigned cutoff=trim.threshold(clock,held,free,__ctru_linear_heap_size);
        unsigned removed=0;
        if(cutoff&&trim.selective){
            BankTrimPlan plan;
            for(unsigned slot=0;slot<assets.size();++slot){
                const Asset* a=assets[slot];
                if(!a||a->retainedAt||!a->references)continue;
                unsigned youngest=~0u,found=0;
                for(const auto& item:liveInstances())if(item.identity&&item.asset==a){
                    youngest=std::min(youngest,clock-item.lastUse);++found;
                }
                plan.offer(slot,a->residentBytes,youngest,a->references,found);
            }
            const unsigned need=TransitionTrim::need(free,__ctru_linear_heap_size);
            plan.choose(need);
            unsigned released=0;
            for(unsigned i=0;i<plan.selected;++i){
                const auto& row=plan.banks[i];
                auto* a=assets[row.slot];
                const auto id=a->model.profileSource;
                unsigned count=0;
                // forget() may destroy the asset with its last binding.
                // The preflight count prevents access after that point.
                for(auto& item:liveInstances())if(item.identity&&item.asset==a){
                    if(!forget(item.identity))break;
                    ++removed;
                    if(++count==row.references)break;
                }
                if(count!=row.references||assets[row.slot])break;
                ++released;
                OSReport("DLTRIMBANK %u %016llx %u %u %u\n",clock,(unsigned long long)id,
                         row.bytes,row.age,row.references);
            }
            OSReport("DLTRIMPLAN %u %u %u %u %u %u\n",clock,need,plan.used,plan.selected,released,plan.forecast);
            if(removed)memoryRefusedClock=~0u;
            trim.pending=true;trim.collectFrame=clock;trim.freeBefore=free;trim.expected=plan.forecast;
        }else if(cutoff)removed=evictIdle(cutoff);
        trim.removed+=removed;
        if(prior!=trim.pressured)OSReport("DLTRIMAT %u %u %u %u %u %u\n",clock,clock-trim.start,
                                         unsigned(free),unsigned(__ctru_linear_heap_size),cutoff,removed);
    }
}
void GameAssets::trimAfterCollection(){
    if(!trim.pending)return;
    trim.pending=false;
    OSReport("DLTRIMEND %u %u %u %u\n",trim.collectFrame,trim.freeBefore,unsigned(linearSpaceFree()),trim.expected);
}
#endif
#if defined(__3DS__)
void GameAssets::entering(bool warming,ordon::Visit visit){
    // Zero-reference preloads use a separate policy.
    if(loader||!entrance.requested||!renderer||!renderer->owner()||busy)return;
    if((warming&&!entrance.previous)||(!warming&&!entrance.previous&&
       retainedAssets&&clock%120==0)){
        // An unused reservation cannot follow the previous room indefinitely.
        for(auto* a:assets)if(a&&a->retainedAt&&(warming||clock-a->retainedAt>=ordon::lifetime(a->source))){
            if(!unloadAsset(a))break;
            ++retainedDrops;
        }
    }
    if(!warming && entrance.previous)entrance.clearRecent();
    auto admit=[&](const SourceIdentity& source){
        for(auto* a:assets)if(a&&a->source==source){++entrance.skipped;return;}
        for(auto& s:reader::slots)if(s.state.load(std::memory_order_acquire)!=reader::idle &&
                                     s.key==source.sha256){++entrance.skipped;return;}
        const auto limit=EntranceModels::allowance(linearSpaceFree(),__ctru_linear_heap_size,retainedBytes);
        if(retainedAssets>=retainMax || limit<128){
            ++entrance.skipped;return;
        }
        static constexpr FogParameters live{.perDraw=true};
        const auto begin=svcGetSystemTick();
        // beginFrame joined the renderer worker. During this callback we
        // alone own the queue and no ordinary draws have been submitted.
        const bool ready=prepare(source,limit,&live);
        if(ready)++entrance.prepared;
        else ++entrance.failed;
        OSReport("DLSTAGE %u %016llx %u %u %lu %u\n",clock,
                 (unsigned long long)EntranceModels::key(source),unsigned(ready),retainedBytes,
                 (unsigned long)((svcGetSystemTick()-begin)*1000000/SYSCLOCK_ARM11),unsigned(failure));
    };
    const bool first=warming&&!entrance.previous;
    if(first){
        warmStart=clock;extraLoadTicks=0;
        // The continuous opening still owns the previous scene's banks.
        // Retire cold bindings now so the next completed picture can reclaim
        // them before admitting the four later actors. Never evict a new draw.
        if(ordon::delay(visit) && entrance.enabled &&
           !EntranceModels::roomFor(linearSpaceFree(),__ctru_linear_heap_size,512u<<10))
            evictIdle(90);
    }
    entrance.collect(clock,warming,admit);
    // Reserve after the first world pass for the opening. Its large terrain
    // upload can also trigger an idle collection that drops earlier reserves.
    if(warming && clock-warmStart==ordon::delay(visit) && entrance.enabled && visit!=ordon::Visit::other){
        // Budget the added work separately. Never delay an already visible
        // scene. Slow cards finish remaining models on the normal path.
        const auto start=svcGetSystemTick();
        const unsigned before=entrance.prepared;
        for(const auto& source:ordon::list(visit)){
            if(svcGetSystemTick()-start>=SYSCLOCK_ARM11*9ULL/10)break;
            admit(source);
        }
        extraLoadTicks+=svcGetSystemTick()-start;
        OSReport("DLORDONPRELOAD visit=%u prepared=%u ms=%lu free=%u\n",unsigned(visit),entrance.prepared-before,
                 (unsigned long)((svcGetSystemTick()-start)*1000/SYSCLOCK_ARM11),unsigned(linearSpaceFree()));
    }
    // Four hidden pictures suffice for the first camera to bind its actual
    // models. Use the remaining allowance for models already created in this
    // room but outside this view. Never move these reads onto visible frames.
    if(warming && clock-warmStart==3 && entrance.enabled){
        const auto started=svcGetSystemTick();
        const auto before=entrance.prepared,failures=entrance.failed;
        unsigned attempts=0;
        entrance.surroundings(clock,[&](const SourceIdentity& source){
            if(attempts>=12 || retainedAssets>=retainMax || memoryRefusedClock==clock ||
               extraLoadTicks+svcGetSystemTick()-started>=SYSCLOCK_ARM11*9ULL/10)return false;
            if(source.bytes>512u*1024)return true;
            const auto checked=entrance.prepared+entrance.failed;
            admit(source);
            attempts+=unsigned(checked!=entrance.prepared+entrance.failed);
            return true;
        });
        OSReport("DLNEAR frame=%u attempts=%u prepared=%u fallback=%u ms=%lu reserved=%u\n",
                 clock,attempts,entrance.prepared-before,entrance.failed-failures,
                 (unsigned long)((svcGetSystemTick()-started)*1000/SYSCLOCK_ARM11),retainedBytes);
    }
}
#endif
bool GameAssets::initialize(Renderer& r,GameDraw& d,const char* root){
    if(renderer||d.renderer!=&r||(root&&(!root[0]||std::strlen(root)>=directory.size())))return fail(GameAssetError::protocol);
    if(!r.owner())return fail(GameAssetError::owner);
    if(root){
        bool looseFallback=false;
        if(!ranges.openOptional(root,looseFallback))return fail(GameAssetError::pack);
#if defined(__3DS__)
        if(looseFallback)OSReport("DLMODELS rejected grouped data, using loose files\n");
#endif
        std::memcpy(directory.data(),root,std::strlen(root)+1);
    }
    renderer=&r;draw=&d;failure=GameAssetError::none;
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
    if(auto* file=std::fopen("sdmc:/3ds/zeldatp/model-prime.txt","rb")){
        const bool on=std::fgetc(file)=='1';
        std::fclose(file);
        const auto start=svcGetSystemTick();
        if(on)warm.prepare(root,&ranges);
        OSReport("DLPRIME enabled=%u count=%u bytes=%u us=%lu\n",unsigned(on),warm.count,warm.used,
                 (unsigned long)((svcGetSystemTick()-start)*1000000/SYSCLOCK_ARM11));
    }
    if(auto* f=std::fopen("sdmc:/3ds/zeldatp/model-prefetch.txt","rb")){
        prefetchItems=std::fgetc(f)=='1';
        std::fclose(f);
    }
    if(auto* f=std::fopen("sdmc:/3ds/zeldatp/ordered-strips.txt","rb")){
        const int mode=std::fgetc(f);
        strips::trial.requested=true;
        strips::trial.mode=mode>='0'&&mode<='2'?unsigned(mode-'0'):0;
        std::fclose(f);
    }
    if(auto* f=std::fopen("sdmc:/3ds/zeldatp/queued-normals.txt","rb")){
        const auto mode=std::fgetc(f);
        queued_normals::trial.requested=true;
        queued_normals::trial.mode=mode>='0'&&mode<='2'?unsigned(mode-'0'):0;
        std::fclose(f);
    }
    // instance_hints.hpp: DLINSTANCE at the end of every diagnostic run;
    // instance-index.txt: 0 the walk alone, 1 the index (every build), 2 both.
    instance_hints::trial.requested=true;
    if(auto* f=std::fopen("sdmc:/3ds/zeldatp/instance-index.txt","rb")){
        const int mode=std::fgetc(f);
        instance_hints::trial.mode=mode>='0'&&mode<='2'?unsigned(mode-'0'):0;
        std::fclose(f);
    }
    // unseen::Trial: 0 off, 1 on (every build), 2 verify.
    if(auto* f=std::fopen("sdmc:/3ds/zeldatp/unseen.txt","rb")){
        const int mode=std::fgetc(f);
        unseen::trial.mode=unseen::trial.boot=mode>='0'&&mode<='2'?unsigned(mode-'0'):1;
        std::fclose(f);
    }
    // game::PlainRecords: 0 none, 1 on (every build), 2 verify; DLPLAINRECORDS
    // at the end of the run.
    if(auto* f=std::fopen("sdmc:/3ds/zeldatp/plain-records.txt","rb")){
        const int mode=std::fgetc(f);
        game::plainRecords.mode=game::plainRecords.boot=mode>='0'&&mode<='2'?unsigned(mode-'0'):1;
        std::fclose(f);
    }
    if(auto* f=std::fopen("sdmc:/3ds/zeldatp/temporal-clip.txt","rb")){
        auto& lists=visibility::visibleLists;
        const int mode=std::fgetc(f);
        std::fclose(f);
        lists.requested=true;
        lists.mode=mode>='0'&&mode<='2'?unsigned(mode-'0'):0;
        if(lists.mode&&!lists.memory&&linearSpaceFree()>__ctru_linear_heap_size/5+(1u<<20)+lists.bytes){
            auto* memory=static_cast<std::uint16_t*>(linearMemAlign(lists.bytes,16));
            if(memory&&!lists.attach(memory))linearFree(memory);
        }
    }
    if(auto* f=std::fopen("sdmc:/3ds/zeldatp/edge-planes.txt","rb")){
        const int mode=std::fgetc(f);
        visibility::planeTrial.requested=true;
        visibility::planeTrial.mode=mode>='0'&&mode<='2'?unsigned(mode-'0'):0;
        std::fclose(f);
    }
    if(auto* f=std::fopen("sdmc:/3ds/zeldatp/billboard-axis.txt","rb")){
        billboard_axis::trial.requested=true;
        billboard_axis::trial.enabled=std::fgetc(f)=='1';
        std::fclose(f);
    }
    if(auto* f=std::fopen("sdmc:/3ds/zeldatp/light-history.txt","rb")){
        if(std::fgetc(f)=='1')light_history::trial.start();
        std::fclose(f);
    }
    if(auto* f=std::fopen("sdmc:/3ds/zeldatp/shape-material.txt","rb")){
        const auto mode=std::fgetc(f);
        shape_material::trial.requested=true;
        shape_material::trial.mode=mode>='0'&&mode<='2'?unsigned(mode-'0'):1;
        std::fclose(f);
    }
    if(auto* f=std::fopen("sdmc:/3ds/zeldatp/split-bounds.txt","rb")){
        visibility::splitTrial.requested=true;
        visibility::splitTrial.enabled=std::fgetc(f)=='1';
        std::fclose(f);
    }
    if(auto* f=std::fopen("sdmc:/3ds/zeldatp/zero-uv.txt","rb")){
        zero_uv::trial.requested=true;
        zero_uv::trial.enabled=std::fgetc(f)=='1';
        std::fclose(f);
    }
    if(auto* f=std::fopen("sdmc:/3ds/zeldatp/transition-trim.txt","rb")){
        trim.requested=true;
        const int mode=std::fgetc(f);
        trim.selective=mode=='2';trim.enabled=mode=='1'||trim.selective;
        std::fclose(f);
    }
#endif
#if defined(__3DS__)
    entrance.requested=entrance.enabled=true;
    if(auto* f=std::fopen("sdmc:/3ds/zeldatp/entrance-models.txt","rb")){
        entrance.requested=true;
        entrance.enabled=std::fgetc(f)=='1';
        std::fclose(f);
    }
    {
        reader::hintStore=this;
        reader::hintOwner.store(getThreadLocalStorage(),std::memory_order_release);
    }
#endif
#if defined(__3DS__)
    {
        // joint_table.hpp, on in every build (New
        // 3DS): a row per draw matrix of every ConcatView model of one
        // painter call, 2,048 rows of 160 bytes (the peak was 1,081 in twelve
        // of the busiest rooms; a full table leaves slots to the ordinary
        // way). Diagnostic builds: joint-table.txt 0 off, 1 on, 2 verify,
        // and DLJOINTTABLE at the end of the run.
        auto& poses=jointTable;
        unsigned mode=1;
#if defined(DUSK_GAME_DIAGNOSTICS)
        poses.requested=true;
        if(auto* f=std::fopen("sdmc:/3ds/zeldatp/joint-table.txt","rb")){
            const int c=std::fgetc(f);
            std::fclose(f);
            mode=c>='0'&&c<='2'?unsigned(c-'0'):0;
        }
#endif
        constexpr unsigned rows=2048;
        if(mode&&!poses.pool){
            void* memory=std::malloc(rows*sizeof(JointTable::Entry));
            if(!poses.attach(memory,rows)){std::free(memory);mode=0;}
        }
        poses.mode=poses.bootMode=mode;
    }
#endif
    return true;
}
std::size_t GameAssets::metadataBytes()const{
    std::size_t bytes=0;
    for(auto* a:assets)if(a)bytes+=a->metadata;
    return bytes;
}
bool GameAssets::empty()const{for(const auto& i:liveInstances())if(i.identity)return false;return resident==0;}
bool GameAssets::produce(const void* instance,unsigned slot,DrawUniforms& out,void* user) noexcept {
    auto& i=*static_cast<Instance*>(user);if(instance!=i.identity||!i.asset||!i.producer)return false;
    auto& owner=*i.owner;if(owner.busy){owner.invalidated=true;return false;}
    owner.busy=true;owner.invalidated=false;struct Scope{bool& value;~Scope(){value=false;}} scope{owner.busy};
    if(slot>=i.asset->uniformCount||!i.producer(instance,i.asset->uniforms[slot],out,i.user)||owner.invalidated)return false;
    if(matricesOnly)return true; // The slot before has been through the rest.
    if(face_light::enabled(i.asset->model.uniformTextures[slot]))face_light::apply(out);
    // Screen water shares the scene copy taken before the refracting
    // surfaces. A second capture here would sample earlier water layers.
    if(!i.asset->uniforms[slot].sceneSnapshot && out.motionWidth!=32)return true;
    unsigned why=0;
    if(sceneSnapshot(out,why)){
        if(i.asset->uniforms[slot].depthSnapshot){
            // The D24S8 copy remains in portrait order. Map game UVs to
            // (240*(1-t)/256, 1-400*s/512), including any indirect offset.
            auto& rows=out.uvTransforms[1].rows;
            const auto uv=rows;
            for(unsigned c=0;c<3;++c){
                rows[0][c]=((c==2?1.f:0.f)-uv[1][c])*(240.f/256);
                const float s=out.mirrored?(c==2?1.f:0.f)-uv[0][c]:uv[0][c];
                rows[1][c]=(c==2?1.f:0.f)-s*(400.f/512);
            }
            for(unsigned k=0;k<out.warpCount && k<out.warps.size();++k){
                auto& w=out.warps[k];if(w.unit!=1)continue;
                auto& m=w.effect.matrix;
                for(unsigned c=0;c<3;++c){
                    const float s=m[0][c]/float(w.width),t=m[1][c]/float(w.height);
                    m[0][c]=-t*float(w.width)*(240.f/256);m[1][c]=(out.mirrored?s:-s)*float(w.height)*(400.f/512);
                }
            }
            out.depthSnapshot=true;
        }
        return true;
    }
    // A dummy texture has no game pixels. Defer only the refractive layer
    // until its first source frame is available. The additive glyphs on
    // the second barrier mesh still draw during that first frame.
    out.waitingForCopy=true;
    ++snapshotFallbacks;lastSnapshotFallback=why;
    return true;
}
// Unit 0 reads the game's frame copy (model plan bit 31). The producer left
// the GX texture coordinates over that copy (0..1 across the copy image, t
// down) in `projective` (texture * effect on the position, homogeneous) or,
// for an MTX2x4 texgen from a UV channel, in uvTransforms[0] (S,T,1). The
// frame snapshot holds the same image in GX orientation at (s * scaleU,
// 1 - t * scaleV) of its storage, the copy's edges repeated past it (GX
// clamps there), so the rows only need that affine step: on (S,T,Q) before
// the divide, or on (S,T) directly. A unit-0 indirect warp adds texels of
// the copy (width, height: the GX image) to (s,t) before that step, so its
// matrix rows take the same scales (scaleU, -scaleV): the offset lands where
// GX puts it. Units 1-2 keep theirs.
bool GameAssets::sceneSnapshot(DrawUniforms& out,unsigned& why) noexcept {
    float scaleU,scaleV;
    if(out.motionWidth && (out.motionWidth!=32||!out.projective.enabled)){why=1;return false;}
    const bool projected=out.projective.enabled;
    if(projected?out.projective.source>=PositionSource::normal:out.uvTransforms[0].source>2){why=projected?2:3;return false;}
    if(!game::sceneSnapshotScale(scaleU,scaleV)){why=4;return false;}
    // The copy already contains the reflected scene, while the game's
    // texture matrices still address it from the unreflected camera.
    const float offsetU=out.mirrored?scaleU:0.f;
    if(out.mirrored)scaleU=-scaleU;
    if(projected){
        auto& rows=out.projective.rows;
        for(unsigned c=0;c<4;++c){
            rows[0][c]=rows[0][c]*scaleU+rows[2][c]*offsetU;
            rows[1][c]=rows[2][c]-rows[1][c]*scaleV;
        }
    }else{
        auto& rows=out.uvTransforms[0].rows;
        for(unsigned c=0;c<3;++c){
            rows[0][c]*=scaleU;
            if(c==2)rows[0][c]+=offsetU;
            rows[1][c]=(c==2?1.f:0.f)-rows[1][c]*scaleV;
        }
    }
    for(unsigned n=0;n<out.warpCount&&n<out.warps.size();++n){
        auto& w=out.warps[n];if(w.unit!=0)continue;
        for(auto& x:w.effect.matrix[0])x*=scaleU;
        for(auto& x:w.effect.matrix[1])x*=-scaleV;
    }
    out.sceneSnapshot=true;
    return true;
}
bool GameAssets::bind(const void* instance,const SourceIdentity& source,GameSourceProducer producer,void* user,unsigned inputs,const FogParameters* environment){
    return acquire(instance,source,producer,user,inputs,environment,0);
}
bool GameAssets::prepare(const SourceIdentity& source,unsigned byteLimit,const FogParameters* environment){
    if(!renderer)return fail(GameAssetError::protocol);
    if(!renderer->owner())return fail(GameAssetError::owner);
    if(!byteLimit || byteLimit>EntranceModels::budget || retainedBytes>EntranceModels::budget-byteLimit ||
       retainedAssets>=retainMax)return fail(GameAssetError::budget);
    return acquire(nullptr,source,nullptr,nullptr,63,environment,byteLimit);
}
bool GameAssets::claim(const SourceIdentity& source,unsigned byteLimit,Incoming& in){
    if(!readyModels.find(source.sha256,in.parts))return fail(GameAssetError::missing);
    if(byteLimit&&std::uint64_t(in.parts.cpuBytes)+in.parts.gpuBytes>byteLimit)return fail(GameAssetError::budget);
    // malloc, like the bank's: a model outlives the game's current JKR heap.
    in.cpu=static_cast<std::byte*>(std::malloc(in.parts.cpuBytes));
    if(!in.cpu){memoryRefusedClock=clock;return fail(GameAssetError::allocation);}
    in.gpu=static_cast<std::byte*>(linearMemAlign(in.parts.gpuBytes,cooked::imageAlignment));
    if(!in.gpu){
        // What the renderer answers when an upload finds no linear memory.
        admission=Error::allocation;memoryRefusedClock=clock;dropRetained();
        return fail(GameAssetError::backend);
    }
    return true;
}
GameAssets::Asset* GameAssets::take(const SourceIdentity& source,std::span<std::byte> cpu,std::span<std::byte> gpu,unsigned inputs,bool perDraw,bool published,unseen::Boxes* boxes){
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
    const auto begun=svcGetSystemTick();
#endif
    cooked::Ready ready;
    if(!cooked::open(cpu.data(),cpu.size(),gpu.size(),source,ready)||!gpu.data()||reinterpret_cast<std::uintptr_t>(gpu.data())%cooked::imageAlignment){
        failPack(__LINE__,source);return nullptr;
    }
    const auto& needs=ready.header();
    if((needs.inputs&inputs)!=needs.inputs||(!perDraw&&(needs.inputs&fogInput))){fail(GameAssetError::inputs);return nullptr;}
    const auto metadata=sizeof(Asset)+sizeof(UniformBinding)*needs.slots+(sizeof(unsigned)+sizeof(Model::Part))*needs.parts+
        Model::deformBytes(ready.map)+needs.patternUnits*sizeof(Model::PatternUnit)+needs.patternChoices*sizeof(Model::PatternChoice);
    if(retainedAssets&&metadataBytes()+metadata>metadataLimit)dropRetained();
    if(metadataBytes()+metadata>metadataLimit){fail(GameAssetError::budget);return nullptr;}
    auto* storage=std::malloc(sizeof(Asset));
    if(!storage){fail(GameAssetError::allocation);return nullptr;}
    auto* asset=std::construct_at(static_cast<Asset*>(storage));
    // From the records that the adoption gives back.
    unseen::Boxes made;
    if(!boxes){made=Model::boxPieces(ready,gpu.data());boxes=&made;}
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
    const auto adopting=svcGetSystemTick();
#endif
    // Vacant slots only, as for a fresh upload.
    const bool adopted=[&]{Renderer::AdmitFresh fresh(*renderer);return asset->model.adopt(*renderer,ready,gpu.data(),published);}();
    if(!adopted){
        admission=asset->model.error();
        if(admission==Error::budget||admission==Error::allocation){memoryRefusedClock=clock;dropRetained();}
        std::destroy_at(asset);std::free(asset);fail(GameAssetError::backend);return nullptr;
    }
    const auto& kept=*reinterpret_cast<const cooked::Header*>(asset->model.tables);
    const cooked::Tables tables(asset->model.tables);
    asset->source=source;asset->packBytes=std::uint32_t(cpu.size()+gpu.size());asset->metadata=metadata;
    asset->uniforms=tables.uniforms.data();asset->uniformCount=kept.slots;
    asset->shapes=tables.shapes.data();asset->partCount=kept.parts;
    asset->requiredInputs=kept.inputs;asset->perDraw=perDraw;
    asset->model.bounds=std::move(*boxes);
#if defined(DUSK_GAME_DIAGNOSTICS)
    asset->model.profileSource=0;
    for(unsigned i=0;i<8;++i)asset->model.profileSource=(asset->model.profileSource<<8)|source.sha256[i];
#if defined(__3DS__)
    asset->residentBytes=unsigned(gpu.size());
    const auto done=svcGetSystemTick();
    ++banksOpened;bankBytes+=asset->packBytes;
    bankPrepareUs+=unsigned((done-begun)*1000000/SYSCLOCK_ARM11);
    bankUploadUs+=unsigned((done-adopting)*1000000/SYSCLOCK_ARM11);
#endif
#endif
    return asset;
}
GameAssets::Asset* GameAssets::admit(const SourceIdentity& source,std::span<std::byte> cpu,std::span<std::byte> gpu,bool published,models::Row* row,unseen::Boxes* boxes){
    const auto refuse=[this](GameAssetError e)->Asset*{fail(e);return nullptr;};
    if(busy){invalidated=true;return refuse(GameAssetError::protocol);}
    if(!renderer)return refuse(GameAssetError::protocol);
    if(!renderer->owner())return refuse(GameAssetError::owner);
    if(draw->submitting||renderer->admittingFreshAsset||(renderer->open&&!draw->externalOpen))return refuse(GameAssetError::protocol);
    Asset** place=nullptr;
    for(auto& p:assets){if(p&&p->source==source)return refuse(GameAssetError::identity);if(!p&&!place)place=&p;}
    if(!place)return refuse(GameAssetError::budget);
    busy=true;struct Scope{bool& value;~Scope(){value=false;}} scope{busy};
    admission=Error::none;
    auto* asset=take(source,cpu,gpu,63,true,published,boxes);
    if(!asset)return nullptr;
    asset->row=row;*place=asset;++resident;
    failure=GameAssetError::none;return asset;
}
bool GameAssets::adopt(const SourceIdentity& source,std::span<std::byte> cpu,std::span<std::byte> gpu){
    auto* asset=admit(source,cpu,gpu,false,nullptr);
    if(!asset)return false;
    asset->retainedAt=clock?clock:1;++retainedAssets;retainedBytes+=asset->packBytes;
    return true;
}
GameAssets::Asset* GameAssets::find(const SourceIdentity& source)const{
    for(auto* a:assets)if(a&&a->source==source)return a;
    return nullptr;
}
bool GameAssets::evict(Asset* asset){
    if(busy||!renderer||!renderer->owner())return false;
    for(auto& i:liveInstances())if(i.identity&&i.asset==asset&&!forget(i.identity))return false;
    return unloadAsset(asset);
}
unsigned GameAssets::slotsTaken(ModelResources more)const{
    for(const auto* a:assets)if(a){const auto r=a->model.resources();more.meshes+=r.meshes;more.materials+=r.materials;more.images+=r.images;}
    return std::max({resident*100/assetSlots,more.meshes*100/1000,more.materials*100/400,more.images*100/800});
}
bool GameAssets::banked([[maybe_unused]] const SourceIdentity& source){
#if defined(DUSK_GAME_DIAGNOSTICS)
    return (duskChangedBank&&duskChangedBank(source.sha256.data()))||
        (detail::duskNativeDetail&&detail::duskNativeDetail(source.sha256.data()));
#else
    return false;
#endif
}
bool GameAssets::fits(const Asset& a,const FogParameters* environment){
    // The loader's models all come for the game's live fog; a bind without
    // it takes one that needs none (requiredInputs).
    if(!environment)return !a.environment&&(!a.perDraw||a.row);
    if(environment->perDraw)return a.perDraw;
    return a.environment&&a.environment->enabled==environment->enabled&&
        a.environment->depthFlip==environment->depthFlip&&a.environment->color==environment->color&&
        a.environment->values==environment->values;
}
bool GameAssets::loaded(const SourceIdentity& source,unsigned inputs,const FogParameters* environment)const{
    if(busy||!renderer)return false;
    const Asset* a=find(source);
    return a&&(a->requiredInputs&inputs)==a->requiredInputs&&fits(*a,environment);
}
bool GameAssets::acquire(const void* instance,const SourceIdentity& source,GameSourceProducer producer,void* user,
                         unsigned inputs,const FogParameters* environment,unsigned reservationLimit){
    pendingRead=false;
    if(busy){invalidated=true;return fail(GameAssetError::protocol);}
    if(!renderer)return fail(GameAssetError::protocol);
    if(!renderer->owner())return fail(GameAssetError::owner); // Before any file/GPU operation.
    if((!reservationLimit&&(!instance||!producer))||!source.bytes||inputs>63)return fail(GameAssetError::identity);
    admission=Error::none;
    Instance* vacant=nullptr;
    const auto sameEnvironment=[&](const Asset& a){return fits(a,environment);};
    // Adjacent shape packets usually share an instance. Always recheck the
    // immutable key, producer and environment before using the cached entry.
    Instance* match=!reservationLimit&&recent&&recent->identity==instance?recent:nullptr;
    if(!match&&!reservationLimit)match=assetIndex.find(liveInstances(),instance,identityOf);
    if(!match&&!reservationLimit)for(auto& i:liveInstances())if(!i.identity){vacant=&i;break;}
    if(match){
        if(match->asset->source!=source||match->producer!=producer||match->user!=user||match->inputs!=inputs)
            return fail(GameAssetError::identity);
        if(!sameEnvironment(*match->asset))return fail(GameAssetError::inputs);
        match->lastUse=clock;recent=match;failure=GameAssetError::none;return true;
    }
    if(!reservationLimit){
        if(!vacant&&instancesUsed<instances.size())vacant=&instances[instancesUsed++];
        if(!vacant)return fail(GameAssetError::budget);
    }
    const bool live=!environment||environment->perDraw; // What ready models are made for: this fog, or none.
    if(loader&&live&&!reservationLimit&&!find(source))switch(loader->demand(source)){
    case models::Found::late:++readsPending;pendingRead=true;return fail(GameAssetError::none);
    case models::Found::broken:return fail(GameAssetError::io);
    default:break;
    }
    busy=true;struct Scope{bool& value;~Scope(){value=false;}} scope{busy};
    Asset* asset=nullptr;Asset** destination=nullptr;
    for(auto& p:assets){if(p&&p->source==source)asset=p;if(!p&&!destination)destination=&p;}
    if(reservationLimit&&asset){
        if(!sameEnvironment(*asset))return fail(GameAssetError::inputs);
        failure=GameAssetError::none;return true;
    }
    if(asset&&asset->retainedAt){
        // A kept model: reused as it is, or unloaded when this bind wants
        // other inputs or another fog environment (loaded fresh below).
        if((asset->requiredInputs&inputs)==asset->requiredInputs&&sameEnvironment(*asset)){
            asset->retainedAt=0;--retainedAssets;retainedBytes-=asset->packBytes;++retainedHits;
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
            if(entrance.requested){
                ++entrance.used;
                OSReport("DLSTAGE_HIT %u %016llx\n",clock,(unsigned long long)EntranceModels::key(source));
            }
#endif
        }else{
            if(!unloadAsset(asset))return fail(GameAssetError::backend);
            asset=nullptr;destination=nullptr;
            for(auto& p:assets)if(!p){destination=&p;break;}
        }
    }
    bool created=false;
    if(!asset){
        if(retainedAssets&&(!destination||metadataBytes()+sizeof(Asset)>metadataLimit)){
            dropRetained();
            if(!destination)for(auto& p:assets)if(!p){destination=&p;break;}
        }
        if(!destination||metadataBytes()+sizeof(Asset)>metadataLimit)return fail(GameAssetError::budget);
        if(memoryRefusedClock==clock){++memoryRefusals;return fail(GameAssetError::budget);}
        // Admission between shapes only. Never allocate from a parameter
        // callback, a nested factory or a frame owned by another client.
        if(draw->submitting||renderer->admittingFreshAsset||
           (renderer->open&&!draw->externalOpen))return fail(GameAssetError::protocol);
        if(readyModels.find&&live&&!banked(source)){
            Incoming in;
            if(claim(source,reservationLimit,in)){
                if(!readyModels.read(in.parts,in.cpu,in.gpu))return fail(GameAssetError::io);
                asset=take(source,{in.cpu,in.parts.cpuBytes},{in.gpu,in.parts.gpuBytes},inputs,environment!=nullptr);
                if(!asset)return false;
                in.cpu=in.gpu=nullptr; // The model's and the renderer's now.
                created=true;*destination=asset;++resident;
            }else if(failure!=GameAssetError::missing)return false;
        }
        if(!asset&&!directory[0])return fail(GameAssetError::missing);
    }
    if(!asset){
        constexpr char digits[]="0123456789abcdef";std::array<char,272> path{};
        const auto root=std::strlen(directory.data());std::memcpy(path.data(),directory.data(),root);unsigned at=unsigned(root);
        if(path[at-1]!='/')path[at++]='/';
        for(auto b:source.sha256){path[at++]=digits[b>>4];path[at++]=digits[b&15];}
        std::memcpy(path.data()+at,".dna",5);
        long size=0;Bytes bytes{};bool readAhead=false,checksumChecked=false;
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
        if(const auto hit=warm.find(source);hit.data){
            bytes.value=hit.data;bytes.owned=false;size=hit.size;
            readAhead=checksumChecked=true;
            OSReport("DLPRIME hit %u %.16s %u\n",clock,path.data()+at-64,hit.size);
        }
#endif
#if defined(__3DS__)
        if(!reservationLimit&&!readAhead&&reader::start()){
            reader::Slot* mine=nullptr;reader::Slot* vacantSlot=nullptr;
            for(auto& s:reader::slots){
                auto state=s.state.load(std::memory_order_acquire);
                if(state==reader::done&&!reader::speculative(s)&&clock-s.since>reader::uncollectedPictures&&std::memcmp(s.key.data(),source.sha256.data(),32)){
                    std::free(s.bytes);s.bytes=nullptr;s.state.store(reader::idle,std::memory_order_release);state=reader::idle;
                }
                if(state!=reader::idle&&!std::memcmp(s.key.data(),source.sha256.data(),32)){mine=&s;break;}
                if(state==reader::idle&&!reader::speculative(s)&&!vacantSlot)vacantSlot=&s;
            }
            // Only a model that appears on its own goes to the reader: in a
            // burst of loads (a room opening behind its curtain: burstLoads
            // fresh loads within burstPictures) they stay in the picture, so a
            // room never builds up in front of the player. (A quiet
            // time of 30 pictures sent the first lock-on, 12 pictures after
            // another load, back into the picture: 40 ms open.)
            const bool quiet=clock-loadClocks[(loadAt+1)%burstLoads]>burstPictures;
            if(!mine&&(!vacantSlot||!quiet))goto inPicture;
            if(!mine){
                std::memcpy(vacantSlot->path.data(),path.data(),path.size());
                vacantSlot->range=ranges.lookup(source.sha256);
                std::memcpy(vacantSlot->key.data(),source.sha256.data(),32);vacantSlot->since=clock;
                vacantSlot->state.store(reader::queued,std::memory_order_release);LightEvent_Signal(&reader::kick);
                ++readsStarted;
#if defined(DUSK_GAME_DIAGNOSTICS)
                if(dusk::native::traceEnvironment)OSReport("DLDEMAND %u %.64s queued\n",clock,path.data()+at-64);
#endif
            }
            if(!mine||mine->state.load(std::memory_order_acquire)!=reader::done){
                ++readsPending;pendingRead=true;return fail(GameAssetError::none);
            }
#if defined(DUSK_GAME_DIAGNOSTICS)
            if(reader::speculative(*mine)){
                if(!mine->bytes){
                    // A hint cannot turn a missing or differently sized file
                    // into a new failure. Use the original validated read.
                    mine->state.store(reader::idle,std::memory_order_release);
                    goto inPicture;
                }
                OSReport("DLHINT %u %.16s collected after %u pictures\n",clock,path.data()+at-64,clock-mine->since);
            }else if(dusk::native::traceEnvironment){
                OSReport("DLDEMAND %u %.64s collected %u %ld\n",clock,path.data()+at-64,clock-mine->since,mine->size);
            }
#endif
            bytes.value=mine->bytes;size=mine->size;const int error=mine->error;checksumChecked=mine->checked;
            mine->bytes=nullptr;mine->state.store(reader::idle,std::memory_order_release);
            if(!bytes.value){++readsFailed;return fail(error==ENOENT?GameAssetError::missing:error==ENOMEM?GameAssetError::allocation:GameAssetError::io);}
            if(size<128||std::uint64_t(size)>AssetPack::maxBytes)return failPack(__LINE__,source);
            readAhead=true;
        }
#endif
#if defined(__3DS__)
inPicture:
#endif
        // A load long after the one before it (a lone actor or lock-on model in
        // a room already open) is prepared without the native mesh order: the
        // order costs ~1.5 ms a mesh in that picture. Loads in a room's opening
        // keep it (pausing it for every reader load left 46 meshes
        // unordered and cost the GPU 1.2-1.5 ms in every picture).
        // A large pack from the reader skips the order too: ordering is per index
        // (a 1.8 MB pack prepared in a picture took 150 ms, 123 of them
        // in Model::load), so its picture would stall far past a whole frame.
        const bool lateLoad=readAhead&&(clock-loadClocks[(loadAt+burstLoads-1)%burstLoads]>lateLoadPictures||
                                        std::uint64_t(size)>largeReadBytes);
        if(!reservationLimit){loadClocks[loadAt]=clock;loadAt=(loadAt+1)%burstLoads;}
        if(!readAhead){
        ModelFile file(path.data(),ranges.lookup(source.sha256));
        if(!file)return fail(errno==ENOENT?GameAssetError::missing:GameAssetError::io);
        size=file.size();
        if(size<0)return fail(GameAssetError::io);
        if(reservationLimit&&size>long(reservationLimit))return fail(GameAssetError::budget);
        if(size<128||std::uint64_t(size)>AssetPack::maxBytes)return failPack(__LINE__,source);
        bytes.value=static_cast<std::byte*>(std::malloc(std::size_t(size)));if(!bytes.value){memoryRefusedClock=clock;return fail(GameAssetError::allocation);}
        if(!file.read(bytes.value,std::size_t(size)))return fail(GameAssetError::io);
        }
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(__3DS__)
        const auto bankReady=svcGetSystemTick();
#endif
        AssetPack pack;if(AssetPack::open({bytes.value,std::size_t(size)},source,pack,checksumChecked)!=PackError::none)return failPack(__LINE__,source);
        if(reservationLimit&&std::uint64_t(size)>reservationLimit)return fail(GameAssetError::budget);
        const auto bindings=pack.plan.bindings(inputs);if(bindings.empty())return fail(GameAssetError::inputs);
        if(environment&&environment->perDraw){
            unsigned supplied=0;
            for(unsigned n=0;n<pack.plan.uniformCount();++n)supplied|=pack.plan.uniform(n)->sceneInputs;
            if(supplied!=(pack.plan.requiredInputs()&(lightingInput|fogInput)))return fail(GameAssetError::inputs);
            for(const auto& part:bindings){
                MaterialView mv;
                if(pack.materials.material(part.material,mv)!=PackError::none)return failPack(__LINE__,source);
                const auto& u=*pack.plan.uniform(part.uniformSlot);
                if(mv.requiresFog!=bool(u.sceneInputs&fogInput))return fail(GameAssetError::inputs);
                if(u.motionCode){
                    MeshView mesh;
                    const bool capture=u.motionCode==4||u.motionCode==5;
                    if(pack.meshes.mesh(part.mesh,mesh)!=PackError::none||
                       mesh.motionWidth!=(capture?32u:u.motionCode==6?64u:u.motionCode==1?128u:256u)||
                       part.samplerMask!=(u.motionCode>=4&&u.motionCode<7?1:3))return failPack(__LINE__,source);
                    if(capture){
                        TextureView image;
                        if(pack.images.image(mv.imageIds[0],image)!=PackError::none||
                           image.image.width!=256||image.image.height!=512||image.image.format!=TextureFormat::rgba8||
                           image.image.mipLevels!=1)return failPack(__LINE__,source);
                    }
                }
                if(u.phaseAtlas){
                    TextureView image;
                    if(pack.images.image(mv.imageIds[0],image)!=PackError::none||
                       image.image.width!=(u.coordinates[1]?256:1024)||image.image.height!=1024||(image.image.format!=TextureFormat::la8&&image.image.format!=TextureFormat::l8)||
                       image.image.mipLevels!=1)return failPack(__LINE__,source);
                }
            }
        }
        // Identical source BMDs may resolve different external images in other
        // archives/stages. Until the live variant key is implemented, refuse
        // these assets even if a caller declares every uniform input ready.
        if(pack.requiresTextureContext)return fail(GameAssetError::textureContext);
        // malloc bypasses the game's current temporary JKR solid heap. Asset
        // ownership must survive that heap and is bounded independently above.
        static_assert(sizeof(UniformBinding)%alignof(unsigned)==0&&alignof(FogParameters)<=alignof(unsigned));
        const auto metadata=sizeof(Asset)+sizeof(UniformBinding)*pack.plan.uniformCount()+
            sizeof(unsigned)*pack.plan.size()+((environment&&!environment->perDraw)?sizeof(FogParameters):0);
        const auto tables=pack.plan.size()*sizeof(Model::Part)+Model::deformBytes(pack.deform)+ // Model::load's own.
            pack.patterns.units()*sizeof(Model::PatternUnit)+pack.patterns.choices()*sizeof(Model::PatternChoice);
        if(retainedAssets&&metadataBytes()+metadata+tables>metadataLimit)dropRetained();
        if(metadataBytes()+metadata+tables>metadataLimit)return fail(GameAssetError::budget);
        auto* storage=static_cast<std::byte*>(std::malloc(metadata));
        if(!storage)return fail(GameAssetError::allocation);
        asset=std::construct_at(reinterpret_cast<Asset*>(storage));
        asset->source=source;asset->packBytes=std::uint32_t(size);
        asset->uniforms=reinterpret_cast<UniformBinding*>(storage+sizeof(Asset));
        asset->requiredInputs=pack.plan.requiredInputs();
        asset->partCount=pack.plan.size();
        asset->uniformCount=pack.plan.uniformCount();
        for(unsigned i=0;i<asset->uniformCount;++i){
            auto& u=*std::construct_at(asset->uniforms+i,*pack.plan.uniform(i));
            for(unsigned n=0;n<pack.patterns.units();++n)
                if(const auto p=pack.patterns.unit(n);p.program==(u.material|std::uint32_t(u.pass)<<16))u.pattern=std::uint8_t(p.rest+1);
        }
        asset->shapes=reinterpret_cast<unsigned*>(storage+sizeof(Asset)+sizeof(UniformBinding)*asset->uniformCount);
        std::copy_n(pack.shapes.data(),asset->partCount,asset->shapes);
        asset->metadata=metadata+tables;
        asset->perDraw=environment&&environment->perDraw;
        if(environment&&!asset->perDraw)
            asset->environment=std::construct_at(reinterpret_cast<FogParameters*>(storage+metadata-sizeof(FogParameters)),*environment);
        // Fresh uploads use vacant slots and independent storage. No collection
        // or reuse of retired resources until the next completed frame.
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(__3DS__)
        const auto uploadStart=svcGetSystemTick();
        const auto residentAtStart=renderer->statistics().meshBytes+renderer->statistics().textureBytes;
#endif
        const bool loaded=[&]{
            struct Admission {
                bool& flag;
                explicit Admission(bool& active):flag(active){flag=true;}
                ~Admission(){flag=false;}
            } admission(renderer->admittingFreshAsset);
            struct Paused {
                explicit Paused(bool on){orderPaused=on;}
                ~Paused(){orderPaused=false;}
            } paused(lateLoad);
#if defined(DUSK_GAME_DIAGNOSTICS)
            if(detail::duskNativeDetail)asset->model.detailBank=detail::duskNativeDetail(source.sha256.data());
#endif
            asset->model.facePatterns=face::patterns(source.sha256);
            const bool ok=asset->model.load(*renderer,pack.meshes,pack.materials,pack.images,bindings,environment,&source,&pack.deform,&pack.patterns,
                                            !reservationLimit&&clock-sparedClock<=sparedPictures&&!canRelease(2),&pack.levels);
#if defined(DUSK_GAME_DIAGNOSTICS)
            if(ok && source.sha256==chain::key && asset->uniformCount==1 && asset->uniforms[0].paletteCount==1)
                asset->model.buildChainMesh();
#endif
            return ok;
        }();
        if(!loaded){
            admission=asset->model.error();
            if(admission==Error::budget||admission==Error::allocation){memoryRefusedClock=clock;dropRetained();}
            // Model::load cancels its own partial allocations. Unload remains
            // explicit to retain ownership if an unexpected release fails.
            if(!asset->model.unload()){*destination=asset;++resident;return fail(GameAssetError::backend);}
            std::destroy_at(asset);std::free(asset);return fail(GameAssetError::backend);
        }
#if defined(DUSK_GAME_DIAGNOSTICS)
#if defined(__3DS__)
        // This is a budget prediction. Actual linear memory is sampled
        // immediately after collection, before the next admission.
        const auto residentNow=renderer->statistics().meshBytes+renderer->statistics().textureBytes;
        if(residentNow>=residentAtStart)asset->residentBytes=unsigned(residentNow-residentAtStart);
#endif
        asset->model.profileSource=0;
        for (unsigned i=0;i<8;++i) asset->model.profileSource=(asset->model.profileSource<<8)|source.sha256[i];
#endif
        // The indices each slot draws (posesNormals weighs its normal rows
        // against them); without the count only the slots with no room pose.
        OwnedArray<std::uint32_t> drawn;
        const bool counted=drawn.reset(asset->uniformCount);
        if(counted)for(unsigned n=0;n<asset->partCount;++n){
            const auto& part=asset->model.sequence[n];
            const auto* mesh=Renderer::lookup(renderer->meshes,asset->model.meshes[part.mesh].handle.value);
            if(mesh)drawn[part.uniform]+=mesh->payload.info.indices;
        }
        // Multiple palette slots do not imply blended vertices. Preserve the
        // proof only if all parts sharing the uniform use one full weight.
        for(unsigned i=0;i<asset->uniformCount;++i){
            asset->uniforms[i].independentNormals=!(asset->model.uniformTextures[i]&16);
            // The program that poses normals reads one matrix a vertex.
            asset->uniforms[i].posedNormals=asset->uniforms[i].independentNormals&&
                posesNormals(asset->uniforms[i].paletteCount,counted?drawn[i]:~std::size_t{});
            asset->uniforms[i].axialNormals=!(asset->model.uniformTextures[i]&32);
            // produce() softens the light of a face's own slots only.
            asset->uniforms[i].repeats=i&&repeatsMaterial(asset->uniforms[i],asset->uniforms[i-1])&&
                face_light::enabled(asset->model.uniformTextures[i])==face_light::enabled(asset->model.uniformTextures[i-1]);
        }
        asset->model.boundPieces(asset->uniforms);
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(__3DS__)
        const auto published=svcGetSystemTick();
        ++banksOpened;
        bankBytes+=unsigned(size);
        bankPrepareUs+=unsigned((published-bankReady)*1000000/SYSCLOCK_ARM11);
        bankUploadUs+=unsigned((published-uploadStart)*1000000/SYSCLOCK_ARM11);
#endif
        *destination=asset;++resident;created=true;
    }else if((asset->requiredInputs & inputs)!=asset->requiredInputs||!sameEnvironment(*asset))return fail(GameAssetError::inputs);
    if(reservationLimit){
        asset->retainedAt=clock?clock:1;
        ++retainedAssets;retainedBytes+=asset->packBytes;
        failure=GameAssetError::none;return true;
    }
    *vacant={instance,asset,producer,user,inputs,this,clock};
    if(!draw->bind(instance,asset->model,std::span(asset->shapes,asset->partCount),produce,vacant,asset->uniforms)){
        admission=draw->error();
        *vacant={};
        if(created&&asset->model.unload()){*destination=nullptr;--resident;std::destroy_at(asset);std::free(asset);}
        return fail(GameAssetError::backend);
    }
    assetIndex.remember(liveInstances(),instance,unsigned(vacant-instances.data()),identityOf);
    if(asset->row)loader->seen(*asset->row);
    recent=vacant;++asset->references;failure=GameAssetError::none;return true;
}
unsigned GameAssets::evictIdle(unsigned pictures){
    if(!renderer||busy||!renderer->owner())return 0;
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(memoryRefusedClock==clock&&warm.count){
        warm.clear();
        memoryRefusedClock=~0u;
    }
#endif
    unsigned evicted=0;
    for(auto& i:liveInstances())if(i.identity&&clock-i.lastUse>=pictures){
        if(!forget(i.identity))break;
        ++evicted;
    }
    // Released models may make room: the next fresh load may try again.
    if(evicted)memoryRefusedClock=~0u;
    return evicted;
}
bool GameAssets::canRelease(unsigned pictures)const{
    if(retainedAssets)return true;
    for(const auto& i:liveInstances())if(i.identity&&clock-i.lastUse>=pictures)return true;
    return false;
}
bool GameAssets::sparePatterns(){
    if(!renderer||busy||!renderer->owner())return false;
    bool gave=clock-sparedClock>sparedPictures;
    if(!gave)for(auto* p:assets)if(p&&p->model.sparePatterns())gave=true;
    if(gave)sparedClock=clock;
    return gave;
}
bool GameAssets::unloadAsset(Asset* asset){
    if(beforeUnload)beforeUnload();
    if(!asset->model.unload())return false;
    if(asset->retainedAt){--retainedAssets;retainedBytes-=asset->packBytes;asset->retainedAt=0;}
    for(auto& p:assets)if(p==asset)p=nullptr;
    --resident;std::destroy_at(asset);std::free(asset);
    return true;
}
unsigned GameAssets::dropRetained(){
    if(!renderer||!renderer->owner())return 0;
    unsigned dropped=0;
    for(auto* p:assets)if(p&&p->retainedAt){if(!unloadAsset(p))break;++dropped;}
    if(dropped){retainedDrops+=dropped;memoryRefusedClock=~0u;}
    return dropped;
}
bool GameAssets::forget(const void* instance){
    if(!renderer||!instance)return true;
    if(busy){invalidated=true;return fail(GameAssetError::protocol);}
    if(!renderer->owner())return fail(GameAssetError::owner);
    for(auto& i:liveInstances())if(i.identity==instance){
        if(!draw->forget(instance))return fail(GameAssetError::backend);
        if(recent==&i)recent=nullptr;
        auto* asset=i.asset;
        if(auto* row=asset->row)row->used=std::max<std::uint32_t>(row->used,i.lastUse);
        i={};--asset->references;
        if(!asset->references){
            if(asset->row)break;
            if(retainModels&&asset->packBytes&&asset->packBytes<=retainPackBytes){
                // Oldest kept models go first until this one fits.
                while(retainedAssets&&(retainedAssets>=retainMax||retainedBytes+asset->packBytes>retainTotalBytes)){
                    Asset* oldest=nullptr;
                    for(auto* p:assets)if(p&&p->retainedAt&&(!oldest||clock-p->retainedAt>clock-oldest->retainedAt))oldest=p;
                    if(!oldest||!unloadAsset(oldest))break;
                    ++retainedDrops;
                }
                if(retainedAssets<retainMax&&retainedBytes+asset->packBytes<=retainTotalBytes){
                    asset->retainedAt=clock?clock:1;++retainedAssets;retainedBytes+=asset->packBytes;
                    break;
                }
            }
            if(!unloadAsset(asset))return fail(GameAssetError::backend);
        }
        break;
    }
    while(instancesUsed&&!instances[instancesUsed-1].identity)--instancesUsed;
    failure=GameAssetError::none;return true;
}
}
