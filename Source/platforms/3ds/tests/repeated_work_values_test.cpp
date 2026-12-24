// The values of a native draw (logic.txt drawvalues, J3DModel.cpp nativeGameParameters). The game's
// own file and material blocks, compiled for this computer as the 3DS compiles them, fill a record
// twice from the same live material: with the short ways for the usual values and without. Record,
// answer, refusing check and what the fatal report reads must be the same, bit for bit. What both
// share (the walk over the light slots, the colours and registers asked for, the scene's lights) is
// checked against what the test put into the material.
// And the slots J3DNativePlain.h writes straight into the queue's record: byte for byte what the
// producer and packed::pack leave there, for the shapes of one queued pass one after another.
#define DUSK_GAME_DIAGNOSTICS 1
#include "repeated_work.hpp"
#include <cfenv>
#include <cmath>
#include <cstddef>
#include <memory>
#if defined(__x86_64__)
#include <immintrin.h>
#endif
#include "JSystem/J3DGraphAnimator/J3DModel.h"
#include "JSystem/J3DGraphAnimator/J3DMtxBuffer.h"
#include "JSystem/J3DGraphBase/J3DDrawBuffer.h"
#include "JSystem/J3DGraphBase/J3DMaterial.h"
#include "JSystem/J3DGraphBase/J3DNativeValues.h"
#include "JSystem/J3DGraphBase/J3DSys.h"
#include "d/d_kankyo.h"
#include "d/d_native_logic.h"
#include "../native/actor_lights.hpp"
#include "../native/channel_default.hpp"
#include "../native/game_draw_api.hpp"
#include "../native/joint_table.hpp"
#include "../native/packed_uniforms.hpp"

using dusk::pica::DrawUniforms;
using dusk::pica::UniformBinding;

namespace dNativeLogic {
Census census;
bool g_timing;
unsigned char g_slotBoxes = On, g_jointWalk = On, g_drawValues = On;
}  // namespace dNativeLogic
extern unsigned g_j3dNativeRefusalLine, g_j3dNativeRefusalValue;
extern unsigned long long g_j3dNativeRefusalSource;
bool testDrawValues(const void* instance, const UniformBinding&, DrawUniforms&, void* user) noexcept;  // cut_values()
std::byte* testPlainRecord(const void* instance, const UniformBinding&, const dusk::pica::game::PassView&, std::byte* at, bool matrices) noexcept;

// What the file names and a record does not need.
DUSK_GAME_DATA J3DMtxCalc* J3DJoint::mCurrentMtxCalc;
DUSK_GAME_DATA J3DDrawBuffer::sortFunc J3DDrawBuffer::sortFuncTable[6];
DUSK_GAME_DATA bool J3DShapeMtx::sLODFlag;
JKRDisposer::JKRDisposer() : mLink(this) {}
JKRDisposer::~JKRDisposer() {}
J3DTexture::~J3DTexture() {}
void J3DTexture::loadGXTexObj(u16) {}
void J3DTexture::releaseNativeTexture(u16) {}
void J3DTexture::retainNativeTexture(u16, const ResTIMG&) {}
void J3DMtxBuffer::initialize() {}
void J3DShape::initialize() {}
void J3DShape::draw() const {}
void J3DShape::drawFast() const {}
void J3DShape::simpleDraw() const {}
void J3DShape::simpleDrawCache() const {}
void J3DVertexBuffer::init() {}
J3DVertexBuffer::~J3DVertexBuffer() {}
unsigned reports;
extern "C" void OSReport(const char*, ...) { reports++; }
// The queued pass: its camera and its number.
dusk::pica::Matrix cameraRows;
dusk::pica::game::PassView queuedPass = {&cameraRows, 400.f, 240.f, 0};
bool dusk::pica::game::applyCamera(DrawUniforms& uniforms) {
    uniforms.linearFog.canvasWidth = queuedPass.canvasWidth, uniforms.linearFog.viewportWidth = queuedPass.viewportWidth;
    uniforms.viewProjection = cameraRows;
    return true;
}
void dusk::pica::game::forget(const void*) {}
bool dusk::pica::copyGamePalette(const UniformBinding& binding, unsigned, const float (*)[3][4], const float (*)[3][3], Palette& out) {
    out.count = binding.paletteCount;
    out.form = NormalForm::rows;
    return true;
}
class J3DModelLoader {  // the class a table lets set these
public:
    static void fill(J3DModelData& data, J3DMaterial** list, J3DTexture* textures, u32 flags) {
        data.mFlags = flags;
        data.mMaterialTable.mMaterialNum = 1;
        data.mMaterialTable.mMaterialNodePointer = list;
        data.mMaterialTable.mTexture = textures;
    }
    static void joints(J3DModelData& data, u16 joints, u16 envelopes, u16 matrices, u8* kinds, BE(u16)* places, bool billboard) {
        data.mJointTree.mJointNum = joints, data.mJointTree.mWEvlpMtxNum = envelopes, data.mShapeTable.mShapeNum = 1, data.mbHasBillboard = billboard;
        data.mJointTree.mDrawMtxData.mEntryNum = matrices, data.mJointTree.mDrawMtxData.mDrawMtxFlag = kinds, data.mJointTree.mDrawMtxData.mDrawMtxIndex = places;
    }
};
struct J3DShapeFactory {
    static void fill(J3DShape& shape, GXVtxDescList* described) { shape.mIndex = 0, shape.mVtxDesc = described, shape.mShapeMtx = none; }
    static inline J3DShapeMtx* none[1] = {};
};

// The scene's lights (d_kankyo.cpp).
static u16 lightMaskData[8] = {GX_LIGHT0, GX_LIGHT1, GX_LIGHT2, GX_LIGHT3, GX_LIGHT4, GX_LIGHT5, GX_LIGHT6, GX_LIGHT7};
static LightStatus lightStatusData[8];
#include "cut_lights.inc"

