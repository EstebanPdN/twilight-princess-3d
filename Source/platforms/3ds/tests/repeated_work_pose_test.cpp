// The pose of an animated model with less work (logic.txt posework). The game's own files for the
// curves, the joints and the skins and its three kinds of morph, compiled for this computer as the
// 3DS compiles them, calculate the same models tick by tick four times from the same bytes: the
// former way (the text the switch keeps, with the original's walk and skins), by the rule, in its
// verify mode, and with the switch changed at any tick, as a paired measurement changes it. Curves of
// every shape are shared by several models whose frames go on, back and jump; blends start at any
// moment, from poses the game or a native rule has written to; callbacks change transforms and
// matrices. Every matrix, scale flag, skin matrix, kept transform and quaternion, and what each joint's
// callback finds, must be the same bit for bit, the curves also as the original samples them.
// VERIFY_ONLY: the verify mode alone, which must see a planted fault.
#define DUSK_GAME_DIAGNOSTICS 1
#include "repeated_work.hpp"
#include <cmath>
#include <memory>
#include "JSystem/J3DGraphAnimator/J3DAnimation.h"
#include "JSystem/J3DGraphAnimator/J3DJoint.h"
#include "JSystem/J3DGraphAnimator/J3DModel.h"
#include "JSystem/J3DGraphAnimator/J3DMtxBuffer.h"
#include "JSystem/J3DGraphBase/J3DDrawBuffer.h"
#include "JSystem/J3DGraphBase/J3DMaterial.h"
#include "JSystem/J3DGraphBase/J3DSys.h"
#include "JSystem/JMath/JMath.h"
#include "SSystem/SComponent/c_lib.h"
#include "SSystem/SComponent/c_m3d.h"
#include "d/d_native_logic.h"
#include "m_Do/m_Do_ext.h"
#include "m_Do/m_Do_mtx.h"

namespace dNativeLogic {
Census census;
unsigned char g_slotBoxes = On, g_jointWalk = On, g_drawValues = On, g_actorLights = On, g_poseWork = On;
static Config chosen;
const Config& config() { return chosen; }
}  // namespace dNativeLogic
// What the files name and the test does not need.
DUSK_GAME_DATA int J3DDrawBuffer::entryNum;
J3DSys::J3DSys() {}
DUSK_GAME_DATA J3DSys j3dSys;
DUSK_GAME_DATA Mtx J3DSys::mCurrentMtx;
DUSK_GAME_DATA Vec J3DSys::mCurrentS;
DUSK_GAME_DATA Vec J3DSys::mParentS;
J3DDrawMtxData::J3DDrawMtxData() {}
J3DDrawMtxData::~J3DDrawMtxData() {}
MtxP J3DModel::getAnmMtx(int joint) { return mMtxBuffer->getAnmMtx(joint); }
void J3DModel::setAnmMtx(int joint, Mtx m) { mMtxBuffer->setAnmMtx(joint, m); }
void Z2SoundObjBase::framework(u32, s8) {}
void Z2SoundObjBase::dispose() {}
bool Z2SoundObjBase::stopOK(Z2SoundHandlePool&) { return true; }
Z2SoundHandlePool* Z2SoundObjBase::startSound(JAISoundID, u32, s8) { return NULL; }
Z2SoundHandlePool* Z2SoundObjBase::startLevelSound(JAISoundID, u32, s8) { return NULL; }
void Z2SoundObjBase::init(Vec*, u8) {}
void Z2SoundObjAnime::init(Vec*, u8) {}
void mDoExt_changeMaterial(J3DModel*) {}
void* operator new(std::size_t size, JKRHeapToken) noexcept { return std::malloc(size); }
void* operator new(std::size_t size, JKRHeapToken, int) noexcept { return std::malloc(size); }
void operator delete(void* at, JKRHeapToken) noexcept { std::free(at); }
static J3DModel* nextModel;
J3DModel* mDoExt_J3DModel__create(J3DModelData*, u32, u32) { return nextModel; }
// The original's sampling of a joint (cut_pose()), from the table as the file has it.
void testOriginalTransform(const J3DAnmTransformKey& anm, J3DAnmTransformKeyTable* table, f32 frame, u16 joint, J3DTransformInfo* out);
struct J3DJointFactory {  // the classes a joint and a tree let set these
    static void number(J3DJoint& joint, u16 number, bool compensates) { joint.mJntNo = number, joint.mScaleCompensate = compensates; }
};
class J3DModelLoader {
public:
    static void fill(J3DModelData& data, std::vector<J3DJoint*>& joints, J3DMtxCalc* calc, J3DMaterial** list) {
        J3DJointTree& tree = data.mJointTree;
        tree.mJointNodePointer = joints.data(), tree.mJointNum = u16(joints.size()), tree.mRootNode = joints[0], tree.mBasicMtxCalc = calc;
        data.mMaterialTable.mMaterialNum = 1, data.mMaterialTable.mMaterialNodePointer = list;
    }
    static void skins(J3DModelData& data, std::vector<u8>& counts, BE(u16)* indices, BE(f32)* weights, BE(Mtx)* inverse) {
        J3DJointTree& tree = data.mJointTree;
        tree.mWEvlpMtxNum = u16(counts.size()), tree.mWEvlpMixMtxNum = counts.data();
        tree.mWEvlpMixMtxIndex = indices, tree.mWEvlpMixWeight = weights, tree.mInvJointMtx = inverse;
    }
};
#include "cut_morphs.inc"

