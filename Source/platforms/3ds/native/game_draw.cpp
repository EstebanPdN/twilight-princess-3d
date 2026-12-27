#include "zero_uv.hpp"
#include "../runtime/pose_frames.hpp"
#include "split_bounds.hpp"
#if (defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)) || defined(DUSK_TEST_SHAPE_MATERIAL)
#include "shape_material.hpp"
#include "queued_normals.hpp"
#include "joint_table.hpp"
#include "billboard_axis.hpp"
#include "edge_planes.hpp"
#include "temporal_visibility.hpp"
#endif
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(__3DS__)
#include "chain_draw.hpp"
#endif
#if defined(__3DS__)
#include "../runtime/memory_budget.hpp"
#include "../runtime/scene_transition.hpp"
#include "../runtime/native_queue.hpp"
#include "../runtime/native_queue_ctru.hpp"
#endif
#include "snapshot_layout.hpp"
#include "../runtime/presentation.hpp"
#include "../runtime/stereo.hpp"
#include "model_profile.hpp"
#include "game_draw.hpp"
#include "face_light.hpp"
#include "particle_batch.hpp"
#include <memory>
#include <new>
#include <algorithm>
#include <bit>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include "game_assets.hpp"
#include "model_loader.hpp"
#include "camera.hpp"
#include "game_draw_api.hpp"
#include "game_setup.hpp"
#include "foliage.hpp"
#include "sky.hpp"
#if defined(__3DS__)
extern "C" bool duskNativeLoadLockstep; // load-lockstep.txt (game_startup.cpp)
#endif
namespace dusk::pica {
bool GameDraw::onOwnerThread(){if(!renderer)return fail(Error::protocol);if(!renderer->owner())return fail(renderer->error());return true;}
bool GameDraw::initialize(Renderer& r){
    if(renderer)return fail(Error::protocol);
    if(!r.owner())return fail(r.error());
    if(r.open)return fail(Error::protocol);
    renderer=&r;failure=Error::none;return true;
}
bool GameDraw::beginExternalFrame(C3D_RenderTarget* target){
    if(submitting){invalidated=true;return fail(Error::protocol);}
    if(!renderer)return fail(Error::protocol);
    auto& r=*renderer;if(!r.owner())return fail(r.error());
    if(r.open||externalOpen||!target||!target->frameBuf.colorBuf||!target->frameBuf.width||!target->frameBuf.height)return fail(Error::protocol);
    // Caller has completed the previous entire shared SDK/GSP frame. Never
    // call this from a mere draw-buffer flush or an unfinished queue callback.
    r.collect();r.makeCopies();r.open=true;r.emitted=false;r.chainOpen=false;r.stats.frameDraws=0;r.stats.transientBytes=0;
    if(!r.target(target)){r.open=false;return fail(r.error());}
    externalOpen=true;++r.stats.frames;failure=Error::none;return true;
}
bool GameDraw::endExternalFrame(){
    if(submitting){invalidated=true;return fail(Error::protocol);}
    if(!renderer)return fail(Error::protocol);
    auto& r=*renderer;if(!r.owner())return fail(r.error());
    if(!r.open||!externalOpen)return fail(Error::protocol);
    externalOpen=false;r.open=false;failure=Error::none;return true; // External owner still submits FrameEnd.
}
bool GameDraw::bind(const void* instance,Model& model,std::span<const unsigned> shapes,GameUniformProducer producer,void* user,const UniformBinding* slotInputs){
    if(submitting){invalidated=true;return fail(Error::protocol);}
    if(!renderer)return fail(Error::protocol);
    if(!renderer->owner())return fail(renderer->error());
    if(!instance||!producer||!model.loaded||model.renderer!=renderer||shapes.size()!=model.partCount)return fail(Error::invalidAsset);
    Binding* vacant=nullptr;
    for(auto& slot:liveBindings()){if(slot.instance==instance)return fail(Error::protocol);if(!slot.instance&&!vacant)vacant=&slot;}
    if(!vacant&&bindingsUsed<bindings.size())vacant=&bindings[bindingsUsed++];
    if(!vacant)return fail(Error::budget);
    for(unsigned shape:shapes)if(shape>=4096)return fail(Error::invalidAsset);
    if(shapes.empty()||shapes.size()>maxModelParts)return fail(Error::invalidAsset);
    auto* table=static_cast<std::uint16_t*>(std::malloc(2*sizeof(std::uint16_t)*shapes.size()));
    if(!table)return fail(Error::allocation);
    vacant->instance=instance;vacant->model=&model;vacant->producer=producer;vacant->user=user;vacant->revision=model.revision;
    vacant->shapes=table;vacant->byShape=table+shapes.size();vacant->inputs=slotInputs;
    // Build the shape lookup once at admission. Preserve the model's part
    // order even for noncontiguous entries referring to the same shape.
    for(unsigned n=0;n<shapes.size();++n){
        vacant->shapes[n]=std::uint16_t(shapes[n]);
        vacant->byShape[n]=std::uint16_t(n);
    }
    std::sort(vacant->byShape,vacant->byShape+shapes.size(),[&](unsigned a,unsigned b){
        return vacant->shapes[a]!=vacant->shapes[b]?vacant->shapes[a]<vacant->shapes[b]:a<b;
    });
    shapeIndex.remember(liveBindings(),instance,unsigned(vacant-bindings.data()),instanceOf);
    failure=Error::none;return true;
}
bool GameDraw::forget(const void* instance){
    if(!renderer)return true;
    if(submitting){invalidated=true;return fail(Error::protocol);}
    if(!renderer->owner())return fail(renderer->error());
    for(auto& slot:liveBindings())if(slot.instance==instance){
        if(recent==&slot)recent=nullptr;
        std::free(slot.shapes);slot={};
    }
    while(bindingsUsed&&!bindings[bindingsUsed-1].instance)--bindingsUsed;
    failure=Error::none;return true;
}
bool GameDraw::empty()const{for(const auto& slot:liveBindings())if(slot.instance)return false;return true;}
namespace game {void mendedShape();}
// What the draw refused for a joint without a place, or for a number too small
// for the PICA, is drawn again with that joint as a point (contracts.hpp
// mendPalette) and that number as zero. The refusal comes before anything is
// submitted, so a sound draw pays two comparisons.
template<class Draw> static Submission drawMended(std::span<DrawUniforms> slots,Draw&& draw,bool* mended=nullptr){
    const auto result=draw();
    if(result.submitted||result.error!=Error::invalidAsset)return result;
    if(mended)*mended=true;
    bool small=false;unsigned sound=0,all=0;
    for(auto& u:slots){small|=settleUniforms(u);all+=u.palette.count;sound+=mendPalette(u.palette);}
    if(!sound||(sound==all&&!small))return result; // No joint has a place, or something else is wrong.
    if(sound!=all)game::mendedShape();
    return draw();
}
Submission GameDraw::draw(const void* instance,unsigned shape){
    const auto reject=[&](Error e){failure=e;return Submission{0,e};};
    refusal=0; // Names this draw's refusal only (refusedBeforeSubmit).
    if(submitting){invalidated=true;return reject(Error::protocol);}
    if(!renderer)return reject(Error::protocol);
    auto& r=*renderer;if(!r.owner())return reject(r.error());if(!r.open||!externalOpen)return reject(Error::protocol);
    Binding* binding=recent&&recent->instance==instance?recent:shapeIndex.find(liveBindings(),instance,instanceOf);
    if(!instance||!binding){refusal=1;return reject(Error::invalidAsset);}
    recent=binding;
    auto& model=*binding->model;
    if(!model.loaded||model.renderer!=renderer||model.revision!=binding->revision)return reject(Error::invalidHandle);
    std::array<unsigned,maxShapeParts> selection;
    unsigned count=0,distinct=0;
    // The parameter slots the shape's parts use, ascending.
    std::array<std::uint16_t,maxShapeParts> used;
    const auto end=binding->byShape+model.partCount;
    auto part=std::lower_bound(binding->byShape,end,shape,[&](unsigned n,unsigned wanted){
        return binding->shapes[n]<wanted;
    });
    for(;part!=end&&binding->shapes[*part]==shape;++part){
        if(count==maxShapeParts){refusal=4;return reject(Error::budget);}
        const unsigned n=*part;
        selection[count++]=n;
        const unsigned slot=model.sequence[n].uniform;
        unsigned at=0;while(at<distinct&&used[at]<slot)++at;
        if(at<distinct&&used[at]==slot)continue;
        for(unsigned k=distinct;k>at;--k)used[k]=used[k-1];
        used[at]=std::uint16_t(slot);++distinct;
    }
    if(!count){refusal=2;return reject(Error::invalidAsset);}
    if(count>r.limits.drawsPerFrame-r.stats.frameDraws)return reject(Error::budget);
    submitting=true;invalidated=false;
    struct Scope {bool& active;~Scope(){active=false;}} scope{submitting};
    // Visit only referenced slots in ascending order, once per shape.
    std::array<const DrawUniforms*,maxShapeParts> records;
    for(unsigned k=0;k<distinct;++k){
        const unsigned n=used[k];
        // Back to the default record in what the last producer changed (no
        // 1.7 KB rebuild), then filled in place.
        packed::reset(uniforms[k],uniformsDirty[k]);
        bool produced;
        {DUSK_PAINT_SPAN(span,producer);produced=binding->producer(instance,n,uniforms[k],binding->user);}
        uniformsDirty[k]=produced?packed::touched(uniforms[k]):packed::Dirty{0,0,0,0,true};
        if(!produced){refusal=3;return reject(Error::invalidAsset);}
        if(invalidated)return reject(Error::protocol);
        records[k]=&uniforms[k];
    }
    // A producer cannot silently unload/reload the resident asset under the draw.
    if(invalidated)return reject(Error::protocol);
    if(!model.loaded||model.revision!=binding->revision)return reject(Error::invalidHandle);
    // A depth-only pass is not the caster's colour pass: nothing remembered.
    r.casterSlot=depthOnlyPixels(pixelOverride)?0:casterSlot;r.cullOverride=cullOverride;r.pixelOverride=pixelOverride;r.opacity=opacity;r.eyePattern=eyePattern;
    const dusk::native::presentation::ModelPose poseKey(
        std::uint32_t(reinterpret_cast<std::uintptr_t>(instance)),shape);
    r.dissolve=dissolve.image?&dissolve:nullptr;r.modelInstance=detailed(*binding,instance);
    auto result=drawMended(std::span(uniforms).first(distinct),[&]{return model.drawPartsBySlot(std::span(selection).first(count),
        std::span(used).first(distinct),std::span(records).first(distinct),deformed.positions?&deformed:nullptr);});
    failure=result.error;
    r.casterSlot=0;r.cullOverride=0;r.pixelOverride=0;r.opacity=255;r.eyePattern=0;r.dissolve=nullptr;r.modelInstance=0;
    if(!result)refusal=model.refusal;
    return result;
}
GameDraw::Binding* GameDraw::bound(const void* instance){
    if(!instance)return nullptr;
    Binding* binding=recent&&recent->instance==instance?recent:shapeIndex.find(liveBindings(),instance,instanceOf);
    return binding&&binding->model->loaded&&binding->model->revision==binding->revision?binding:nullptr;
}
std::uint8_t GameDraw::solidAlpha(const void* instance,unsigned shape){
    if(!renderer||submitting)return 0;
    const auto* binding=bound(instance);
    if(!binding)return 0;
    const auto& model=*binding->model;
    const auto end=binding->byShape+model.partCount;
    auto part=std::lower_bound(binding->byShape,end,shape,[&](unsigned n,unsigned wanted){return binding->shapes[n]<wanted;});
    std::uint8_t found=0;
    for(;part!=end&&binding->shapes[*part]==shape;++part){
        const auto solid=model.sequence[*part].solid;
        if(solid==Model::laterPart)continue;
        if(!solid||(found&&found!=solid))return 0;
        found=solid;
    }
    return found;
}
bool GameDraw::outOfView(const void* instance,unsigned shape,const void* posed,const game::ShapePose& pose,const unseen::Sides& sides,unseen::Pieces& hidden){
    // The vertices of a face the game deforms are not the resident ones.
    auto* binding=deformed.positions?nullptr:bound(instance);
    if(!binding||!binding->inputs)return false;
    // Most models are in view for long: one that nothing was left out of for
    // four pictures is looked at in one of four, each model in its own. What is
    // recorded beyond need changes no pixel.
    const unsigned picture=unsigned(renderer->stats.frames)+unsigned(binding-bindings.data());
    if(picture-binding->hiddenAt>4&&picture%4)return false;
    const auto& model=*binding->model;
    const auto end=binding->byShape+model.partCount;
    auto part=std::lower_bound(binding->byShape,end,shape,[&](unsigned n,unsigned wanted){return binding->shapes[n]<wanted;});
    const Model::Part* before=nullptr;
    const float (*base)[4]=nullptr;
    constexpr unsigned none=~0u;
    unsigned place=0,opened=none; // The material `base` is of.
    bool out=false,all=true;
    // The eye is where the camera's space begins, and the material's own cull holds.
    bool turns=!cullOverride&&!pixelOverride&&sides.all==15&&sides.w[0]==0&&sides.w[1]==0&&sides.w[2]<0&&sides.w[3]==0;
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
    turns=turns&&unseen::trial.mode!=2; // checkHidden looks at the sides alone.
#endif
    int seen=0; // Which way every triangle of the mesh turns (unseen::Facing).
    for(;part!=end&&binding->shapes[*part]==shape;++part,++place){
        const auto& piece=model.sequence[*part];
        const auto& slot=binding->inputs[piece.uniform];
        // Each pass of a material draws the same pieces again.
        if(!before||before->mesh!=piece.mesh||binding->inputs[before->uniform].palette!=slot.palette){
            const auto boxes=model.bounds.of(piece.mesh);
            if(!boxes.empty()&&slot.material!=opened)opened=pose.open(posed,slot,base)?slot.material:none;
            out=!boxes.empty()&&opened!=none&&
                sides.hides(boxes,slot.palette,base,[&](unsigned id){return pose.matrix(posed,id);});
            const auto* facing=!out&&turns&&opened!=none&&boxes.size()==1&&!slot.palette.empty()?model.bounds.facing(piece.mesh):nullptr;
            seen=facing?facing->seen(boxes[0],pose.matrix(posed,slot.palette[0]),base):0;
        }
        before=&piece;
        bool away=false; // The PICA turns every triangle down.
        if(seen)if(const auto* material=Renderer::lookup(renderer->materials,model.materials[piece.material].handle.value))
            away=material->payload.state.cull==(seen>0?Cull::front:Cull::back);
        if(!out&&!away){all=false;continue;}
        hidden.add(place);
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
        hidden.skinned|=model.bounds.of(piece.mesh).size()>1;
        if(const auto* mesh=Renderer::lookup(renderer->meshes,model.meshes[piece.mesh].handle.value))
            hidden.triangles+=mesh->payload.info.indices/3;
#endif
    }
    if(hidden.count)binding->hiddenAt=picture;
    return all&&place;
}
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
void GameDraw::checkHidden(const void* instance,unsigned shape,const void* posed,const unseen::Sides& sides,const unseen::Pieces& hidden){
    const auto& binding=*bound(instance);
    const auto& model=*binding.model;
    submitting=true;
    const auto end=binding.byShape+model.partCount;
    auto part=std::lower_bound(binding.byShape,end,shape,[&](unsigned n,unsigned wanted){return binding.shapes[n]<wanted;});
    for(unsigned place=0;part!=end&&binding.shapes[*part]==shape;++part,++place){
        if(!hidden.has(place))continue;
        const auto& piece=model.sequence[*part];
        auto& u=packing.fresh();
        posedInstance=posed;
        const bool produced=binding.producer(instance,piece.uniform,u,binding.user);
        posedInstance=nullptr;
        const auto* mesh=Renderer::lookup(renderer->meshes,model.meshes[piece.mesh].handle.value);
        // A refused shape draws nothing.
        if(produced&&mesh)unseen::trial.check(sides,u.palette,static_cast<const std::byte*>(mesh->payload.data),mesh->payload.info);
        packing.produced(produced);
    }
    submitting=false;
}
#endif
// The renderer is lent to the thread that runs a queued record (its owner
// check accepts it) for the record's duration.
struct RendererLoan {
    Renderer& r;const void* previous;
    explicit RendererLoan(Renderer& x):r(x),previous(x.borrowerTls.exchange(getThreadLocalStorage(),std::memory_order_relaxed)){}
    ~RendererLoan(){r.borrowerTls.store(previous,std::memory_order_relaxed);}
    RendererLoan(const RendererLoan&)=delete;RendererLoan& operator=(const RendererLoan&)=delete;
};
GameDraw::Prepared GameDraw::prepareQueued(const void* instance,unsigned shape,std::byte* record,std::size_t capacity,std::size_t& bytes,unsigned& cursor,bool& more,
                                           std::span<const void* const> others,const unseen::Pieces* hidden){
    const auto reject=[&](Error e){failure=e;return Prepared::failed;};
    bytes=0;
    refusal=0; // Never reuse the previous direct submission's diagnostic.
    lent={};
    if(submitting){invalidated=true;return reject(Error::protocol);}
    if(!renderer||!record)return reject(Error::protocol);
    // Owner thread, frame flags only: nothing the drawing side writes.
    if(!renderer->open||!externalOpen)return reject(Error::protocol);
    Binding* binding=recent&&recent->instance==instance?recent:shapeIndex.find(liveBindings(),instance,instanceOf);
    if(!instance||!binding)return reject(Error::invalidAsset);
    recent=binding;
    auto& model=*binding->model;
    if(!model.loaded||model.renderer!=renderer||model.revision!=binding->revision)return reject(Error::invalidHandle);
    QueuedDraw head;head.head.kind=QueuedKind::model;head.model=&model;head.revision=binding->revision;head.casterSlot=depthOnlyPixels(pixelOverride)?0:casterSlot;head.cullOverride=cullOverride;head.pixelOverride=pixelOverride;head.opacity=opacity;head.eyePattern=eyePattern;
    // A shape's parts in draw order, from `cursor` on, as many as the
    // record's parameter slots hold; `more`: parts are left for another record.
    const std::size_t fixed=sizeof(QueuedDraw)+(deformed.positions?sizeof deformed:0)+(dissolve.image?sizeof dissolve:0);
    if(capacity<fixed+packed::maxBytes){failure=Error::none;return Prepared::direct;}
    const unsigned maxSlots=unsigned(std::min<std::size_t>((capacity-fixed)/packed::maxBytes,maxQueuedSlots));
    unsigned count=0,slots=0;
    // The parameter slots of the record's parts, ascending.
    std::array<std::uint16_t,maxQueuedSlots> used;
    const auto end=binding->byShape+model.partCount;
    auto part=std::lower_bound(binding->byShape,end,shape,[&](unsigned n,unsigned wanted){
        return binding->shapes[n]<wanted;
    });
    unsigned place=0; // In the shape's draw order.
    for(;part!=end&&binding->shapes[*part]==shape&&place<cursor;++part)++place;
    if(place!=cursor)return reject(Error::protocol);
    for(;part!=end&&binding->shapes[*part]==shape;++part,++place){
        // Before the limits: parts left out alone never ask for another record.
        if(hidden&&hidden->has(place))continue;
        if(count==maxQueuedParts)break;
        const unsigned n=*part;
        const unsigned slot=model.sequence[n].uniform;
        unsigned at=0;while(at<slots&&used[at]<slot)++at;
        if(at==slots||used[at]!=slot){
            if(slots==maxSlots)break;
            for(unsigned k=slots;k>at;--k)used[k]=used[k-1];
            used[at]=std::uint16_t(slot);++slots;
        }
        head.selection[count++]=std::uint16_t(n);
    }
    if(!count)return reject(Error::invalidAsset);
    more=part!=end&&binding->shapes[*part]==shape;
    // An instance batch travels in one record of one slot (the bridge planks
    // and cage bars have no more).
    if(!others.empty()&&(slots!=1||more||cursor||others.size()>255)){failure=Error::none;return Prepared::direct;}
    std::byte* at=record+sizeof(QueuedDraw);
    std::size_t room=capacity-sizeof(QueuedDraw);
    // Slots that repeat the one before them send their matrices alone: every
    // build (shape_material.hpp checks it on the console).
    const UniformBinding* inputs=binding->inputs;
#if (defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)) || defined(DUSK_TEST_SHAPE_MATERIAL)
    auto& trial=shape_material::trial;
    if(inputs)trial.record(slots);
    if(!trial.mode||queued_normals::trial.mode)inputs=nullptr;
    const std::byte* before=nullptr; // Mode 2: the last slot that does not repeat.
#endif
    submitting=true;invalidated=false;
    struct Scope {bool& active;~Scope(){active=false;}} scope{submitting};
    // Slot n's matrices, of `other` when given, over the slot in `packing`.
    const auto pose=[&](unsigned n,const void* other){
        matricesOnly=true;posedInstance=other;
        const bool produced=binding->producer(instance,n,packing.value,binding->user);
        matricesOnly=false;posedInstance=nullptr;
        packing.posed();
        return produced;
    };
    unsigned k=0;
    for(unsigned s=0;s<slots;++s){
        const unsigned n=used[s];
        head.slotIds[k]=std::uint16_t(n);
        // The producer fills the reusable record (the default record again
        // in what the last one changed); what differs from the default goes
        // into the queue record.
        bool repeats=inputs&&s&&!slotSpecific;
        // Also past slots without a part here: each repeats the one before it.
        for(unsigned i=n;repeats&&i>used[s-1];--i)repeats=inputs[i].repeats;
#if (defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)) || defined(DUSK_TEST_SHAPE_MATERIAL)
        const bool proposed=repeats&&trial.mode==2;
        if(repeats)++trial.attempts;
        if(proposed){
            // As below, for the comparison only: the record keeps the whole slot.
            if(pose(n,nullptr))trial.propose(packing.value,before);
            else trial.proposed=false;
            repeats=false;
        }
        queued_normals::Scope normalScope;
#endif
        auto& u=repeats?packing.value:packing.fresh();
        bool produced;
        {
            DUSK_PAINT_SPAN(span,producer);
            if(!repeats)slotSpecific=false;
            produced=repeats?pose(n,nullptr):binding->producer(instance,n,u,binding->user);
        }
        if(!produced){packing.produced(false);refusal=3;return reject(Error::invalidAsset);}
        if(!repeats)for(unsigned w=0;w<u.warpCount;++w){
            const auto image=u.warps[w].image();
            lent.add(image.texels.data(),image.texels.size());
        }
        std::size_t written;
        if(repeats){
            {DUSK_PAINT_SPAN(span,pack);written=packed::packMatrices(u,at,room);}
            head.repeats|=1u<<k;
        }else{
            std::uint32_t sections=0;
            bool omitNormals=false;
#if (defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)) || defined(DUSK_TEST_SHAPE_MATERIAL)
            if(queued_normals::trial.source.selected){
                head.derivedNormals|=1u<<k;
                ++queued_normals::trial.source.offered;
                omitNormals=queued_normals::trial.mode==1;
            }
#endif
            {DUSK_PAINT_SPAN(span,pack);written=packed::pack(u,at,room,&sections,omitNormals);}
            packing.packed(sections);
        }
#if (defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)) || defined(DUSK_TEST_SHAPE_MATERIAL)
        if(repeats){++trial.hits;++trial.repeated;}else ++trial.whole;
        if(proposed)trial.compare(u);
        else if(!repeats)before=at;
#endif
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(__3DS__)
        if(profile::paintTimers)++profile::paintParts.slots;
#endif
        if(invalidated)return reject(Error::protocol);
        if(!written)return reject(Error::protocol); // maxSlots keeps packed::maxBytes per slot.
        at+=written;room-=written;
        ++k;
    }
    // The other models of a batch travel as matrices alone.
    if(!others.empty()&&slotSpecific){failure=Error::none;return Prepared::direct;}
    for(const void* other:others){
        bool produced;
        {DUSK_PAINT_SPAN(span,producer);produced=pose(used[0],other);}
        std::size_t written=0;
        const auto key=detailed(*binding,other);
        if(produced&&room>sizeof key){
            DUSK_PAINT_SPAN(span,pack);
            std::memcpy(at,&key,sizeof key);at+=sizeof key;room-=sizeof key;
            written=packed::packMatrices(packing.value,at,room);
        }
#if (defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)) || defined(DUSK_TEST_SHAPE_MATERIAL)
        if(written&&trial.mode==2){
            // The record keeps the matrices; what its own whole slot would
            // have been is compared with what they rebuild.
            ++trial.attempts;
            trial.propose(packing.value,record+sizeof(QueuedDraw));
            posedInstance=other;
            produced=binding->producer(instance,used[0],packing.fresh(),binding->user);
            posedInstance=nullptr;
            packing.produced(produced);
            if(produced)trial.compare(packing.value);
        }
#endif
        if(invalidated)return reject(Error::protocol);
        // A model that cannot be posed, or a full record: each on its own.
        if(!produced||!written){packing.produced(false);failure=Error::none;return Prepared::direct;}
        at+=written;room-=written;
    }
    if(deformed.positions){
        std::memcpy(at,&deformed,sizeof deformed);at+=sizeof deformed;
        lent.add(deformed.positions,3*sizeof(float)*deformed.positionCount);
        lent.add(deformed.normals,3*sizeof(float)*deformed.normalCount);
    }
    if(dissolve.image){std::memcpy(at,&dissolve,sizeof dissolve);at+=sizeof dissolve;}
    const std::size_t size=std::size_t(at-record);
    if(invalidated)return reject(Error::protocol);
    if(!model.loaded||model.revision!=binding->revision)return reject(Error::invalidHandle);
    head.poseInstance=std::uint32_t(reinterpret_cast<std::uintptr_t>(instance));
    head.poseShape=shape;
    head.parts=std::uint8_t(count);head.slots=std::uint8_t(k);head.copies=std::uint8_t(others.size());head.instance=detailed(*binding,instance);
    std::memcpy(record,&head,sizeof head);
    cursor=place;bytes=size;failure=Error::none;return Prepared::ready;
}
std::size_t GameDraw::preparePlain(const void* instance,unsigned shape,std::byte* record,std::size_t capacity,const game::ShapePose& pose,
                                   const game::PassView& view,std::span<const void* const> others,const unseen::Pieces& hidden){
    static_assert(maxQueuedSlots<=32);
    if(!pose.plain||submitting||!renderer||!renderer->open||!externalOpen||deformed.positions||dissolve.image||others.size()>255||
       capacity<sizeof(QueuedDraw)+maxQueuedSlots*packed::maxBytes)return 0;
#if (defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)) || defined(DUSK_TEST_SHAPE_MATERIAL)
    if(shape_material::trial.mode!=1||queued_normals::trial.mode)return 0; // Theirs are other records.
#endif
    Binding* binding=bound(instance);
    if(!binding||!binding->inputs||binding->model->renderer!=renderer)return 0;
    recent=binding;
    const auto& model=*binding->model;
    // The head, field by field in the ring: most of it is zero.
    std::memset(record,0,sizeof(QueuedDraw));
    const auto put=[record](std::size_t at,auto value){std::memcpy(record+at,&value,sizeof value);};
    std::array<std::uint16_t,maxQueuedSlots> used;
    unsigned count=0,slots=0,place=0;
    std::uint32_t rest=0;
    auto first=view;first.rest=&rest;
    const auto end=binding->byShape+model.partCount;
    auto part=std::lower_bound(binding->byShape,end,shape,[&](unsigned n,unsigned wanted){return binding->shapes[n]<wanted;});
    for(;part!=end&&binding->shapes[*part]==shape;++part,++place){
        if(hidden.has(place))continue;
        const unsigned n=*part,slot=model.sequence[n].uniform;
        unsigned at=0;while(at<slots&&used[at]<slot)++at;
        if(at==slots||used[at]!=slot){
            if(slots==maxQueuedSlots)return 0;
            for(unsigned k=slots;k>at;--k)used[k]=used[k-1];
            used[at]=std::uint16_t(slot);++slots;
        }
        if(count==maxQueuedParts)return 0;
        put(offsetof(QueuedDraw,selection)+2*count++,std::uint16_t(n));
    }
    if(!count||(!others.empty()&&slots!=1))return 0;
    std::byte* at=record+sizeof(QueuedDraw);
    std::uint32_t repeats=0;
    {
        DUSK_PAINT_SPAN(span,producer);
        for(unsigned s=0;s<slots;++s){
            const unsigned n=used[s];
            put(offsetof(QueuedDraw,slotIds)+2*s,std::uint16_t(n));
            // Also past slots without a part here: each repeats the one before it.
            bool repeat=s!=0;
            for(unsigned i=n;repeat&&i>used[s-1];--i)repeat=binding->inputs[i].repeats;
            if(!repeat&&face_light::enabled(model.uniformTextures[n]))return 0;
            at=pose.plain(instance,binding->inputs[n],s?view:first,at,repeat);
            if(!at)return 0;
            repeats|=std::uint32_t(repeat)<<s;
        }
        for(const void* other:others){
            const auto key=detailed(*binding,other);
            if(std::size_t(record+capacity-at)<sizeof key+packed::maxMatrixBytes)return 0;
            std::memcpy(at,&key,sizeof key);
            at=pose.plain(other,binding->inputs[used[0]],view,at+sizeof key,true);
            if(!at)return 0;
        }
    }
#if (defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)) || defined(DUSK_TEST_SHAPE_MATERIAL)
    auto& trial=shape_material::trial;
    const unsigned again=unsigned(std::popcount(repeats));
    trial.record(slots);trial.attempts+=again;trial.hits+=again;trial.repeated+=again;trial.whole+=slots-again;
#endif
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(__3DS__)
    if(profile::paintTimers)profile::paintParts.slots+=slots;
#endif
    put(offsetof(QueuedDraw,head)+offsetof(QueuedHead,kind),QueuedKind::model);
    put(offsetof(QueuedDraw,model),binding->model);
    put(offsetof(QueuedDraw,repeats),repeats);
    put(offsetof(QueuedDraw,instance),detailed(*binding,instance));
    put(offsetof(QueuedDraw,poseInstance),std::uint32_t(reinterpret_cast<std::uintptr_t>(instance)));
    put(offsetof(QueuedDraw,poseShape),std::uint32_t(shape));
    put(offsetof(QueuedDraw,rest),rest);
    put(offsetof(QueuedDraw,revision),binding->revision);
    const std::uint8_t bytes[8]={std::uint8_t(count),std::uint8_t(slots),std::uint8_t(depthOnlyPixels(pixelOverride)?0:casterSlot),cullOverride,
                                 pixelOverride,opacity,eyePattern,std::uint8_t(others.size())};
    static_assert(offsetof(QueuedDraw,copies)==offsetof(QueuedDraw,parts)+7);
    std::memcpy(record+offsetof(QueuedDraw,parts),bytes,sizeof bytes);
    lent={};refusal=0;failure=Error::none;return std::size_t(at-record);
}
// Keeping the target across passes (every
// build): see enterQueued. On unless the startup reads keep-target-off.txt
// (game_startup.cpp); the diagnostic A/B "loosetarget" turns it off in B.
// Written by the game thread (at startup and at block edges), read by the
// drawing side, which counts the records it kept in the diagnostic and host
// builds (DLKEEP per block).
namespace {std::atomic<bool> keepTarget{true};}
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
namespace {std::atomic<std::uint32_t> keptTargets{};}
namespace game {unsigned takeKeptTargets(){return keptTargets.exchange(0,std::memory_order_relaxed);}}
inline void countKept(){keptTargets.fetch_add(1,std::memory_order_relaxed);}
#else
inline void countKept(){}
#endif
namespace game {
void setKeepTarget(bool on){keepTarget.store(on,std::memory_order_relaxed);}
void setKeptDraws(unsigned mode){Renderer::keptWanted.store(std::uint8_t(mode),std::memory_order_relaxed);}
KeptDraws takeKeptDraws(){
    const auto k=std::exchange(Renderer::keptCounts,{});
    KeptDraws out{k.draws,k.states,k.rows,k.rests,k.checks,k.wrong,k.quick,k.hints,{}};
    std::copy(k.not_.begin(),k.not_.end(),out.not_);return out;
}
}
inline bool keepingTarget(){return keepTarget.load(std::memory_order_relaxed);}
// Billboards built by the vertex unit (Renderer::drawBillboards): every
// build (SD switch boards-off.txt expands them on the CPU;
// diagnostic A/B "expandboards" does so in B). The diagnostic and host
// builds count the quads each way (DLBOARDS per block).
namespace {std::atomic<bool> boardsOnGpu{true};}
namespace game {void setVertexBoards(bool on){boardsOnGpu.store(on,std::memory_order_relaxed);}}
inline bool vertexBoards(){return boardsOnGpu.load(std::memory_order_relaxed);}
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
namespace {std::atomic<std::uint32_t> boardQuads[2]{};}
namespace game {void takeBoardCounts(unsigned& built,unsigned& expanded){
    built=boardQuads[1].exchange(0,std::memory_order_relaxed);expanded=boardQuads[0].exchange(0,std::memory_order_relaxed);}}
inline void countBoards(bool built,unsigned quads){boardQuads[built?1:0].fetch_add(quads,std::memory_order_relaxed);}
#else
inline void countBoards(bool,unsigned){}
#endif
Error GameDraw::enterQueued(const QueuedHead& head,void* output){
    if(!renderer)return Error::protocol;
    auto& r=*renderer;
    if(!r.owner())return r.error();
    if(!r.open||!externalOpen)return Error::protocol;
    auto* target=static_cast<C3D_RenderTarget*>(output);
    const bool again=head.pass!=drawnPass||r.activeTarget!=target||passScissorMoved;
    // keepTarget (every build): while nothing but this
    // renderer drew since the drawing side set its target (anything else
    // calls resumeQueued: drawnPass 0) and the target is the same, the
    // renderer's applied state is still what the GPU holds. A record of another pass then needs only its
    // scissor: a flat record sets its own (its caller), any other record
    // the one in its head. The target is not set again, so the renderer
    // keeps what it applied and the frame buffer is not bound again.
    if(again&&keepingTarget()&&drawnPass&&r.activeTarget==target){
        if(head.pass==flatQueuedPass){passScissorMoved=true;countKept();return Error::none;}
        if(head.scissored){
            const auto& b=head.scissor;
            if(!r.scissorIs(b[0],b[1],b[2],b[3])&&!r.scissor(b[0],b[1],b[2],b[3]))return r.error();
            drawnPass=head.pass;passScissorMoved=false;countKept();return Error::none;
        }
    }
    if(again){
        passScissorMoved=false;
        // The first queued record of a native pass: whatever drew in between
        // (the worker's other shapes) left the context in an unknown state.
        if(!r.target(target))return r.error();
        if(head.scissored&&!r.scissor(head.scissor[0],head.scissor[1],head.scissor[2],head.scissor[3]))return r.error();
        drawnPass=head.pass;
    }
    return Error::none;
}
Submission GameDraw::runQueued(const void* record,std::size_t bytes,void* output){
    // Drawing side: never writes GameDraw::failure (the owner thread's).
    const auto reject=[](Error e,unsigned submitted=0){return Submission{submitted,e};};
    if(!renderer||!record||bytes<sizeof(QueuedDraw))return reject(Error::protocol);
    auto& r=*renderer;
    QueuedDraw head;std::memcpy(&head,record,sizeof head);
    if(!head.model||!head.parts||head.parts>maxQueuedParts||head.slots>maxQueuedSlots)return reject(Error::invalidAsset);
    if((head.derivedNormals|head.repeats)>>head.slots||(head.repeats&1u)||(head.copies&&head.slots!=1))return reject(Error::invalidAsset);
#if (defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)) || defined(DUSK_TEST_SHAPE_MATERIAL)
    if(head.derivedNormals&&!queued_normals::trial.mode)return reject(Error::invalidAsset);
#else
    if(head.derivedNormals)return reject(Error::invalidAsset);
#endif
    if(head.head.kind!=QueuedKind::model)return reject(Error::protocol);
    DUSK_EMIT_LAPS(laps);
    RendererLoan loan(r);
    if(const auto e=enterQueued(head.head,output);e!=Error::none)return reject(e);
    auto& model=*head.model;
    if(!model.loaded||model.renderer!=&r||model.revision!=head.revision)return reject(Error::invalidHandle);
    std::array<const DrawUniforms*,maxQueuedSlots> bySlot{};
    const auto* at=static_cast<const std::byte*>(record)+sizeof(QueuedDraw);
    std::size_t left=bytes-sizeof(QueuedDraw);
    const std::byte* whole=nullptr; // The last slot that came whole.
    for(unsigned k=0;k<head.slots;++k){
        // Ascending and distinct (prepareQueued).
        if(head.slotIds[k]>=maxModelParts||(k&&head.slotIds[k]<=head.slotIds[k-1]))return reject(Error::invalidAsset);
        if(head.repeats&(1u<<k)){
            const std::size_t used=packed::unpackMatrices(whole,at,left,drawn[k],drawnDirty[k]);
            if(!used)return reject(Error::invalidAsset);
            at+=used;left-=used;
            bySlot[k]=&drawn[k];
            continue;
        }
        whole=at;
        // Each slot back into its reusable record (only what it changed).
        bool omitNormals=false;
#if (defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)) || defined(DUSK_TEST_SHAPE_MATERIAL)
        const bool derive=(head.derivedNormals&(1u<<k))!=0;
        omitNormals=derive&&queued_normals::trial.mode==1;
#endif
        const bool same=!k&&head.rest&&head.rest==drawnRest.record&&r.keptDraws;
        std::size_t used=0;
        if(same&&r.keptDraws==1){
            used=packed::unpackSame(at,left,drawn[0],drawnDirty[0]);
            if(used)r.restHint={&drawn[0],drawnRest.checked};
        }else if(same){used=packed::unpack(at,left,drawn[0],drawnDirty[0],omitNormals);r.checkRest(drawn[0],drawnRest.checked);}
        if(!used){if(!k)drawnRest={};used=packed::unpack(at,left,drawn[k],drawnDirty[k],omitNormals);}
        if(!used)return reject(Error::invalidAsset);
#if (defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)) || defined(DUSK_TEST_SHAPE_MATERIAL)
        if(derive){
            if(!queued_normals::reconstruct(drawn[k].palette,!omitNormals))return reject(Error::invalidAsset);
#if defined(__3DS__)
            if(!omitNormals&&svcGetProcessorID()==2)++queued_normals::trial.sink.onWorker;
#endif
        }
#endif
        at+=used;left-=used;
        bySlot[k]=&drawn[k];
    }
    // An instance batch never shares a record with either; their sizes differ.
    DeformedArrays arrays;Dissolve cut;
    static_assert(sizeof arrays!=sizeof cut);
    if(!head.copies){
        if(left==sizeof arrays||left==sizeof arrays+sizeof cut){std::memcpy(&arrays,at,sizeof arrays);at+=sizeof arrays;left-=sizeof arrays;}
        if(left==sizeof cut){std::memcpy(&cut,at,sizeof cut);left=0;}
        if(left)return reject(Error::invalidAsset);
    }
    DUSK_EMIT_LAP(laps,unpack);
    std::array<unsigned,maxQueuedParts> selection;
    for(unsigned i=0;i<head.parts;++i)selection[i]=head.selection[i];
    r.casterSlot=head.casterSlot;r.cullOverride=head.cullOverride<=3?head.cullOverride:0;
    r.pixelOverride=pixelOverrideOf(head.pixelOverride);r.opacity=head.opacity;r.eyePattern=head.eyePattern;
    const dusk::native::presentation::ModelPose poseKey(head.copies?0:head.poseInstance,head.poseShape);
    r.dissolve=cut.image?&cut:nullptr;r.modelInstance=head.instance;
    bool mended=false;
    const auto draw=[&]{return drawMended(std::span(drawn).first(head.slots),[&]{return model.drawPartsBySlot(std::span(selection).first(head.parts),
        std::span(head.slotIds).first(head.slots),std::span(bySlot).first(head.slots),arrays.positions?&arrays:nullptr);},&mended);};
    auto result=draw();
    if(!drawnRest.record&&head.rest&&result&&r.keptDraws)if(const auto checked=r.restOf(drawn[0]))drawnRest={head.rest,checked};
    for(unsigned n=0;n<head.copies&&result;++n){
        // The next model: the same slot, its own matrices.
        if(left<sizeof r.modelInstance){result.error=Error::invalidAsset;break;}
        std::memcpy(&r.modelInstance,at,sizeof r.modelInstance);at+=sizeof r.modelInstance;left-=sizeof r.modelInstance;
        const std::size_t used=packed::unpackPose(at,left,drawn[0],drawnDirty[0]);
        at+=used;left-=used;
        const auto next=used?draw():Submission{0,Error::invalidAsset};
        result.submitted+=next.submitted;result.error=next.error;
    }
    if(result&&left)result.error=Error::invalidAsset;
    r.casterSlot=0;r.cullOverride=0;r.pixelOverride=0;r.opacity=255;r.eyePattern=0;r.dissolve=nullptr;r.modelInstance=0;
    r.restHint={};if(mended)drawnRest={}; // Its numbers are no longer the record's.
    return result;
}
namespace game {
#if defined(__3DS__)
// Model records are written in place in the draw queue when it has a
// contiguous span for the largest record (Queue::Draft), instead of in
// queueRecord_ and copied by the push. The same bytes either way. Console
// A/B 106: 0.5 to 1.7 ms of game-thread work a picture. Every build.
static bool drawInPlace=true;
#endif
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
// Owned by the shape producer. The worker reads only a committed record.
struct DrawDraftCounters {
    bool requested{};
    unsigned ready{},direct{},copied{},failed{};
    std::uint64_t volume{},saved{};
};
static DrawDraftCounters drawDraft;
// Game thread only, between pictures (dev_console.cpp abApply).
void setDrawDraft(bool on){drawDraft.requested=true;drawInPlace=on;}
void takeDrawDraftCounts(unsigned& direct,unsigned& copied,unsigned& failed){
    direct=drawDraft.direct;copied=drawDraft.copied;failed=drawDraft.failed;
    drawDraft.direct=drawDraft.copied=drawDraft.failed=0;
}
void setRepeatedSlots(bool on){shape_material::trial.mode=on?1:0;}
void takeSlotCounts(unsigned& repeated,unsigned& whole){
    auto& t=shape_material::trial;
    repeated=t.repeated;whole=t.whole;
    t.repeated=t.whole=0;
}
#endif
namespace {C3D_RenderTarget* shadowTarget{};TextureHandle shadowTexture{};MaterialHandle shadowWhite{};}
namespace {
// Frame snapshot (takeSnapshot): a 512x256 VRAM image in GX orientation, the
// 256x512 linear scratch the transfer engine fills, the copy material.
constexpr unsigned snapshotTextureWidth=snapshot::storageW,snapshotTextureHeight=snapshot::storageH;
#if defined(__3DS__)
C3D_RenderTarget* leftSnapshot{};
#endif
C3D_RenderTarget* snapshotTarget{};TextureHandle snapshotTexture{},snapshotScratch{};MaterialHandle snapshotCopy{};
const void* snapshotIdentity{};std::uint16_t snapshotWidth{},snapshotHeight{};bool snapshotReady{};
snapshot::Layout snapshotScale{1,1}; // Of the last copy taken, as its width and height.
// A picture asks for several copies (m_Do_graphic.cpp retry_captue_frame): the
// refracting water and the haze read the first, the mist, the flares and the
// screen's particles the second. A copy waits for the GPU, so each one is taken
// while something read that one in its own last 30 requests.
struct CopyReads {unsigned asked{},readAt{};bool read{};};
std::array<CopyReads,4> copyReads{};
unsigned copiesAsked{},copiesPicture=~0u;
CopyReads* lastCopy{}; // The one asked for last. None: an immediate one, read in later pictures.
void countCopyRead(){if(lastCopy){lastCopy->read=true;lastCopy->readAt=lastCopy->asked;}}
// A request left out stays open for its own picture only: its first reader
// takes the copy. Never sample the previous scene or substitute the
// placeholder texture.
SnapshotCopy pendingSnapshot{};
unsigned pendingPicture=~0u;
bool copyWanted{}; // By a part of the shape in preparation (queueShape).
SnapshotStatistics snapshotStats{};
bool frameToCopy();bool copyFrame(const SnapshotCopy&);bool takeLeftOut();
}
namespace {Renderer nativeRenderer;GameDraw nativeDraw;GameAssets nativeAssets;models::Loader nativeLoader;C3D_RenderTarget* mainOutput{};C3D_RenderTarget* currentOutput{};CameraProjection camera;float canvasWidth{},viewportWidth{};bool cameraValid{},cameraFailure{};bool initialized{},lifetimeFailure{},attempted{};Error lifecycleError=Error::none;GameAssetError assetError=GameAssetError::none;unsigned lastSubmitted{};}
#if defined(DUSK_GAME_DIAGNOSTICS)
bool unusableModelStops=true;
#else
bool unusableModelStops=false;
#endif
GameDraw& bindings(){return nativeDraw;}
Renderer& renderer(){return nativeRenderer;}
void publishPendingTransient(){
    if(!nativeRenderer.publishPending()){
        static unsigned failures;
        if(failures++<4&&logLine)logLine("Native transient publication: a deferred cache flush failed\n");
    }
}
void setDeferredPublish(bool on){nativeRenderer.setDeferredPublish(on);}
void takePublishCounts(unsigned& flushes,unsigned& kib){nativeRenderer.takePublishCounts(flushes,kib);}
bool initialize(void* nativeTarget){return initialize(nativeTarget,Limits{}.commandBytes);}
bool initialize(void* nativeTarget,std::size_t commandBytes,bool (*ensureWords)(std::uint32_t),bool (*reserveCapture)(),bool (*prepareDraw)(),bool (*countDraw)()){
    if(attempted||!nativeTarget){lifecycleError=Error::protocol;return false;}
    attempted=true;
    Limits limits;
    // The game binds a full outdoor map, animation tracks and live actors.
    // These are demand ceilings within the existing shared linear heap.
    // Up to 100 clouds x three layers, reflection and sun depth pass.
    // Each quad uses 240 bytes of vertices and at most 16 bytes of indices.
    limits.transientBytes=1u<<20;
    limits.meshBytes=8u<<20;
    // One count for the models' images and the 2D/effect image cache. The
    // cache holds itself to budgetBytes, so models always find 8 MB. They
    // have no limit of their own and may use its share too: its next image
    // is then refused until idle models go (releaseIdleModels).
    // With the meshes that is 18 of the 24 MiB of linear memory
    // (runtime/memory_budget.hpp linearHeapBytes).
    limits.textureBytes=(textureBudgetTest?(32u<<20):(8u<<20))+images::budgetBytes;
    limits.commandBytes=commandBytes;
    if(commandBytes<32768+4096){lifecycleError=Error::budget;return false;}
    const auto draws=(commandBytes-32768)/4096;
    limits.ensureWords=ensureWords;limits.reserveCapture=reserveCapture;limits.prepareDraw=prepareDraw;limits.countDraw=countDraw;
    // With ensureWords the command arena is reclaimed as it fills, so the
    // count is only a runaway guard: busy rooms (D_SB09's grass and
    // particles) pass 1,024 draws in one picture.
    limits.drawsPerFrame=ensureWords?4096:(draws>1024?1024:unsigned(draws));
    // Direct command words (pica_direct.hpp); native-direct-off.txt sends
    // every draw through C3D_DrawElements instead (A/B).
    if(auto* off=std::fopen("sdmc:/3ds/zeldatp/native-direct-off.txt","rb")){std::fclose(off);limits.directCommands=false;}
    const char* banks=nullptr; // Play builds draw the models of data.twilight alone.
#if defined(DUSK_GAME_DIAGNOSTICS) || !defined(__3DS__) // The host tests' models are banks.
    banks="sdmc:/3ds/zeldatp/native";
#endif
    if(!nativeRenderer.initialize(limits)||!nativeDraw.initialize(nativeRenderer)||!nativeAssets.initialize(nativeRenderer,nativeDraw,banks)){lifecycleError=Error::backend;return false;}
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
    if(auto* f=std::fopen("sdmc:/3ds/zeldatp/draw-draft.txt","rb")){
        drawDraft.requested=true;drawInPlace=std::fgetc(f)=='1';
        std::fclose(f);
    }
#endif
    {
        // The shadow image and the casters' material (constant white, no
        // depth, every channel written). White or nothing: 16 bits hold it.
        shadowTexture=nativeRenderer.createRenderTexture(shadowImageWidth,shadowImageHeight,shadowTarget,GPU_RGBA4);
        Material white;white.stages[0].rgb=white.stages[0].alpha={Source::constant,Source::constant,Source::constant};
        white.stages[0].constant=0xffffffffu;white.cull=Cull::none;white.depthTest=white.depthWrite=false;
        white.colorWrite=white.alphaWrite=true;
        shadowWhite=nativeRenderer.createMaterial(white);
        if(!shadowWhite.value)shadowTarget=nullptr;
    }
    {
        snapshotTexture=nativeRenderer.createRenderTexture(snapshotTextureWidth,snapshotTextureHeight,snapshotTarget);
        snapshotScratch=nativeRenderer.createScratchTexture(256,512);
        Material copy;copy.stages[0].rgb=copy.stages[0].alpha={Source::texture0,Source::primary,Source::primary};
        copy.textureMask=1;copy.cull=Cull::none;copy.depthTest=copy.depthWrite=false;copy.colorWrite=copy.alphaWrite=true;
        snapshotCopy=nativeRenderer.createMaterial(copy);
        if(!snapshotTexture.value||!snapshotScratch.value||!snapshotCopy.value)snapshotTarget=nullptr;
        // Model parts that project the game's frame copy read the same image.
        if(snapshotTarget)nativeRenderer.setSceneSnapshot(snapshotTexture,snapshotScratch);
#if defined(__3DS__)
        // Keep the left copy separate throughout refraction, including JPA
        // users. The scratch is reused only after the previous list split.
        if(snapshotTarget&&dusk::native::stereo::mainView(nativeTarget)){
            nativeRenderer.createRenderTexture(snapshotTextureWidth,snapshotTextureHeight,leftSnapshot);
            if(!leftSnapshot&&logLine)logLine("Native stereo: left snapshot allocation failed\n");
        }
#endif
    }
#if defined(__3DS__)
    // Images may have what only a picture with two eyes uses (VideoLoan).
    for(const auto& half:dusk::native::stereo::leftHalves())nativeRenderer.lendVideo(half.memory,half.bytes);
    if(leftSnapshot)nativeRenderer.lendVideo(leftSnapshot->frameBuf.colorBuf,std::size_t(snapshotTextureWidth)*snapshotTextureHeight*4);
#endif
    mainOutput=static_cast<C3D_RenderTarget*>(nativeTarget);initialized=true;lifecycleError=Error::none;return true;
}
#if defined(__3DS__)
namespace {
// Reads the ready models ahead of their draws (model_loader.hpp).
void startLoader(){
#if defined(DUSK_GAME_DIAGNOSTICS)
    // model-loader.txt = 0: each draw reads its own model, as before. Two whole
    // runs to compare: within one, what is in memory already would decide.
    if(auto* f=std::fopen("sdmc:/3ds/zeldatp/model-loader.txt","rb")){
        const bool off=std::fgetc(f)=='0';std::fclose(f);
        if(off){if(logLine)logLine("Native models: read by the picture that draws them (model-loader.txt)\n");return;}
    }
#endif
    const models::Host host{
        +[]{
            // Not for models: what the 2D images may still take, and a megabyte
            // for all that comes and goes without a budget.
            const auto images=std::min(images::statistics().bytes,images::budgetBytes);
            const auto others=std::uint32_t(images::budgetBytes-images)+(1u<<20),free=std::uint32_t(linearSpaceFree());
            return free>others?free-others:0;
        },
        +[]{return std::uint64_t(svcGetSystemTick())/268;},
        +[]{return duskNativeLoadLockstep;},
        +[](const char* line){if(logLine)logLine(line);},
    };
    if(!nativeLoader.start(nativeAssets,host,dusk::native::budget::readAheadBytes))return;
    // The linear heap is the models' limit now: the loader leaves the rest of it alone.
    nativeRenderer.setModelLimits(dusk::native::budget::linearHeapBytes,dusk::native::budget::linearHeapBytes);
    if(logLine)logLine("Native models: read ahead of their draws\n");
}
}
#endif
const char* useReadyModels(){
    namespace data=dusk::native::data;
    if(data::modelVersion()!=cooked::version)return data::versionText("has models of",data::modelVersion(),cooked::version);
    nativeAssets.readyModels={data::findModel,data::readModel};
    knownSources.tagged=[](std::span<const std::byte> model,SourceIdentity& source){
        const auto number=data::taggedModel(model);
        if(number==data::none)return false;
        source={data::models()[number].sha256,data::models()[number].bytes};
        return true;
    };
    knownSources.staged=[](SourceIdentity& source,std::uint32_t stage){
        const auto number=data::numberOf(source.sha256);
        const auto result=number==data::none?data::none:data::variantOf(number,stage);
        if(result==data::none)return false;
        source={data::models()[result].sha256,data::models()[result].bytes};
        return true;
    };
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(duskChangedBank)knownSources.banked=[](const SourceIdentity& source){return duskChangedBank(source.sha256.data());};
#endif
#if defined(__3DS__)
    startLoader();
#endif
    return nullptr;
}
namespace {
// A delayed viewport, projection or list invalidates the current publication.
// Never write GameDraw, its submission guard or the camera from another thread.
std::atomic<bool> cameraChanged{true};
bool hasCamera(){return cameraValid&&!cameraChanged.load(std::memory_order_relaxed);}
void syncQueue(); // The queued native shapes are drawn (setDrawQueue).
}
void notifyCameraChange() noexcept {cameraChanged.store(true,std::memory_order_relaxed);}
void invalidateCamera(){cameraValid=false;nativeDraw.invalidateInputs();}
// Models the game no longer draws (another stage, a dead actor) are released
// after 90 pictures once three quarters of a budget or of the store's places
// are in use (releaseIdleModels); a full budget or heap releases every model
// not drawn in the last two pictures (drawSourceShape).
unsigned evictedTotal{},evictionRounds{},deferredDraws{},pictureCount{},fullReleasePicture{~0u};
void noteEviction(unsigned evicted,const char* why){
    if(!evicted)return;
    evictedTotal+=evicted;++evictionRounds;
    if(logLine){
        const auto& s=nativeRenderer.statistics();char line[192];
        std::snprintf(line,sizeof line,"Native assets: %s released %u idle models (%u in all, %u rounds, %u draws deferred), mesh %u KB tex %u KB before, %u resident\n",
                      why,evicted,evictedTotal,evictionRounds,deferredDraws,unsigned(s.meshBytes>>10),unsigned(s.textureBytes>>10),nativeAssets.residentAssets());
        logLine(line);
    }
}
#if defined(__3DS__)
void prepareEntrance(bool warming,const char* stage,int room,int point,int layer){
    nativeAssets.entering(warming,warming&&stage?ordon::visit(stage,room,point,layer):ordon::Visit::other);
}
#endif
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
void reportEntrance(){
    nativeLoader.report();
    if(const auto& d=drawDraft;d.requested&&logLine){
        char line[160];
        std::snprintf(line,sizeof(line),"DLQDRAFT %u %u %u %u %u %llu %llu\n",
                      unsigned(drawInPlace),d.ready,d.direct,d.copied,d.failed,
                      (unsigned long long)d.volume,(unsigned long long)d.saved);
        logLine(line);
    }
    if(const auto& t=strips::trial;t.requested&&logLine){
        const auto& a=t.upload;
        const auto& b=t.draw;
        char line[224];
        std::snprintf(line,sizeof(line),"DLSTRIPS %u %u %u %u %u %u %u %u %u %u %llu %llu %llu\n",
                      t.mode,a.inspected,a.selected,a.limited,a.moreMisses,a.invalid,a.peak,
                      b.draws,b.eligible,b.converted,(unsigned long long)b.original,
                      (unsigned long long)b.possible,(unsigned long long)b.actual);
        logLine(line);
    }
    if(const auto& n=queued_normals::trial;n.requested&&logLine){
        char line[170];
        std::snprintf(line,sizeof(line),"DLNORMALQ %u %u %u %u %u %u %u %u %u\n",n.mode,n.source.slots,
                      n.source.offered,n.source.fallback,n.sink.decoded,n.sink.joints,n.sink.verified,
                      n.sink.different,n.sink.onWorker);
        logLine(line);
    }
    if(const auto& p=jointTable;p.requested&&logLine){
        char line[200];
        std::snprintf(line,sizeof(line),"DLJOINTTABLE %u %u %u %u %u %u %u %u %u %u %u %u %u %u\n",p.mode,p.capacity,p.peak,
                      p.slots,p.handled,p.refs,p.composed,p.full,p.large,p.other,p.verified,p.different,
                      p.arraySlots,p.billboardSlots);
        logLine(line);
    }
    if(const auto& w=plainRecords;w.records&&logLine){
        char line[96];
        std::snprintf(line,sizeof(line),"DLPLAINRECORDS %u %u %u %u %u\n",w.mode,w.records,w.plain,w.verified,w.different);
        logLine(line);
    }
    if(const auto& i=instance_hints::trial;i.requested&&logLine){
        char line[136];
        std::snprintf(line,sizeof(line),"DLINSTANCE %u %u %u %u %u %llu\n",i.mode,i.lookups,i.hits,
                      i.checked,i.wrong,(unsigned long long)i.skipped);
        logLine(line);
    }
    if(const auto& v=visibility::visibleLists;v.requested&&logLine){
        char line[200];
        std::snprintf(line,sizeof(line),"DLVISLIST %u %u %u %u %u %u %u %u %u %u %u %llu %llu %llu\n",
                      v.mode,v.available()?unsigned(v.bytes):0,v.calls,v.attempts,v.builds,v.uses,v.hits,
                      v.verified,v.wrong,v.full,v.failed,(unsigned long long)v.considered,
                      (unsigned long long)v.baseline,(unsigned long long)v.kept);
        logLine(line);
    }
    if(const auto& e=visibility::planeTrial;e.requested&&logLine){
        char line[144];
        std::snprintf(line,sizeof(line),"DLEDGES %u %u %u %u %llu %llu %llu\n",e.mode,e.calls,e.verified,e.wrong,
                      (unsigned long long)e.fineTests,(unsigned long long)e.fullPlanes,(unsigned long long)e.remaining);
        logLine(line);
    }
    const auto& axis=billboard_axis::trial;
    if(axis.requested&&logLine){
        char line[96];
        std::snprintf(line,sizeof(line),"DLBILLBOARD %u %u %u\n",unsigned(axis.enabled),axis.collapsed,axis.used);
        logLine(line);
    }
    const auto& m=shape_material::trial;
    if(m.requested&&logLine){
        char line[156];
        std::snprintf(line,sizeof(line),"DLSHAPEMAT %u %u %u %u %u %u %u 0\n",
                      m.mode,m.groups,m.slots,m.attempts,m.hits,m.verified,m.mismatch);
        logLine(line);
    }
    const auto& s=visibility::splitTrial;
    if(s.requested&&logLine){
        char line[152];
        std::snprintf(line,sizeof(line),"DLSPLIT %u %u %u %llu %llu\n",unsigned(s.enabled),s.meshes,s.draws,
                      (unsigned long long)s.considered,(unsigned long long)s.submitted);
        logLine(line);
    }
    const auto& z=zero_uv::trial;
    if(z.requested&&logLine){
        char line[176];
        std::snprintf(line,sizeof(line),"DLUV48 %u %u %u %llu %llu %u %u %u\n",
                      unsigned(z.enabled),z.total,z.packed,(unsigned long long)z.vertices,
                      (unsigned long long)z.saved,z.draws,z.warped,z.casters);
        logLine(line);
        std::snprintf(line,sizeof(line),"DLUVCAST %u %u\n",z.fastCasters,z.casters);
        logLine(line);
    }
    const auto& t=nativeAssets.trim;
    if(t.requested&&logLine){
        char line[128];
        std::snprintf(line,sizeof(line),"DLTRIMRESERVE %u\n",freePercent);
        logLine(line);
        std::snprintf(line,sizeof(line),"DLTRIM %u %u %u %u\n",t.selective?2u:unsigned(t.enabled),t.entries,t.pressured,t.removed);
        logLine(line);
    }
    const auto& e=nativeAssets.entrance;
    if(!e.requested||!logLine)return;
    char line[152];
    std::snprintf(line,sizeof(line),"DLSTAGE_TOTAL %u %u %u %u %u %u %u\n",
                  unsigned(e.enabled),e.hints,e.prepared,e.used,e.skipped,e.failed,nativeAssets.retainedDrops);
    logLine(line);
}
#endif
void releaseIdleModels(){
    nativeAssets.advance();++pictureCount;
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
    if(nativeAssets.trim.requested)nativeAssets.trimBeforeCollection(dusk::native::transitionHeld());
#endif
    if(logLine&&pictureCount%300==0){
        static std::uint32_t reported=~0u;
        const auto& o=meshOrderTotals;
        if(o.all!=reported){
            reported=o.all;char line[224];
            std::snprintf(line,sizeof line,"Native mesh order: %u meshes loaded, %u keep their order (parts), %u without memory, %u tried, %u ordered (%u indices), vertex store misses %u -> %u, %u ms\n",
                          unsigned(o.all),unsigned(o.kept),unsigned(o.failed),unsigned(o.meshes),unsigned(o.ordered),unsigned(o.indices),unsigned(o.missesBefore),unsigned(o.missesAfter),unsigned(o.ticks/268112));
            logLine(line);
        }
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
        if(auto& u=unseen::trial.recent;u.shapes){
            char line[160]; // DLUNSEEN's counts over these 300 pictures.
            std::snprintf(line,sizeof line,"DLUNSEEN_TOTAL %u %u %u %u %u %u %u %u %u\n",pictureCount,u.shapes,u.rigid,u.skinned,u.casters,
                          u.triangles,u.pieces,u.vertices,u.wrong);
            logLine(line);
            u={};
        }
#endif
    }
    if(logLine&&pictureCount%100==0){
        static unsigned readsReported=~0u;
        if(nativeAssets.readsStarted!=readsReported){
            readsReported=nativeAssets.readsStarted;char line[224];
            std::snprintf(line,sizeof line,"Native asset reads: %u read by the reader thread, %u model draws left out while reading, %u failed; kept models %u reused %u dropped %u\n",
                          nativeAssets.readsStarted,nativeAssets.readsPending,nativeAssets.readsFailed,nativeAssets.retainedCount(),nativeAssets.retainedHits,nativeAssets.retainedDrops);
            logLine(line);
        }
    }
#if defined(__3DS__)
    if(nativeLoader.on()){
        // Its models leave by their own rules. Here go the places of what is
        // not drawn, and the models that came from a bank with them.
        if(nativeAssets.instanceCount()>384||linearSpaceFree()<(4u<<20))noteEviction(nativeAssets.evictIdle(90),"idle");
        return;
    }
#endif
    const auto& s=nativeRenderer.statistics();const auto& l=nativeRenderer.limitsInUse();
    if(s.meshBytesBeforePacking>l.meshBytes/4*3||s.textureBytes>l.textureBytes/4*3||nativeAssets.residentAssets()>96||nativeAssets.instanceCount()>384)
        {nativeAssets.dropRetained();noteEviction(nativeAssets.evictIdle(90),"idle");}
}
bool beginFrame(){
    syncQueue();looksDrawn();invalidateCamera();
    if(!initialized||lifetimeFailure){lifecycleError=Error::protocol;return false;}
    releaseIdleModels();
    const bool okay=nativeDraw.beginExternalFrame(mainOutput);
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
    if(okay&&nativeAssets.trim.pending)nativeAssets.trimAfterCollection();
#endif
#if defined(__3DS__)
    if(okay)nativeLoader.pump(dusk::native::transitionHeld());
#endif
    if(okay)currentOutput=mainOutput;
    lifecycleError=nativeDraw.error();return okay;
}
bool endFrame(){syncQueue();invalidateCamera();if(!initialized||lifetimeFailure){lifecycleError=Error::protocol;return false;}const bool okay=nativeDraw.endExternalFrame();if(okay)currentOutput=nullptr;lifecycleError=nativeDraw.error();return okay;}
unsigned submittedParts(){return lastSubmitted;}
FrameCounters frameCounters(){
    const auto& s=nativeRenderer.statistics();
    return {s.triangles,s.fogDropped,s.intermediateRefused,s.frameDraws,
            unsigned(s.meshBytes),unsigned(s.textureBytes),omittedShapes,
            unsigned(nativeAssets.readsPending),deferredDraws,
#if defined(DUSK_GAME_DIAGNOSTICS)
            nativeAssets.banksOpened,nativeAssets.bankBytes,nativeAssets.bankPrepareUs,nativeAssets.bankUploadUs,
            s.videoImages,unsigned(s.videoBytes),s.videoRefused,s.videoMeshes,unsigned(s.videoMeshBytes),s.videoMeshRefused,
#endif
            };
}
bool frameActive(){return initialized&&nativeDraw.frameActive();}
unsigned pictureNumber(){return pictureCount;}
namespace {
// setShapeScissor: physical bounds the shapes drawn or queued next take
// instead of the camera's (owner thread).
bool shapeScissorSet{};std::array<std::uint16_t,4> shapeScissor{};
std::array<std::uint16_t,4> passScissor(){
    if(shapeScissorSet)return shapeScissor;
    return {std::uint16_t(camera.left),std::uint16_t(camera.top),std::uint16_t(camera.right),std::uint16_t(camera.bottom)};
}
}
bool setShapeScissor(const CameraRegion* region){
    shapeScissorSet=shapesClippedAway=false;
    nativeDraw.setSecondView(region!=nullptr);
    if(!region)return true;
    if(!initialized||!mainOutput||!hasCamera())return false;
    if(outsideCanvas(*region)){shapesClippedAway=true;return true;}
    const Matrix identity{Row{1,0,0,0},Row{0,1,0,0},Row{0,0,1,0},Row{0,0,0,1}};
    CameraProjection bounds;
    if(!prepareCamera(identity,*region,mainOutput->frameBuf.width,mainOutput->frameBuf.height,bounds))return false;
    // Within the camera's own scissor (GX's scissor replaced it; the game
    // clamps its rectangle to it).
    const unsigned l=std::max(bounds.left,camera.left),t=std::max(bounds.top,camera.top);
    const unsigned r=std::min(bounds.right,camera.right),b=std::min(bounds.bottom,camera.bottom);
    if(l>=r||t>=b){shapesClippedAway=true;return true;}
    shapeScissor={std::uint16_t(l),std::uint16_t(t),std::uint16_t(r),std::uint16_t(b)};
    shapeScissorSet=true;return true;
}
void setShapeCull(unsigned value){nativeDraw.setCullOverride(value);}
void setShapeAppearance(unsigned alpha,unsigned pattern){nativeDraw.setAppearance(alpha,pattern);}
void setShapeDeform(const DeformedArrays& arrays){nativeDraw.setDeformed(arrays);}
bool setShapeDissolve(const void* image,const float (*matrix)[4]){
    Dissolve cut;images::View view;
    // A padded image cannot repeat.
    if(image&&flatImage(image,view)&&!view.padded){
        // The native image's T points up: Q - T.
        for(unsigned c=0;c<4;++c){
            cut.rows[0][c]=settleFlat(matrix[0][c]);cut.rows[1][c]=settleFlat(matrix[2][c]-matrix[1][c]);cut.rows[2][c]=settleFlat(matrix[2][c]);
        }
        if(validProjection(cut.rows))cut.image=view.texture;
    }
    nativeDraw.setDissolve(cut);
    return bool(cut.image);
}
void setShapePixel(unsigned value){nativeDraw.setPixelOverride(value);}
std::uint8_t solidAlpha(const void* instance,unsigned shape){return nativeDraw.solidAlpha(instance,shape);}
bool target(void* output){
    lastSubmitted=0;assetError=GameAssetError::none;cameraFailure=false;
    if(!initialized||lifetimeFailure){lifecycleError=Error::protocol;return false;}
    if(output!=mainOutput)invalidateCamera(); // A fresh main publication may follow an offscreen pass.
    if(!nativeRenderer.target(static_cast<C3D_RenderTarget*>(output))){lifecycleError=nativeRenderer.error();return false;}
    currentOutput=static_cast<C3D_RenderTarget*>(output);
    const auto s=passScissor();
    const bool okay=!hasCamera()||nativeRenderer.scissor(s[0],s[1],s[2],s[3]);lifecycleError=nativeRenderer.error();return okay;
}
bool publishCamera(void* output,const Matrix& projection,const CameraRegion& region){
    invalidateCamera();
    if(!initialized||lifetimeFailure||!nativeDraw.frameActive()||!nativeDraw.onOwnerThread()||output!=mainOutput){cameraFailure=true;return false;}
    // Clear before preparing the new rows. A later notification must survive.
    cameraChanged.store(false,std::memory_order_relaxed);
    if(!prepareCamera(projection,region,mainOutput->frameBuf.width,mainOutput->frameBuf.height,camera)){cameraFailure=true;return false;}
    canvasWidth=region.canvasWidth;viewportWidth=region.width;
    cameraValid=true;cameraFailure=false;return true;
}
bool applyCamera(DrawUniforms& uniforms){
    if(!initialized||lifetimeFailure||!nativeDraw.frameActive()||!hasCamera()||currentOutput!=mainOutput)return false;
    uniforms.linearFog.canvasWidth=canvasWidth;uniforms.linearFog.viewportWidth=viewportWidth;
    uniforms.viewProjection=camera.rows;return true;
}
bool clear(unsigned char r,unsigned char g,unsigned char b,unsigned char a){
    if(!initialized||lifetimeFailure){lifecycleError=Error::protocol;return false;}
    const bool okay=nativeRenderer.clear((unsigned(r)<<24)|(unsigned(g)<<16)|(unsigned(b)<<8)|a,0);lifecycleError=nativeRenderer.error();return okay;
}
const void* refusedInstance{}; // owner thread, cold: the last instance whose direct draw failed
bool drawShape(const void* instance,unsigned shape){if(!initialized||lifetimeFailure){lifecycleError=Error::protocol;return false;}auto result=nativeDraw.draw(instance,shape);lastSubmitted=result.submitted;lifecycleError=result.error;if(!result)refusedInstance=instance;return bool(result);}
namespace {
char lastAssetFailure[512]{};
// What the last queued shape was found bound to. The next one of its model
// asks the same: only painting runs inside a queued pass, and forget() and
// every search for a binding end this.
struct Asked {
    const void* instance{};const SourceIdentity* source{};GameSourceProducer producer{};void* user{};unsigned inputs{},pass{};
    bool operator==(const Asked&)const=default;
};
Asked lastAsked{};
bool (*queuePush)(const void*,std::size_t){};
void (*queueSync)(){};
void (*queueBorrowed)(const void*,const void*){}; // The record pushed last reads this memory of the game's.
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
bool bindInQueue=true; // False: every new instance goes to the GPU's owner, as before (A/B "overlapsync").
#else
constexpr bool bindInQueue=true;
#endif
std::byte* queueRecord_{};
// Header plus 24 packed parameter slots at their largest; a shape with more
// parts takes several records. What is pushed is only the packed size.
constexpr std::size_t queueCapacity=sizeof(QueuedDraw)+maxQueuedSlots*packed::maxBytes+sizeof(DeformedArrays)+sizeof(Dissolve);
static_assert(sizeof(QueuedFlat)+sizeof(FlatUniforms)+particleBatchQuads*(sizeof(Vertex)*4+6*sizeof(std::uint16_t))+maxFlatParts*sizeof(FlatPart)<=queueCapacity);
std::uint32_t queuedPass{};bool queuedPassOpen{};
char queuedFailureText[512]{}; // Drawing side only.
// Draws left out of a picture: the log names the first and one in 600.
std::atomic<unsigned> leftOutDraws{};
std::atomic<unsigned> mendedShapes{}; // Shapes drawn with a joint as a point (drawMended).
bool named(unsigned count){return count<=8||count%600==0;}
bool queuedSpare{}; // Drawing side only: the picture can go without the draw runQueued refused.
// Notes that; true when the log will not name the draw either, so what is
// wrong with it need not be looked for.
bool quietly(bool spare){queuedSpare=spare;return spare&&!named(leftOutDraws.load(std::memory_order_relaxed)+1);}
bool refusedDraw(Error e){return e==Error::invalidAsset||e==Error::budget;}
// Of a model only the refusals met on the console: the producer's (3), an
// invalid asset with no code (0) and the numeric guard of a
// shape's parameters (100000 + check; met in one room: a palette
// with |position| 9.8e6). A missing binding, shape or budget stays fatal.
bool refusedShape(Error e,unsigned code){return e==Error::invalidAsset&&(code==0||code==3||code>=100000);}
unsigned queuedUniformsLine{}; // Drawing side only: contracts.cpp line of a refused foliage/cloud record.
QueueStatistics queueStats{};
void syncQueue(){if(queueSync)queueSync();}
void stampHead(QueuedHead& head){
    head.pass=queuedPass;head.scissored=1;
    head.scissor=passScissor();
}
// Models the game asked for that have no usable asset. The answer is kept:
// asking again costs an SD request (14 to 27 ms) and a drained draw queue,
// for every shape of every picture. A failed read is asked again after 64
// pictures and then after twice as many each time: a card that was away for a
// moment gives its model back, and a file that stays unreadable costs ten
// reads in an hour. A model that found no room in memory is asked for again
// after four pictures, when the models of a room that was left can go, then
// after twice as many each time and at most 64.
struct UnusableModel {std::uint64_t key{};unsigned pause{},askAt{};GameAssetError why{};};
std::array<UnusableModel,256> unusableModels{};unsigned unusableCount{}; // Full: the oldest gives its place.
unsigned modelRefusal{}; // refusedBeforeSubmit's answer to the last asset error.
std::uint64_t modelKey(const SourceIdentity& source){std::uint64_t key;std::memcpy(&key,source.sha256.data(),sizeof key);return key;}
UnusableModel* unusableModel(const SourceIdentity& source){
    const auto key=modelKey(source);
    for(unsigned i=0;i<std::min(unusableCount,unsigned(unusableModels.size()));++i)
        if(unusableModels[i].key==key)return &unusableModels[i];
    return nullptr;
}
// The last answer stands: refused without asking.
bool knownUnusable(const SourceIdentity& source){
    auto* known=unusableModelStops?nullptr:unusableModel(source);
    // Its reads failed, and then one did not: it is drawn now, not after the pause.
    if(known&&known->why==GameAssetError::io&&nativeLoader.has(source)){*known={};return false;}
    if(!known||pictureCount>=known->askAt)return false;
    assetError=known->why;lifecycleError=Error::invalidAsset;
    modelRefusal=0x1000u+unsigned(assetError);return true;
}
// No room for the model that was asked for last.
bool memoryFull(){
    const auto e=nativeAssets.error();const auto a=nativeAssets.admissionError();
    return e==GameAssetError::budget||e==GameAssetError::allocation||
           (e==GameAssetError::backend&&(a==Error::budget||a==Error::allocation));
}
// The model's own fault, not the engine's?
bool modelAtFault(){
    switch(assetError){
    case GameAssetError::identity:case GameAssetError::missing:case GameAssetError::io:
    case GameAssetError::pack:case GameAssetError::inputs:case GameAssetError::textureContext:return true;
    case GameAssetError::backend:return nativeAssets.admissionError()==Error::invalidAsset;
    default:return false;
    }
}
void noteUnusable(const SourceIdentity& source){
    modelRefusal=0;
    const bool full=memoryFull();
#if defined(DUSK_GAME_DIAGNOSTICS)
    // A route can be timed while a conversion is still open. A room that needs
    // more memory than there is stops it all the same.
    static bool asked=false;
    if(!asked){
        asked=true;
        if(auto* f=std::fopen("sdmc:/3ds/zeldatp/native-missing-skip.txt","rb")){std::fclose(f);unusableModelStops=false;}
    }
    if(full)return;
#endif
    if(unusableModelStops||!(full||modelAtFault()))return;
    modelRefusal=0x1000u+unsigned(assetError);
    auto* known=unusableModel(source);
    if(!known){
        known=&unusableModels[unusableCount++%unusableModels.size()];
        *known={modelKey(source)};
        if(logLine){
            char key[65]{};
            for(unsigned i=0;i<source.sha256.size();++i)std::snprintf(key+2*i,3,"%02x",source.sha256[i]);
            const char* reason=full?"without room in memory":
                               assetError==GameAssetError::missing?"missing":assetError==GameAssetError::io?"unreadable for now":
                               assetError==GameAssetError::identity?"without a source":"damaged or of another version";
            char line[160];
            std::snprintf(line,sizeof line,"Native model %s, its shapes are left out: %s\n",reason,key);
            logLine(line);
        }
    }
    known->why=assetError;
    known->pause=known->pause?known->pause*2:full?4:64;
    if(full)known->pause=std::min(known->pause,64u);
    known->askAt=full||assetError==GameAssetError::io?pictureCount+known->pause:~0u;
}
void noteAssetFailure(unsigned shape,const SourceIdentity& identity){
    assetError=nativeAssets.error();lifecycleError=Error::invalidAsset;
    if(assetError==GameAssetError::missing||assetError==GameAssetError::inputs||
       assetError==GameAssetError::backend||assetError==GameAssetError::budget){
        char key[65]{};
        constexpr char hex[]="0123456789abcdef";
        for(unsigned i=0;i<identity.sha256.size();++i){
            key[2*i]=hex[identity.sha256[i]>>4];key[2*i+1]=hex[identity.sha256[i]&15];
        }
        const auto& stats=nativeRenderer.statistics();
        const char* reason="Model refused";
        if(assetError==GameAssetError::missing)reason="Missing model";
        else if(assetError==GameAssetError::inputs)reason="Missing inputs";
        else if(assetError==GameAssetError::budget)reason="Asset limit";
        else switch(nativeAssets.admissionError()){
            case Error::budget:reason=nativeRenderer.resourceFailure();break;
            case Error::invalidAsset:{static char text[32];std::snprintf(text,sizeof text,"Invalid data (model.cpp:%u)",modelInvalidLine);reason=text;break;}
            case Error::allocation:reason="Allocation";break;
            case Error::protocol:reason="Protocol";break;
            default:break;
        }
        std::snprintf(lastAssetFailure,sizeof(lastAssetFailure),
                      "%s shape %u\n%s.dna\nPICA %llu tri %llu proj %llu fog %llu\nKB %u mesh %u tex, assets %u",
                      reason,shape,key,static_cast<unsigned long long>(stats.draws),
                      static_cast<unsigned long long>(stats.triangles),
                      static_cast<unsigned long long>(stats.projectiveDraws),
                      static_cast<unsigned long long>(stats.fogPasses),
                      unsigned(stats.meshBytes/1024),unsigned(stats.textureBytes/1024),nativeAssets.residentAssets());
    }
    noteUnusable(identity);
}

// A retry after releasing an idle or recycled binding may start a reader
// request just like the initial bind. Its request has already incremented
// readsPending. Keep the same pending result and never submit old geometry.
bool waitingAfterRetry(unsigned shape,const SourceIdentity& source,bool recycled){
    if(!nativeAssets.readPending()||nativeAssets.error()!=GameAssetError::none||lifetimeFailure)return false;
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(logLine){
        char line[144];
        std::snprintf(line,sizeof line,"DLRETRY %u %s %u %02x%02x%02x%02x%02x%02x%02x%02x pending\n",
                      pictureCount,recycled?"recycled":"budget",shape,
                      source.sha256[0],source.sha256[1],source.sha256[2],source.sha256[3],
                      source.sha256[4],source.sha256[5],source.sha256[6],source.sha256[7]);
        logLine(line);
    }
#else
    (void)shape;(void)source;(void)recycled;
#endif
    assetError=GameAssetError::none;
    lifecycleError=Error::none;
    return true;
}
}
bool drawSourceShape(const void* instance,unsigned shape,const SourceIdentity& identity,GameSourceProducer producer,void* user,unsigned inputs){
    lastSubmitted=0;assetError=GameAssetError::none;
    if(!initialized||lifetimeFailure){lifecycleError=Error::protocol;return false;}
    if(!hasCamera()||currentOutput!=mainOutput){cameraFailure=true;lifecycleError=Error::invalidAsset;return false;}
    cameraFailure=false;
    if(unusableCount&&!nativeAssets.bound(instance)&&knownUnusable(identity))return false;
    static constexpr FogParameters live{.perDraw=true};
    const auto untried=nativeAssets.memoryRefusals;
    if(!nativeAssets.bind(instance,identity,producer,user,inputs,(inputs&fogInput)?&live:nullptr)){
        // Its .dna is being read on the reader thread: drawn from a later picture.
        if(nativeAssets.readPending()){assetError=GameAssetError::none;lifecycleError=Error::none;return true;}
        // Game heaps free without destructors: a bound address can come back
        // as another model. Forget the stale binding and bind once more.
        const bool stale=nativeAssets.error()==GameAssetError::identity&&nativeAssets.bound(instance);
        // A full budget: release every model not drawn in the last two
        // pictures and bind once more (slots come back at once; mesh and
        // image memory after the next completed frame, so a model that still
        // does not fit is left out of this one picture only).
        // Linear or heap memory refused (Allocation) counts as full too: the
        // released models' memory also only comes back at the next picture.
        const bool full=!stale&&memoryFull();
        unsigned released=0;
        if(full){
            syncQueue();released=nativeAssets.dropRetained()+nativeAssets.evictIdle(2)+nativeLoader.leave();noteEviction(released,"full budget");
            // Memory released earlier in this picture also comes back at the next one.
            if(released)fullReleasePicture=pictureCount;else if(fullReleasePicture==pictureCount)released=1;
            // Refused unread, after another model found no room: it may have some, and is tried in the next picture.
            else if(nativeAssets.memoryRefusals!=untried)released=1;
            // Every model is in use: better a face at rest than a model missing.
            else if(nativeAssets.sparePatterns()){
                released=1;fullReleasePicture=pictureCount;
                if(logLine)logLine("Native assets: memory full with every model in use, texture patterns without room stay at rest\n");
            }
        }
        if(full&&released&&!nativeAssets.bind(instance,identity,producer,user,inputs,(inputs&fogInput)?&live:nullptr)&&memoryFull()){
            ++deferredDraws;
            static unsigned loggedPicture=~0u,loggedPictures;
            if(logLine&&loggedPicture!=pictureCount&&loggedPictures<32){
                loggedPicture=pictureCount;++loggedPictures;char line[160];
                std::snprintf(line,sizeof line,"Native assets: memory full, draws deferred to the next picture (%u deferred, %u loads refused before reading, in all)\n",
                              deferredDraws,nativeAssets.memoryRefusals);logLine(line);
            }
            assetError=GameAssetError::none;lifecycleError=Error::none;return true;
        }
        if(full&&released&&waitingAfterRetry(shape,identity,false))return true;
        if(full&&released&&logLine&&!nativeAssets.bound(instance)){
            char line[128];std::snprintf(line,sizeof line,"Native assets: bind after release refused (asset error %d, admission %d)\n",
                                         int(nativeAssets.error()),int(nativeAssets.admissionError()));logLine(line);
        }
        if(full&&released&&nativeAssets.bound(instance))return drawShape(instance,shape);
        if(!stale||(forget(instance),lifetimeFailure)||
           !nativeAssets.bind(instance,identity,producer,user,inputs,(inputs&fogInput)?&live:nullptr)){
            if(stale&&waitingAfterRetry(shape,identity,true))return true;
            noteAssetFailure(shape,identity);
            return false;
        }
    }
    const auto fallbacks=GameAssets::snapshotFallbacks;
    const bool drawn=drawShape(instance,shape);
    if(GameAssets::snapshotFallbacks!=fallbacks&&logLine){
        static unsigned loggedReasons;
        const unsigned bit=1u<<(GameAssets::lastSnapshotFallback&31);
        if(!(loggedReasons&bit)){
            loggedReasons|=bit;char line[192];
            std::snprintf(line,sizeof line,"Native frame-copy layer deferred (reason %u: 1 motion, 2 normal source, 3 UV source, 4 no snapshot yet), model %02x%02x%02x%02x%02x%02x%02x%02x\n",
                          GameAssets::lastSnapshotFallback,identity.sha256[0],identity.sha256[1],identity.sha256[2],identity.sha256[3],
                          identity.sha256[4],identity.sha256[5],identity.sha256[6],identity.sha256[7]);
            logLine(line);
        }
    }
    return drawn;
}
void forget(const void* instance){
    if(!initialized)return;
    // A queued record names the model, not the instance: only the model's
    // unloading waits for the queue (beforeUnload), and memory of the instance
    // that a record reads is the queue's to know (setDrawQueue `borrowed`).
    lastAsked={};
    if(!nativeAssets.forget(instance)||!nativeDraw.forget(instance))lifetimeFailure=true;
}
void syncQueued(){syncQueue();}
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
void setBindInQueue(bool on){bindInQueue=on;}
#endif
void setDrawQueue(bool (*push)(const void*,std::size_t),void (*sync)(),void (*borrowed)(const void*,const void*)){
    if(push&&!queueRecord_)queueRecord_=static_cast<std::byte*>(std::malloc(queueCapacity));
    queuePush=queueRecord_?push:nullptr;queueSync=sync;queueBorrowed=borrowed;queuedPassOpen=false;
    nativeAssets.beforeUnload=sync;
}
bool beginQueuedPass(void* output){
    queuedPassOpen=false;
    if(!queuePush||!initialized||lifetimeFailure||!output||output!=mainOutput||!nativeDraw.frameActive())return false;
    // What game::target records for the owner thread, without the renderer
    // (the drawing side sets the target when it reaches the first record).
    lastSubmitted=0;assetError=GameAssetError::none;cameraFailure=false;
    currentOutput=mainOutput;
    if(!hasCamera())return false;
    if(!++queuedPass)++queuedPass;
    queuedPassOpen=true;return true;
}
void endQueuedPass(){queuedPassOpen=false;}
bool queuing(){return queuedPassOpen&&queuePush&&initialized&&!lifetimeFailure;}
bool queueRecord(QueuedKind kind,const void* body,std::size_t bodyBytes,const DrawUniforms& u){
    // The head, the packed parameters (self-sized), then the body.
    const std::size_t bodyWords=(bodyBytes+3)/4*4;
    if(!queuing()||!body||sizeof(QueuedHead)+packed::maxBytes+bodyWords>queueCapacity||!hasCamera()||currentOutput!=mainOutput){lifecycleError=Error::protocol;return false;}
    QueuedHead head;head.kind=kind;stampHead(head);
    std::memcpy(queueRecord_,&head,sizeof head);
    const std::size_t parameters=packed::pack(u,queueRecord_+sizeof head,packed::maxBytes);
    if(!parameters){lifecycleError=Error::protocol;return false;}
    std::byte* at=queueRecord_+sizeof head+parameters;
    std::memset(at,0,bodyWords);std::memcpy(at,body,bodyBytes);
    const std::size_t bytes=sizeof head+parameters+bodyWords;
    if(queuePush(queueRecord_,bytes)){++queueStats.queued;lifecycleError=Error::none;return true;}
    // Not taken: drawn here, after everything queued.
    ++queueStats.refusedPush;syncQueue();
    if(runQueued(queueRecord_,bytes,currentOutput)){lifecycleError=Error::protocol;return false;}
    lifecycleError=Error::none;return true;
}
void refusedQueuedPass(){queuedPassOpen=false;++queueStats.refusedPasses;}
const QueueStatistics& queueStatistics(){return queueStats;}
namespace {
// What no pixel of the picture can show is not recorded: a record costs this
// thread about 34 us, the drawing side 40 and the PICA its vertices. True:
// that is the whole shape. Else `hidden` holds its parts to leave out and
// `others`, the rest of an instance batch, moves to `shown` without the models
// to leave out. A batch draws whole models, the first of them always: it
// carries the material.
bool outOfView(const void* instance,unsigned shape,const ShapePose& pose,std::span<const void* const>& others,
               std::array<const void*,64>& shown,unseen::Pieces& hidden){
    const bool casting=nativeDraw.casting(); // Recorded for its shadow.
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
    if(!unseen::trial.mode)return false;
#else
    if(casting)return false;
#endif
    if(others.size()>shown.size())return false;
    const auto eye=dusk::native::stereo::eye();
    const auto sides=dusk::native::stereo::frameActive()?unseen::Sides(camera.rows,eye.separation,eye.convergence):unseen::Sides(camera.rows);
    bool none=nativeDraw.outOfView(instance,shape,instance,pose,sides,hidden);
    unsigned count=0;
    for(const void* other:others){
        unseen::Pieces all;
        if(!nativeDraw.outOfView(instance,shape,other,pose,sides,all)){shown[count++]=other;continue;}
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
        unseen::trial.leftOut(all);
        if(unseen::trial.mode==2)nativeDraw.checkHidden(instance,shape,other,sides,all);
#endif
    }
    others={shown.data(),count};
    if(count){hidden={};none=false;}
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
    unseen::trial.shape(hidden,none,casting);
    if(casting)hidden={};
    else if(unseen::trial.mode==2)nativeDraw.checkHidden(instance,shape,instance,sides,hidden);
#endif
    return none&&!casting;
}
}
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
BoundOnce boundOnce;
#endif
Queued queueSourceShape(const void* instance,unsigned shape,const SourceIdentity& identity,GameSourceProducer producer,void* user,unsigned inputs,
                        std::span<const void* const> others,const ShapePose* pose){
    lastSubmitted=0;assetError=GameAssetError::none;
    if(!queuedPassOpen||!queuePush||!initialized||lifetimeFailure||!hasCamera()||currentOutput!=mainOutput){++queueStats.noPass;return Queued::direct;}
    const Asked asked{instance,&identity,producer,user,inputs,queuedPass};
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
    const bool known=boundOnce.on&&asked==lastAsked;
    ++boundOnce.shapes;boundOnce.known+=known;
#else
    const bool known=asked==lastAsked;
#endif
    if(known)return queueShape(instance,shape,others,pose);
    lastAsked={};
    static constexpr FogParameters live{.perDraw=true};
    const FogParameters* const fog=(inputs&fogInput)?&live:nullptr;
    // Its model is here: another instance is bound to it without the GPU.
    const auto here=[&]{return bindInQueue&&nativeAssets.loaded(identity,inputs,fog);};
    if(!nativeAssets.bound(instance)){
        if(knownUnusable(identity))return Queued::failed;
        // Still on its way: nothing to draw, and nothing to stop the queue for.
        if(nativeLoader.leftOut(identity)){++nativeAssets.readsPending;lifecycleError=Error::none;return Queued::queued;}
        // Admission creates GPU resources: only with the GPU (direct path).
        if(!here()){++queueStats.notBound;return Queued::direct;}
        ++queueStats.boundHere;
    }
    if(!nativeAssets.bind(instance,identity,producer,user,inputs,fog)){
        // A stale binding: game heaps free without destructors, and a bound
        // address comes back as another model's. Forgotten and bound again
        // here when that model is here, else by drawSourceShape with the GPU.
        bool again=false;
        if(nativeAssets.error()==GameAssetError::identity&&here()){
            forget(instance);
            if(lifetimeFailure){lifecycleError=Error::protocol;return Queued::failed;}
            again=nativeAssets.bind(instance,identity,producer,user,inputs,fog);
            if(again)++queueStats.boundHere;
        }
        if(!again){
            // Stale, or no place for one more instance: drawSourceShape makes room and binds it.
            if(nativeAssets.error()==GameAssetError::identity||memoryFull()){++queueStats.notBound;return Queued::direct;}
            noteAssetFailure(shape,identity);
            return Queued::failed;
        }
    }
    lastAsked=asked;
    return queueShape(instance,shape,others,pose);
}
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
PlainRecords plainRecords;
static unsigned plainMode(){return plainRecords.mode;}
#else
static constexpr unsigned plainMode(){return 1;}
#endif
Queued queueShape(const void* instance,unsigned shape,std::span<const void* const> others,const ShapePose* pose){
    lastSubmitted=0;
    if(!queuedPassOpen||!queuePush||!initialized||lifetimeFailure||!hasCamera()||currentOutput!=mainOutput){++queueStats.noPass;return Queued::direct;}
    unseen::Pieces hidden;std::array<const void*,64> shown;
    {
        DUSK_PAINT_SPAN(span,unseen);
        if(pose&&outOfView(instance,shape,*pose,others,shown,hidden)){lifecycleError=Error::none;return Queued::queued;}
    }
    unsigned cursor=0,parts=0;bool more=true,local=false;
    while(more){
        const unsigned from=cursor;copyWanted=false;
        std::size_t bytes=0;
        std::byte* record=queueRecord_;
#if defined(__3DS__)
        const bool candidate=!local&&drawInPlace&&queuePush==dusk::native::queueNativeDrawRecord;
        if(candidate)dusk::native::claimNativeDrawFront();
        dusk::native::drawqueue::Queue::Draft draft(dusk::native::drawqueue::queue(),candidate?queueCapacity:0);
        if(draft.data())record=draft.data();
#endif
        const auto plainAt=[&](std::byte* at){
            DUSK_PAINT_SPAN(span,prepare);
            return nativeDraw.preparePlain(instance,shape,at,queueCapacity,*pose,{&camera.rows,canvasWidth,viewportWidth,queuedPass},others,hidden);
        };
        const bool whole=pose&&!cursor;
        if(whole&&plainMode()==1)bytes=plainAt(record);
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
        ++plainRecords.records;plainRecords.plain+=bytes!=0;
#endif
        if(bytes)more=false;
        else{
            GameDraw::Prepared prepared;
            {DUSK_PAINT_SPAN(span,prepare);prepared=nativeDraw.prepareQueued(instance,shape,record,queueCapacity,bytes,cursor,more,others,&hidden);}
            switch(prepared){
            case GameDraw::Prepared::direct:++queueStats.tooLarge;return Queued::direct;
            case GameDraw::Prepared::failed:lastSubmitted=parts;lifecycleError=nativeDraw.error();return Queued::failed;
            case GameDraw::Prepared::ready:break;
            }
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
            // The local record is free while this one is written in the ring.
            if(whole&&plainMode()==2&&record!=queueRecord_)if(const auto plain=plainAt(queueRecord_)){
                ++plainRecords.verified;
                plainRecords.different+=more||plain!=bytes||std::memcmp(record,queueRecord_,bytes);
            }
#endif
        }
        if(copyWanted&&!local){
            // The first reader of a copy this picture left out: the copy goes
            // before it and the record is made again, with the part that waited.
#if defined(__3DS__)
            draft.cancel();
#endif
            takeLeftOut();cursor=from;more=true;
            continue;
        }
        QueuedHead head;std::memcpy(&head,record,sizeof head);
        stampHead(head);
        std::memcpy(record,&head,sizeof head);
        const auto byteAt=[record](std::size_t at){return std::to_integer<unsigned>(record[at]);};
        const unsigned drawnParts=byteAt(offsetof(QueuedDraw,parts))*(1u+byteAt(offsetof(QueuedDraw,copies)));
        bool pushed=local;
        if(!local){
            DUSK_PAINT_SPAN(span,push);
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
            if(drawDraft.requested){++drawDraft.ready;drawDraft.volume+=bytes;}
#endif
#if defined(__3DS__)
            if(draft.data()){
                pushed=draft.commit(bytes);
#if defined(DUSK_GAME_DIAGNOSTICS)
                if(pushed){++drawDraft.direct;drawDraft.saved+=bytes;}
                else ++drawDraft.failed;
#endif
                if(!pushed){
                    // A source may have invalidated the pass while filling
                    // an unpublished record. Keep the original local path.
                    std::memcpy(queueRecord_,record,bytes);
                    draft.cancel();
                }
            }else
#endif
            {
                pushed=queuePush(queueRecord_,bytes);
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
                if(drawDraft.requested){
                    if(pushed)++drawDraft.copied;
                    else ++drawDraft.failed;
                }
#endif
            }
        }
        if(!pushed){
            if(!parts){++queueStats.refusedPush;return Queued::direct;}
            // Part of the shape is queued: the rest is drawn here, after
            // everything queued (this thread holds the GPU then).
            ++queueStats.refusedPush;syncQueue();local=true;
        }
        if(local){
            if(runQueued(queueRecord_,bytes,currentOutput)){lifecycleError=Error::protocol;lastSubmitted=parts;return Queued::failed;}
        }else{
            ++queueStats.queued;
            if(const auto& lent=nativeDraw.borrowed();queueBorrowed&&lent.to)
                queueBorrowed(reinterpret_cast<const void*>(lent.from),reinterpret_cast<const void*>(lent.to));
        }
        parts+=drawnParts;
    }
    lastSubmitted=parts;lifecycleError=Error::none;return Queued::queued;
}
namespace {
void (*flatSync)(){};void (*flatDrewHere)(){};void* (*flatTarget)(){};
FlatStatistics flatStats{};
constexpr std::uint32_t flatPass=flatQueuedPass; // flat records keep the target of their predecessor
}
namespace {
struct QueuedCasters {QueuedHead head{};std::array<ShadowTile,8> tiles{};std::uint32_t count{},fast{};};
}
// A/B switch (developer_script.cpp, shadow-replay-off.txt): no caster is
// remembered or replayed; set once at startup before the first frame.
bool shadowReplayOn=true;
void setShadowReplay(bool on){shadowReplayOn=on;}
// A/B switches (caster-fast-off.txt, caster-fast-late.txt): the record
// carries the choice, so the drawing side reads nothing the game thread writes.
bool casterFastOn=true;unsigned casterFastLate{};
void setCasterFastPath(bool on){casterFastOn=on;}
void setCasterFastLate(unsigned records){casterFastOn=false;casterFastLate=records;}
void setShadowCaster(unsigned slot){nativeDraw.setCaster(shadowReplayOn?slot:0);}
TextureHandle shadowImage(){return shadowTarget?shadowTexture:TextureHandle{};}
void takeShadowStatistics(unsigned& remembered,unsigned& drawn,unsigned& overflow,unsigned long long& replayTicks,unsigned& replayCore,
                          unsigned& indices,unsigned& whole,unsigned& lost){
    const auto s=nativeRenderer.takeCasterStatistics();remembered=s.remembered;drawn=s.drawn;overflow=s.overflow;replayTicks=s.replayTicks;replayCore=s.replayCore;
    indices=s.indices;whole=s.whole;lost=s.lost;
}
WarpStatistics takeWarpStatistics(){const auto s=nativeRenderer.takeWarpStatistics();return {s.draws,s.vertices,s.refused};}
#if defined(DUSK_GAME_DIAGNOSTICS)
MeshPlaceReport meshPlaceReport(){
    const auto& s=nativeRenderer.statistics();
    MeshPlaceReport out{s.videoMeshes,unsigned(s.videoMeshBytes>>10),s.videoMeshRefused,{}};
    for(unsigned n=0;n<out.held.size();++n){
        const auto share=shareOf(nativeRenderer.chosenMeshes(),std::size_t(out.sizes[n])<<10);
        out.held[n]={unsigned(100*share.vertices+.5f),unsigned(100*share.lists+.5f)};
    }
    return out;
}
#endif
DeformStatistics takeDeformStatistics(){const auto s=nativeRenderer.takeDeformStatistics();return {s.draws,s.vertices,s.atRest};}
SignedStatistics takeSignedStatistics(){const auto s=nativeRenderer.takeSignedStatistics();return {s.stages,s.kept};}
PatternStatistics takePatternStatistics(){const auto s=nativeRenderer.takePatternStatistics();return {s.draws,s.atRest};}
DirectStatistics takeDirectStatistics(){
    static_assert(direct::groups==6);
    const auto s=nativeRenderer.takeDirectStatistics();DirectStatistics out{};
    for(unsigned g=0;g<direct::groups;++g){out.words[g]=s.words[g];out.full[g]=s.full[g];out.delta[g]=s.delta[g];}
    out.draws=s.draws;out.flushes=s.flushes;out.fallbacks=s.fallbacks;out.matrixRows=s.matrixRows;out.recordBytes=s.recordBytes;out.largeDraws=s.largeDraws;out.on=s.on;return out;
}
bool drawShadowCasters(std::span<const ShadowTile> tiles){
    nativeDraw.setCaster(0);
    if(!shadowReplayOn)return false;
    if(!initialized||lifetimeFailure||!shadowTarget||!nativeDraw.frameActive()||tiles.size()>QueuedCasters{}.tiles.size())return false;
    QueuedCasters record;record.head.kind=QueuedKind::casters;record.head.pass=flatPass;
    record.count=std::uint32_t(tiles.size());std::copy(tiles.begin(),tiles.end(),record.tiles.begin());
    if(casterFastLate&&--casterFastLate==0)casterFastOn=true;
    record.fast=casterFastOn?1u:0u;
    if(queuePush&&queuePush(&record,sizeof record))return true;
    // Drawn here: everything queued first, then this thread holds the GPU.
    if(queueSync)queueSync();else if(flatSync)flatSync();
    void* output=flatTarget?flatTarget():currentOutput;
    const char* why=runQueued(&record,sizeof record,output);
    if(flatDrewHere)flatDrewHere();
    return !why;
}
namespace {
struct QueuedSnapshot {QueuedHead head{};std::array<Vertex,16> v{};std::array<std::uint16_t,24> ix{};std::uint32_t quads{};
    snapshot::Layout drawn{};
};
}
SnapshotStatistics snapshotStatistics(){return snapshotStats;}
bool sceneSnapshotScale(float& scaleU,float& scaleV){
    if(!initialized||lifetimeFailure||!snapshotTarget)return false;
    countCopyRead();
    if(!snapshotReady){copyWanted=pendingPicture==pictureCount;return false;}
    scaleU=snapshotWidth*snapshotScale.x/snapshotTextureWidth;scaleV=snapshotHeight*snapshotScale.y/snapshotTextureHeight;
    return true;
}
bool isSnapshot(const void* identity){return identity&&identity==snapshotIdentity;}
bool takeSnapshot(const void* identity,const SnapshotCopy& c,bool immediate){
    const auto refuse=[]{++snapshotStats.refused;return false;};
    if(!frameToCopy())return refuse();
    if(!identity||!c.width||!c.height||c.width>c.imageWidth||c.firstRow+c.height>c.imageHeight||c.imageWidth>snapshotTextureWidth||c.imageHeight>snapshotTextureHeight||
       !(c.canvasWidth>0)||!(c.canvasHeight>0)||!(c.sourceWidth>0)||!(c.sourceHeight>0))return refuse();
    if(snapshotIdentity&&snapshotIdentity!=identity)return refuse(); // One copy image.
    snapshotIdentity=identity;
    pendingPicture=~0u;lastCopy=nullptr;
    if(!immediate){
        if(copiesPicture!=pictureCount){copiesPicture=pictureCount;copiesAsked=0;}
        lastCopy=&copyReads[std::min<std::size_t>(copiesAsked++,copyReads.size()-1)];
        ++lastCopy->asked;
        if(!lastCopy->read||lastCopy->asked-lastCopy->readAt>30){
            pendingSnapshot=c;pendingPicture=pictureCount;
            snapshotReady=false;++snapshotStats.skipped;return false;
        }
    }
    return copyFrame(c);
}
namespace {
bool frameToCopy(){return initialized&&!lifetimeFailure&&snapshotTarget&&nativeDraw.frameActive()&&mainOutput&&currentOutput==mainOutput;}
// The first reader of a copy that this picture asked for and left out.
bool takeLeftOut(){
    if(pendingPicture!=pictureCount)return false;
    pendingPicture=~0u;
    if(!frameToCopy()||!copyFrame(pendingSnapshot))return false;
    --snapshotStats.skipped;return true;
}
bool copyFrame(const SnapshotCopy& c){
    const auto refuse=[]{++snapshotStats.refused;return false;};
    const auto& fb=mainOutput->frameBuf;
    if(fb.width!=240||fb.height!=400)return refuse();
    QueuedSnapshot record;record.head.kind=QueuedKind::snapshot;record.head.pass=flatPass;
    // Destination texel corner (ci,cj) samples the source point of texel
    // coordinates (si,sj): GX row j at t=1 from the top (row 0), the
    // portrait colour buffer (memory row = screen x, column = 240 - screen y),
    // as the translator's GPU copy (gx_pica.cpp gpuCaptureCopy, orientation 0).
    const float tw=float(snapshotTextureWidth),th=float(snapshotTextureHeight);
    // Preserve partial and letterboxed copies. Keep the logical dimensions
    // for texture clients while covering the LCD footprint in storage.
    auto scale=snapshot::layout(c.imageWidth,c.imageHeight);
    const bool smaller=snapshot::wanted!=snapshot::Size::lcd&&lastCopy==copyReads.data()&&scale.x==snapshot::scaleX;
    if(smaller)scale=snapshot::smaller(snapshot::wanted);
    scale.classic=dusk::native::presentation::classic;
    record.drawn=scale;
    const float dw=c.width*scale.x,dh=c.height*scale.y,row0=c.firstRow*scale.y;
    const float right=snapshot::end(c.imageWidth,scale.x,snapshotTextureWidth),bottom=snapshot::end(c.imageHeight,scale.y,snapshotTextureHeight);
    unsigned quad=0;
    auto corner=[&](Vertex& v,float ci,float cj,float si,float sj){
        v={};
        v.position={ci/tw*2-1,(1-cj/th)*2-1,-0.5f};
        const float lx=c.left+si*c.sourceWidth/dw,ly=c.top+sj*c.sourceHeight/dh;
        const float px=snapshot::sourceX(lx,c.canvasWidth,scale.classic),py=ly*240.f/c.canvasHeight;
        v.uv[0]={(240.f-py)/256.f,1-px/512.f};
    };
    auto rectangle=[&](float c0,float r0,float c1,float r1){
        const float cs[4]{c0,c1,c1,c0},rs[4]{r0,r0,r1,r1};
        for(unsigned k=0;k<4;++k){
            // Past the copy: the centre of its last column or row (GX clamps there).
            const float si=c0>=dw?dw-0.5f:cs[k],sj=r0>=row0+dh?dh-0.5f:(r1<=row0?0.5f:rs[k]-row0);
            corner(record.v[quad*4+k],cs[k],rs[k],si,sj);
        }
        const auto first=std::uint16_t(quad*4);
        const std::uint16_t ix[6]{first,std::uint16_t(first+1),std::uint16_t(first+2),first,std::uint16_t(first+2),std::uint16_t(first+3)};
        std::copy(ix,ix+6,record.ix.begin()+quad*6);++quad;
    };
    rectangle(0,row0,dw,row0+dh);
    if(dw<right)rectangle(dw,row0,right,row0+dh);
    if(row0+dh<bottom)rectangle(0,row0+dh,dw,bottom);
    if(dw<right&&row0+dh<bottom)rectangle(dw,row0+dh,right,bottom);
    record.quads=quad;
    if(!queuePush||!queuePush(&record,sizeof record)){
        if(queueSync)queueSync();else if(flatSync)flatSync();
        void* output=flatTarget?flatTarget():currentOutput;
        const char* why=runQueued(&record,sizeof record,output);
        if(flatDrewHere)flatDrewHere();
        if(why)return refuse();
    }
    snapshotWidth=std::uint16_t(c.imageWidth);snapshotHeight=std::uint16_t(c.imageHeight);snapshotScale=scale;
    snapshotReady=true;++snapshotStats.taken;
#if defined(DUSK_GAME_DIAGNOSTICS)
    ++(smaller?snapshot::smallerCopies:snapshot::fullCopies);
#endif
    return true;
}
}
// Before a cache miss changes what a queued draw may still name (an image
// whose bytes changed, the slot of a look this picture asked for): the queue
// is drained first.
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
// Diagnostic builds: the drains and their ticks (flatDrainCounts, takeFlatNews).
// Owner thread.
namespace {unsigned flatDrains{},flatDrainsLeft{};unsigned long long flatDrainTicks{};}
void flatDrainCounts(unsigned& drains,unsigned long long& ticks){drains=flatDrains;ticks=flatDrainTicks;}
void flatDrain(){
    const auto& queue=dusk::native::drawqueue::queue().counters();const auto taken=queue.takeovers;
    const auto start=dusk::native::gxProfileTick();
    if(queueSync)queueSync();else if(flatSync)flatSync();
    ++flatDrains;flatDrainsLeft+=queue.takeovers!=taken;flatDrainTicks+=dusk::native::gxProfileTick()-start;
}
FlatNews takeFlatNews(){
    static FlatNews before{};
    const auto s=sourceStatistics();
    const auto i=images::statistics();
    const FlatNews now{unsigned(s.compiles),unsigned(s.evicted),unsigned(s.waited),s.resident,
                       unsigned(i.made),unsigned(i.waited),unsigned(i.beside),flatDrains,flatDrainsLeft,flatDrainTicks};
    FlatNews news=now;
    news.looks-=before.looks;news.looksReplaced-=before.looksReplaced;news.looksWaited-=before.looksWaited;
    news.images-=before.images;news.imagesWaited-=before.imagesWaited;news.imagesRefused-=before.imagesRefused;
    news.drains-=before.drains;news.drainsLeft-=before.drainsLeft;news.drainTicks-=before.drainTicks;
    before=now;return news;
}
#else
void flatDrain(){if(queueSync)queueSync();else if(flatSync)flatSync();}
#endif
void setFlatHooks(void (*sync)(),void (*drewHere)(),void* (*target)()){flatSync=sync;flatDrewHere=drewHere;flatTarget=target;}
void resumeQueued(){nativeDraw.resumeQueued();}
bool compileFlatLook(const SourceCombiner& c,const SourcePixel& p,CompiledSource& out,MaterialParameters& parameters,SourceError* e){
    if(!initialized||lifetimeFailure){if(e)*e=SourceError::backend;return false;}
    NativeProgram n;std::array<std::uint8_t,3> maps{},coordinates{};LookKey key;
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
    if(recall.mode!=1&&recallLook(nativeRenderer,c,p,out)){
        lookParameters(c,parameters);
        if(recall.mode==2){
            CompiledSource again;MaterialParameters values;
            const bool same=lookProgram(c,p,n,values,maps,coordinates)&&compileNative(nativeRenderer,n,p,again,nullptr,flatDrain)&&
                again.material.value==out.material.value&&out.maps==maps&&out.coordinates==coordinates&&again.units==out.units&&
                again.rasterRead==out.rasterRead&&again.nothing==out.nothing;
            ++recall.looks;recall.different+=!same;
        }
        return true;
    }
#else
    if(recallLook(nativeRenderer,c,p,out)){lookParameters(c,parameters);return true;}
#endif
    if(!lookProgram(c,p,n,parameters,maps,coordinates,&key)){
        if(e)*e=SourceError::combiner;
        // Each missing look once (the first 64): its key, for native_look_shapes.py.
        static std::array<std::uint32_t,64> reported{};static unsigned reportedCount=0;
        const std::uint32_t id=key.size?key.hash:0;
        if(logLine&&reportedCount<reported.size()&&std::find(reported.begin(),reported.begin()+reportedCount,id)==reported.begin()+reportedCount){
            reported[reportedCount++]=id;
            char line[2*maxLookKeyBytes+64];
            int at=key.size?std::snprintf(line,sizeof line,"Native look missing: ")
                           :std::snprintf(line,sizeof line,"Native look without a key (stage count %u)\n",unsigned(c.stageCount));
            for(unsigned i=0;key.size&&i<key.size&&at+3<int(sizeof line);++i)at+=std::snprintf(line+at,sizeof line-at,"%02x",key.bytes[i]);
            if(key.size&&at+2<int(sizeof line)){line[at++]='\n';line[at]=0;}
            logLine(line);
        }
        return false;
    }
    if(!compileNative(nativeRenderer,n,p,out,e,flatDrain))return false;
    out.maps=maps;out.coordinates=coordinates;
    rememberLook(c,p,out);
    return true;
}
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
void setFlatRecall(unsigned mode){recall.mode=mode;}
void takeFlatRecall(unsigned& looks,unsigned& images,unsigned& different){
    looks=recall.looks;images=recall.images;different=recall.different;
    recall={recall.mode,0,0,0};
}
#endif
bool compileFlatNative(const NativeProgram& n,const SourcePixel& p,CompiledSource& out,SourceError* e){
    if(!initialized||lifetimeFailure){if(e)*e=SourceError::backend;return false;}
    return compileNative(nativeRenderer,n,p,out,e,flatDrain);
}
bool flatRawImage(const void* texels,unsigned format,unsigned width,unsigned height,images::View& out,bool mutablePixels,
                  const images::Palette* palette){
    if(!initialized||lifetimeFailure)return false;
    return images::acquireRaw(nativeRenderer,texels,format,width,height,out,mutablePixels,flatDrain,palette);
}
namespace {
// CPU-painted images (writeFlatIndexedImage): owner thread only, like the
// image cache. Each is one linear RGBA8 texture rewritten in place.
// head: the identity's 32 header bytes when painted. A different header at
// that address (freed and reused for another image) is not this painting.
struct PaintedImage {const void* identity{};TextureHandle texture{};std::uint16_t width{},height{},storageWidth{},storageHeight{};
                     std::array<std::uint8_t,32> head{};};
std::array<PaintedImage,8> paintedImages{};
PaintedImage* findPainted(const void* identity){
    if(!identity)return nullptr;
    for(auto& p:paintedImages)if(p.identity==identity)return &p;
    return nullptr;
}
// A queued draw may name its image: the queue is drained first.
void forgetPainted(const void* identity){
    if(PaintedImage* p=findPainted(identity)){if(p->texture){flatDrain();nativeRenderer.release(p->texture);}*p={};}
}
// A free slot; when none, one whose identity now holds another header (its
// image was freed without forgetFlatImage).
PaintedImage* vacantPainted(){
    for(auto& e:paintedImages)if(!e.identity)return &e;
    for(auto& e:paintedImages)if(std::memcmp(e.head.data(),e.identity,32)){forgetPainted(e.identity);return &e;}
    return nullptr;
}
unsigned paddedExtent(unsigned v){unsigned p=8;while(p<v)p<<=1;return p;}
// The image cache's layout (texture_gx.cpp decodeLevel): 8x8 tiles row-major
// from the authored top row, Morton order inside a tile, padding repeating
// the last column and row (clamp sampling).
void swizzleIndexed(std::uint32_t* target,const std::uint8_t* indices,std::size_t stride,unsigned width,unsigned height,
                    unsigned storageWidth,unsigned storageHeight,const std::uint32_t* lut){
    static constexpr auto morton=[]{
        std::array<std::uint8_t,128> t{};
        for(unsigned m=0;m<64;++m){
            t[m]=std::uint8_t((m&1)+((m>>1)&2)+((m>>2)&4));
            t[64+m]=std::uint8_t(((m>>1)&1)+((m>>2)&2)+((m>>3)&4));
        }
        return t;
    }();
    for(unsigned ty=0;ty<storageHeight;ty+=8)for(unsigned tx=0;tx<storageWidth;tx+=8){
        if(tx+8<=width&&ty+8<=height){
            const std::uint8_t* tile=indices+std::size_t(ty)*stride+tx;
            for(unsigned m=0;m<64;++m)*target++=lut[tile[std::size_t(morton[64+m])*stride+morton[m]]];
            continue;
        }
        for(unsigned m=0;m<64;++m){
            const unsigned x=std::min(tx+morton[m],width-1),y=std::min(ty+morton[64+m],height-1);
            *target++=lut[indices[std::size_t(y)*stride+x]];
        }
    }
}
}
bool writeFlatIndexedImage(const void* identity,unsigned width,unsigned height,const std::uint8_t* indices,std::size_t stride,
                           const std::uint32_t* lut){
    if(!initialized||lifetimeFailure||!identity||!indices||!lut||!width||!height||width>1024||height>1024||stride<width)return false;
    if(!nativeDraw.frameActive())return false;
    PaintedImage* p=findPainted(identity);
    if(p&&p->texture&&(p->width!=width||p->height!=height||std::memcmp(p->head.data(),identity,32))){forgetPainted(identity);p=nullptr;}
    if(p&&p->texture){
        std::size_t bytes{};
        auto* storage=static_cast<std::uint32_t*>(nativeRenderer.textureStorage(p->texture,bytes));
        if(!storage||bytes!=std::size_t(p->storageWidth)*p->storageHeight*4){forgetPainted(identity);return false;}
        swizzleIndexed(storage,indices,stride,width,height,p->storageWidth,p->storageHeight,lut);
        return R_SUCCEEDED(GSPGPU_FlushDataCache(storage,bytes));
    }
    PaintedImage* slot=p?p:vacantPainted();
    if(!slot)return false;
    const unsigned tw=paddedExtent(width),th=paddedExtent(height);
    TextureInfo info{std::uint16_t(tw),std::uint16_t(th),TextureFormat::rgba8,Wrap::clamp,Wrap::clamp,true,1};
    if(textureBytes(info)!=std::size_t(tw)*th*4)return false;
    auto paint=[&](std::span<std::byte> texels){
        swizzleIndexed(reinterpret_cast<std::uint32_t*>(texels.data()),indices,stride,width,height,tw,th,lut);return true;
    };
    const TextureHandle handle=images::make(nativeRenderer,info,paint,flatDrain);
    if(!handle)return false;
    // A decode of the unpainted buffer, if any: a queued draw may name it.
    images::forget(identity);
    *slot={identity,handle,std::uint16_t(width),std::uint16_t(height),std::uint16_t(tw),std::uint16_t(th),{}};
    std::memcpy(slot->head.data(),identity,32);
    return true;
}
bool reserveFlatImage(const void* identity){
    if(!identity)return false;
    PaintedImage* p=findPainted(identity);
    if(p&&p->texture&&!std::memcmp(p->head.data(),identity,32))return true;
    if(p)forgetPainted(identity);
    p=vacantPainted();if(!p)return false;
    *p={};p->identity=identity;std::memcpy(p->head.data(),identity,32);return true;
}
bool isFlatPainted(const void* identity){const PaintedImage* p=findPainted(identity);return p&&p->texture&&!std::memcmp(p->head.data(),identity,32);}
void forgetFlatImage(const void* identity){forgetPainted(identity);images::forget(identity);}
bool flatImage(const void* header,images::View& out,const images::Palette* palette,bool mutablePixels,bool intensity){
    if(!initialized||lifetimeFailure)return false;
    if(PaintedImage* p=findPainted(header);p&&std::memcmp(p->head.data(),header,32))forgetPainted(header);
    else if(p){
        if(!p->texture)return false; // Reserved, not painted yet: nothing to sample.
        out={};out.texture=p->texture;out.width=p->width;out.height=p->height;
        out.scaleU=float(p->width)/p->storageWidth;out.scaleV=float(p->height)/p->storageHeight;
        out.mipLevels=1;out.padded=p->width!=p->storageWidth||p->height!=p->storageHeight;return true;
    }
    if(header&&header==snapshotIdentity){
        countCopyRead();
        if(!snapshotReady&&!takeLeftOut())return false;
        out={};out.texture=snapshotTexture;out.width=snapshotWidth;out.height=snapshotHeight;
        out.scaleU=snapshotWidth*snapshotScale.x/snapshotTextureWidth;out.scaleV=snapshotHeight*snapshotScale.y/snapshotTextureHeight;
        out.mipLevels=1;out.padded=true;return true;
    }
    return images::acquire(nativeRenderer,header,out,palette,mutablePixels,flatDrain,intensity);
}
const Reach* flatReach(const images::View& view){
    return initialized&&!lifetimeFailure?images::reach(nativeRenderer,view):nullptr;
}
const FlatStatistics& flatStatistics(){return flatStats;}
void leftOut(const char* what){
    const unsigned count=leftOutDraws.fetch_add(1,std::memory_order_relaxed)+1;
    if(named(count)&&logLine){
        char line[sizeof queuedFailureText+48];std::snprintf(line,sizeof line,"Native draw left out: %s (%u in all)\n",what,count);logLine(line);
    }
}
unsigned drawsLeftOut(){return leftOutDraws.load(std::memory_order_relaxed);}
void mendedShape(){
    const unsigned count=mendedShapes.fetch_add(1,std::memory_order_relaxed)+1;
    if(named(count)&&logLine){
        char line[96];std::snprintf(line,sizeof line,"Native draw: a joint without a place drawn as a point (%u in all)\n",count);logLine(line);
    }
}
bool prepareFlat(const Matrix& projection,const CameraRegion& viewport,const CameraRegion& scissor,FlatDraw& out){
    if(!initialized||!mainOutput)return false;
    CameraProjection view,clip;
    const unsigned w=mainOutput->frameBuf.width,h=mainOutput->frameBuf.height;
    if(!prepareCamera(projection,viewport,w,h,view)||!prepareCamera(projection,scissor,w,h,clip))return false;
    out.viewProjection=view.rows;
    // What validateUniforms accepts (refused here, not on the drawing side).
    for(const auto& row:out.viewProjection)for(unsigned c=0;c<4;++c){
        const float x=row[c],limit=c==3?0x1p20f:32768.f;
        if(!(x>-limit&&x<limit))return false;
    }
    if(out.viewProjection[3]==Row{})return false;
    // The scissor within the viewport's own bounds (an authored scissor may
    // reach past the viewport; the clip volume cuts there anyway).
    const unsigned l=std::max(view.left,clip.left),t=std::max(view.top,clip.top);
    const unsigned r=std::min(view.right,clip.right),b=std::min(view.bottom,clip.bottom);
    out.scissor={std::uint16_t(l),std::uint16_t(t),std::uint16_t(r>l?r:l),std::uint16_t(b>t?b:t)};
    return true;
}
bool prepareFlatCamera(FlatDraw& out){
    if(!initialized||!nativeDraw.frameActive()||!hasCamera()||currentOutput!=mainOutput)return false;
    out.viewProjection=camera.rows;
    out.scissor={std::uint16_t(camera.left),std::uint16_t(camera.top),std::uint16_t(camera.right),std::uint16_t(camera.bottom)};
    out.fog.canvasWidth=canvasWidth;out.fog.viewportWidth=viewportWidth;
    return true;
}
namespace {
// One flat record: `fill` writes the vertices where the record keeps them, in
// the queue's ring itself when it has room (the draft), else in the owner's
// record buffer, so no producer's corners are copied twice (the
// flat path cost 1.7 us a corner on the game thread; without the
// copy 4.1 ms less in Ganondorf's room, same pictures). settled: `fill` wrote no magnitude
// under 2^-62 (settleFlat, game_draw_api.hpp).
bool flatRecord(const FlatDraw& d,std::size_t count,std::span<const std::uint16_t> indices,
                bool (*fill)(void*,Vertex*),void* context,bool settled,const void* caller,
                std::span<const std::uint32_t> groundOwners={}){
    if(!groundOwners.empty() && (groundOwners.size()>separateNormals || count!=4*groundOwners.size() ||
        indices.size()!=6*groundOwners.size() || !d.parts.empty()))return false;
    if(!initialized||lifetimeFailure||!nativeDraw.frameActive()||!count||indices.empty()||
       count>0xffff||indices.size()>0xffff||d.parts.size()>maxFlatParts){++flatStats.refused;return false;}
    // An empty scissor draws nothing (an authored clip of zero size).
    if(d.scissor[0]>=d.scissor[2]||d.scissor[1]>=d.scissor[3])return true;
    if(!queueRecord_)queueRecord_=static_cast<std::byte*>(std::malloc(queueCapacity));
    if(!queueRecord_){++flatStats.refused;return false;}
    // The weather quads' largest draw (d_kankyo_rain.cpp KyrNativeQuads: 384
    // corners, six indices per four) fits one record.
    static_assert(sizeof(QueuedFlat)+384*sizeof(Vertex)+(384/4*6*2+3)/4*4+sizeof(FlatUniforms)<=queueCapacity);
    const std::size_t indexBytes=(indices.size_bytes()+3)/4*4;
    const std::size_t vertexBytes=count*sizeof(Vertex);
    const std::size_t bytes=sizeof(QueuedFlat)+vertexBytes+indexBytes+sizeof(FlatUniforms)+d.parts.size_bytes()+groundOwners.size_bytes();
    if(bytes>queueCapacity){++flatStats.refused;return false;}
    std::byte* record=queueRecord_;
#if defined(__3DS__)
    const bool ring=queuePush==dusk::native::queueNativeDrawRecord;
    dusk::native::drawqueue::Queue::Draft draft(dusk::native::drawqueue::queue(),ring?bytes:0);
    if(draft.data())record=draft.data();
#endif
    QueuedFlat head;head.head.kind=QueuedKind::flat;head.head.pass=flatPass;head.head.scissored=1;head.head.scissor=d.scissor;
    head.head.reserved[0]=std::uint8_t(groundOwners.size());
    head.material=d.material;head.textures=d.textures;
    head.vertices=std::uint16_t(count);head.indices=std::uint16_t(indices.size());
    head.caller=std::uint32_t(reinterpret_cast<std::uintptr_t>(caller));
    static_assert(sizeof(QueuedFlat)%alignof(Vertex)==0);
    std::memcpy(record,&head,sizeof head);
    std::byte* at=record+sizeof head;
    if(!fill(context,reinterpret_cast<Vertex*>(at)))return false; // the caller counts why
    if(!settled){
        // Magnitudes under 2^-62 are zero in the GPU's 24-bit floats; the
        // renderer refuses them as words, so they are written as zero here
        // (a 2D quad computed y = 2e-19 in R_SP01).
        constexpr unsigned floatsPerVertex=offsetof(Vertex,color)/4;
        std::byte* word=at;
        for(std::size_t n=0;n<count;++n,word+=sizeof(Vertex)-4*floatsPerVertex)
            for(unsigned k=0;k<floatsPerVertex;++k,word+=4){
                std::uint32_t bits;std::memcpy(&bits,word,4);
                const std::uint32_t magnitude=bits&0x7fffffffu;
                if(magnitude&&magnitude<0x20800000u)std::memset(word,0,4);
            }
    }
    at+=vertexBytes;
    std::memcpy(at,indices.data(),indices.size_bytes());
    if(indexBytes>indices.size_bytes())std::memset(at+indices.size_bytes(),0,indexBytes-indices.size_bytes());
    at+=indexBytes;
    // The few uniforms a flat draw has; the drawing side fills a DrawUniforms
    // from them (its 1.4 KB are not built on this core).
    FlatUniforms u{d.viewProjection,d.samplers,d.samplerMask,d.screenUv,d.skyAtInfinity,d.parameters,d.fog};
    std::memcpy(at,&u,sizeof u);
    if(!d.parts.empty())std::memcpy(at+sizeof u,d.parts.data(),d.parts.size_bytes());
    if(!groundOwners.empty())std::memcpy(at+sizeof u,groundOwners.data(),groundOwners.size_bytes());
    flatStats.vertices+=count;
#if defined(__3DS__)
    if(draft.data()){
        if(draft.commit(bytes)){++flatStats.queued;return true;}
        std::memcpy(queueRecord_,record,bytes);draft.cancel();record=queueRecord_;
    }else
#endif
    if(queuePush&&queuePush(record,bytes)){++flatStats.queued;return true;}
    // Drawn here: everything queued first, then this thread holds the GPU.
    if(queueSync)queueSync();else if(flatSync)flatSync();
    void* output=flatTarget?flatTarget():currentOutput;
    nativeDraw.resumeQueued();
    const char* why=runQueued(record,bytes,output);
    nativeDraw.resumeQueued();
    if(flatDrewHere)flatDrewHere();
    if(why){++flatStats.refused;return false;}
    ++flatStats.local;return true;
}
}
bool drawFlat(const FlatDraw& d,std::span<const Vertex> vertices,std::span<const std::uint16_t> indices){
    return flatRecord(d,vertices.size(),indices,[](void* c,Vertex* out){
        const auto& from=*static_cast<const std::span<const Vertex>*>(c);
        std::memcpy(static_cast<void*>(out),from.data(),from.size_bytes());return true;
    },&vertices,false,__builtin_return_address(0));
}
bool drawGroundMarks(const FlatDraw& d,std::span<const Vertex> vertices,std::span<const std::uint16_t> indices,
                     std::span<const std::uint32_t> owners){
    return flatRecord(d,vertices.size(),indices,[](void* c,Vertex* out){
        const auto& from=*static_cast<const std::span<const Vertex>*>(c);
        std::memcpy(static_cast<void*>(out),from.data(),from.size_bytes());
        for(unsigned i=0;i<from.size();++i)out[i].boneRows[0]=std::uint8_t((i/4)*3);
        return true;
    },&vertices,false,__builtin_return_address(0),owners);
}
bool flatInPlace(){
#if defined(__3DS__)
    return true;
#else
    return false;
#endif
}
bool drawFlatFilled(const FlatDraw& d,std::size_t count,std::span<const std::uint16_t> indices,
                    bool (*fill)(void*,Vertex*),void* context,bool settled){
    return flatRecord(d,count,indices,fill,context,settled,__builtin_return_address(0));
}
// Billboards (billboards.hpp): one compact record, the corners written by the
// drawing side (runQueued). The same pass, scissor, material, uniforms and
// counters as a flat draw of the same quads.
bool drawBillboards(const FlatDraw& d,const BillboardFrame& frame,std::span<const Billboard> quads){
    if(!initialized||lifetimeFailure||!nativeDraw.frameActive()||quads.empty()||quads.size()>maxBillboards){++flatStats.refused;return false;}
    if(!billboards::allValid(frame,reinterpret_cast<const std::byte*>(quads.data()),unsigned(quads.size()))){++flatStats.refused;return false;}
    if(d.scissor[0]>=d.scissor[2]||d.scissor[1]>=d.scissor[3])return true;
    if(!queueRecord_)queueRecord_=static_cast<std::byte*>(std::malloc(queueCapacity));
    if(!queueRecord_){++flatStats.refused;return false;}
    static_assert(sizeof(QueuedBillboards)%4==0&&sizeof(FlatUniforms)%4==0);
    static_assert(sizeof(QueuedBillboards)+sizeof(FlatUniforms)+maxBillboards*sizeof(Billboard)<=queueCapacity);
    const std::size_t bytes=sizeof(QueuedBillboards)+sizeof(FlatUniforms)+quads.size_bytes();
    std::byte* record=queueRecord_;
#if defined(__3DS__)
    const bool ring=queuePush==dusk::native::queueNativeDrawRecord;
    dusk::native::drawqueue::Queue::Draft draft(dusk::native::drawqueue::queue(),ring?bytes:0);
    if(draft.data())record=draft.data();
#endif
    QueuedBillboards head;head.head.kind=QueuedKind::billboards;head.head.pass=flatPass;head.head.scissored=1;head.head.scissor=d.scissor;
    head.material=d.material;head.textures=d.textures;head.quads=std::uint16_t(quads.size());
    head.caller=std::uint32_t(reinterpret_cast<std::uintptr_t>(__builtin_return_address(0)));
    head.frame=frame;
    std::byte* at=record;
    std::memcpy(at,&head,sizeof head);at+=sizeof head;
    FlatUniforms u{d.viewProjection,d.samplers,d.samplerMask,false,false,d.parameters,d.fog};
    std::memcpy(at,&u,sizeof u);at+=sizeof u;
    std::memcpy(at,quads.data(),quads.size_bytes());
    flatStats.vertices+=quads.size()*4;
#if defined(__3DS__)
    if(draft.data()){
        if(draft.commit(bytes)){++flatStats.queued;return true;}
        std::memcpy(queueRecord_,record,bytes);draft.cancel();record=queueRecord_;
    }else
#endif
    if(queuePush&&queuePush(record,bytes)){++flatStats.queued;return true;}
    // Drawn here: everything queued first, then this thread holds the GPU.
    if(queueSync)queueSync();else if(flatSync)flatSync();
    void* output=flatTarget?flatTarget():currentOutput;
    nativeDraw.resumeQueued();
    const char* why=runQueued(record,bytes,output);
    nativeDraw.resumeQueued();
    if(flatDrewHere)flatDrewHere();
    if(why){++flatStats.refused;return false;}
    ++flatStats.local;return true;
}
// Lines (lines.hpp): one compact record, the vertices made by the drawing
// side (runQueued). The same pass, scissor, material and uniforms as the flat
// draws that carried their vertices.
bool drawLines(const FlatDraw& d,const LineFrame& frame,void (*fill)(void*,std::byte*),void* context){
    if(!initialized||lifetimeFailure||!nativeDraw.frameActive()||!linestrips::valid(frame)){++flatStats.refused;return false;}
    if(d.scissor[0]>=d.scissor[2]||d.scissor[1]>=d.scissor[3])return true;
    if(!queueRecord_)queueRecord_=static_cast<std::byte*>(std::malloc(queueCapacity));
    if(!queueRecord_){++flatStats.refused;return false;}
    static_assert(sizeof(QueuedLines)%4==0&&sizeof(FlatUniforms)%4==0);
    static_assert(sizeof(QueuedLines)+sizeof(FlatUniforms)+linestrips::maxPointBytes<=queueCapacity);
    const std::size_t bytes=sizeof(QueuedLines)+sizeof(FlatUniforms)+linestrips::pointBytes(frame);
    std::byte* record=queueRecord_;
#if defined(__3DS__)
    const bool ring=queuePush==dusk::native::queueNativeDrawRecord;
    dusk::native::drawqueue::Queue::Draft draft(dusk::native::drawqueue::queue(),ring?bytes:0);
    if(draft.data())record=draft.data();
#endif
    QueuedLines head;head.head.kind=QueuedKind::lines;head.head.pass=flatPass;head.head.scissored=1;head.head.scissor=d.scissor;
    head.material=d.material;head.textures=d.textures;
    head.caller=std::uint32_t(reinterpret_cast<std::uintptr_t>(__builtin_return_address(0)));
    head.frame=frame;
    std::byte* at=record;
    std::memcpy(at,&head,sizeof head);at+=sizeof head;
    FlatUniforms u{d.viewProjection,d.samplers,d.samplerMask,false,false,d.parameters,d.fog};
    std::memcpy(at,&u,sizeof u);at+=sizeof u;
    fill(context,at);
    flatStats.vertices+=linestrips::vertexCount(frame);
#if defined(__3DS__)
    if(draft.data()){
        if(draft.commit(bytes)){++flatStats.queued;return true;}
        std::memcpy(queueRecord_,record,bytes);draft.cancel();record=queueRecord_;
    }else
#endif
    if(queuePush&&queuePush(record,bytes)){++flatStats.queued;return true;}
    // Drawn here: everything queued first, then this thread holds the GPU.
    if(queueSync)queueSync();else if(flatSync)flatSync();
    void* output=flatTarget?flatTarget():currentOutput;
    nativeDraw.resumeQueued();
    const char* why=runQueued(record,bytes,output);
    nativeDraw.resumeQueued();
    if(flatDrewHere)flatDrewHere();
    if(why){++flatStats.refused;return false;}
    ++flatStats.local;return true;
}
namespace {
// The nearest corner in the picture of loose quads that come closer than the
// picture's own bound knows (stereo.hpp limitRecord); 0 when none does. Their
// positions are in the space of the camera rows.
struct RecordDepth {
    const Matrix& rows;
    const float bound=dusk::native::stereo::recordBound();
    float nearest=0.f;
    explicit RecordDepth(const Matrix& m):rows(m){}
    bool needed()const{const Row& w=rows[3];return bound>0.f&&(w[0]!=0.f||w[1]!=0.f||w[2]!=0.f);}
    void include(const std::array<float,3>& p,float reach=0.f){
        const auto at=[&](unsigned r){return rows[r][0]*p[0]+rows[r][1]*p[1]+rows[r][2]*p[2]+rows[r][3];};
        const float w=at(3)-reach;
        if(!(w<bound)||w<=1.f||(nearest>0.f&&w>=nearest))return;
        const float side=w+2.f*reach;
        if(std::fabs(at(0))<=side&&std::fabs(at(1))<=side)nearest=w;
    }
    ~RecordDepth(){dusk::native::stereo::limitRecord(0.f);}
};
}
const char* runQueued(const void* record,std::size_t bytes,void* output){
    constexpr const char* again="Native queued draw refused";
    if(!initialized)return "Native queued draw before initialization";
    QueuedHead head;
    if(!record||bytes<sizeof head)return "Native queued record truncated";
    std::memcpy(&head,record,sizeof head);
    nativeRenderer.countRecord(bytes);
#if defined(DUSK_GAME_DIAGNOSTICS)
    const profile::KindSpan counted(unsigned(head.kind),nativeRenderer.statistics());
#endif
    Submission result{};
    if(head.kind==QueuedKind::model)result=nativeDraw.runQueued(record,bytes,output);
    else if(head.kind==QueuedKind::foliage){
        const auto* bytes0=static_cast<const std::byte*>(record);
        const DrawUniforms* parameters{};
        const std::size_t packedBytes=nativeDraw.drawingUnpack(bytes0+sizeof head,bytes-sizeof head,parameters);
        if(!packedBytes)return "Native queued foliage record truncated";
        const std::size_t body=bytes-sizeof head-packedBytes;
        RendererLoan loan(nativeRenderer);
        result.error=nativeDraw.enterQueued(head,output);
        if(result.error==Error::none){
            const auto draw=[&]{return foliage::drawQueued(bytes0+sizeof head+packedBytes,body,*parameters);};
            if(draw()||(nativeRenderer.error()==Error::invalidAsset&&nativeDraw.settleDrawing()&&draw()))result.submitted=1;
            else{result.error=nativeRenderer.error()==Error::budget?Error::budget:Error::invalidAsset;queuedUniformsLine=uniformsRefusal(*parameters,0);}
        }
    }else if(head.kind==QueuedKind::clouds){
        const auto* bytes0=static_cast<const std::byte*>(record);
        const DrawUniforms* parameters{};
        const std::size_t packedBytes=nativeDraw.drawingUnpack(bytes0+sizeof head,bytes-sizeof head,parameters);
        if(!packedBytes)return "Native queued cloud record truncated";
        const std::size_t body=bytes-sizeof head-packedBytes;
        RendererLoan loan(nativeRenderer);
        result.error=nativeDraw.enterQueued(head,output);
        if(result.error==Error::none){
            const auto draw=[&]{return sky::drawQueued(bytes0+sizeof head+packedBytes,body,*parameters);};
            if(draw()||(nativeRenderer.error()==Error::invalidAsset&&nativeDraw.settleDrawing()&&draw()))result.submitted=1;
            else{result.error=nativeRenderer.error()==Error::budget?Error::budget:Error::invalidAsset;queuedUniformsLine=uniformsRefusal(*parameters,0);}
        }
    }else if(head.kind==QueuedKind::flat){
        QueuedFlat flat;
        if(bytes<sizeof flat)return "Native queued flat record truncated";
        std::memcpy(&flat,record,sizeof flat);
        const std::size_t indexBytes=(std::size_t(flat.indices)*2+3)/4*4;
        const unsigned marks=flat.head.reserved[0];
        const std::size_t payload=sizeof flat+std::size_t(flat.vertices)*sizeof(Vertex)+indexBytes+sizeof(FlatUniforms);
        const std::size_t whole=payload+marks*sizeof(std::uint32_t);
        if(marks && (marks>separateNormals || flat.vertices!=4*marks || flat.indices!=6*marks || bytes!=whole))
            return "Native ground mark record size";
        if(bytes<whole||(bytes-whole)%sizeof(FlatPart)||(bytes-whole)/sizeof(FlatPart)>maxFlatParts)return "Native queued flat record size";
        const std::span<const FlatPart> parts{reinterpret_cast<const FlatPart*>(static_cast<const std::byte*>(record)+whole),(bytes-whole)/sizeof(FlatPart)};
        const auto* bytes0=static_cast<const std::byte*>(record)+sizeof flat;
        RendererLoan loan(nativeRenderer);
        result.error=nativeDraw.enterQueued(flat.head,output);
        if(result.error==Error::none&&!(keepingTarget()&&nativeRenderer.scissorIs(flat.head.scissor[0],flat.head.scissor[1],flat.head.scissor[2],flat.head.scissor[3]))&&
           !nativeRenderer.scissor(flat.head.scissor[0],flat.head.scissor[1],flat.head.scissor[2],flat.head.scissor[3]))
            result.error=nativeRenderer.error();
        if(result.error==Error::none){
            const auto* v=reinterpret_cast<const Vertex*>(bytes0);
            const auto* ix=reinterpret_cast<const std::uint16_t*>(bytes0+std::size_t(flat.vertices)*sizeof(Vertex));
            FlatUniforms compact;
            std::memcpy(&compact,bytes0+std::size_t(flat.vertices)*sizeof(Vertex)+indexBytes,sizeof compact);
            // The reusable drawing-side record (no 1.7 KB default built per draw).
            DrawUniforms& u=nativeDraw.drawingDefault();
            u.viewProjection=compact.viewProjection;u.samplers=compact.samplers;u.samplerMask=compact.samplerMask;
            u.material=compact.parameters;u.linearFog=compact.fog;
            nativeDraw.drawingChanged(packed::viewProjection|packed::sampler0*7|packed::material|packed::fog);
            if(compact.screenUv){
                // (uv w, w): the divide for each pixel leaves uv straight on the screen.
                u.projective={{Row{},Row{},u.viewProjection[3]},PositionSource::posed,true,true};
                nativeDraw.drawingChanged(packed::projective);
            }
            RecordDepth depth(u.viewProjection);
            if(compact.skyAtInfinity){
                dusk::native::stereo::limitRecord(dusk::native::stereo::skyAtInfinity);
            }else if(depth.needed()){
                for(unsigned n=0;n<flat.vertices;++n)depth.include(v[n].position);
                dusk::native::stereo::limitRecord(depth.nearest);
            }
            dusk::native::presentation::GroundMark anchors[separateNormals];
            if(marks) {
                // drawingDefault resets count and all dirty rows. The first
                // eight matrices are identity, including after a model pass.
                u.palette.count=marks;
                const auto* ids=static_cast<const std::byte*>(record)+payload;
                for(unsigned n=0;n<marks;++n){
                    auto& mark=anchors[n];
                    std::memcpy(&mark.owner,ids+n*4,4);
                    for(unsigned axis=0;axis<3;++axis)
                        mark.centre[axis]=(v[4*n].position[axis]+v[4*n+2].position[axis])*.5f;
                }
            }
            const dusk::native::presentation::GroundBatch batch(marks?anchors:nullptr);
            if(nativeRenderer.drawTransient({v,flat.vertices},{ix,flat.indices},flat.material,flat.textures,u,parts))result.submitted=1;
            else{
                result.error=nativeRenderer.error();
                if(quietly(refusedDraw(result.error)))return again;
                // What the renderer refused, for the report.
                GeometryInfo info;const bool geometry=inspectGeometry({v,flat.vertices},{ix,flat.indices},info);
                const unsigned uniformsLine=uniformsRefusal(u,0);const bool uniforms=!uniformsLine;
                // The first vertex the geometry check refuses (or an index past the end).
                unsigned bad=flat.vertices;Vertex first{};
                for(unsigned n=0;n<flat.vertices&&bad==flat.vertices;++n){
                    std::memcpy(&first,v+n,sizeof first);GeometryInfo one;std::uint16_t zero[3]{};
                    if(!inspectGeometry({&first,1},{zero,3},one))bad=n;
                }
                unsigned highIndex=0;for(unsigned n=0;n<flat.indices;++n){std::uint16_t x;std::memcpy(&x,ix+n,2);highIndex=std::max(highIndex,unsigned(x));}
                std::snprintf(queuedFailureText,sizeof queuedFailureText,
                    "Native queued flat draw refused: caller %08lx bad vertex %u p %g %g %g n %g %g %g uv %g %g w %u/%u/%u/%u rows %u/%u/%u/%u top index %u; "
                    "error %u (%s; draws %u, transient %u KB) geometry %d uniforms %d (contracts.cpp:%u) v %u i %u mask %u s0 %u/%u/%u/%u/%u/%u/%u s1 %u/%u/%u/%u/%u/%u/%u",
                    (unsigned long)flat.caller,bad,first.position[0],first.position[1],first.position[2],first.normal[0],first.normal[1],first.normal[2],
                    first.uv[0][0],first.uv[0][1],first.weights[0],first.weights[1],first.weights[2],first.weights[3],
                    first.boneRows[0],first.boneRows[1],first.boneRows[2],first.boneRows[3],highIndex,
                    unsigned(result.error),result.error==Error::budget?nativeRenderer.resourceFailure():"-",nativeRenderer.statistics().frameDraws,
                    unsigned(nativeRenderer.statistics().transientBytes>>10),geometry,uniforms,uniformsLine,flat.vertices,flat.indices,compact.samplerMask,
                    unsigned(compact.samplers[0].wrapS),unsigned(compact.samplers[0].wrapT),unsigned(compact.samplers[0].magnify),unsigned(compact.samplers[0].minify),
                    unsigned(compact.samplers[0].mipmap),unsigned(compact.samplers[0].firstLevel),unsigned(compact.samplers[0].lastLevel),
                    unsigned(compact.samplers[1].wrapS),unsigned(compact.samplers[1].wrapT),unsigned(compact.samplers[1].magnify),unsigned(compact.samplers[1].minify),
                    unsigned(compact.samplers[1].mipmap),unsigned(compact.samplers[1].firstLevel),unsigned(compact.samplers[1].lastLevel));
                return queuedFailureText;
            }
        }
    }else if(head.kind==QueuedKind::billboards){
        QueuedBillboards quads;
        if(bytes<sizeof quads)return "Native queued billboard record truncated";
        std::memcpy(&quads,record,sizeof quads);
        if(!quads.quads||quads.quads>maxBillboards||bytes!=sizeof quads+sizeof(FlatUniforms)+std::size_t(quads.quads)*sizeof(Billboard))
            return "Native queued billboard record size";
        const auto* bytes0=static_cast<const std::byte*>(record)+sizeof quads;
        RendererLoan loan(nativeRenderer);
        result.error=nativeDraw.enterQueued(quads.head,output);
        if(result.error==Error::none&&!(keepingTarget()&&nativeRenderer.scissorIs(quads.head.scissor[0],quads.head.scissor[1],quads.head.scissor[2],quads.head.scissor[3]))&&
           !nativeRenderer.scissor(quads.head.scissor[0],quads.head.scissor[1],quads.head.scissor[2],quads.head.scissor[3]))
            result.error=nativeRenderer.error();
        if(result.error==Error::none){
            FlatUniforms compact;
            std::memcpy(&compact,bytes0,sizeof compact);
            DrawUniforms& u=nativeDraw.drawingDefault();
            u.viewProjection=compact.viewProjection;u.samplers=compact.samplers;u.samplerMask=compact.samplerMask;
            u.material=compact.parameters;u.linearFog=compact.fog;
            nativeDraw.drawingChanged(packed::viewProjection|packed::sampler0*7|packed::material|packed::fog);
            struct Fill {const BillboardFrame* frame;const std::byte* quads;unsigned count;} fill{&quads.frame,bytes0+sizeof compact,quads.quads};
            const auto write=+[](void* c,Vertex* v,std::uint16_t* ix){
                const auto& f=*static_cast<const Fill*>(c);
                billboards::expand(*f.frame,f.quads,f.count,v,ix);
                return true;
            };
            // The vertex unit builds the corners (billboard.v.pica) when the
            // draw is one its program reproduces; otherwise they are expanded
            // here as before.
            const bool built=vertexBoards()&&nativeRenderer.billboardsPlain(quads.material,u);
            RecordDepth depth(u.viewProjection);
            if(depth.needed()){
                for(unsigned n=0;n<quads.quads;++n){
                    Billboard b;std::memcpy(&b,fill.quads+n*sizeof b,sizeof b);
                    depth.include(b.centre,std::fabs(b.size));
                }
                dusk::native::stereo::limitRecord(depth.nearest);
            }
            countBoards(built,quads.quads);
            if(built?nativeRenderer.drawBillboards(quads.frame,fill.quads,quads.quads,quads.material,quads.textures,u):
                     nativeRenderer.drawTransientFilled(4u*quads.quads,6u*quads.quads,quads.material,quads.textures,u,write,&fill))result.submitted=1;
            else{
                result.error=nativeRenderer.error();
                if(quietly(refusedDraw(result.error)))return again;
                std::snprintf(queuedFailureText,sizeof queuedFailureText,
                    "Native queued billboards refused: caller %08lx quads %u error %u (%s; draws %u, transient %u KB) uniforms line %u",
                    (unsigned long)quads.caller,unsigned(quads.quads),unsigned(result.error),
                    result.error==Error::budget?nativeRenderer.resourceFailure():"-",nativeRenderer.statistics().frameDraws,
                    unsigned(nativeRenderer.statistics().transientBytes>>10),uniformsRefusal(u,0));
                return queuedFailureText;
            }
        }
    }else if(head.kind==QueuedKind::lines){
        QueuedLines strips;
        if(bytes<sizeof strips)return "Native queued line record truncated";
        std::memcpy(&strips,record,sizeof strips);
        const LineFrame& frame=strips.frame;
        if(!linestrips::valid(frame)||bytes!=sizeof strips+sizeof(FlatUniforms)+linestrips::pointBytes(frame))return "Native queued line record size";
        const auto* bytes0=static_cast<const std::byte*>(record)+sizeof strips;
        RendererLoan loan(nativeRenderer);
        result.error=nativeDraw.enterQueued(strips.head,output);
        if(result.error==Error::none&&!(keepingTarget()&&nativeRenderer.scissorIs(strips.head.scissor[0],strips.head.scissor[1],strips.head.scissor[2],strips.head.scissor[3]))&&
           !nativeRenderer.scissor(strips.head.scissor[0],strips.head.scissor[1],strips.head.scissor[2],strips.head.scissor[3]))
            result.error=nativeRenderer.error();
        if(result.error==Error::none){
            FlatUniforms compact;
            std::memcpy(&compact,bytes0,sizeof compact);
            DrawUniforms& u=nativeDraw.drawingDefault();
            u.viewProjection=compact.viewProjection;u.samplers=compact.samplers;u.samplerMask=compact.samplerMask;
            u.material=compact.parameters;u.linearFog=compact.fog;
            nativeDraw.drawingChanged(packed::viewProjection|packed::sampler0*7|packed::material|packed::fog);
            struct Fill {const LineFrame* frame;const std::byte* points;} fill{&frame,bytes0+sizeof compact};
            const auto write=+[](void* c,Vertex* v,std::uint16_t* ix){
                const auto& f=*static_cast<const Fill*>(c);
                linestrips::expand(*f.frame,f.points,v,ix);
                return true;
            };
            if(nativeRenderer.drawTransientFilled(linestrips::vertexCount(frame),linestrips::indexCount(frame),strips.material,strips.textures,u,write,&fill))result.submitted=1;
            else{
                result.error=nativeRenderer.error();
                if(quietly(refusedDraw(result.error)))return again;
                // The first point that is no place the renderer takes.
                const unsigned count=unsigned(frame.lines)*frame.points,line=unsigned(linestrips::lineBytes(frame));
                unsigned bad=count;std::array<float,3> p{};
                for(unsigned n=0;n<count&&bad==count;++n){
                    std::memcpy(&p,fill.points+n/frame.points*line+n%frame.points*sizeof p,sizeof p);
                    for(const float x:p)if(!(std::fabs(x)<=0x1p20f))bad=n;
                }
                std::snprintf(queuedFailureText,sizeof queuedFailureText,
                    "Native queued lines refused: caller %08lx lines %u of %u points error %u (%s; draws %u, transient %u KB) uniforms line %u; bad point %u at %g %g %g, width %g lights %u",
                    (unsigned long)strips.caller,unsigned(frame.lines),unsigned(frame.points),unsigned(result.error),
                    result.error==Error::budget?nativeRenderer.resourceFailure():"-",nativeRenderer.statistics().frameDraws,
                    unsigned(nativeRenderer.statistics().transientBytes>>10),uniformsRefusal(u,0),bad,double(p[0]),double(p[1]),double(p[2]),
                    double(frame.width*frame.scale),unsigned(frame.lightCount));
                return queuedFailureText;
            }
        }
    }else if(head.kind==QueuedKind::snapshot){
        QueuedSnapshot snap;
        if(bytes!=sizeof snap)return "Native queued snapshot record size";
        std::memcpy(&snap,record,sizeof snap);
        if(!snap.quads||snap.quads>4||!snapshotTarget)return "Native queued snapshot record refused";
        snapshot::drawn=snap.drawn;
        RendererLoan loan(nativeRenderer);
        auto* source=static_cast<C3D_RenderTarget*>(output);
        const auto copy=[&](C3D_RenderTarget* to,void* other=nullptr){
            return nativeRenderer.drawSnapshot(source,to,snapshotScratch,snapshotCopy,
                std::span<const Vertex>(snap.v.data(),snap.quads*4),std::span<const std::uint16_t>(snap.ix.data(),snap.quads*6),other);
        };
        bool drawn=copy(snapshotTarget);
#if defined(__3DS__)
        namespace stereo=dusk::native::stereo;
        snapshot::eyes={};
        if(drawn && leftSnapshot && stereo::mainView(source) && stereo::pairColor()){
            // The left half starts at offset zero. Keep the SDK frame buffer intact.
            drawn=copy(leftSnapshot,stereo::pairColor());
            if(drawn)snapshot::eyes={std::uint32_t(osConvertVirtToPhys(snapshotTarget->frameBuf.colorBuf)>>3),
                                     std::uint32_t(osConvertVirtToPhys(leftSnapshot->frameBuf.colorBuf)>>3),
                                     stereo::pictureNumber()};
        }
#endif
        const Error drawnError=nativeRenderer.error();
        nativeDraw.resumeQueued();
        if(!nativeRenderer.target(source))return "Native snapshot: pass target refused";
        if(!drawn){
            if(quietly(refusedDraw(drawnError)))return again;
            std::snprintf(queuedFailureText,sizeof queuedFailureText,"Native snapshot refused: error %u",unsigned(drawnError));
            return queuedFailureText;
        }
        return nullptr;
    }else if(head.kind==QueuedKind::casters){
        QueuedCasters casters;
        if(bytes!=sizeof casters)return "Native queued casters record size";
        std::memcpy(&casters,record,sizeof casters);
        if(casters.count>casters.tiles.size()||!shadowTarget)return "Native queued casters record refused";
        RendererLoan loan(nativeRenderer);
        const bool drawn=nativeRenderer.drawCasters(shadowTarget,{casters.tiles.data(),casters.count},shadowWhite,casters.fast!=0);
        const Error drawnError=nativeRenderer.error();
        // Back to the pass target; the next record sets its own state again.
        nativeDraw.resumeQueued();
        if(!nativeRenderer.target(static_cast<C3D_RenderTarget*>(output)))return "Native shadow casters: pass target refused";
        if(!drawn){
            if(quietly(refusedDraw(drawnError)))return again;
            std::snprintf(queuedFailureText,sizeof queuedFailureText,"Native shadow casters refused: error %u",unsigned(drawnError));
            return queuedFailureText;
        }
        return nullptr;
    }else return "Native queued record of an unknown kind";
    if(result)return nullptr;
    const char* why="protocol/backend failure";
    switch(result.error){
    case Error::invalidAsset:why="shape or parameters refused";break;
    case Error::invalidHandle:why="resident model expired";break;
    case Error::budget:why="frame draw budget exhausted";break;
    case Error::wrongThread:why="renderer owner mismatch";break;
    default:break;
    }
    unsigned refusal=0;char detail[320]{};
    if(head.kind==QueuedKind::model&&bytes>=sizeof(QueuedDraw)){
        QueuedDraw draw;std::memcpy(&draw,record,sizeof draw);
        if(draw.model){
            refusal=draw.model->lastRefusal();
            if(quietly(refusedShape(result.error,refusal)))return again;
            int used=0;
            // The first parameter slot's palette (the refusal at
            // contracts.cpp's palette check names a bone or a bound).
            DrawUniforms u;packed::Dirty whole{0,0,0,0,true};
            if(bytes>sizeof(QueuedDraw)&&packed::unpack(static_cast<const std::byte*>(record)+sizeof(QueuedDraw),bytes-sizeof(QueuedDraw),u,whole)&&
               used>=0&&std::size_t(used)<sizeof detail){
                float worst=0;unsigned at=0;
                for(unsigned i=0;i<3*packed::bonesOf(u.palette.count,u.palette.form);++i)for(unsigned c=0;c<4;++c){
                    const float x=u.palette.position[i][c];const float m=x==x?(x<0?-x:x):1e30f;if(m>worst){worst=m;at=i*4+c;}}
                float normal=0;
                for(unsigned i=0;i<3*packed::normalsOf(u.palette.count,u.palette.form);++i)for(unsigned c=0;c<3;++c){
                    const float x=u.palette.normal[i][c];const float m=x==x?(x<0?-x:x):1e30f;if(m>normal)normal=m;}
                std::snprintf(detail+used,sizeof detail-used," palette %u, largest |position| %g at %u, largest |normal| %g; refused slot %u palette %u highest bone %u |position| %g |normal| %g finite %d",u.palette.count,double(worst),at,double(normal),
                    lastUniformRefusal.slot,lastUniformRefusal.count,lastUniformRefusal.highest,double(lastUniformRefusal.largest),double(lastUniformRefusal.largestNormal),int(lastUniformRefusal.finite));
            }
        }
    }
    if(head.kind!=QueuedKind::model){
        if(quietly(refusedDraw(result.error)))return again;
        const auto& st=nativeRenderer.statistics();
        std::snprintf(detail,sizeof detail," renderer %s, draws %u, transient %u KB, uniforms contracts.cpp:%u",
                      result.error==Error::budget?nativeRenderer.resourceFailure():"-",st.frameDraws,unsigned(st.transientBytes>>10),queuedUniformsLine);
    }
    std::snprintf(queuedFailureText,sizeof queuedFailureText,"Native queued draw: %s (submitted parts=%u, kind %u, refusal %u)%s",
                  why,result.submitted,unsigned(head.kind),refusal,detail);
    return queuedFailureText;
}
const char* runQueuedOrLeaveOut(const void* record,std::size_t bytes,void* output){
    queuedSpare=false;
    const char* why=runQueued(record,bytes,output);
    if(!why||!queuedSpare)return why;
    leftOut(why);return nullptr;
}
unsigned refusedBeforeSubmit(){
    if(lifecycleError!=Error::invalidAsset||lifetimeFailure||cameraFailure||lastSubmitted)return 0;
    if(assetError!=GameAssetError::none)return modelRefusal;
    return refusedShape(lifecycleError,nativeDraw.refusal)?nativeDraw.refusal+1:0;
}
const char* failure(){
    if(lifetimeFailure)return "Native game model lifetime violation";
    if(cameraFailure)return "Native game camera/pass binding missing or unsupported";
    if(lifecycleError==Error::budget&&assetError==GameAssetError::none){
        const auto& stats=nativeRenderer.statistics();
        std::snprintf(lastAssetFailure,sizeof(lastAssetFailure),"Native draw limit, draws %u/%u, fog %llu, transient %u/%u KiB, textures %u/%u KiB, meshes %u KiB, last resource: %s",
                      stats.frameDraws,nativeRenderer.limitsInUse().drawsPerFrame,static_cast<unsigned long long>(stats.fogPasses),
                      unsigned(stats.transientBytes>>10),unsigned(nativeRenderer.limitsInUse().transientBytes>>10),
                      unsigned(stats.textureBytes>>10),unsigned(nativeRenderer.limitsInUse().textureBytes>>10),unsigned(stats.meshBytes>>10),
                      nativeRenderer.resourceFailure());
        return lastAssetFailure;
    }
    if(assetError==GameAssetError::textureContext)return "Native external-image context/variant proof missing";
    switch(assetError){case GameAssetError::identity:return "Native game source identity missing or changed";case GameAssetError::missing:return lastAssetFailure;case GameAssetError::io:return dusk::native::data::damagedBlock()==dusk::native::data::none?"Native model read failed":dusk::native::data::statusText(dusk::native::data::Status::malformed);case GameAssetError::pack:{const auto& h=nativeAssets.packSource.sha256;std::snprintf(lastAssetFailure,sizeof(lastAssetFailure),"Native model identity or integrity rejected (game_assets.cpp:%u, source %02x%02x%02x%02x%02x%02x%02x%02x, %u bytes)",nativeAssets.packLine,h[0],h[1],h[2],h[3],h[4],h[5],h[6],h[7],unsigned(nativeAssets.packSource.bytes));return lastAssetFailure;}case GameAssetError::inputs:return lastAssetFailure;case GameAssetError::allocation:return "Native asset staging allocation failed";case GameAssetError::budget:return lastAssetFailure;case GameAssetError::owner:return "Native asset load attempted outside render owner";case GameAssetError::protocol:return "Native asset admission outside writable render boundary";case GameAssetError::backend:return lastAssetFailure;case GameAssetError::none:case GameAssetError::textureContext:break;}
    if(lifecycleError==Error::invalidAsset&&nativeDraw.refusal){
        const auto* source=nativeAssets.sourceOfInstance(refusedInstance);
        std::snprintf(lastAssetFailure,sizeof(lastAssetFailure),"Native game draw refused (refusal %u) model %02x%02x%02x%02x%02x%02x%02x%02x; last uniform refusal slot %u palette %u highest bone %u largest |position| %g finite %d",nativeDraw.refusal,
            source?source->sha256[0]:0,source?source->sha256[1]:0,source?source->sha256[2]:0,source?source->sha256[3]:0,
            source?source->sha256[4]:0,source?source->sha256[5]:0,source?source->sha256[6]:0,source?source->sha256[7]:0,
            lastUniformRefusal.slot,lastUniformRefusal.count,lastUniformRefusal.highest,double(lastUniformRefusal.largest),int(lastUniformRefusal.finite));
        return lastAssetFailure;
    }
    switch(lifecycleError){case Error::invalidAsset:return "Native game asset, shape or parameter producer missing";case Error::invalidHandle:return "Native game resident model binding expired";case Error::budget:return "Native game frame/resource budget exhausted";case Error::wrongThread:return "Native game renderer owner mismatch";case Error::none:return "none";default:return "Native game renderer protocol/backend failure";}
}
bool releaseAfterContextDestroyed(){
    if(!initialized)return true;
    syncQueue();
    // Stopping a room leaves its last live actors in the game heaps.
    // No scene transition runs their destructors. The workers and GPU
    // have drained, so retire even the bindings used in the final picture.
    if(lifetimeFailure||nativeDraw.frameActive()){lifecycleError=Error::protocol;return false;}
    nativeLoader.stop();
    nativeAssets.evictIdle(0);nativeAssets.dropRetained();
    if(!nativeDraw.empty()||!nativeAssets.empty()||lifetimeFailure){lifecycleError=Error::protocol;return false;}
    const bool okay=nativeRenderer.releaseAfterContextDestroyed();if(okay){forgetCompiledSources();images::forgetAll();paintedImages={};initialized=false;mainOutput=nullptr;}return okay;
}
}
}