namespace {
constexpr float unorm = 1.f / 255;
struct Counts {
    unsigned long long whole, refused, loose, own, bytes, outside, signedOnes, lights, blackLights, badFalloffs, sceneLights, warps, warpsRefused, unwarped, baked;
    // Of the slots written straight into the record: all, those with lights, scene lights, a copy's own values, fog, the default
    // for a missing colour, registers, signed ones, a moved coordinate, one projected, a pattern, blended joints, joints composed by this way; matrices alone;
    // and what it left to the producer: slots the producer refused, movable scenery.
    unsigned long long plain, plainLit, plainScene, plainOwn, plainFog, plainDefault, plainRegisters, plainSigned, plainMoved, plainProjected, plainPattern,
        plainBlended, plainComposed, plainMatrices, leftRefused, leftScenery;
} counts;

f32 real(Random& r, f32 low, f32 high) { return low + (high - low) * f32(r.below(1 << 20)) / f32(1 << 20); }

// Falloffs k0, k1, k2 and whether the record takes a light that has them: on the console a number
// below the normal ones is a zero.
struct Falloff { f32 k[3]; bool usable; };
const f32 tiny = 1e-42f, smallest = 1.17549435e-38f, most = 1048576.f, more = std::nextafter(most, INFINITY);
const Falloff falloffs[] = {
    {{1.f, 0.f, 1e-6f}, true}, {{1.f, 0.f, 0.f}, true}, {{0.f, 1e-3f, 0.f}, true}, {{0.f, 0.f, 1e-9f}, true}, {{-1.f, 0.f, 0.f}, true},
    {{0.f, 0.f, 0.f}, false}, {{-0.f, 0.f, -0.f}, false}, {{tiny, 0.f, 0.f}, false}, {{0.f, -tiny, tiny}, false}, {{tiny, 1.f, 0.f}, true},
    {{smallest, 0.f, 0.f}, true}, {{0.f, 0.f, -smallest}, true}, {{most, 0.f, 0.f}, true}, {{1.f, -most, 0.f}, true}, {{more, 0.f, 0.f}, false},
    {{1.f, 0.f, -more}, false}, {{1.f, 3e30f, 0.f}, false}, {{INFINITY, 0.f, 0.f}, false}, {{1.f, 1.f, -INFINITY}, false}, {{NAN, 1.f, 1.f}, false},
    {{1.f, NAN, 0.f}, false}, {{0.f, 0.f, -NAN}, false}};
const Falloff& falloff(Random& r) { return falloffs[r.below(3) ? r.below(5) : r.below(std::size(falloffs))]; }

// A register's part: nearly always a byte.
s16 part(Random& r, bool wild) {
    static const s16 edges[] = {-1, 256, -256, 255, 0, 1023, -1024, 1024, -1025, 511, 32767, -32768};
    if (!wild || r.below(2)) return s16(r.below(256));
    return r.below(2) ? edges[r.below(std::size(edges))] : s16(int(r.below(2048)) - 1024);
}

// One material with every block the game makes, and the model and the data it belongs to.
struct World {
    J3DColorBlockLightOn lit;
    J3DColorBlockLightOff unlit;
    J3DColorBlockNull noColours;
    J3DTexGenBlockBasic coordinates;
    J3DTevBlockNull tevNull;
    J3DTevBlock1 tev1;
    J3DTevBlock2 tev2;
    J3DTevBlock4 tev4;
    J3DTevBlock16 tev16;
    J3DTevBlockPatched tevPatched;
    J3DIndBlockFull indirect;
    J3DIndBlockNull noIndirect;
    J3DPEBlockFull pixels;
    J3DPEBlockOpa noFog;
    J3DLightObj lights[8];
    const Falloff* falls[8];
    J3DTexMtx matrices[8];
    J3DMaterial material;
    J3DMaterial* list[1] = {&material};
    struct Images {
        ResTIMG header[2];
        u8 texels[2][64];
    } images = {};
    std::unique_ptr<J3DTexture> textures;
    alignas(J3DModelData) u8 dataBytes[sizeof(J3DModelData)] = {};
    J3DModelData& data = *reinterpret_cast<J3DModelData*>(dataBytes);  // zero, as its constructor leaves it
    J3DMtxBuffer buffer;
    Mtx draw = {};
    Mtx33 normal = {};
    Mtx* draws[1] = {&draw};
    Mtx33* normals[1] = {&normal};
    J3DMatPacket packet;
    J3DModel model;
    J3DNativeValues own;
    J3DLightInfo ownLights[8];
    const Falloff* ownFalls[8];
    J3DTexMtx ownMatrices[8];
    bool copies;  // The model has values of its own.
    J3DNativeLooseShape loose = {};
    J3DNativeLight looseLights[8];
    UniformBinding binding;
    // The matrices of a ConcatView model and of another of its data (an instance batch), and the shape they pose.
    struct Pose {
        Mtx base, joints[4], envelopes[2];
        u8 unscaled[4];
    } pose, twinPose;
    u8 kinds[6];
    BE(u16) places[6];
    GXVtxDescList described[3];
    J3DShape shape;
    J3DShapePacket shapePacket, twinPacket;
    J3DMtxBuffer twinBuffer;
    J3DModel twin;
    bool scenery;  // The model's entry kept its fog and lights (actor_fog.hpp, actor_lights.hpp).

    World() {
        for (int i = 0; i < 2; i++) {
            ResTIMG& h = images.header[i];
            h.format = GX_TF_I8, h.width = 8, h.height = 8, h.mipmapCount = 1, h.minFilter = h.magFilter = GX_LINEAR;
            h.imageOffset = s32(images.texels[i] - reinterpret_cast<u8*>(&h));
        }
        textures.reset(new J3DTexture(2, images.header));
        buffer.mpDrawMtxArr[1] = draws, buffer.mpNrmMtxArr[1] = normals, buffer.mMtxNum = 1, buffer.mCurrentViewNo = 0;
        model.mModelData = &data, model.mMtxBuffer = &buffer, model.mMatPacket = &packet;
        material.mIndex = 0, material.mShape = &shape;
        loose.data = &data, loose.lights = looseLights;
        J3DShapeFactory::fill(shape, described);
        twinBuffer.mMtxNum = 1, twinBuffer.mCurrentViewNo = 0;
        twin.mModelData = &data, twin.mMtxBuffer = &twinBuffer, twin.mMatPacket = &packet;
        posed(model, buffer, shapePacket, pose), posed(twin, twinBuffer, twinPacket, twinPose);
    }
    void posed(J3DModel& m, J3DMtxBuffer& b, J3DShapePacket& p, Pose& from) {
        b.mpUserAnmMtx = from.joints, b.mpWeightEvlpMtx = from.envelopes, b.mpScaleFlagArr = from.unscaled;
        p.setBaseMtxPtr(&from.base), m.mShapePacket = &p;
    }