namespace {
enum Side { Former, ByRule, Verified, Mixed, Sides };
#if defined(VERIFY_ONLY)
constexpr Side compared[] = {Verified};
#else
constexpr Side compared[] = {ByRule, Verified, Mixed};
#endif
struct { unsigned long long samples, joints, skins, blends, reads, scaled, keyed; } counts;

u32 bits(f32 v) {
    u32 b;
    std::memcpy(&b, &v, 4);
    return v == v ? b : 0x7fc00000u;  // any NaN: which one a sum keeps is the compiler's choice
}
f32 value(Random& r) {
    switch (r.below(24)) {
    case 0: return 0.f;
    case 1: return -0.f;
    case 2: return 1.f;
    case 3: return -1.f;
    default: return (f32(r.below(200001)) - 100000.f) / 997.f;
    }
}
f32 scale(Random& r) { return r.below(3) ? 1.f : r.below(4) ? f32(1 + r.below(40)) / 16.f : r.below(2) ? std::nextafter(1.f, 2.f) : value(r); }

// ---- curves ----
// Most have whole times that go on, as the disc's; a wild one has times that go back or lie far
// apart, tangents whose products a float rounds, or more keys than the short way counts. False
// for one that goes back: the former way finds another key for a rotation than the original there.
template <typename T>
bool curve(Random& r, J3DAnmKeyTableBase& info, std::vector<T>& values, bool wild, bool ones) {
    constexpr bool turns = std::is_same_v<T, s16>;
    const unsigned kind = r.below(20);
    const unsigned count = ones ? r.below(2) : kind == 0 ? 0 : kind < 7 ? 1 : wild && r.below(6) == 0 ? 500 + r.below(80) : kind < 18 ? 2 + r.below(8) : 10 + r.below(50);
    const bool split = r.below(4) == 0;
    info.mMaxFrame = u16(count), info.mOffset = u16(values.size()), info.mType = u16(split);
    const unsigned far = wild ? r.below(5) : 0;  // 1: times far apart, 2: that go back, 3: long segments with steep tangents
    const auto part = [&] { return turns ? T(r.below(3) ? int(r.below(4001)) - 2000 : int(r.below(65536)) - 32768) : T(r.below(4) ? value(r) : f32(r.below(5))); };
    const auto tangent = [&] { return turns ? T(far == 1 ? int(r.below(201)) - 100 : far == 3 || (wild && r.below(3) == 0) ? int(r.below(65536)) - 32768 : int(r.below(401)) - 200) : T(value(r) / 16); };
    if (count <= 1) {
        if (count) values.push_back(ones ? T(1) : part());
        return true;
    }
    f32 time = far == 1 ? -30000.f : r.below(4) ? 0.f : f32(int(r.below(40)) - 20);
    for (unsigned i = 0; i < count; i++) {
        values.push_back(T(time)), values.push_back(part()), values.push_back(tangent());
        if (split) values.push_back(tangent());
        const int step = far == 1 ? std::min(32767 - int(time), int(r.below(3) ? r.below(2000) : 20000 + r.below(40000))) : far == 2 && r.below(4) == 0 ? -int(r.below(9)) : far == 3 && count < 20 ? 100 + int(r.below(1200)) : r.below(20) == 0 ? 0 : 1 + int(r.below(count > 20 ? 3 : 12));
        time += f32(step) + (!turns && r.below(8) == 0 ? 0.25f : 0.f);
    }
    return far != 2;
}
// An animation: its numbers and table as the loader leaves them, and a prepared table for each side.
struct Clip {
    std::vector<f32> scales, moves;
    std::vector<s16> turns;
    std::vector<J3DAnmTransformKeyTable> table, prepared[Sides];
    std::vector<std::unique_ptr<mDoExt_transAnmBas>> anms;
    bool ordered = true;
    // wild: how many of twelve curves are.
    void make(Random& r, unsigned joints, unsigned wild) {
        table.resize(joints * 3);
        for (unsigned joint = 0; joint < joints; joint++) {
            const bool ones = r.below(5) != 0;
            for (unsigned axis = 0; axis < 3; axis++) {
                J3DAnmTransformKeyTable& t = table[joint * 3 + axis];
                curve(r, t.mScaleInfo, scales, r.below(12) < wild, ones);
                ordered &= curve(r, t.mRotationInfo, turns, r.below(12) < wild, false);
                curve(r, t.mTranslateInfo, moves, r.below(12) < wild, false);
            }
        }
        // A curve's place in its values has 16 bits; the last reads up to a whole key past its own.
        for (auto* of : {&scales, &moves}) of->resize(of->size() + 8);
        turns.resize(turns.size() + 8);
        const int shift = r.below(3) ? 0 : int(r.below(3));
        for (int side = 0; side < Sides; side++) {
            prepared[side] = table;
            anms.emplace_back(new mDoExt_transAnmBas(NULL));
            J3DAnmTransformKey& a = *anms.back();
            a.field_0x1e = u16(joints), a.mFrameMax = s16(10 + r.below(60)), a.mAttribute = 2, a.mDecShift = shift;
            if (side) a.mFrameMax = anms[0]->mFrameMax;
            a.mScaleData = scales.data(), a.mRotData = turns.data(), a.mTransData = moves.data();
            a.mAnmTable = reinterpret_cast<J3DAnmTransformKey::JointTable*>(prepared[side].data());
            a.prepareNativeTracks();
        }
    }
    bool fits() const { return turns.size() < 65536 && scales.size() < 65536 && moves.size() < 65536; }
};
bool sameInfo(const J3DTransformInfo& a, const J3DTransformInfo& b) {
    const f32 x[] = {a.mScale.x, a.mScale.y, a.mScale.z, a.mTranslate.x, a.mTranslate.y, a.mTranslate.z};
    const f32 y[] = {b.mScale.x, b.mScale.y, b.mScale.z, b.mTranslate.x, b.mTranslate.y, b.mTranslate.z};
    bool same = a.mRotation.x == b.mRotation.x && a.mRotation.y == b.mRotation.y && a.mRotation.z == b.mRotation.z;
    for (int i = 0; i < 6; i++) same &= bits(x[i]) == bits(y[i]);
    return same;
}
f32 anyFrame(Random& r) {
    switch (r.below(50)) {
    case 0: return NAN;
    case 1: return 40000.f;
    case 2: return -32768.f;
    case 3: return -INFINITY;
    case 4: return -32767.5f;
    case 5: return std::nextafter(f32(r.below(60)), 0.f);
    default: return r.below(3) ? f32(int(r.below(90)) - 10) : f32(int(r.below(9000)) - 1000) / 97.f;
    }
}
// A frame between the first and the last key of one of its curves, or just outside.
f32 frameOf(Random& r, const Clip& clip) {
    const J3DAnmTransformKeyTable& t = clip.table[r.below(unsigned(clip.table.size()))];
    const bool turn = r.below(2);
    const J3DAnmKeyTableBase& info = turn ? t.mRotationInfo : t.mTranslateInfo;
    const unsigned count = info.mMaxFrame, first = info.mOffset, last = first + (count - 1) * (info.mType ? 4 : 3);
    if (count < 2 || r.below(6) == 0) return anyFrame(r);
    const f32 low = turn ? clip.turns[first] : clip.moves[first], high = turn ? clip.turns[last] : clip.moves[last];
    const f32 at = low - 1.f + (high - low + 2.f) * f32(r.below(10001)) / 10000.f;
    return r.below(2) ? at : std::floor(at);
}
// The clip's joints against the original's text, for frames that run on and frames that jump.
void sampled(Random& r, Clip& clip, unsigned joints, unsigned long long seed) {
    f32 frame = 0.f;
    const f32 step = f32(int(r.below(9)) - 3) / 4.f;
    for (int n = 0; n < 24; n++) {
        frame = r.below(2) ? frame + step : frameOf(r, clip);
        if (frame != frame) frame = 0.f;  // no frame of the game; the former way answers one as the last key
        for (unsigned joint = 0; joint < joints; joint++) {
            J3DTransformInfo wanted = {}, made = {};
            testOriginalTransform(*clip.anms[Former], clip.table.data(), frame, u16(joint), &wanted);
            for (const Side side : compared) {
                dNativeLogic::g_poseWork = side == Verified ? dNativeLogic::Verify : dNativeLogic::On;
                clip.anms[side]->calcTransform(frame, u16(joint), &made);
                expect(sameInfo(wanted, made), "a joint's sample", seed, joint, (long long)frame);
                counts.samples++;
            }
        }
    }
}

// ---- a model and its morphs ----
unsigned tick;
u64 seen;
struct Bend : mDoExt_McaMorfCallBack1_c {
    int execute(u16 joint, J3DTransformInfo* info) override {
        if ((joint + tick) % 4 == 0) info->mRotation.y = s16(info->mRotation.y + 311 * tick);
        if ((joint + tick) % 11 == 0) info->mScale.y = 1.25f;
        return 1;
    }
} bend;
struct Twist : mDoExt_McaMorfCallBack2_c {
    void execute(u16 joint) override {
        if ((joint + tick) % 5 == 0) {
            J3DSys::mCurrentMtx[1][3] += 2.f;
            MTXCopy(J3DSys::mCurrentMtx, J3DMtxCalc::getMtxBuffer()->getAnmMtx(joint));
        }
    }
} twist;
int callback(J3DJoint* joint, int time) {
    const auto see = [](const void* at, unsigned count) {
        for (const f32* v = static_cast<const f32*>(at); count--; v++) seen = (seen ^ bits(*v)) * 0x100000001b3ull + 1;
    };
    seen = (seen ^ (joint->getJntNo() * 2 + time)) * 0x100000001b3ull;
    see(J3DSys::mCurrentMtx, 12), see(&J3DSys::mCurrentS, 3), see(&J3DSys::mParentS, 3);
    see(J3DMtxCalc::getMtxBuffer()->getAnmMtx(joint->getJntNo()), 12);
    seen += J3DMtxCalc::getMtxBuffer()->getScaleFlag(joint->getJntNo());
    if (joint->getJntNo() % 3 == 1 && time == 0) J3DSys::mCurrentMtx[0][1] *= 0.5f;
    return 1;
}
J3DMtxCalcNoAnm<J3DMtxCalcCalcTransformMaya, J3DMtxCalcJ3DSysInitMaya> maya;
J3DMtxCalcNoAnm<J3DMtxCalcCalcTransformBasic, J3DMtxCalcJ3DSysInitBasic> basic;

struct Shape {  // what the models of one kind share
    std::vector<J3DJoint> joints;
    std::vector<J3DJoint*> nodes;
    std::vector<u8> skins;
    std::unique_ptr<BE(u16)[]> indices;
    std::unique_ptr<BE(f32)[]> weights;
    std::unique_ptr<BE(Mtx)[]> inverse;
    alignas(J3DMaterial) u8 material[sizeof(J3DMaterial)] = {};
    J3DMaterial* list[1] = {reinterpret_cast<J3DMaterial*>(material)};
    alignas(J3DModelData) u8 dataBytes[sizeof(J3DModelData)] = {};
    J3DModelData& data = *reinterpret_cast<J3DModelData*>(dataBytes);  // zero, as its constructor leaves it

