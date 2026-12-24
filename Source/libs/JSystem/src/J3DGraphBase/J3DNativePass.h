#pragma once
#include "JSystem/J3DGraphBase/J3DPacket.h"
#include "JSystem/J3DGraphBase/J3DShape.h"
#include "JSystem/J3DGraphBase/J3DMaterial.h"
#include "JSystem/J3DGraphBase/J3DNativeInstances.h"
#include "JSystem/J3DGraphBase/J3DNativeValues.h"
#include "JSystem/J3DGraphAnimator/J3DModelData.h"
#include "d/d_native_lod.h"
#include "../../../../platforms/3ds/native/face_patterns.hpp"
#include "JSystem/J3DGraphAnimator/J3DModel.h"
#include "../../../../platforms/3ds/native/game_draw_api.hpp"
#include "../../../../platforms/3ds/native/model_profile.hpp"
#include "../../../../platforms/3ds/native/solid_shapes.hpp"
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
#include "../../../../platforms/3ds/native/chain_draw.hpp"
#include "../../../../platforms/3ds/runtime/stereo.hpp"
#endif

extern "C" bool duskNativeGameDrawBegin(void** target);
extern "C" void duskNativeGameDrawEnd(void);
extern "C" bool duskNativeQueuedPassBegin(void** target);
extern "C" void duskNativeQueuedPassEnd(void);
extern unsigned g_j3dNativeRefusalLine; // J3DModel.cpp: the producer check that refused.
extern unsigned g_j3dNativeRefusalValue;            // J3DModel.cpp: a value that check saw (cold).
extern unsigned long long g_j3dNativeRefusalSource; // J3DModel.cpp: model source hash, first 8 bytes.
extern const J3DModelData* g_j3dNativeRefusalModel; // J3DModel.cpp: the model data the producer last read.
// J3DModel.cpp: a loose material shape, drawn now or queued.
bool J3DNativeDrawLoose(J3DNativeLooseShape& shape, unsigned index);
dusk::pica::game::Queued J3DNativeQueueLoose(J3DNativeLooseShape& shape, unsigned index);

// Each uninterrupted sequence of native materials owns the Citro3D context.
// No sorting, list comparison, tape writes or transitions between shapes.
// End the sequence before every other packet, including nested draw buffers.
// Queued: the game thread builds each shape's parameters and the GX worker
// draws them in queue order (gxJobNativeDraw). A shape that cannot be queued
// (a model to admit, a queue that does not accept) is drawn here after a
// sync, and the next shape tries the queue again.
class J3DNativePass {
    enum Mode : unsigned char { idle, queued, direct };
    Mode mode = idle;
    bool queuedAny = false;
    bool queueRefused = false; // The queue did not accept this sequence: direct to its end.