    void light(Random& r, J3DLightInfo& l, const Falloff*& fall) {
        l.mLightPosition = {real(r, -900, 900), real(r, -900, 900), real(r, -900, 900)};
        l.mLightDirection = {real(r, -1, 1), real(r, -1, 1), real(r, -1, 1)};
        l.mColor = {u8(r.next()), u8(r.next()), u8(r.next()), u8(r.next())};
        if (r.below(4) == 0) l.mColor.r = l.mColor.g = l.mColor.b = 0;
        if (r.below(4) == 0) l.mColor.a = 0;
        l.mCosAtten = {real(r, -9, 9), real(r, -9, 9), real(r, -9, 9)};
        fall = &falloff(r);
        l.mDistAtten = {fall->k[0], fall->k[1], fall->k[2]};
    }
    void matrix(Random& r, J3DTexMtx& m) {
        static const u8 modes[] = {0, 0, 0, 0, 1, 6, 7, 8, 9, 9, 5, 10};
        J3DTexMtxInfo& info = m.getTexMtxInfo();
        info.mInfo = u8(modes[r.below(std::size(modes))] | (r.below(2) ? 0x80 : 0)), info.mProjection = u8(r.below(2));
        info.mSRT = {real(r, .1f, 8.f), real(r, .1f, 8.f), s16(r.next()), real(r, -2, 2), real(r, 0, 5)};
        for (int i = 0; i < 16; i++) (&info.mEffectMtx[0][0])[i] = i % 5 ? real(r, -1, 1) : 1.f;
        for (int i = 0; i < 12; i++) (&m.getMtx()[0][0])[i] = real(r, -4, 4);
    }
    void fog(Random& r, J3DFogInfo& f) {
        static const u8 types[] = {0, 2, 2, 2, 4, 5, 6, 7};
        f.mType = r.below(80) ? types[r.below(std::size(types))] : 3, f.mAdjEnable = u8(r.below(80) ? r.below(2) : 2), f.mCenter = u16(r.below(640));
        f.mStartZ = real(r, 1, 9000), f.mEndZ = r.below(20) ? f.mStartZ + real(r, 1, 9000) : f.mStartZ;
        f.mColor = {u8(r.next()), u8(r.next()), u8(r.next()), u8(r.next())};
        for (auto& radius : f.mFogAdjTable.r) radius = u16(r.below(400) ? 1 + r.below(4095) : r.below(5000));
    }
    void joints(Random& r, Pose& p) {
        Mtx* const all[] = {&p.base, &p.joints[0], &p.joints[1], &p.joints[2], &p.joints[3], &p.envelopes[0], &p.envelopes[1]};
        for (Mtx* m : all) {
            for (int i = 0; i < 12; i++) (&(*m)[0][0])[i] = i % 4 == 3 ? real(r, -900, 900) : real(r, -2, 2);
            if (r.below(12) == 0) for (int i = 0; i < 3; i++) (*m)[i][r.below(3)] = r.below(2) ? 0.f : tiny;  // Flat: no inverse.
        }
        for (u8& flag : p.unscaled) flag = u8(r.below(3));
    }
    // Coordinates as the game leaves them: unit 0's now and then projected from the position, in a model of post matrices the
    // register J3DTexGenBlockPatched::calcPostTexMtx gives each.
    void generators(Random& r) {
        const bool post = data.checkFlag(0x20);
        for (int i = 0; i < 8; i++) {
            J3DTexCoord& coordinate = *coordinates.getTexCoord(i);
            const bool projected = r.below(6) == 0;
            if (projected) {
                coordinate.mTexGenType = GX_TG_MTX3x4, coordinate.mTexGenSrc = GX_TG_POS, coordinate.setTexGenMtx(u8(r.below(20) ? GX_TEXMTX0 + 3 * i : GX_IDENTITY));
                for (J3DTexMtx* m : {&matrices[i], &ownMatrices[i]}) m->getTexMtxInfo().mInfo = u8((r.below(20) ? 8 + r.below(2) : r.below(12)) | (r.below(2) ? 0x80 : 0));
            }
            if (r.below(6) == 0) {  // An animation at rest: its matrix changes nothing, but perhaps the sign of a zero.
                for (J3DTexMtx* m : {&matrices[i], &ownMatrices[i]}) MTXIdentity(m->getMtx()), m->getMtx()[r.below(2)][2] = r.below(4) ? 0.f : -0.f;
                if (r.below(6) == 0) matrices[i].getMtx()[0][1] = -0.f;
            }
            coordinate.resetTexMtxReg();
            if (post && r.below(20)) coordinate.setTexMtxReg(projected ? 0 : GX_IDENTITY);
        }
    }
    // What tells the shapes of one queued pass apart, and what a build may switch.
    void another(Random& r) {
        if (r.below(4) == 0) generators(r);
        J3DColorChan chan;
        chan.mColorChanID = channel(r, r.below(4) != 0);
        if (r.below(2)) lit.setColorChan(0, chan);
        if (r.below(4) == 0) fog(r, *pixels.getFog());
        J3DFogInfo& now = copies ? own.fog : *pixels.getFog();  // Only its colour, only its last radius.
        if (r.below(4) == 0) now.mColor.b ^= 1;
        if (r.below(4) == 0) now.mFogAdjTable.r[9] = u16(1 + r.below(4095));
        if (r.below(4) == 0) copies = !copies, packet.mNativeValues = copies ? &own : NULL;
        if (r.below(4) == 0) lit.setLight(r.below(8), r.below(2) ? &lights[r.below(8)] : NULL);
        binding.parameterColors = u8(r.next() & 127);
        binding.paletteCount = r.below(2) ? 1 : 1 + r.below(16), binding.independentNormals = r.below(2), binding.posedNormals = r.below(2);
        for (u16& id : binding.palette) id = u16(r.below(300) ? 1 + r.below(6) : r.below(9));
    }
    void concat(Random& r) {
        J3DModel::sNativePaintSerial += 2;  // Another picture: nothing kept of the last one's movable scenery.
        joints(r, pose), joints(r, twinPose);
        if (!binding.motionCode && !binding.phaseAtlas) generators(r);
        for (int i = 0; i < 6; i++) kinds[i] = u8(r.below(300) ? r.below(4) == 0 : 2), places[i] = u16(r.below(kinds[i] ? 2 : 4) + (r.below(300) ? 0 : 4));
        J3DModelLoader::joints(data, 4, 2, 6, kinds, places, r.below(60) == 0);
        described[0].attr = GX_VA_POS, described[0].type = GX_INDEX16;
        described[1].attr = r.below(2) ? GX_VA_CLR0 : GX_VA_NRM, described[1].type = r.below(4) ? GX_INDEX16 : GX_NONE;
        described[2].attr = GX_VA_NULL, described[2].type = GX_NONE;
        model.mFlags = r.below(60) ? r.below(2) * J3DMdlFlag_UseDefaultJ3D : 1u << r.below(4);
        model.mSkinDeform = r.below(90) ? NULL : reinterpret_cast<J3DSkinDeform*>(&loose), model.mVtxColorCalc = r.below(90) ? NULL : reinterpret_cast<J3DVtxColorCalc*>(&loose);
        model.mUnkCalc1 = r.below(90) ? NULL : reinterpret_cast<J3DUnkCalc1*>(&loose), model.mUnkCalc2 = r.below(90) ? NULL : reinterpret_cast<J3DUnkCalc2*>(&loose);
        const f32 colour[3] = {real(r, 0, 1), real(r, 0, 1), real(r, 0, 1)};
        J3DNativeAmbientOverride(r.below(40) ? NULL : colour);
        // As the player's build has them, or off as in the first diagnostics.
        auto& channels = dusk::pica::vertexDefault;
        channels.requested = r.below(8) != 0, channels.enabled = r.below(8) != 0;
        auto& entries = dusk::pica::actorFog;
        entries.requested = entries.enabled = r.below(8) != 0, entries.watchLights = entries.restoreLights = r.below(8) != 0;
        scenery = r.below(8) == 0;
        if (scenery) {
            struct { J3DLightObj& mLightObj; J3DLightObj* mLights; } actor = {lights[0], &lights[2]};
            entries.remember(J3DModel::sNativePaintSerial, &model, &data, 0);
            dusk::pica::actorLights<J3DLightInfo>.remember(entries, J3DModel::sNativePaintSerial, &model, &data, actor);
            fog(r, *pixels.getFog());  // Its entry in another room came after.
            for (int i = 0; i < 8; i++) light(r, *lights[i].getLightInfo(), falls[i]);
        }
    }
    u16 channel(Random& r, bool on) {
        return calcColorChanID(on, u8(r.below(2)), u8(r.below(3) == 0 ? 0xff : r.below(4) ? r.next() : r.below(8)), u8(r.below(80) ? GX_DF_CLAMP : r.below(3)),
                               u8(r.below(80) ? GX_AF_SPOT : r.below(3)), u8(r.below(40) == 0));
    }
    template <class Tev> void stages(Random& r, Tev& tev, unsigned room, bool warps) {
        tev.setTevStageNum(u8(1 + r.below(room)));
        // Stage 0-1, matrix 1-3, a bias; now and then a form that is not served.
        auto warp = [&] { return (r.below(2) | r.below(8) << 4 | (1 + r.below(3)) << 9) | (r.below(8) ? 0 : 1u << r.below(21)); };
        const u32 same = warp();
        const bool one = r.below(3) != 0;
        for (unsigned i = 0; i < room; i++) {
            J3DTevOrder order;
            order.mTexCoord = u8(r.below(8) ? r.below(3) : 0xff), order.mTexMap = u8(r.below(8) ? 0 : r.below(10));
            tev.setTevOrder(i, order);
            J3DTevStage stage;
            for (int k = 1; k < 8; k++) reinterpret_cast<u8*>(&stage)[k] = u8(r.next());
            tev.setTevStage(i, stage);
            J3DIndTevStage form;
            form.mInfo = !warps ? 0 : one ? same : r.below(3) ? warp() : 0;
            if (r.below(6) == 0) form.mInfo |= 0xe00000u << r.below(8);  // Not the form's.
            tev.setIndTevStage(i, form);
            if (i < 8) tev.setTexNo(i < room ? i : 0, u16(r.below(3)));
        }
        const bool wild = r.below(3) == 0;
        for (unsigned i = 0; i < 4; i++) {
            J3DGXColorS10 colour;
            colour.r = part(r, wild), colour.g = part(r, wild), colour.b = part(r, wild), colour.a = part(r, wild);
            tev.setTevColor(i, colour);
            J3DGXColor constant;
            constant.r = u8(r.next()), constant.g = u8(r.next()), constant.b = u8(r.next()), constant.a = u8(r.next());
            tev.setTevKColor(i, constant);
        }
    }

