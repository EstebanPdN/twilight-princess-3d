#pragma once
#include <span>
#include "model.hpp"
#include "game_draw_api.hpp"
#include "packed_uniforms.hpp"
#include "instance_hints.hpp"
#include "lines.hpp"
namespace dusk::pica {
struct UniformBinding;
// Supplies native parameters for one native model uniform slot. No GPU calls,
// registry changes, reentry, or object destruction during this synchronous call.
using GameUniformProducer=bool(*)(const void* gameInstance,unsigned nativeSlot,DrawUniforms&,void* user) noexcept;
// Queued native records (game::queueSourceShape, game::queueFoliage ->
// game::runQueued): a common head (what is drawn and the pass it belongs
// to), then the kind's body. Copied whole into the second-core queue; read
// back with memcpy (the ring is only word aligned). Parameter records travel
// packed (packed_uniforms.hpp): only what differs from the default record.
// The pass of flat records (flat draws, billboards, casters, snapshots):
// they keep the target of the records before them.
inline constexpr std::uint32_t flatQueuedPass=0xfffffffeu;
struct QueuedHead {
    QueuedKind kind{};std::uint32_t pass{};std::array<std::uint16_t,4> scissor{};
    std::uint8_t scissored{},reserved[3]{};
};
// A flat draw: then `vertices` Vertex records, `indices` (padded to a word),
// one FlatUniforms record and either the draw's parts or, for a batch of
// ground marks, one owner id per quad (head.reserved[0] holds their count).
struct FlatUniforms{Matrix viewProjection;std::array<Sampler,3> samplers;std::uint8_t samplerMask;bool screenUv,skyAtInfinity;MaterialParameters parameters;LinearFog fog;};
struct QueuedFlat {
    QueuedHead head{};
    MaterialHandle material{};std::array<TextureHandle,3> textures{};
    std::uint16_t vertices{},indices{};
    // The producer's return address, for the fatal report only.
    std::uint32_t caller{};
};
// Billboards (billboards.hpp): then one FlatUniforms record and `quads`
// Billboard records.
struct QueuedBillboards {
    QueuedHead head{};
    MaterialHandle material{};std::array<TextureHandle,3> textures{};
    std::uint16_t quads{},reserved{};
    std::uint32_t caller{};
    BillboardFrame frame{};
};
// The lines of a material (lines.hpp): then one FlatUniforms record and the
// frame's points.
struct QueuedLines {
    QueuedHead head{};
    MaterialHandle material{};std::array<TextureHandle,3> textures{};
    std::uint32_t caller{};
    LineFrame frame{};
};
// Parameter slots and parts one queued model record carries (a shape with
// more takes several records).
constexpr unsigned maxQueuedSlots=24,maxQueuedParts=48;
// A model shape (some of its parts): then `slots` parameter records, at most
// maxQueuedSlots, whole (packed_uniforms.hpp pack, self-sized) or, where bit k
// of `repeats` is set, slot k's matrices alone (packMatrices): the rest of it
// is the last whole slot's, the same material. Never the first slot.
// An instance batch: a record of one slot, then for each of `copies` more models
// of the same data its GameDraw::detailed and that slot's matrices; the parts are
// drawn for each.
// An instance the game deforms: its DeformedArrays follow its slots. Then, for
// one that dissolves, its Dissolve.
struct QueuedDraw {
    QueuedHead head{};std::uint32_t derivedNormals{}; // bit k selects the record's k-th slot
    Model* model{};std::uint32_t repeats{},instance{};std::uint64_t revision{}; // instance: GameDraw::detailed
    std::uint8_t parts{},slots{},casterSlot{},cullOverride{},pixelOverride{},opacity{255},eyePattern{},copies{};
    std::array<std::uint16_t,maxQueuedParts> selection{};
    std::array<std::uint16_t,maxQueuedSlots> slotIds{};
    // Unlike the LOD hint (instance), this identity is also needed for
    // models whose parameter producer has a user record.
    std::uint32_t poseInstance{},poseShape{};
    // What the first slot holds beside its matrices and material, by the
    // producer's number (game::PassView::rest); 0: not said.
    std::uint32_t rest{},spare{};
};
static_assert(alignof(DrawUniforms)<=4&&sizeof(QueuedHead)%4==0&&sizeof(QueuedFlat)%4==0&&alignof(Vertex)<=4&&sizeof(QueuedDraw)%8==0&&sizeof(DrawUniforms)%4==0);
class GameDraw {
public:
    GameDraw()=default;GameDraw(const GameDraw&)=delete;GameDraw& operator=(const GameDraw&)=delete;
    bool initialize(Renderer&);
    // Existing game queue owns SDK FrameBegin/End. Admission must follow its
    // verified prior-work completion, before retiring/reusing native storage.
    bool beginExternalFrame(C3D_RenderTarget*);
    bool endExternalFrame();
    // sourceShapeForEachPart is compiled ownership metadata, not a display list.
    // This mapping is copied; model and producer/user storage remain borrowed.
    // `slotInputs`: the producer's own table, an entry per parameter slot, if
    // it has one and honours matricesOnly (UniformBinding::repeats); borrowed.
    bool bind(const void* instance,Model&,std::span<const unsigned> sourceShapeForEachPart,GameUniformProducer,void* user,
              const UniformBinding* slotInputs=nullptr);
    bool forget(const void* instance);
    Submission draw(const void* instance,unsigned shape);
    // Queued draws. prepareQueued (owner thread) writes the header and every
    // used slot's parameters into `record`; direct when they do not fit.
    // runQueued (the thread holding the GPU, in queue order) draws it.
    enum class Prepared:std::uint8_t{ready,direct,failed};
    // `cursor`: parts of the shape already in earlier records (advanced);
    // `more`: parts are left for another record. `others`: models of the same
    // data drawn after this one by the same record (QueuedDraw::copies), all
    // of them or direct. `hidden`: parts to leave out (outOfView).
    Prepared prepareQueued(const void* instance,unsigned shape,std::byte* record,std::size_t capacity,std::size_t& bytes,unsigned& cursor,bool& more,
                           std::span<const void* const> others={},const unseen::Pieces* hidden=nullptr);
    // The same record without the producer's: written once, in place, by
    // ShapePose::plain. Its size; 0: not such a shape, prepareQueued's then.
    std::size_t preparePlain(const void* instance,unsigned shape,std::byte* record,std::size_t capacity,const game::ShapePose&,
                             const game::PassView&,std::span<const void* const> others,const unseen::Pieces& hidden);
    // Owner side: the parts of a bound model's shape that show nothing between
    // `sides` when `posed`, that model or another of its data, draws them.
    // True: none of them does.
    bool outOfView(const void* instance,unsigned shape,const void* posed,const game::ShapePose&,const unseen::Sides& sides,unseen::Pieces& hidden);
    // Owner side: the shapes queued next are remembered for a shadow, which
    // the drawing side does as it draws them.
    bool casting()const{return casterSlot&&!depthOnlyPixels(pixelOverride);}
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
    // The vertices of the parts outOfView left out, where their record would
    // have had them, and how many of them show (unseen::Trial, mode 2).
    void checkHidden(const void* instance,unsigned shape,const void* posed,const unseen::Sides&,const unseen::Pieces&);
#endif
    Submission runQueued(const void* record,std::size_t bytes,void* output);
    // The drawing side's part of every queued record: the record's pass
    // target and scissor (set at a pass's first record). The caller holds the
    // renderer (Renderer::borrowerTls).
    Error enterQueued(const QueuedHead&,void* output);
    // Something else used the GPU context: the next record sets its target again.
    void resumeQueued(){drawnPass=0;}
    // Drawing side: the reusable parameter record of a queued flat or
    // foliage draw (the first queued slot's), the default record until the
    // caller changes it; drawingChanged names the sections it changed.
    DrawUniforms& drawingDefault(){drawnRest={};packed::reset(drawn[0],drawnDirty[0]);drawnDirty[0]={};return drawn[0];}
    void drawingChanged(std::uint32_t sections){drawnDirty[0].sections|=sections;}
    // Its numbers too small for the PICA, as zero (contracts.hpp); true: there were some.
    bool settleDrawing(){return settleUniforms(drawn[0]);}
    // Drawing side: one packed record into that same reusable record; its
    // size, 0 when malformed.
    std::size_t drawingUnpack(const std::byte* in,std::size_t available,const DrawUniforms*& out){
        out=&drawn[0];drawnRest={};return packed::unpack(in,available,drawn[0],drawnDirty[0]);
    }
    // Owner side: the shadow caster slot of the shapes drawn or queued next
    // (0: none). Their parts are remembered for Renderer::drawCasters.
    void setCaster(unsigned slot){casterSlot=std::uint8_t(slot<256?slot:0);}
    // Owner side: 0, or 1 + the Cull the shapes drawn or queued next take.
    void setCullOverride(unsigned value){cullOverride=std::uint8_t(value<=3?value:0);}
    // Owner side: the pixel operations the shapes drawn or queued next take
    // (PixelOverride, game::setShapePixel).
    void setAppearance(unsigned alpha,unsigned pattern){
        opacity=std::uint8_t(alpha<=255?alpha:255);eyePattern=std::uint8_t(pattern<=7?pattern:0);
    }
    void setPixelOverride(unsigned value){pixelOverride=pixelOverrideOf(value);}
    // Owner side: the shapes drawn or queued next show their models a second
    // time in this picture, from another side (game::setShapeScissor).
    void setSecondView(bool on){secondView=on;}
    // Owner side: Model::solidAlpha of a bound model's shape, else 0.
    std::uint8_t solidAlpha(const void* instance,unsigned shape);
    // Owner side: the vertices of the shapes drawn or queued next, when the
    // game deforms them (null positions: it does not).
    void setDeformed(const DeformedArrays& arrays){deformed=arrays;}
    bool deforming()const{return deformed.positions!=nullptr;}
    // The game's own memory that the record prepared last reads, and what lies
    // between: the arrays of a deformed model, the images of warps (`to` 0: none).
    struct Borrowed {
        std::uintptr_t from=~std::uintptr_t(0),to{};
        void add(const void* data,std::size_t bytes){
            const auto at=reinterpret_cast<std::uintptr_t>(data);
            if(data&&bytes){from=std::min(from,at);to=std::max(to,at+bytes);}
        }
    };
    const Borrowed& borrowed()const{return lent;}
    // Owner side: the image the shapes drawn or queued next dissolve by.
    void setDissolve(const Dissolve& value){dissolve=value;}
    bool empty()const;
    bool frameActive()const{return externalOpen;}
    bool onOwnerThread();
    void invalidateInputs(){if(submitting)invalidated=true;} // Owner only; poisons reentrant producers.
    Error error()const{return failure;}
private:
    friend class GameAssets;
    // shapes[part] and byShape (parts sorted by shape): one heap block of
    // 2 x partCount entries, made by bind and freed by forget.
    struct Binding {const void* instance{};Model* model{};GameUniformProducer producer{};void* user{};std::uint64_t revision{};
        std::uint16_t* shapes{};std::uint16_t* byShape{};
        const UniformBinding* inputs{};
        unsigned hiddenAt{}; // Its last picture with a part left out (outOfView).
    };
    bool fail(Error e){failure=e;return false;}
    // The number by which the renderer knows a model from one picture to the
    // next, to draw it with fewer triangles where it is small; 0: draw it whole.
    // A second view in one picture is: the first may have chosen from far away.
    // So is a shape whose place comes with the producer's `user`, not with its
    // model (a loose one, J3DModel.h): one picture may show it in many places.
    // And a model the game deforms: its lists were judged at rest.
    std::uint32_t detailed(const Binding& from,const void* instance)const{
        return secondView||from.user||deformed.positions?0:std::uint32_t(reinterpret_cast<std::uintptr_t>(instance));
    }
    Renderer* renderer{};
    // Bound model instances (a busy room holds well over a hundred). Searches
    // stop at bindingsUsed, one past the highest slot in use.
    std::array<Binding,512> bindings{};unsigned bindingsUsed{};
    std::span<Binding> liveBindings(){return {bindings.data(),bindingsUsed};}
    std::span<const Binding> liveBindings()const{return {bindings.data(),bindingsUsed};}
    Binding* bound(const void* instance); // Null: not bound, or its model has been unloaded.
    Binding* recent{};
    static constexpr auto instanceOf=[](const Binding& b){return b.instance;};
    instance_hints::Index shapeIndex;
    // One shared bounded draw workspace (direct draws, owner side): entry k
    // holds the k-th parameter slot the shape uses.
    std::array<DrawUniforms,maxShapeParts> uniforms{};
    std::array<packed::Dirty,maxShapeParts> uniformsDirty{}; // What each entry holds away from the default record.
    packed::Workspace packing; // Owner side: prepareQueued's producer record, packed into the queue record.
    // Drawing side only (runQueued and game::runQueued, on the thread that
    // holds the GPU): the queued records' slots, unpacked.
    std::array<DrawUniforms,maxQueuedSlots> drawn{};
    std::array<packed::Dirty,maxQueuedSlots> drawnDirty{};
    // What drawn[0] holds beside its matrices and material: the producer's
    // number and the renderer's (Renderer::KeptRest), 0 when something else
    // wrote there.
    struct DrawnRest {std::uint32_t record{},checked{};} drawnRest{};
    bool submitting{},invalidated{},externalOpen{};Error failure=Error::none;
    std::uint8_t casterSlot{}; // Owner side (setCaster).
    std::uint8_t cullOverride{}; // Owner side (setCullOverride).
    std::uint8_t opacity{255},eyePattern{};
    std::uint8_t pixelOverride{}; // Owner side (setPixelOverride).
    bool secondView{}; // Owner side (setSecondView).
    DeformedArrays deformed{}; // Owner side (setDeformed).
    Dissolve dissolve{}; // Owner side (setDissolve).
    Borrowed lent{}; // Owner side (borrowed).
    std::uint32_t drawnPass{}; // Drawing side only: the queued pass the target was set for.
    bool passScissorMoved{}; // Drawing side only: a kept flat record set its own scissor (keepTarget).
public:
    unsigned refusal{}; // Owner side, cold: why draw() refused (1 binding, 2 shape, 3 producer, 4 over maxShapeParts parts, else the model's).
};
namespace game {GameDraw& bindings();Renderer& renderer();}
}