    void beginDirect() {
        void* framebuffer = nullptr;
        if (!duskNativeGameDrawBegin(&framebuffer))
            OSPanic(__FILE__, __LINE__, "Unsafe native game draw boundary");
        mode = direct;
        if (!dusk::pica::game::target(framebuffer)) {
            finish();
            OSPanic(__FILE__, __LINE__, "%s", dusk::pica::game::failure());
        }
    }
    // Asset/shape validation can fail before the producer runs. In that
    // case the last producer's pointer may refer to a deleted room.
    static void startShape(const J3DModelData* data) {
        g_j3dNativeRefusalModel = data;
        g_j3dNativeRefusalSource = 0;
        g_j3dNativeRefusalValue = 0;
        g_j3dNativeRefusalLine = 0;
    }
    // A shape whose parameters the producer refused (g_j3dNativeRefusalLine
    // names the check): left out and counted, reported once per check, so a
    // sweep of the game finds every open case at once. Other failures stay fatal.
    static bool leftOut(unsigned index) {
        // A late failure of a split record already changed the picture.
        if (dusk::pica::game::submittedParts() != 0) return false;
        unsigned line = g_j3dNativeRefusalLine;
        // After a room-to-room hop in R_SP01 a
        // shape was refused without a named check (model 4d67aa15...,
        // shape 13: refusal 3 by the producer, or invalid asset with no
        // refusal code) and the game stopped. A refusal before anything was
        // submitted is left out too, reported once per model as line 1 with
        // the refusal code plus one as its value (0x1000 plus the asset
        // error: no usable asset, game_draw_api.hpp unusableModelStops).
        if (line == 0) {
            if (const unsigned code = dusk::pica::game::refusedBeforeSubmit()) {
                line = 1;
                g_j3dNativeRefusalValue = code;
            }
        }
        if (line == 0) return false;
        // Once per check and model (a sweep names every model a check hits).
        static unsigned long long seen[256];
        static unsigned seenCount;
        const unsigned total = ++dusk::pica::game::omittedShapes;
        if (!g_j3dNativeRefusalSource && g_j3dNativeRefusalModel) {
            const auto& sha = g_j3dNativeRefusalModel->getNativeSource().sha256;
            for (unsigned b = 0; b < 8; ++b) g_j3dNativeRefusalSource = (g_j3dNativeRefusalSource << 8) | sha[b];
        }
        // A model without a source is known by its address.
        const unsigned long long model =
            g_j3dNativeRefusalSource ? g_j3dNativeRefusalSource : reinterpret_cast<std::uintptr_t>(g_j3dNativeRefusalModel);
        const unsigned long long key = (model << 12) ^ line;
        bool first = true;
        for (unsigned i = 0; i < seenCount; i++) {
            if (seen[i] == key) return true;
            if (seen[i] >> 12 == key >> 12) first = false;
        }
        if (seenCount >= 256) return true;
        seen[seenCount++] = key;
        OSReport("Native shape left out: producer line %u, shape %u (%u left out so far), value 0x%x, model %016llx\n", line, index, total,
                 g_j3dNativeRefusalValue, g_j3dNativeRefusalSource);
        if (first && dusk::pica::game::modelLeftOut) dusk::pica::game::modelLeftOut(g_j3dNativeRefusalModel);
        return true;
    }
    // A shadow caster's shapes in the scene camera are remembered for the
    // caster pass (d_drawlist.cpp, as J3DShapePacket::draw tags them).
    struct CasterScope {
        explicit CasterScope(unsigned slot) { dusk::pica::game::setShadowCaster(slot); }
        ~CasterScope() { dusk::pica::game::setShadowCaster(0); }
    };
    // A blend-shape face (a cutscene's Midna or Link): its vertices are
    // where its last calc() put them, not the asset's own. Never one of an
    // instance batch (J3DDrawBuffer.cpp).
    struct DeformScope {
        const bool on;
        explicit DeformScope(J3DModel& model) : on(model.mDeformData != nullptr) {
            if (on) dusk::pica::game::setShapeDeform(model.nativeDeformedArrays());
        }
        ~DeformScope() { if (on) dusk::pica::game::setShapeDeform({}); }
    };
    // Link on the way through a portal: the image that cuts the model away,
    // where the material's last matrix lays it (d_resorce.cpp setWarpSRT).
    struct DissolveScope {
        bool on = false;
        DissolveScope(J3DModel& model, const J3DShape& shape) {
            const auto* data = model.getModelData();
            const void* image = data != nullptr ? data->getNativeDissolve() : nullptr;
            if (image == nullptr) return;
            const J3DNativeMaterial material(shape.getMaterial(), &model);
            on = dusk::pica::game::setShapeDissolve(image, material.getTexMtx(material.getTexGenNum() - 1)->getMtx());
        }
        ~DissolveScope() { if (on) dusk::pica::game::setShapeDissolve(nullptr); }
    };
    template <class Draw> void drawDirect(Draw draw, unsigned index) {
        if (!draw()) {
            if (leftOut(index)) return;
            finish();
            OSPanic(__FILE__, __LINE__, "%s (submitted parts=%u, producer line %u, shape %u)",
                    dusk::pica::game::failure(), dusk::pica::game::submittedParts(),
                    g_j3dNativeRefusalLine, index);
        }
    }
public:
    J3DNativePass() = default;
    J3DNativePass(const J3DNativePass&) = delete;
    J3DNativePass& operator=(const J3DNativePass&) = delete;
    ~J3DNativePass() { finish(); }

    void finish() {
        const Mode was = mode;
        mode = idle;
        if (was == queued) {
            dusk::pica::game::endQueuedPass();
            if (queuedAny) duskNativeQueuedPassEnd();
        }
        queuedAny = false;
        if (was != direct) return;
        duskNativeGameDrawEnd();
    }

    // finish() and a fresh sequence: the queue may be tried again.
    void reset() {
        finish();
        queueRefused = false;
    }

    void shape(const J3DShapePacket& packet) {
        if (packet.checkFlag(J3DShpFlag_Hidden) || !packet.getShape()) return;
        if (dusk::pica::game::shapesClippedAway) return; // setShapeScissor: no pixel left.
        DUSK_PAINT_SPAN(span, shape);
        countShape();
        auto* model = packet.getModel();
        j3dSys.setModel(model);
        if (!model) {
            finish();
            OSPanic(__FILE__, __LINE__, "Native shape packet without a model");
        }
        const unsigned index = packet.getShape()->getIndex();
        const auto* data=model->getModelData();
        startShape(data);
        unsigned opacity=model->mNativeFadePhase==dNativeLod::drawPhase ? model->mNativeFade : 255;
        if(packet.mRoomDetail!=J3DShapePacket::distantBackdrop && packet.mRoomOpacity<opacity)
            opacity=packet.mRoomOpacity;
        if(!opacity)return;
        unsigned pattern=0;
        const auto patterns=data?dusk::pica::face::patterns(data->getNativeSource().sha256):0;
        if(patterns){
            auto* mat=packet.getShape()->getMaterial();
            if(mat && mat->getIndex()<(patterns==6?1:2))
                pattern=dusk::pica::face::pattern(mat->getTexNo(0),patterns);
        }
        struct AppearanceScope {
            ~AppearanceScope(){dusk::pica::game::setShapeAppearance(255,0);}
        } appearance;
        dusk::pica::game::setShapeAppearance(opacity,pattern);
        if (const auto* batch = J3DNativeInstancesOf(model)) instances(packet, *batch, index);
        else posed(*model, packet, index);
    }