    void fill(Random& r) {
        const bool whole = r.below(2);
        for (int i = 0; i < 8; i++) {
            light(r, *lights[i].getLightInfo(), falls[i]);
            lit.setLight(i, whole || r.below(5) ? &lights[i] : NULL);
            matrix(r, matrices[i]);
            coordinates.setTexMtx(i, r.below(40) ? &matrices[i] : NULL);
            J3DTexCoord coordinate;
            coordinate.mTexGenType = u8(r.below(20) ? GX_TG_MTX2x4 : r.below(2) ? GX_TG_SRTG : GX_TG_MTX3x4);
            coordinate.mTexGenSrc = u8(r.below(20) ? GX_TG_TEX0 + r.below(3) : r.below(2) ? GX_TG_POS : GX_TG_NRM);
            if (coordinate.mTexGenType == GX_TG_SRTG) coordinate.mTexGenSrc = GX_TG_COLOR0;
            coordinate.setTexGenMtx(u8(r.below(2) ? GX_IDENTITY : GX_TEXMTX0 + 3 * i));
            coordinates.setTexCoord(i, &coordinate);
            coordinates.getTexCoord(i)->resetTexMtxReg();
        }
        coordinates.setTexGenNum(r.below(20) ? 3 + r.below(6) : 1);
        for (J3DColorBlock* block : {static_cast<J3DColorBlock*>(&lit), static_cast<J3DColorBlock*>(&unlit)}) {
            block->setColorChanNum(u8(r.below(80) != 0)), block->setCullMode(u8(r.below(4)));
            for (int i = 0; i < 2; i++) {
                J3DColorChan chan;
                chan.mColorChanID = channel(r, r.below(4) >= unsigned(i ? 3 : 1));
                block->setColorChan(i, chan);
                const GXColor colour = {u8(r.next()), u8(r.next()), u8(r.next()), u8(r.next())};
                block->setMatColor(i, J3DGXColor(colour)), block->setAmbColor(i, J3DGXColor(colour));
            }
        }
        const bool warps = r.below(4) == 0;
        stages(r, tev1, 1, warps), stages(r, tev2, 2, warps), stages(r, tev4, 4, warps), stages(r, tev16, 16, warps), stages(r, tevPatched, 8, warps);
        for (int i = 0; i < 4; i++) {
            J3DIndTexOrder order;
            order.mCoord = u8(r.below(r.below(8) ? 3 : 8)), order.mMap = u8(r.below(r.below(8) ? 2 : 9));
            indirect.setIndTexOrder(i, order);
            J3DIndTexCoordScale scale;
            scale.mScaleS = u8(r.below(9)), scale.mScaleT = u8(r.below(r.below(8) ? 9 : 10));
            indirect.setIndTexCoordScale(i, scale);
        }
        for (int i = 0; i < 3; i++) {
            J3DIndTexMtx m;
            for (int k = 0; k < 6; k++) (&m.field_0x0[0][0])[k] = real(r, -1, 1);
            m.field_0x18 = s8(r.below(8));
            indirect.setIndTexMtx(i, m);
        }
        indirect.setIndTexStageNum(u8(r.below(8) ? 2 + r.below(3) : r.below(2)));
        fog(r, *pixels.getFog());
        J3DTevBlock* const tevs[] = {&tev1, &tev2, &tev4, &tev16, &tevPatched, &tevNull};
        material.mColorBlock = r.below(30) ? static_cast<J3DColorBlock*>(&lit) : r.below(2) ? static_cast<J3DColorBlock*>(&unlit) : &noColours;
        material.mTexGenBlock = &coordinates;
        material.mTevBlock = tevs[r.below(40) ? 1 + r.below(4) : r.below(6)];
        material.mIndBlock = r.below(6) ? static_cast<J3DIndBlock*>(&indirect) : &noIndirect;
        material.mPEBlock = r.below(40) ? static_cast<J3DPEBlock*>(&pixels) : &noFog;
        J3DModelLoader::fill(data, list, r.below(20) ? textures.get() : NULL, (r.below(4) ? 0 : 0x20) | (r.below(3) ? 0x10 : 0));
        // A copy's own values, as its entry kept them.
        copies = r.below(3) == 0;
        for (int i = 0; i < 8; i++) {
            light(r, ownLights[i], ownFalls[i]), matrix(r, ownMatrices[i]);
            own.light[i] = r.below(5) ? &ownLights[i] : NULL, own.texMtx[i] = r.below(2) ? &ownMatrices[i] : NULL;
        }
        fog(r, own.fog);
        const bool wild = r.below(3) == 0;
        for (auto& colour : own.tevColor) colour.r = part(r, wild), colour.g = part(r, wild), colour.b = part(r, wild), colour.a = part(r, wild);
        for (auto& colour : own.tevKColor) colour.r = u8(r.next()), colour.g = u8(r.next()), colour.b = u8(r.next()), colour.a = u8(r.next());
        const GXColor colour = {u8(r.next()), u8(r.next()), u8(r.next()), u8(r.next())};
        own.matColor = J3DGXColor(colour), own.ambColor = J3DGXColor(colour);
        packet.mNativeValues = copies ? &own : NULL, packet.mNativeValuesPicture = 0;
        packet.mNativePattern = u16(r.below(4));

        for (LightStatus& l : lightStatusData) {
            l.position = {real(r, -900, 900), real(r, -900, 900), real(r, -900, 900)}, l.mLightDir = {real(r, -1, 1), real(r, -1, 1), real(r, -1, 1)};
            l.color = {u8(r.next()), u8(r.next()), u8(r.next()), 255};
            if (r.below(2)) l.color = {0, 0, 0, 255};
            l.mCutoff = r.below(3) ? real(r, 1, 90) : r.below(2) ? 90.f : real(r, -9, 180), l.mSpotFn = GXSpotFn(r.below(8));
            l.mRefDist = r.below(4) ? real(r, 1, 9000) : r.below(2) ? 0.f : -5.f, l.mRefBrightness = r.below(4) ? .99999f : real(r, -.2f, 1.2f);
            l.mDistFn = GXDistAttnFn(r.below(4));
        }
        for (J3DNativeLight& l : looseLights) {
            for (int k = 0; k < 3; k++) l.position[k] = real(r, -900, 900), l.direction[k] = real(r, -1, 1), l.color[k] = real(r, 0, 1), l.angle[k] = real(r, -9, 9);
            const Falloff& fall = falloff(r);
            std::copy(fall.k, fall.k + 3, l.distance);
            l.mask = 1u << r.below(8);
        }
        loose.lightCount = int(r.below(9)), loose.material = r.below(2) ? &material : NULL, loose.pattern = r.below(4);
        for (f32& c : loose.ambient) c = real(r, 0, 1);
        loose.fog.supplied = loose.fog.enabled = r.below(2), loose.fog.start = real(r, 1, 99), loose.fog.end = real(r, 100, 999);

        binding = {};
        binding.material = 1, binding.anchor = 1, binding.paletteCount = 1, binding.palette[0] = 1, binding.mapped = true;
        for (auto& coordinate : binding.coordinates) coordinate = u8(r.below(3) ? 1 + r.below(r.below(6) ? 3 : 8) : 0);
        binding.parameterColors = u8(r.next() & (r.below(12) ? 127 : 255)), binding.parameterSigned = u8(r.below(5) ? 0 : r.below(8));
        binding.sceneInputs = u8((r.below(6) ? dusk::pica::lightingInput : 0) | (r.below(6) ? dusk::pica::fogInput : 0));
        binding.motionCode = u8(r.below(30) ? 0 : r.below(8)), binding.phaseAtlas = r.below(60) == 0, binding.vertexColor = r.below(60) == 0;
        binding.pattern = u8(r.below(4));
        if (r.below(30) == 0) baked(r);
        for (u16& id : binding.palette) id = 1;
        concat(r);
    }
    // A scroll the converter baked: the water's (code 6) or the atlas of a barrier.
    void baked(Random& r) {
        const bool water = r.below(2);
        const J3DTextureSRTInfo scroll = {water ? 1.f : .1f, water ? 1.f : 3.f, 0, 0.f, real(r, 0, 1)};
        matrices[1].getTexMtxInfo().mSRT = scroll, ownMatrices[1].getTexMtxInfo().mSRT = scroll;
        coordinates.setTexMtx(1, &matrices[1]), coordinates.setTexGenNum(2);
        J3DTexCoord& coordinate = *coordinates.getTexCoord(1);
        coordinate.mTexGenType = GX_TG_MTX2x4, coordinate.mTexGenSrc = GX_TG_TEX0;
        binding.motionCode = water ? 6 : 0, binding.phaseAtlas = !water, binding.vertexColor = false;
        binding.coordinates = {2, u8(r.below(3)), u8(r.below(3))};
    }