    static J3DTransformInfo rest(Random& r) {
        J3DTransformInfo info = {};
        info.mScale = {1.f, 1.f, 1.f};
        if (r.below(4) == 0) info.mScale = {scale(r), scale(r), scale(r)};
        if (r.below(3)) info.mRotation = {s16(r.below(3) ? 0 : r.next()), s16(r.below(3) ? 0 : r.next()), s16(r.next())};
        info.mTranslate = {value(r), value(r), value(r)};
        return info;
    }
    void make(Random& r, unsigned count) {
        joints.resize(count);
        const unsigned callbacks = r.below(3) ? 0 : 30;
        for (unsigned i = 0; i < count; i++) {
            nodes.push_back(&joints[i]);
            J3DJointFactory::number(joints[i], u16(i), r.below(3) == 0);
            joints[i].setTransformInfo(rest(r));
            if (r.below(100) < callbacks) joints[i].setCallBack(callback);
            if (i) joints[r.below(3) ? i - 1 : r.below(i)].appendChild(&joints[i]);
        }
        new (&data.getJointTree()) J3DJointTree;
        J3DModelLoader::fill(data, nodes, r.below(2) ? static_cast<J3DMtxCalc*>(&maya) : &basic, list);
        skins.resize(r.below(3) ? r.below(3 * count) : 0);
        unsigned entries = 0;
        for (u8& skin : skins) skin = u8(r.below(12) ? 1 + r.below(4) : 0), entries += skin ? skin : 1;  // one without an entry reads one
        indices.reset(new BE(u16)[entries + 1]), weights.reset(new BE(f32)[entries + 1]), inverse.reset(new BE(Mtx)[count + 1]);
        for (unsigned i = 0; i < entries; i++) indices[i] = u16(r.below(count)), weights[i] = r.below(8) ? f32(r.below(101)) / 100.f : value(r);
        u32* const words = reinterpret_cast<u32*>(inverse.get());
        for (unsigned i = 0; i < 12 * count; i++) words[i] = __builtin_bswap32(bits(value(r)));
        J3DModelLoader::skins(data, skins, indices.get(), weights.get(), inverse.get());
    }
};

enum Kind { SO, Plain, Two, Still };
struct Model {  // one side's: its matrices and its morph
    J3DMtxBuffer buffer;
    std::unique_ptr<Mtx[]> matrices, skins;
    std::vector<u8> flags, skinFlags;
    alignas(J3DModel) u8 modelBytes[sizeof(J3DModel)] = {};
    J3DModel& model = *reinterpret_cast<J3DModel*>(modelBytes);
    std::unique_ptr<mDoExt_morf_c> morph;
    mDoExt_McaMorfSO* so = NULL;
    mDoExt_McaMorf* plain = NULL;
    mDoExt_McaMorf2* two = NULL;
    u64 found = 0;