    // A material shape drawn outside a J3DModel (J3DModel.h
    // J3DNativeLooseShape; keyed by its model data).
    void loose(J3DNativeLooseShape& shape, unsigned index) {
        DUSK_PAINT_SPAN(span, shape);
        countShape();
        startShape(shape.data);
        submit(index, [&shape, index] { return J3DNativeQueueLoose(shape, index); },
               [&shape, index] { return J3DNativeDrawLoose(shape, index); });
    }

private:
    void posed(J3DModel& model, const J3DShapePacket& packet, unsigned index) {
        const unsigned slot = packet.getBaseMtxPtr() == (Mtx*)j3dSys.getViewMtx() ? model.mNativeShadowSlot : 0;
        // Entered for its shadow alone (mDoExt_modelShadowDL): nothing without a tile, nor in a mirror.
        if (model.mNativeShadowSlot & dusk::pica::shadowOnly && !(slot & ~dusk::pica::shadowOnly)) return;
        CasterScope caster(slot);
        DeformScope deform(model);
        DissolveScope dissolve(model, *packet.getShape());
        submit(index, [&model, index] { return model.queueNativeShape(index); },
               [&model, index] { return model.drawNativeShape(index); });
    }
    // An instance batch (J3DNativeInstances.h): `packet`'s model, the last of
    // the set, was entered for all of them. It is drawn first and the others
    // after it in reverse, as the packets of their own entries would be: one
    // record, the material once and each model's matrices. Each model on its
    // own where that cannot be (the carrier still to admit, a full queue, a
    // shadow caster among them: the drawing side remembers one slot a record).
    void instances(const J3DShapePacket& packet, const J3DNativeInstances& batch, unsigned index) {
        auto& stats = J3DNativeInstancesStats();
        const void* others[J3DNativeInstances::maxModels];
        unsigned count = 0;
        bool casters = packet.getModel()->mNativeShadowSlot != 0;
        const unsigned material = packet.getShape()->getMaterial()->getIndex();
        for (int i = batch.count - 2; i >= 0; i--) {
            auto* model = batch.models[i];
            // Only the carrier had its viewCalc, and a mirror moves the base
            // of the packets it draws. Its entry kept the values of all.
            model->getShapePacket(index)->setBaseMtxPtr(packet.getBaseMtxPtr());
            j3dNativeValues.share(packet.getModel()->getMatPacket(material), model->getMatPacket(material));
            casters |= model->mNativeShadowSlot != 0;
            others[count++] = model;
        }
        if (!casters && queueOpen()) {
            DUSK_PAINT_SPAN(queueSpan, queue);
            if (packet.getModel()->queueNativeShape(index, {others, count}) == dusk::pica::game::Queued::queued) {
                queuedAny = true;
                stats.draws++;
                stats.instances += batch.count;
#if defined(DUSK_GAME_DIAGNOSTICS)
                stats.block[0]++;
                stats.block[1] += batch.count;
#endif
                return;
            }
        }
        stats.why = casters ? "shadow caster" : "not queued";
        stats.alone += batch.count;
#if defined(DUSK_GAME_DIAGNOSTICS)
        stats.block[2] += batch.count;
#endif
        for (int i = batch.count - 1; i >= 0; i--) {
            j3dSys.setModel(batch.models[i]);
            startShape(batch.models[i]->getModelData());
            posed(*batch.models[i], packet, index);
        }
        j3dSys.setModel(packet.getModel());
    }
    static void countShape() {
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
        if (dusk::pica::profile::paintTimers) ++dusk::pica::profile::paintParts.shapes;
#endif
    }
    template <class Draw> void drawTimed(Draw draw, unsigned index) {
        DUSK_PAINT_SPAN(span, direct);
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
        if (dusk::pica::profile::paintTimers) ++dusk::pica::profile::paintParts.directShapes;
#endif
        drawDirect(draw, index);
    }
    // The sequence's queued pass, opened by its first shape.
    bool queueOpen() {
        if (mode == idle && !queueRefused) {
            void* framebuffer = nullptr;
            if (duskNativeQueuedPassBegin(&framebuffer) && dusk::pica::game::beginQueuedPass(framebuffer))
                mode = queued;
            else {
                dusk::pica::game::refusedQueuedPass();
                queueRefused = true;
            }
        }
        return mode == queued;
    }
    template <class Queue, class Draw> void submit(unsigned index, Queue queue, Draw draw) {
        if (queueOpen()) {
            dusk::pica::game::Queued queuedAs;
            {
                DUSK_PAINT_SPAN(queueSpan, queue);
                queuedAs = queue();
            }
            switch (queuedAs) {
            case dusk::pica::game::Queued::queued:
                queuedAny = true;
                return;
            case dusk::pica::game::Queued::failed:
                if (leftOut(index)) return;
                finish();
                OSPanic(__FILE__, __LINE__, "%s (producer line %u, shape %u)", dusk::pica::game::failure(),
                        g_j3dNativeRefusalLine, index);
            case dusk::pica::game::Queued::direct:
                break;
            }
            // This shape alone on the game thread; the next one queues again.
            finish();
            beginDirect();
            g_j3dNativeRefusalLine = 0;
            drawTimed(draw, index);
            finish();
            return;
        }
        if (mode == idle) beginDirect();
        drawTimed(draw, index);
    }

public:

#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
    bool chainRun(J3DShapePacket*& packet) {
        namespace batch = dusk::pica::chain;
        auto* first = packet->getModel();
        auto* data = first ? first->getModelData() : nullptr;
        if (!data || data->getNativeSource().sha256 != batch::key) return false;
        ++batch::candidates;
        const auto* binding = batch::binding(data->getNativeSource());
        if (!binding || binding->material != 1 || data->getMaterialNum()!=1 ||
            binding->motionCode || batch::packets || dusk::native::stereo::frameActive()) {
            ++batch::unavailable;
            return false;
        }
        // The simple-model list is submitted as normal shape packets.
        // Only batch four adjacent links with the same material and mesh.
        // Copy each model's own normal matrix, including nonuniform scale.
        dusk::pica::Palette all{}, part{};
        all.count = 0;
        auto* last = packet;
        J3DModel* lastModel = nullptr;
        for (unsigned n=0; n<batch::copies; ++n) {
            if (n) last = static_cast<J3DShapePacket*>(last->getNextPacket());
            auto* m = last ? last->getModel() : nullptr;
            if (!m || m->getModelData()!=data || !last->getShape() ||
                last->getShape()!=packet->getShape() || last->checkFlag(J3DShpFlag_Hidden) ||
                m->mNativeShadowSlot || m->mNativeFade!=255 ||
                !m->copyNativePalette(*binding,part) || !batch::append(all,part)) {
                ++batch::partial;
                return false;
            }
            lastModel = m;
        }
        batch::packets = &all;
        shape(*packet);
        batch::packets = nullptr;
        packet = last;
        j3dSys.setModel(lastModel);
        ++batch::combined;
        return true;
    }
#endif
    void material(J3DMatPacket& material) {
        j3dSys.setTexture(material.mpTexture);
        unsigned count = 0;
        for (auto* packet = material.getShapePacket(); packet;
             packet = static_cast<J3DShapePacket*>(packet->getNextPacket())) {
            if (++count > 1024) {
                finish();
                OSPanic(__FILE__, __LINE__, "Native model packet chain exceeds its bound");
            }
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
            if (dusk::pica::chain::enabled && count<=1021 && chainRun(packet)) {
                count+=dusk::pica::chain::copies-1;
                continue;
            }
#endif
            coloured(*packet);
        }
    }

private:
    // A shape of a material packet, with the blend and depth write its actor
    // gave it (J3DModel::setNativePixels). One of a see-through body that its
    // joint packet left to this draw writes its depth too (solid_shapes.hpp).
    void coloured(const J3DShapePacket& packet) {
        unsigned pixels = packet.getNativePixels();
        auto* body = dusk::pica::solidShapes.find(packet.getModel(), J3DModel::sNativePaintSerial);
        if (body && packet.getShape() && packet.getShape()->getIndex() < dusk::pica::SolidShapes::shapes) {
            const unsigned long long bit = 1ull << packet.getShape()->getIndex();
            body->coloured |= bit;
            if (body->solid & bit) {
                body->solid &= ~bit;
                pixels = dusk::pica::solidPixels;
            }
        }
        if (pixels == dusk::pica::ownPixels) {
            shape(packet);
            return;
        }
        dusk::pica::game::setShapePixel(pixels);
        shape(packet);
        dusk::pica::game::setShapePixel(dusk::pica::ownPixels);
    }
};