    // The scene's light of a slot, from the values the test gave it (GXInitLightSpot, GXInitLightDistAttn).
    struct Scene { bool lit, usable; f32 angle[3]; };
    static Scene scene(unsigned slot) {
        const LightStatus& l = lightStatusData[slot];
        Scene s = {(l.color.r | l.color.g | l.color.b) != 0, false, {1.f, 0.f, 0.f}};
        const f32 c = std::cos(3.14159265358979f * l.mCutoff / 180.0f), one = 1.0f - c, d = one * one;
        const f32 cones[7][3] = {{1.f, 0.f, 0.f}, {-1000.f * c, 1000.f, 0.f}, {-c / one, 1.f / one, 0.f}, {0.f, -c / one, 1.f / one},
                                 {c * (c - 2.f) / d, 2.f / d, -1.f / d}, {-4.f * c / d, 4.f * (1.f + c) / d, -4.f / d}, {1.f - 2.f * c * c / d, 4.f * c / d, -2.f / d}};
        if (l.mCutoff > 0.f && l.mCutoff <= 90.f && l.mSpotFn < 7) std::copy(cones[l.mSpotFn], cones[l.mSpotFn] + 3, s.angle);
        const f32 distance = l.mRefDist <= 0.f ? 0.000001f : l.mRefDist, b = l.mRefBrightness;
        f32 k = 0.f;  // the larger of the two terms
        if (b > 0.f && b < 1.f && l.mDistFn != GX_DA_OFF) {
            const f32 half = l.mDistFn == GX_DA_MEDIUM ? .5f : 1.f;
            const f32 k1 = half * (1.f - b) / (b * distance), k2 = half * (1.f - b) / (distance * (b * distance));
            k = l.mDistFn == GX_DA_GENTLE ? k1 : l.mDistFn == GX_DA_STEEP ? k2 : std::max(k1, k2);
        }
        s.usable = k <= 1048576.f;
        return s;
    }