#if defined(DUSK_GAME_DIAGNOSTICS) && defined(__3DS__)
const dusk::pica::UniformBinding* dusk::pica::chain::binding(const SourceIdentity& source){
    return source.sha256==key ? game::nativeAssets.chainBinding(source) : nullptr;
}
#endif
#if defined(__3DS__)
extern "C" void OSReport(const char* format,...);
#endif
namespace dusk::pica::game {
void reportImages(){
#if defined(__3DS__)
    const auto x=nativeRenderer.imageShare();char line[320];int at=0;
    for(const auto& [name,kinds]:{std::pair{"placed",&x.placed},{"left",&x.left},{"away",&x.away}}){
        at+=std::snprintf(line+at,sizeof(line)-at," %s",name);
        for(const auto bytes:*kinds)at+=std::snprintf(line+at,sizeof(line)-at,"/%u",unsigned(bytes>>10));
    }
    OSReport("Native images in VRAM, KB by need 1 2 4 .. 256:%s; largest left %u, crowded %u, free %lu, meshes %u\n",line,
             unsigned(x.largestLeft>>10),x.crowded,static_cast<unsigned long>(vramSpaceFree()>>10),unsigned(nativeRenderer.statistics().videoMeshBytes>>10));
    namespace census=program_census;if(!census::used)return;
    syncQueue();census::sort();
    if(census::lost)OSReport("Native vertex programs: %u draws not counted\n",census::lost);
    OSReport("Native vertex programs: %u changes of slot, %u with the common cases apart\n",census::binds,census::turns);
    for(unsigned n=0;n<std::min(census::used,40u);++n){
        const auto& e=census::entries[n];
        OSReport("Native vertex program slot %lu bools %04lx loops %lu tail %08lx: draws %lu indices %llu computed %llu\n",static_cast<unsigned long>(e.key&255),static_cast<unsigned long>(e.key>>8&0xffff),
                 static_cast<unsigned long>(e.key>>24),static_cast<unsigned long>(e.tail),static_cast<unsigned long>(e.draws),static_cast<unsigned long long>(e.indices),static_cast<unsigned long long>(e.computed));
    }
    census::clear();
#endif
}
}
