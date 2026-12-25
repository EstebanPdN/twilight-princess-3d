#include "fog_mode.hpp"
#include "model.hpp"
#include "game_source.hpp"
#include "packed_uniforms.hpp"
#include "pattern_map.hpp"
#include "face_source.hpp"
#include "face_light.hpp"
#include "zero_uv.hpp"
#include "billboard_axis.hpp"
// The emit laps (DUSK_EMIT_LAP) expand to nothing outside console diagnostic builds.
#include "model_profile.hpp"
#if defined(DUSK_GAME_DIAGNOSTICS)
#include "chain_draw.hpp"
#endif
#include "../runtime/vertex_order.hpp"
#include <cstring>
#include <cmath>
#include <algorithm>
#include <memory>
#include <cstdlib>
namespace dusk::pica {
namespace {
#if defined(__3DS__)
std::uint64_t orderClock(){return svcGetSystemTick();}
#else
std::uint64_t orderClock(){return 0;}
#endif
// The draw's colour replaces the target's without reading it: the packs write
// opaque materials as custom one/zero blends (j3d_native_materials.py).
bool readsTarget(BlendFactor f){
    return f==BlendFactor::destinationColor||f==BlendFactor::oneMinusDestinationColor||
           f==BlendFactor::destinationAlpha||f==BlendFactor::oneMinusDestinationAlpha;
}
bool replacesTarget(const auto& m){
    if(m.blend==Blend::opaque)return true;
    if(m.blend!=Blend::custom)return false;
    const auto& b=m.customBlend;
    return b.colorDestination==BlendFactor::zero&&b.alphaDestination==BlendFactor::zero&&
           !readsTarget(b.colorSource)&&!readsTarget(b.alphaSource)&&
           b.color!=BlendEquation::minimum&&b.color!=BlendEquation::maximum&&
           b.alpha!=BlendEquation::minimum&&b.alpha!=BlendEquation::maximum;
}
}
Model::~Model(){std::free(tables);std::free(deformed);}
void Model::place(std::byte* ready){
    tables=ready;
    const auto at=ready?cooked::Tables(ready):cooked::Tables{};
    motionCode=at.motionCode;meshes=at.meshes;materials=at.materials;images=at.images;sequence=at.parts;
    patternUnits=at.patternUnits;patternChoices=at.patternChoices;
    uniformBones=at.uniformBones;uniformParameters=at.uniformParameters;uniformTextures=at.uniformTextures;uniformUsed=at.uniformUsed;
}
bool Model::cancel(Error e){unload();failure=e;return false;}
unsigned modelInvalidLine;
bool Model::invalid(unsigned line){modelInvalidLine=line;return cancel(Error::invalidAsset);}
// A material blended by its alpha and tested against the depth, whose alpha is
// one value everywhere. While that value is 1 its draws replace the picture's
// colour, so writing depth with them hides the same surfaces as a depth-only
// pass of the whole model before them (game::setShapePixel, solidPixels).
std::uint8_t Model::solidAlpha(const dusk::pica::Material& m){
    // A later pass only adds to what the first one drew, whatever its depth
    // function (a direct pass draws where the first pass did).
    if(m.laterPass)return laterPart;
    if(m.route!=Route::main||m.fogAfter||!m.depthTest||m.depth!=Compare::greaterEqual||!m.colorWrite)return 0;
    const auto& b=m.customBlend;
    const bool over=m.blend==Blend::alpha||(m.blend==Blend::custom&&b.color==BlendEquation::add&&
        b.colorSource==BlendFactor::sourceAlpha&&b.colorDestination==BlendFactor::oneMinusSourceAlpha);
    if(!over)return 0;
    // An alpha test left to depth-only passes (direct passes) must let alpha 1
    // through, or those passes would have drawn nothing.
    if(m.alphaTestDepthOnly&&!passes(m.alpha,255,m.alphaReference))return 0;
    return constantAlpha(m);
}
bool Model::load(Renderer& r,const MeshPack& geometry,const MaterialPack& fragments,const TexturePack& pixels,std::span<const PartBinding> bindings,const FogParameters* environment,const SourceIdentity* original,const DeformMap* deform,const PatternMap* patterns,bool patternsOptional,const LevelMap* levels){
    if(renderer)return fail(Error::protocol);
    if(revision==~std::uint64_t{})return fail(Error::budget);
    if(!r.writable())return fail(r.error());
    if(bindings.empty()||bindings.size()>maxModelParts)return fail(Error::invalidAsset);
    renderer=&r;partCount=unsigned(bindings.size());
    // Per-slot and resource tables, sized for this model (no fixed ceiling).
    slotCount=0;
    for(const auto& b:bindings){if(b.uniformSlot>=maxModelParts)return invalid(__LINE__);slotCount=std::max(slotCount,b.uniformSlot+1);}
    const unsigned patterned=patterns?patterns->units():0,choices=patterned?patterns->choices():0;
    {
        const std::size_t shaders=std::min<std::size_t>(partCount,fragments.size());
        auto* at=static_cast<std::byte*>(std::calloc(1,partCount*(sizeof(Resource<MeshHandle>)+sizeof(Part))+shaders*sizeof(Resource<MaterialHandle>)+
            cooked::maxImages*sizeof(Resource<TextureHandle>)+patterned*sizeof(PatternUnit)+choices*sizeof(PatternChoice)+slotCount*5u));
        if(!at)return cancel(Error::allocation);
        tables=at;
        const auto room=[&]<class T>(std::span<T>& table,std::size_t count){table={reinterpret_cast<T*>(at),count};at+=table.size_bytes();};
        room(meshes,partCount);room(materials,shaders);room(images,cooked::maxImages);room(sequence,partCount);
        room(patternUnits,patterned);room(patternChoices,choices);
        room(motionCode,slotCount);room(uniformBones,slotCount);room(uniformParameters,slotCount);room(uniformTextures,slotCount);room(uniformUsed,slotCount);
        for(auto& p:sequence)std::construct_at(&p);
    }
    // Meshes some part draws in an order-dependent way (blended, no depth
    // write, chained, moving) keep the pack's triangle order.
    // malloc, not new: the game's operator new takes its current JKR heap.
    struct Freed {void operator()(void* p)const{std::free(p);}};
    std::unique_ptr<std::uint8_t,Freed> keepOrder(static_cast<std::uint8_t*>(std::calloc(partCount,1)));
    if(!keepOrder)return cancel(Error::allocation);
    // The source bank cannot change between dependency validation and
    // upload. Reuse that exact span, including its checked layout. Keep
    // sampler, material and binding validation per part. Both tables are
    // optional, local and independent of the renderer and of other loads.
    struct CheckedMesh { MeshView view; GeometryInfo info; };
    OwnedArray<CheckedMesh> checkedMeshes;
    OwnedArray<TextureView> checkedImages;
    unsigned checkedCount=0;
    if(reuseCheckedViews){
        checkedMeshes.reset(std::min(partCount,geometry.size()));
        checkedImages.reset(pixels.size());
    }
    const auto readMesh=[&](unsigned slot,MeshView& v,GeometryInfo& info){
        auto* cached=slot<checkedMeshes.size()?&checkedMeshes[slot]:nullptr;
        const auto id=meshes[slot].id;
        if(cached&&cached->view.id==id){
            v=cached->view;
            info=cached->info;
            return true;
        }
        if(geometry.mesh(id,v)!=PackError::none||!inspectPackedGeometry(v.vertices,v.indices,info))return false;
        info.motionWidth=v.motionWidth;
        if(cached)*cached={v,info};
        return true;
    };
    const auto readImage=[&](std::uint32_t id,TextureView& v){
        for(unsigned i=0;i<checkedCount;++i)if(checkedImages[i].id==id){
            v=checkedImages[i];
            return true;
        }
        if(pixels.image(id,v)!=PackError::none)return false;
        if(checkedCount<checkedImages.size())checkedImages[checkedCount++]=v;
        return true;
    };
    std::uint64_t skinMask=0;
    const auto faceMask=original?portrait::cache.maskFor(*original,&skinMask):0;
    const auto faceImage=[&](unsigned id){return id && id<=64 && (faceMask&(std::uint64_t(1)<<(id-1)));};
    // Face banks only. Eyes are clamped by the game. The skin
    // (material 5) also has a single authored level. The converter
    // generated three extra levels that bleed across the nose in
    // profile on PICA. Keep linear min/mag, for old banks as well.
    const auto baseLevelOnly=[&](unsigned id,std::uint32_t material){
        return faceImage(id)||(facePatterns==7&&material>=1&&material<=5)||
               (facePatterns==6&&(material==1||material==3||material==4));
    };
    // The game moves every vertex of a model with a map, and its normals too
    // when the map names them.
    const bool deforms=deform&&deform->size(),deformsNormals=deforms&&deform->mesh(0).normals;
    // A BTP switches texture number independently of the UV animation. A
    // bank without a pattern map keeps the eyelids of the three known faces
    // in BTP order, before the static parts (face_patterns.hpp).
    for(unsigned i=0;i<facePatterns&&!patterned;++i){
        const unsigned id=i+(facePatterns==6?3:1),side=facePatterns==6?32:64;
        TextureView image;
        if(!readImage(id,image)||image.image.width!=side||image.image.height!=side||
           index(images,imageCount,id)!=int(i))return invalid(__LINE__);
    }
    // Validate every dependency and sampler before allocating any GPU resource.
    // Pack payloads remain immutable/alive for this synchronous load only.
    for(unsigned n=0;n<partCount;++n){const auto& b=bindings[n];auto& p=sequence[n];
        if(!b.mesh||!b.material||b.uniformSlot>=maxModelParts)return invalid(__LINE__);
        for(const auto& sampler:b.samplers)if(!validateSampler(sampler,8))return invalid(__LINE__);
        MeshView mesh;GeometryInfo info;MaterialView material;Material resolved;
        const int mi=index(meshes,meshCount,b.mesh);
        if(mi<0)return cancel(Error::budget);
        if(!readMesh(unsigned(mi),mesh,info))return invalid(__LINE__);
        if(fragments.material(b.material,material)!=PackError::none)return invalid(__LINE__);
        if(!instantiateMaterial(material,environment,resolved))return invalid(1000+(material.requiresFog?100:0)+(material.initialSnapshotOnly?200:0)+(environment?10:0)+(environment&&environment->perDraw?20:0)+(material.state.fog?1:0)+(environment&&environment->enabled?2:0));
        if(b.samplerMask!=resolved.textureMask)return invalid(__LINE__);
        if(mesh.motionWidth&&(!info.rigidFirst||resolved.textureMask!=(mesh.motionWidth<=64?1:3)))return invalid(__LINE__);
        const auto code=std::uint8_t(mesh.motionWidth/32);
        if(uniformUsed[b.uniformSlot]&&motionCode[b.uniformSlot]!=code)return invalid(__LINE__);
        motionCode[b.uniformSlot]=code;
        const int ma=index(materials,materialCount,b.material);
        if(ma<0)return cancel(Error::budget);
        if(!replacesTarget(resolved)||!resolved.depthTest||!resolved.depthWrite||resolved.route!=Route::main||mesh.motionWidth)keepOrder.get()[mi]=1;
        p.mesh=std::uint16_t(mi);p.material=std::uint16_t(ma);p.uniform=std::uint16_t(b.uniformSlot);p.textureMask=std::uint8_t(resolved.textureMask);p.samplers=b.samplers;
        if(skinMask){
            const auto id=material.imageIds[0];
            const bool skin=p.textureMask==1 && id && id<=64 && (skinMask&(std::uint64_t(1)<<(id-1)));
            uniformTextures[b.uniformSlot]|=skin?face_light::skin:face_light::other;
        }
        if(!info.rigidFirst)uniformTextures[b.uniformSlot]|=16;
        // Every part sharing this slot must have an axis-aligned normal.
        if(!info.rigidFirst||info.highestBone||mesh.motionWidth||deformsNormals||!billboard_axis::proven(mesh.vertices))
            uniformTextures[b.uniformSlot]|=32;
        p.perDrawFog=resolved.perDrawFog;
        p.fogOverlay=resolved.perDrawFog&&fogRoute(resolved)==FogRoute::overlay;
        p.solid=solidAlpha(resolved);
        p.highestBone=std::uint8_t(info.highestBone);p.depth=resolved.depthTest||resolved.depthWrite;
        for(unsigned stage=0;stage<resolved.stageCount;++stage)for(auto selected:resolved.stages[stage].constantBindings)if(selected)p.parameters|=1u<<parameterBit(selected);
        uniformUsed[p.uniform]=true;uniformBones[p.uniform]=std::max(uniformBones[p.uniform],std::uint8_t(info.highestBone));
        uniformTextures[p.uniform]|=p.textureMask|(p.perDrawFog?8u:0u);needsDepth|=resolved.depthTest||resolved.depthWrite;
        for(unsigned stage=0;stage<resolved.stageCount;++stage)for(auto selected:resolved.stages[stage].constantBindings)if(selected)uniformParameters[p.uniform]|=1u<<parameterBit(selected);
        for(unsigned unit=0;unit<3;++unit)if(p.textureMask&(1u<<unit)){
            // The composite's unit0 is the renderer's intermediate colour.
            if(resolved.route==Route::composite&&unit==0){if(!validateSampler(b.samplers[0],1))return invalid(__LINE__);continue;}
            if(baseLevelOnly(material.imageIds[unit],b.material))p.samplers[unit].firstLevel=p.samplers[unit].lastLevel=0;
            TextureView image;if(!readImage(material.imageIds[unit],image)||!validateSampler(b.samplers[unit],image.image.mipLevels))return invalid(__LINE__);
            // GameAssets::produce always substitutes the shared scene image
            // or defers this screen-water pass. Validate the bank as usual
            // but do not allocate and publish its 512 KiB empty capture.
            // An independent Model::load still owns its capture destination.
            if(unit==0 && mesh.motionWidth==32 && r.admittingFreshAsset && r.sceneSnapshotImage &&
               image.image.width==256 && image.image.height==512 && image.image.format==TextureFormat::rgba8 &&
               image.image.mipLevels==1)continue;
            const int im=index(images,imageCount,image.id);if(im<0)return cancel(Error::budget);p.images[unit]=std::uint8_t(im);
        }
        for(unsigned i=0;i<patterned&&!p.pattern;++i)if(const auto u=patterns->unit(i);u.program==b.material){
            if(!(p.textureMask&(1u<<u.unit))||p.images[u.unit]==255)return invalid(__LINE__);
            p.pattern=std::uint8_t(i+1);
        }
    }
    restImages=imageCount;
    for(unsigned i=0;i<patterned;++i){const auto u=patterns->unit(i);
        patternUnits[i]={u.first,u.count,u.unit};
        for(unsigned n=u.first;n<unsigned(u.first+u.count);++n){PatternMap::Choice c;TextureView image;
            if(!patterns->choice(n,c)||!readImage(c.image,image)||!validateSampler(c.sampler,image.image.mipLevels))return invalid(__LINE__);
            if(baseLevelOnly(c.image,u.program))c.sampler.firstLevel=c.sampler.lastLevel=0;
            const int im=index(images,imageCount,c.image);if(im<0)return cancel(Error::budget);
            patternChoices[n]={c.number,std::uint8_t(im),c.sampler};
        }
    }
    // Work memory of the triangle order (56 KiB), for this load only.
    struct Ordering {
        struct Work {native::vertex_order::Scratch order;std::uint32_t seen[2048];};
        std::unique_ptr<Work,Freed> work;native::vertex_order::Scratch* scratch{};std::uint32_t* seen{};bool tried{};
        bool ready(){if(!tried){tried=true;work.reset(static_cast<Work*>(std::calloc(1,sizeof(Work))));if(work){scratch=&work->order;seen=work->seen;}}return bool(work);}
    } ordering;
    for(unsigned n=0;n<meshCount;++n){MeshView v;
        GeometryInfo info;
        if(!readMesh(n,v,info))return invalid(__LINE__);
        info.deformed=deforms;
        std::span<const std::byte> indices=v.indices;
        std::unique_ptr<std::uint16_t,Freed> ordered;
        ++meshOrderTotals.all;
        if(keepOrder.get()[n])++meshOrderTotals.kept;
        if(orderedMeshes&&!orderPaused&&!keepOrder.get()[n]&&info.indices>=48&&!ordering.ready())++meshOrderTotals.failed;
        if(orderedMeshes&&!orderPaused&&!keepOrder.get()[n]&&info.indices>=48&&ordering.ready()){
            const std::uint64_t started=orderClock();
            ++meshOrderTotals.meshes;
            ordered.reset(static_cast<std::uint16_t*>(std::malloc(4*std::size_t(info.indices))));
            if(!ordered)++meshOrderTotals.failed;
            if(ordered){
                auto* source=ordered.get()+info.indices;
                std::memcpy(source,v.indices.data(),info.indices*2);
                native::vertex_order::order(source,ordered.get(),info.indices,*ordering.scratch);
                const unsigned before=native::vertex_store::count(source,info.indices,ordering.seen).misses24;
                const unsigned after=native::vertex_store::count(ordered.get(),info.indices,ordering.seen).misses24;
                // Worth it only when it saves one vertex program run in sixteen.
                if(after+before/16<=before){
                    indices=std::as_bytes(std::span<const std::uint16_t>(ordered.get(),info.indices));
                    ++meshOrderTotals.ordered;meshOrderTotals.missesBefore+=before;meshOrderTotals.missesAfter+=after;meshOrderTotals.indices+=info.indices;
                }
            }
            meshOrderTotals.ticks+=orderClock()-started;
        }
#if defined(DUSK_GAME_DIAGNOSTICS) || defined(DUSK_TEST_ZERO_UV)
        if(zero_uv::trial.requested){
            ++zero_uv::trial.total;
            // Keep the original layout for the chain experiment's CPU expansion.
            const bool chainSize=info.vertices==96 && info.indices==144;
            info.zeroUV=zero_uv::trial.enabled && !info.motionWidth && !deforms && !chainSize &&
                        zero_uv::eligible(v.vertices);
        }
#endif
        const auto fewer=levels?levels->find(v.id):LevelMap::Mesh{};
        if(!fewer.run.empty()&&(fewer.vertices!=info.vertices||fewer.indices!=info.indices))return invalid(__LINE__);
        meshes[n].handle=r.uploadMesh(v.vertices,indices,info,v.motion,fewer.run);if(!meshes[n].handle)return cancel(r.error());
#if defined(DUSK_GAME_DIAGNOSTICS) || defined(DUSK_TEST_ZERO_UV)
        if(info.zeroUV){
            ++zero_uv::trial.packed;
            zero_uv::trial.vertices+=info.vertices;
            zero_uv::trial.saved+=align16(v.vertices.size())-zero_uv::indexOffset(info);
        }
#endif
#if defined(DUSK_GAME_DIAGNOSTICS)
        if(detailBank&&!keepOrder.get()[n]&&info.rigidFirst&&!info.highestBone&&!info.motionWidth){
            for(unsigned i=0;i<detailBank->count;++i){
                const auto& recipe=detailBank->recipes[i];
                if(recipe.mesh!=v.id)continue;
                if(recipe.indices!=info.indices||recipe.vertices!=info.vertices||
                   recipe.checksum!=crc32(v.vertices,v.indices)||!detail::Selection::valid(recipe))break;
                if(auto* slot=r.lookup(r.meshes,meshes[n].handle.value))slot->payload.detailMap=&recipe;
                break;
            }
        }
#endif
    }
    if(deforms&&!mapDeform(*deform))return false;
    for(unsigned n=0;n<materialCount;++n){MaterialView v;Material m;
        if(fragments.material(materials[n].id,v)!=PackError::none||!instantiateMaterial(v,environment,m))return invalid(__LINE__);
        materials[n].handle=r.createMaterial(m);if(!materials[n].handle)return cancel(r.error());}
    for(unsigned n=0;n<imageCount;++n){TextureView v;if(!readImage(images[n].id,v))return invalid(__LINE__);
        TextureInfo info{v.image.width,v.image.height,v.image.format};info.mipLevels=v.image.mipLevels;
        // Avoid the second (lossy) ETC encode on faces. Upload once on
        // admission, using the original CMPR colours including alpha.
        if(original && faceImage(v.id) && (info.format==TextureFormat::etc1||info.format==TextureFormat::etc1a4)){
            if(auto* pixels0=portrait::cache.rgba(*original,v.id,info.width,info.height)){
                const auto bytes=std::size_t(info.width)*info.height*4;
                images[n].handle=r.createTexture({info.width,info.height,TextureFormat::rgba8},
                    {reinterpret_cast<const std::byte*>(pixels0),bytes},true);
                std::free(pixels0);
                if(images[n].handle)continue;
                if(r.error()!=Error::budget&&r.error()!=Error::allocation)return cancel(r.error());
            }
        }
        images[n].handle=r.createTexture(info,v.payload,true);if(images[n].handle)continue;
        if(!patternsOptional||n<restImages||(r.error()!=Error::budget&&r.error()!=Error::allocation))return cancel(r.error());}
    loaded=true;++revision;failure=Error::none;return true;
}
void Model::keepDeform(const DeformMap& map){
    static_assert(std::is_trivially_destructible_v<DeformedMesh>&&alignof(DeformedMesh)>=4);
    auto* copy=reinterpret_cast<std::byte*>(deformed+meshCount);
    std::memcpy(copy,map.data().data(),map.data().size());
    const auto kept=map.over(copy);
    for(unsigned n=0;n<meshCount;++n)std::construct_at(deformed+n)->map=cooked::rowOf(kept,meshes[n].id);
}
bool Model::mapDeform(const DeformMap& map){
    if(map.size()!=meshCount)return invalid(__LINE__);
    deformed=static_cast<DeformedMesh*>(std::malloc(deformBytes(map)));
    if(!deformed)return cancel(Error::allocation);
    keepDeform(map);
    for(unsigned n=0;n<meshCount;++n){
        // The stream replaces v0 (and v1) of the 60-byte layout only.
        const auto* mesh=renderer->lookup(renderer->meshes,meshes[n].handle.value);
        if(!mesh||deformed[n].map.vertices!=mesh->payload.info.vertices||
           mesh->payload.info.motionWidth||mesh->payload.info.zeroUV)return invalid(__LINE__);
    }
    return true;
}
bool Model::adopt(Renderer& r,const cooked::Ready& ready,std::byte* gpu,bool published){
    if(renderer)return fail(Error::protocol);
    if(revision==~std::uint64_t{})return fail(Error::budget);
    auto* rows=ready.map.size()?static_cast<DeformedMesh*>(std::malloc(deformBytes(ready.map))):nullptr;
    if(ready.map.size()&&!rows)return fail(Error::allocation);
    const auto held=r.adopt(ready,gpu,published);
    if(!held){std::free(rows);return fail(r.error());}
    // Nothing after this line fails.
    const auto& h=ready.header();
    renderer=&r;block=held;facePatterns=h.facePatterns;needsDepth=h.needsDepth;
    partCount=h.parts;slotCount=h.slots;meshCount=h.meshes;materialCount=h.materials;imageCount=restImages=h.images;
    if(rows){deformed=rows;meshes=ready.tables.meshes;keepDeform(ready.map);}
    // Every record is read: give their end of the block back.
    auto* resident=static_cast<std::byte*>(std::realloc(ready.block,ready.resident));
    place(resident?resident:ready.block);
    auto* boxes=cooked::Tables(tables).boxes.data();
    for(const auto& m:meshes){
        auto& mesh=r.lookup(r.meshes,m.handle.value)->payload;
        if(mesh.sphere[3]<0)continue;
        mesh.bounds=boxes;
        boxes+=visibility::count(mesh.info.indices)+(mesh.fine?visibility::fineCount(mesh.info.indices):0);
    }
    loaded=true;++revision;failure=Error::none;return true;
}
namespace {
struct PieceMesh {GeometryInfo info;const std::byte* vertices{};const visibility::Box* blocks{};}; // Null: it has none.
// mesh(n), asked in order from the first at each pass; plain(n): the material
// draws into the picture and nowhere else.
template<class Mesh,class Plain>
void boxMeshes(unseen::Boxes& out,std::span<const cooked::Part> parts,const UniformBinding* slots,unsigned meshes,Mesh&& mesh,Plain&& plain){
    // What such a piece draws depends on more than its own pixels (a chain's
    // target, a copy of the frame) or on vertices that move.
    std::array<std::uint32_t,maxModelParts/32> kept{};
    for(const auto& part:parts){
        const auto& slot=slots[part.uniform];
        if(!plain(part.material)||slot.motionCode||slot.sceneSnapshot||slot.depthSnapshot)kept[part.mesh/32]|=1u<<(part.mesh%32);
    }
    const auto boxes=[&](unsigned n,const PieceMesh& m)->unsigned{
        const auto& info=m.info;
        if(!m.vertices||kept[n/32]>>(n%32)&1||!info.rigidFirst||info.deformed||info.motionWidth||info.billboard)return 0;
        return m.blocks?1:info.zeroUV?0:info.highestBone+1;
    };
    unsigned total=0;
    for(unsigned n=0;n<meshes;++n)total+=boxes(n,mesh(n));
    if(!out.reserve(meshes,total))return; // Everything is recorded, as before.
    for(unsigned n=0;n<meshes;++n){
        const PieceMesh m=mesh(n);
        const auto mine=out.next(boxes(n,m));
        if(mine.empty())continue;
        if(m.blocks)mine[0]=unseen::around({m.blocks,visibility::count(m.info.indices)});
        else unseen::build(mine,m.vertices,m.info.vertices);
        if(mine.size()==1&&!m.info.highestBone&&m.info.indices<=unseen::Facing::maxIndices)
            out.face(n,meshes,unseen::Facing::of(m.vertices,m.info.zeroUV?zero_uv::stride:sizeof(Vertex),m.info.vertices,m.vertices+zero_uv::indexOffset(m.info),m.info.indices));
    }
}
}
void Model::boundPieces(const UniformBinding* slots){
    boxMeshes(bounds,sequence.first(partCount),slots,meshCount,[&](unsigned n)->PieceMesh{
        const auto* m=renderer->lookup(renderer->meshes,meshes[n].handle.value);
        if(!m)return {};
        return {m->payload.info,static_cast<const std::byte*>(m->payload.data),m->payload.bounds};
    },[&](unsigned n){
        const auto* m=renderer->lookup(renderer->materials,materials[n].handle.value);
        return m&&m->payload.state.route==Route::main;
    });
}
unseen::Boxes Model::boxPieces(const cooked::Ready& ready,const std::byte* gpu){
    unseen::Boxes out;
    const visibility::Box* blocks{}; // One mesh's after the other's.
    boxMeshes(out,ready.tables.parts,ready.tables.uniforms.data(),unsigned(ready.meshes.size()),[&](unsigned n)->PieceMesh{
        if(!n)blocks=ready.tables.boxes.data();
        const auto& m=ready.meshes[n];const auto count=cooked::boxesOf(m);
        blocks+=count;
        return {cooked::geometry(m),gpu+m.offset,count?blocks-count:nullptr};
    },[&](unsigned n){return Route(ready.materials[n][offsetof(Material,route)])==Route::main;});
    return out;
}
#if defined(DUSK_GAME_DIAGNOSTICS)
void Model::buildChainMesh(){
    if(!loaded||deformed||partCount!=1||meshCount!=1||materialCount!=1||chainMesh)return;
    auto* mesh=renderer->lookup(renderer->meshes,meshes[0].handle.value);
    auto* material=renderer->lookup(renderer->materials,materials[0].handle.value);
    if(!mesh||!material||material->payload.fogRoute==FogRoute::constant||
       material->payload.state.route!=Route::main||!replacesTarget(material->payload.state))return;
    const auto& m=mesh->payload;
    using namespace chain;
    if(m.info.zeroUV||m.info.vertices!=vertexCount||m.info.indices!=indexCount||m.info.motionWidth||
       m.info.highestBone||!m.info.rigidFirst)return;
    std::unique_ptr<Expanded,decltype(&std::free)> expanded(static_cast<Expanded*>(std::malloc(sizeof(Expanded))),&std::free);
    if(!expanded)return;
    std::construct_at(expanded.get());
    const auto* v=static_cast<const Vertex*>(m.data);
    static_assert(vertexCount*sizeof(Vertex)%16==0);
    const auto* ix=reinterpret_cast<const std::uint16_t*>(v+vertexCount);
    if(!expanded->build(v,ix))return;
    chainMesh=renderer->createMesh(expanded->vertices,expanded->indices);
    if(auto* combined=renderer->lookup(renderer->meshes,chainMesh.value))
        combined->payload.linkSource=meshes[0].handle;
}
#endif
unsigned Model::sparePatterns(){
    if(block)return 0; // A ready model's images lie in one block: nothing comes back.
    unsigned spared=0;
    for(unsigned n=restImages;n<imageCount;++n)if(images[n].handle&&renderer->release(images[n].handle)){images[n].handle={};++spared;}
    return spared;
}
bool Model::unload(){
    if(!renderer){failure=Error::none;return true;}
    if(!renderer->owner())return fail(renderer->error());
    loaded=false;Error first=Error::none;
    const auto release=[&](auto& resources,unsigned count){for(unsigned n=0;n<count;++n)if(resources[n].handle){
        if(renderer->release(resources[n].handle))resources[n].handle={};else if(first==Error::none)first=renderer->error();
    }};
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(chainMesh){
        if(renderer->release(chainMesh))chainMesh={};else first=renderer->error();
    }
#endif
    release(meshes,meshCount);release(materials,materialCount);release(images,imageCount);
    // Last: the renderer frees it with the slots that point into it.
    if(first==Error::none&&block){if(renderer->release(block))block={};else first=renderer->error();}
    if(first!=Error::none)return fail(first); // Retain remaining ownership for diagnosis/retry.
    std::free(tables);place(nullptr);std::free(deformed);bounds.clear();
    facePatterns=false;renderer=nullptr;deformed={};needsDepth=false;partCount=slotCount=meshCount=materialCount=imageCount=restImages=0;
    failure=Error::none;return true;
}
Submission Model::draw(std::span<const DrawUniforms> parameters){
    const auto reject=[&](Error e,unsigned submitted=0){failure=e;return Submission{submitted,e};};
    if(!renderer||!loaded)return reject(Error::protocol);
    auto& r=*renderer;if(!r.owner())return reject(r.error());
    if(!r.open)return reject(Error::protocol);
    if(needsDepth&&!r.hasDepth)return reject(Error::invalidAsset);
    if(partCount>r.limits.drawsPerFrame-r.stats.frameDraws)return reject(Error::budget);
    // One preflight per used pose/parameter slot, before any model submission.
    for(unsigned n=0;n<slotCount;++n)if(uniformUsed[n]){
        if(n>=parameters.size())return reject(Error::invalidAsset);
        const auto& u=parameters[n];
        if(u.samplerMask||!validateUniforms(u,uniformBones[n])||(u.material.suppliedMask&uniformParameters[n])!=uniformParameters[n])return reject(Error::invalidAsset);
        if(u.motionWidth!=32u*motionCode[n])return reject(Error::invalidAsset);
        if(bool(uniformTextures[n]&8)!=u.linearFog.supplied)return reject(Error::invalidAsset);
        if(u.projective.enabled&&(uniformTextures[n]&1)&&!u.uvTransforms[0].passthrough(0))return reject(Error::invalidAsset);
    }
    unsigned cost=0;
    for(unsigned n=0;n<partCount;++n)cost+=drawCost(n,parameters[sequence[n].uniform]);
    if(cost>r.limits.drawsPerFrame-r.stats.frameDraws)return reject(Error::budget);
    unsigned submitted=0;
    for(unsigned n=0;n<partCount;++n){
        if(!submitPart(n,parameters[sequence[n].uniform]))return reject(failure,submitted);
        ++submitted;
    }
    failure=Error::none;return {submitted,Error::none};
}
Error Model::preflightPart(unsigned index,const DrawUniforms& u,bool uniformsChecked,unsigned* line)const{
    const auto refuse=[&](unsigned at){if(line)*line=at;return Error::invalidAsset;};
    if(!renderer||!loaded)return Error::protocol;
    if(index>=partCount)return refuse(__LINE__);
    const auto& p=sequence[index];
    if(u.motionWidth!=32u*motionCode[p.uniform])return refuse(__LINE__);
    if(p.perDrawFog!=u.linearFog.supplied)return refuse(__LINE__);
    if((p.depth&&!renderer->hasDepth)||u.samplerMask||(!uniformsChecked&&!validateUniforms(u,p.highestBone))||
       (u.material.suppliedMask&p.parameters)!=p.parameters)return refuse(__LINE__);
    if(u.projective.enabled&&(p.textureMask&1)&&!u.uvTransforms[0].passthrough(0))return refuse(__LINE__);
    if(u.sceneSnapshot&&(!(p.textureMask&1)||!renderer->sceneSnapshotImage))return refuse(__LINE__);
    return Error::none;
}
const Model::PatternChoice* Model::patternChoice(const PatternUnit& u,unsigned number)const{
    for(unsigned n=u.first;n<unsigned(u.first+u.count);++n)if(patternChoices[n].number==number)return &patternChoices[n];
    return nullptr;
}
bool Model::submitPart(unsigned index,const DrawUniforms& parameters,const DeformedArrays* arrays){
    if(parameters.waitingForCopy){failure=Error::none;return true;}
    const auto& p=sequence[index];
    std::array<TextureHandle,3> textures{};
    for(unsigned unit=0;unit<3;++unit)if((p.textureMask&(1u<<unit))&&p.images[unit]!=255)textures[unit]=images[p.images[unit]].handle;
    const auto* samplers=&p.samplers;
    std::array<Sampler,3> picked;
    if(parameters.material.pattern&&p.pattern){
        const auto& u=patternUnits[p.pattern-1];
        const auto* choice=patternChoice(u,parameters.material.pattern-1u);
        if(choice&&images[choice->image].handle){
            textures[u.unit]=images[choice->image].handle;
            picked=p.samplers;picked[u.unit]=choice->sampler;samplers=&picked;
            renderer->patternStats.draws.fetch_add(1,std::memory_order_relaxed);
        }else renderer->patternStats.atRest.fetch_add(1,std::memory_order_relaxed);
    }
    if(facePatterns && !patternUnits.size() && renderer->eyePattern && renderer->eyePattern<=facePatterns &&
       (materials[p.material].id==1||(facePatterns==7&&materials[p.material].id==2)))
        textures[0]=images[renderer->eyePattern-1].handle;
    // The game's frame copy (fbtex_dummy): the renderer's frame snapshot.
    if(parameters.sceneSnapshot){
        if(!(p.textureMask&1)||!renderer->sceneSnapshotImage)return fail(Error::invalidAsset);
        textures[0]=renderer->sceneSnapshotImage;
        if(parameters.depthSnapshot){
            if(!(p.textureMask&2)||!renderer->depthScratch)return fail(Error::invalidAsset);
            textures[1]=renderer->depthScratch;
        }
    }
#if defined(DUSK_GAME_DIAGNOSTICS)
    const auto& stats=renderer->statistics();
    const auto beforeCalls=stats.draws,beforeTriangles=stats.triangles,beforeRigid=stats.rigidDraws;
#endif
    auto handle=meshes[p.mesh].handle;
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(chainMesh && parameters.palette.count==chain::copies)handle=chainMesh;
#endif
    const auto* stream=arrays?renderer->deformStream(deformed?deformed+p.mesh:nullptr,*arrays):nullptr;
    if(!renderer->drawBound(handle,materials[p.material].handle,textures,parameters,samplers,stream))return fail(renderer->error());
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(profile::held.active){
        unsigned spots=0,units=0;
        for(unsigned i=0;i<parameters.pointCount;++i){
            const auto& point=parameters.points[i];
            const bool spot=point.spot();
            spots+=unsigned(spot);
            units+=unsigned(!spot && point.falloff==std::array<float,3>{1,0,0});
        }
        profile::held.add(profileSource,unsigned(stats.draws-beforeCalls),unsigned(stats.triangles-beforeTriangles),
                          parameters.lit,parameters.pointCount,parameters.linearFog.enabled,stats.rigidDraws>beforeRigid,
                          spots,units);
    }
#endif
    failure=Error::none;return true;
}
Submission Model::drawParts(std::span<const unsigned> indices,std::span<const DrawUniforms> parameters){
    return drawSelected(indices,parameters.size(),[&](unsigned slot){return &parameters[slot];});
}
Submission Model::drawPartsBySlot(std::span<const unsigned> indices,std::span<const std::uint16_t> slotIds,std::span<const DrawUniforms* const> records,
                                  const DeformedArrays* arrays){
    // A record carries a few slots (maxQueuedSlots): a short search.
    const std::size_t carried=std::min(slotIds.size(),records.size());
    return drawSelected(indices,slotCount,[&](unsigned slot)->const DrawUniforms*{
        for(std::size_t k=0;k<carried;++k)if(slotIds[k]==slot)return records[k];
        return nullptr;
    },arrays);
}
template<class Slot> Submission Model::drawSelected(std::span<const unsigned> indices,std::size_t slotCount,Slot slotOf,const DeformedArrays* arrays){
    DUSK_EMIT_LAPS(laps);
    refusal=0;
    const auto reject=[&](Error e,unsigned submitted=0){failure=e;return Submission{submitted,e};};
    if(!renderer||!loaded)return reject(Error::protocol);
    auto& r=*renderer;if(!r.owner())return reject(r.error());
    if(!r.open)return reject(Error::protocol);
    r.forgetRest();
    if(indices.size()>r.limits.drawsPerFrame-r.stats.frameDraws)return reject(Error::budget);
    if(indices.size()>maxShapeParts){refusal=__LINE__;return reject(Error::budget);}
    // A single part needs no slot sorting or second lookup. On malformed
    // input the full path below still reports the exact rejection reason.
    if(indices.size()==1 && indices.front()<partCount){
        const unsigned index=indices.front();
        const auto& part=sequence[index];
        const auto* u=part.uniform<slotCount?slotOf(part.uniform):nullptr;
        if(u && !r.refusalOf(*u,part.highestBone)){
            const auto error=preflightPart(index,*u,true,&refusal);
            if(error!=Error::none)return reject(error);
            if(drawCost(index,*u)>r.limits.drawsPerFrame-r.stats.frameDraws)return reject(Error::budget);
            DUSK_EMIT_LAP(laps,validate);
            if(!submitPart(index,*u,arrays))return reject(failure);
            failure=Error::none;
            return {1,Error::none};
        }
    }
    // Parts share their parameter slots: check each used slot's uniforms
    // once, against the highest bone any selected part of it reads (the
    // bone check is the only part-dependent one and it is monotone). The
    // selected slots, in ascending order (a shape uses a few).
    std::array<std::uint16_t,maxShapeParts> used;std::array<std::uint8_t,maxShapeParts> highest;unsigned distinct=0;
    for(unsigned index:indices){
        if(index>=partCount||sequence[index].uniform>=slotCount||!slotOf(sequence[index].uniform))
            {refusal=__LINE__;return reject(Error::invalidAsset);}
        const unsigned slot=sequence[index].uniform,bone=sequence[index].highestBone;
        unsigned at=0;while(at<distinct&&used[at]<slot)++at;
        if(at<distinct&&used[at]==slot){highest[at]=std::uint8_t(std::max<unsigned>(highest[at],bone));continue;}
        for(unsigned k=distinct;k>at;--k){used[k]=used[k-1];highest[k]=highest[k-1];}
        used[at]=std::uint16_t(slot);highest[at]=std::uint8_t(bone);++distinct;
    }
    for(unsigned k=0;k<distinct;++k){const unsigned n=used[k];
        if(const unsigned why=r.refusalOf(*slotOf(n),unsigned(highest[k]))){
            const auto& u=*slotOf(n);auto& d=lastUniformRefusal;d={n,u.palette.count,unsigned(highest[k]),0.f,true};
            const unsigned bones=packed::bonesOf(u.palette.count,u.palette.form),normals=packed::normalsOf(u.palette.count,u.palette.form);
            for(unsigned i=0;i<3*bones;++i)for(float x:u.palette.position[i]){if(!std::isfinite(x))d.finite=false;else d.largest=std::max(d.largest,std::fabs(x));}
            for(unsigned i=0;i<3*normals;++i)for(float x:u.palette.normal[i]){if(!std::isfinite(x))d.finite=false;else d.largestNormal=std::max(d.largestNormal,std::fabs(x));}
            refusal=100000+why;return reject(Error::invalidAsset);}
    }
    unsigned cost=0;
    for(unsigned index:indices){
        const auto& u=*slotOf(sequence[index].uniform);
        const auto error=preflightPart(index,u,true,&refusal);if(error!=Error::none)return reject(error);
        cost+=drawCost(index,u);
        if(cost>r.limits.drawsPerFrame-r.stats.frameDraws)return reject(Error::budget);
    }
    DUSK_EMIT_LAP(laps,validate);
    unsigned submitted=0;
    for(unsigned index:indices){if(!submitPart(index,*slotOf(sequence[index].uniform),arrays))return reject(failure,submitted);++submitted;}
    failure=Error::none;return {submitted,Error::none};
}
Submission Model::drawPart(unsigned index,const DrawUniforms& parameters){
    const auto reject=[&](Error e){failure=e;return Submission{0,e};};
    if(!renderer||!loaded)return reject(Error::protocol);
    auto& r=*renderer;if(!r.owner())return reject(r.error());
    if(!r.open)return reject(Error::protocol);
    if(r.stats.frameDraws>=r.limits.drawsPerFrame)return reject(Error::budget);
    const auto error=preflightPart(index,parameters);if(error!=Error::none)return reject(error);
    if(!submitPart(index,parameters))return reject(failure);
    return {1,Error::none};
}
}