    // What both ways share, against what the material holds.
    void shared(const DrawUniforms& o, unsigned long long seed) const {
        const J3DColorChan* const rgb = material.mColorBlock->getColorChan(0);
        const J3DColorChan* const alpha = material.mColorBlock->getColorChan(1);
        unsigned count = 0;
        for (unsigned slot = 0; (binding.sceneInputs & dusk::pica::lightingInput) && slot < 8; slot++) {
            const bool colour = rgb->getEnable() && (rgb->getLightMask() >> slot & 1), opacity = alpha->getEnable() && (alpha->getLightMask() >> slot & 1);
            if (!colour && !opacity) continue;
            const J3DLightObj* const object = material.mColorBlock->getLight(slot);
            const J3DLightInfo* const l = copies ? own.light[slot] : object ? &object->mInfo : NULL;
            if (l && scenery) return;  // Its entry's lights, not these.
            const dusk::pica::PointLight& p = o.points[std::min(count, 7u)];
            if (!l) {
                const Scene s = scene(slot);
                if (!colour || !s.lit || !s.usable) continue;
                const GXColor& c = lightStatusData[slot].color;
                expect(p.color[0] == c.r / 255.f && p.color[1] == c.g / 255.f && p.color[2] == c.b / 255.f && p.alpha == 0.f, "a scene light's colour", seed, slot);
                expect(p.angle[0] == s.angle[0] && p.angle[1] == s.angle[1] && p.angle[2] == s.angle[2], "a scene light's cone", seed, slot, lightStatusData[slot].mSpotFn);
                counts.sceneLights++, count++;
                continue;
            }
            const GXColor& c = l->mColor;
            if (!(colour && (c.r | c.g | c.b)) && !(opacity && c.a)) { counts.blackLights++; continue; }
            if (!(copies ? ownFalls : falls)[slot]->usable) { counts.badFalloffs++; continue; }
            expect(p.position[0] == l->mLightPosition.x && p.direction[1] == l->mLightDirection.y && p.angle[2] == l->mCosAtten.z, "a light's place", seed, slot);
            expect(p.color[0] == (colour ? c.r * unorm : 0.f) && p.color[1] == (colour ? c.g * unorm : 0.f) && p.color[2] == (colour ? c.b * unorm : 0.f), "a light's colour", seed, slot);
            expect(p.alpha == (opacity ? c.a * unorm : 0.f), "a light's alpha", seed, slot);
            counts.lights++, count++;
        }
        expect(count == o.pointCount, "the lights", seed, count, o.pointCount);
        if (binding.motionCode || binding.phaseAtlas) {
            expect(!o.warpCount && !o.warpRefusals, "a warp beside a baked scroll", seed, o.warpCount, o.warpRefusals);
            counts.baked++;
        }
        for (unsigned i = 0; i < 7; i++) {
            const bool live = binding.parameterColors >> i & 1, asSigned = binding.parameterSigned >> i & 1;
            if (!live || asSigned) expect(o.material.colors[i] == 0, "a colour nobody asked for", seed, i);
            if (!live && !asSigned) continue;  // The block may have none.
            int v[4] = {};
            if (i < 3) {
                const GXColorS10& c = copies ? own.tevColor[i] : *material.mTevBlock->getTevColor(i);
                v[0] = c.r, v[1] = c.g, v[2] = c.b, v[3] = c.a;
            } else {
                const GXColor& c = copies ? own.tevKColor[i - 3] : *material.mTevBlock->getTevKColor(i - 3);
                v[0] = c.r, v[1] = c.g, v[2] = c.b, v[3] = c.a;
            }
            if (asSigned) {
                expect(std::equal(v, v + 4, &o.material.registers[i * 4]), "a signed register", seed, i);
                counts.signedOnes++;
            } else if (std::all_of(v, v + 4, [](int x) { return x >= 0 && x < 256; })) {
                expect(o.material.colors[i] == (unsigned(v[0]) | unsigned(v[1]) << 8 | unsigned(v[2]) << 16 | unsigned(v[3]) << 24), "a colour of bytes", seed, i);
                counts.bytes++;
            } else {
                counts.outside++;
            }
        }
    }
};

struct Left {
    DrawUniforms record;
    bool drawn, slotSpecific;
    unsigned line, value;
    unsigned long long source;
};
Left produce(World& w, unsigned char rule, bool loose) {
    static const LightStatus* const lights = lightStatusData;
    LightStatus before[8];
    std::memcpy(before, lights, sizeof(before));
    dNativeLogic::g_drawValues = rule;
    g_j3dNativeRefusalValue = 0, dusk::pica::slotSpecific = false;
    Left left;
    left.record = DrawUniforms();
    left.drawn = loose ? testDrawValues(&w.data, w.binding, left.record, &w.loose) : testDrawValues(&w.model, w.binding, left.record, NULL);
    left.slotSpecific = dusk::pica::slotSpecific, left.line = g_j3dNativeRefusalLine, left.value = g_j3dNativeRefusalValue, left.source = g_j3dNativeRefusalSource;
    std::memcpy(lightStatusData, before, sizeof(before));
    return left;
}
bool same(const dusk::pica::UnitWarp& a, const dusk::pica::UnitWarp& b) {  // without the padding of a copied one
    return a.texels == b.texels && a.bytes == b.bytes && a.imageWidth == b.imageWidth && a.imageHeight == b.imageHeight && a.format == b.format &&
           a.mipCount == b.mipCount && a.wrapS == b.wrapS && a.wrapT == b.wrapT && a.minFilter == b.minFilter && a.magFilter == b.magFilter &&
           a.unit == b.unit && a.source == b.source && a.projective == b.projective && a.width == b.width && a.height == b.height && a.minLod == b.minLod &&
           a.maxLod == b.maxLod && a.lodBias == b.lodBias && !std::memcmp(&a.effect, &b.effect, sizeof(a.effect)) && !std::memcmp(&a.rows, &b.rows, sizeof(a.rows));
}
// The slots of one queued pass written straight into the record, against the producer's packed.
void plain(World& w, unsigned long long seed, Random& r) {
    namespace packed = dusk::pica::packed;
    alignas(4) static std::byte expected[packed::maxBytes + 64], written[packed::maxBytes + 64];
    auto& table = dusk::pica::jointTable;
    queuedPass.pass++;
    for (unsigned n = 0; n < 4; n++) {
        if (n && r.below(4)) w.another(r);  // Else the same slot again: all of it is held.
        // Each way composes the joints of a new painter call now and then.
        const bool first = r.below(2), afresh = r.below(2);
        std::byte* end = NULL;
        unsigned composed = 0;
        const auto write = [&] {
            const unsigned before = table.composed;
            end = testPlainRecord(&w.model, w.binding, queuedPass, written, false);
            composed = table.composed - before;
        };
        if (first) write();
        if (afresh && !n) J3DModel::sNativePaintSerial++, queuedPass.pass++;
        const Left general = produce(w, dNativeLogic::On, false);
        if (!first) write();
        const std::size_t bytes = general.drawn ? packed::pack(general.record, expected, packed::maxBytes) : 0;
        if (!end) {
            counts.leftRefused += !general.drawn, counts.leftScenery += general.drawn && w.scenery;
            continue;
        }
        const DrawUniforms& u = general.record;
        expect(general.drawn, "a slot the producer refuses, written", seed, general.line, n);
        expect(std::size_t(end - written) == bytes, "the size of a slot", seed, (long long)(end - written), (long long)bytes);
        if (failures) return;
        expect(!std::memcmp(written, expected, bytes), "a slot written straight into the record", seed, n,
               std::mismatch(written, written + bytes, expected).first - written);
        counts.plain++, counts.plainLit += u.pointCount != 0, counts.plainOwn += w.copies, counts.plainFog += u.linearFog.enabled;
        counts.plainDefault += u.lit && u.channelMask == 3 && !(u.channelColor & 0xffffff), counts.plainRegisters += (u.material.suppliedMask & 7) != 0;
        counts.plainSigned += w.binding.parameterSigned != 0, counts.plainProjected += u.projective.enabled;
        counts.plainMoved += (packed::sectionsOf(u) & 7 * packed::uv0) != 0, counts.plainPattern += u.material.pattern != 0;
        counts.plainBlended += u.palette.count > 1 && u.palette.form == dusk::pica::NormalForm::rows && !w.binding.independentNormals;
        counts.plainComposed += composed != 0;
        for (unsigned slot = 0; slot < 8 && u.pointCount; slot++)
            counts.plainScene += (w.lit.getColorChan(0)->getLightMask() >> slot & 1) && !(w.copies ? (void*)w.own.light[slot] : (void*)w.lit.getLight(slot));
        // The matrices alone: the next slot of the shape, or another model of a batch.
        const J3DModel& posed = r.below(2) ? w.twin : w.model;
        end = testPlainRecord(&posed, w.binding, queuedPass, written, true);
        if (!end) continue;
        DrawUniforms again = u;
        dusk::pica::posedInstance = &posed, dusk::pica::matricesOnly = true;
        const bool drawn = testDrawValues(&w.model, w.binding, again, NULL);
        dusk::pica::posedInstance = NULL, dusk::pica::matricesOnly = false;
        const std::size_t rows = drawn ? packed::packMatrices(again, expected, packed::maxMatrixBytes) : 0;
        expect(std::size_t(end - written) == rows && !std::memcmp(written, expected, rows), "the matrices of a slot", seed, n, &posed == &w.twin);
        counts.plainMatrices++;
    }
}
void world(World& w, unsigned long long seed) {
    Random r(seed);
    w.fill(r);
    const bool loose = r.below(8) == 0;
    const Left then = produce(w, dNativeLogic::Off, loose), now = produce(w, dNativeLogic::On, loose);
    expect(then.drawn == now.drawn, "the answer", seed, then.drawn, now.drawn);
    expect(then.line == now.line && then.value == now.value && then.source == now.source, "the refusing check", seed, then.line, now.line);
    expect(then.slotSpecific == now.slotSpecific, "a coordinate of the slot's own", seed);
    expect(!std::memcmp(&then.record, &now.record, offsetof(DrawUniforms, warps)), "the record", seed, loose);
    for (unsigned i = 0; i < then.record.warpCount; i++) expect(same(then.record.warps[i], now.record.warps[i]), "a warp", seed, i);
    counts.refused += !then.drawn;
    if (then.drawn) {
        counts.whole++, counts.loose += loose, counts.own += !loose && w.copies;
        counts.warps += then.record.warpCount, counts.warpsRefused += then.record.warpRefusals != 0, counts.unwarped += !then.record.warpCount && !then.record.warpRefusals;
        if (!loose) w.shared(now.record, seed);
    }
    if (!loose) plain(w, seed, r);
}
// As the console's FPU, which takes numbers below the normal ones for zeros.
void flushToZero() {
#if defined(__x86_64__)
    _mm_setcsr(_mm_getcsr() | 0x8040);
#elif defined(__aarch64__)
    std::uint64_t control;
    __asm__ volatile("mrs %0, fpcr" : "=r"(control));
    __asm__ volatile("msr fpcr, %0" : : "r"(control | 1u << 24));
#endif
    volatile f32 small = tiny;
    expect(small == 0.f, "a console that flushes to zero", 0);
}
}  // namespace