    void make(Shape& shape, Kind kind, J3DAnmTransform* first, J3DAnmTransform* second, bool calls) {
        const unsigned joints = unsigned(shape.joints.size()), envelopes = unsigned(shape.skins.size());
        matrices.reset(new Mtx[joints]()), skins.reset(new Mtx[envelopes + 1]());
        flags.assign(joints, 9), skinFlags.assign(envelopes + 1, 9);
        buffer.mJointTree = &shape.data.getJointTree();
        buffer.mpAnmMtx = matrices.get(), buffer.mpWeightEvlpMtx = skins.get();
        buffer.mpScaleFlagArr = flags.data(), buffer.mpEvlpScaleFlagArr = skinFlags.data();
        model.mModelData = &shape.data, model.mMtxBuffer = &buffer;
        nextModel = &model;
        mDoExt_McaMorfCallBack1_c* const one = calls ? &bend : NULL;
        mDoExt_McaMorfCallBack2_c* const other = calls ? &twist : NULL;
        if (kind == SO) morph.reset(so = new mDoExt_McaMorfSO(&shape.data, one, other, first, 2, 1.f, 0, -1, NULL, 0x80000, 0));
        if (kind == Plain) morph.reset(plain = new mDoExt_McaMorf(&shape.data, one, other, first, 2, 1.f, 0, -1, 0, NULL, 0x80000, 0));
        if (kind == Two) morph.reset(two = new mDoExt_McaMorf2(&shape.data, one, other, first, second, 2, 1.f, 0, -1, NULL, 0x80000, 0));
    }
    // What J3DModel::calc does with the morph's modelCalc() before it.
    void calculate(Shape& shape, const Vec& size, const Mtx& base) {
        if (morph && morph->mpAnm) morph->mpAnm->setFrame(morph->getFrame());
        shape.joints[0].setMtxCalc(morph.get());
        j3dSys.setModel(&model);
        seen = 0;
        shape.data.getJointTree().calc(&buffer, size, base);
        found = seen;
        buffer.calcWeightEnvelopeMtx();
    }
    std::vector<u32> left(const Shape& shape) const {
        std::vector<u32> words;
        const auto take = [&](const void* at, unsigned count) { for (const f32* v = static_cast<const f32*>(at); count--; v++) words.push_back(bits(*v)); };
        take(matrices.get(), unsigned(12 * shape.joints.size())), take(skins.get(), unsigned(12 * shape.skins.size()));
        words.insert(words.end(), flags.begin(), flags.end()), words.insert(words.end(), skinFlags.begin(), skinFlags.end());
        take(J3DSys::mCurrentMtx, 12), take(&J3DSys::mCurrentS, 3), take(&J3DSys::mParentS, 3);
        for (unsigned i = 0; morph && i < shape.joints.size(); i++) {
            const J3DTransformInfo& info = morph->mpTransformInfo[i];
            take(&info.mScale, 3), take(&info.mTranslate, 3);
            words.push_back(u16(info.mRotation.x)), words.push_back(u16(info.mRotation.y)), words.push_back(u16(info.mRotation.z));
        }
        return words;
    }
};
struct Actor {
    Kind kind;
    Model sides[Sides];
    Vec size = {1.f, 1.f, 1.f};
};

void turnSwitch(Side side, unsigned word) {
    using namespace dNativeLogic;
    g_poseWork = side == Former ? Off : side == ByRule ? On : side == Verified ? Verify : u8(word % 3);
    g_jointWalk = side == Former ? Off : On;
    chosen.envelope = side == Former ? Off : On;
}

void world(unsigned long long seed) {
    Random r(seed);
    const unsigned joints = 1 + r.below(r.below(12) ? 14 : 40);
    Shape shape;
    shape.make(r, joints);
    for (int n = 0; n < 12; n++) {
        Clip alone;
        alone.make(r, 1, 12);
        if (alone.ordered) sampled(r, alone, 1, seed);
    }
    Clip clips[3];
    for (Clip& clip : clips) {
        do clip = Clip(), clip.make(r, joints, r.below(4) ? 0 : 4);
        while (!clip.fits());
        if (clip.ordered) sampled(r, clip, joints, seed);
    }
    std::unique_ptr<Actor> actors[3];
    for (auto& actor : actors) {
        actor.reset(new Actor{Kind(r.below(9) < 5 ? SO : 1 + r.below(3)), {}});
        const unsigned first = r.below(3), second = r.below(4);
        const bool calls = r.below(4) == 0, none = r.below(12) == 0, places = r.below(6) == 0;  // places: the joints' own
        for (int side = 0; side < Sides; side++) {
            turnSwitch(Side(side), 1);
            actor->sides[side].make(shape, actor->kind, none ? NULL : clips[first].anms[side].get(), second < 3 ? clips[second].anms[side].get() : NULL, calls);
            if (places && actor->sides[side].so) actor->sides[side].so->offTranslate(), actor->sides[side].so->setTranslateScale(cXyz(0.5f, 2.f, 1.f));
        }
    }
    for (tick = 0; tick < 36; tick++) {
        if (r.below(4) == 0) shape.joints[r.below(joints)].setTransformInfo(Shape::rest(r));
        for (auto& actor : actors) {
            // What the game does to a morph between two calcs, the same on every side.
            const unsigned event = r.below(24), a = r.below(3), b = r.below(4), joint = r.below(joints);
            const f32 morf = r.below(4) ? f32(1 + r.below(9)) : 0.f, speed = r.below(4) ? 1.f : f32(int(r.below(15)) - 5) / 4.f, rate = f32(r.below(9)) / 8.f;
            f32 frame = frameOf(r, clips[a]);
            if (std::isinf(frame)) frame = 3.f;  // a frame counter never leaves one
            const unsigned long long mask = r.next();
            const bool reads = actor->kind == SO && r.below(6) == 0;
            if (r.below(8) == 0) actor->size = r.below(2) ? Vec{1.f, 1.f, 1.f} : Vec{scale(r), scale(r), scale(r)};
            Mtx base;
            for (int i = 0; i < 12; i++) (&base[0][0])[i] = value(r);
            const unsigned word = unsigned(r.next() >> 9);
            for (int side = 0; side < Sides; side++) {
                Model& m = actor->sides[side];
                turnSwitch(Side(side), word);
                J3DAnmTransform* const clip = clips[a].anms[side].get();
                J3DAnmTransform* const beside = b < 3 ? clips[b].anms[side].get() : NULL;
                if (event < 4 && m.so) m.so->setAnm(clip, 2, morf, speed, 0.f, -1.f);
                if (event < 4 && m.plain) m.plain->setAnm(clip, 2, morf, speed, 0.f, -1.f, NULL);
                if (event < 4 && m.two) m.two->setAnm(clip, beside, rate, 2, morf, speed, 0.f, -1.f);
                if (event == 4 && m.morph) m.morph->setFrameF(frame);
                if (event == 5 && m.so) m.so->nativeKeepPose(clip, frame, mask);
                if (event == 6 && m.so && !m.so->nativeHasCallbacks()) m.so->nativeStorePose();
                if (event == 7 && m.so) {  // Midna's return: the kept pose turned before a blend starts from it
                    Quaternion& kept = m.so->getOldQuaternion()[joint];
                    std::swap(kept.x, kept.w);
                    m.so->getOldTransInfo()[joint].mTranslate.z += 90.f;
                    m.so->setAnm(clip, 2, 6.f, speed, 0.f, -1.f);
                }
                if (m.morph) m.morph->frameUpdate();
                counts.blends += side == ByRule && m.morph && m.morph->mCurMorf < 1.f;
                const unsigned shortWays = dNativeLogic::census.poseShort;
                m.calculate(shape, actor->size, base);
                expect(side != Former || dNativeLogic::census.poseShort == shortWays, "a sample of the former way", seed, tick);
                const std::vector<u32> left = m.left(shape);
                static std::vector<u32> wanted;
                static std::vector<Quaternion> quats;
                static u64 found;
                if (side == Former) wanted = left, found = m.found;
                if (reads) {
                    const Quaternion* const now = m.so->getOldQuaternion();
                    if (side == Former) quats.assign(now, now + joints);
                    for (unsigned i = 0; i < 4 * joints; i++) expect(bits((&quats[0].x)[i]) == bits((&now[0].x)[i]), "a kept quaternion", seed, tick, i / 4);
                    counts.reads++;
                }
                if (std::find(std::begin(compared), std::end(compared), side) == std::end(compared)) continue;
                expect(left == wanted, "a pose", seed, tick, side);
                expect(m.found == found, "what a joint's callback finds", seed, tick, side);
            }
            counts.joints += joints, counts.skins += shape.skins.size();
        }
    }
}
}  // namespace

int main(int argc, char** argv) {
    const unsigned runs = argc > 1 ? unsigned(std::strtoul(argv[1], nullptr, 10)) : 200;
    for (unsigned seed = 1; seed <= runs && failures < 10; seed++) world(seed);
    const dNativeLogic::Census& c = dNativeLogic::census;
    std::printf("pose: %llu joints sampled as the original does, %llu joints and %llu skins calculated, %llu calcs in a blend, %llu looks at the kept "
                "quaternions, %d differences; short curves %u, former %u, quaternions made for a blend %u, verify checks %u mismatches %u\n",
                counts.samples, counts.joints, counts.skins, counts.blends, counts.reads, failures, c.poseShort, c.poseFormer, c.poseQuats, c.poseChecks, c.poseMismatches);
    expect(c.poseMismatches == 0, "the verify mode's count", 0, c.poseMismatches);
    if (!failures) expect(c.poseChecks > 1000 * runs && c.poseShort > 500 * runs && c.poseQuats > 10 * runs && counts.blends > 5 * runs, "worlds that prove something", 0);
    return finish();
}