int main(int argc, char** argv) {
    const unsigned runs = argc > 1 ? unsigned(std::strtoul(argv[1], nullptr, 10)) : 200;
    flushToZero();
    Mtx view;
    MTXIdentity(view);
    view[0][3] = 7.f, view[2][1] = .5f;
    j3dSys.setViewMtx(view);
    for (unsigned n = 0; n < 16; n++) cameraRows[n / 4][n % 4] = f32(n) - 7.5f;
    static dusk::pica::JointTable::Entry pool[16];
    expect(dusk::pica::jointTable.attach(pool, std::size(pool)), "the joint table", 0);
    dusk::pica::jointTable.mode = 1;
    const auto w = std::make_unique<World>();
    for (unsigned long long seed = 1; seed <= runs * 1000ull && failures < 10; seed++) world(*w, seed);
    std::printf("values: %llu whole records (%llu loose, %llu of a copy's own values), %llu refused; %llu colours of bytes, %llu outside, %llu signed registers; "
                "%llu lights, %llu black, %llu by their falloff left out, %llu of the scene; %llu warps, %llu records with one refused, %llu without, %llu with a baked scroll; %d differences\n",
                counts.whole, counts.loose, counts.own, counts.refused, counts.bytes, counts.outside, counts.signedOnes, counts.lights, counts.blackLights,
                counts.badFalloffs, counts.sceneLights, counts.warps, counts.warpsRefused, counts.unwarped, counts.baked, failures);
    std::printf("plain records: %llu slots (%llu lit, %llu by a light of the scene, %llu with a copy's own values, %llu in fog, %llu with the default colour, %llu with registers, %llu with signed ones, "
                "%llu with a moved coordinate, %llu with one projected, %llu with a pattern, %llu blended, %llu that composed joints), %llu of matrices alone; left to the producer: %llu it refused, %llu of movable scenery\n",
                counts.plain, counts.plainLit, counts.plainScene, counts.plainOwn, counts.plainFog, counts.plainDefault, counts.plainRegisters, counts.plainSigned, counts.plainMoved,
                counts.plainProjected, counts.plainPattern, counts.plainBlended, counts.plainComposed, counts.plainMatrices, counts.leftRefused, counts.leftScenery);
    if (!failures) {
        const unsigned long long each[] = {counts.whole / 8, counts.refused, counts.loose, counts.own, counts.bytes, counts.outside, counts.signedOnes, counts.lights,
                                           counts.blackLights, counts.badFalloffs, counts.sceneLights, counts.warps, counts.warpsRefused, counts.unwarped, counts.baked,
                                           counts.plain / 8, counts.plainLit, counts.plainScene, counts.plainOwn, counts.plainFog, counts.plainDefault, counts.plainRegisters,
                                           counts.plainSigned, counts.plainMoved, counts.plainProjected, counts.plainPattern, counts.plainBlended, counts.plainComposed, counts.plainMatrices, counts.leftRefused, counts.leftScenery};
        for (unsigned long long count : each) expect(count >= runs, "records that prove something", 0, (long long)count);
    }
    return finish();
}
