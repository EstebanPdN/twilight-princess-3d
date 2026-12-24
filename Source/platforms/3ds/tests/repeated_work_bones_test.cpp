// The walk over a model's joints (logic.txt jointwalk, J3DJoint.cpp). The game's own file, compiled
// for this computer as the 3DS compiles it, walks the same joints twice from the same bytes: as the
// original does (the text the switch keeps) and as the rule does. Every joint's calc and both calls of
// every callback must come in the same order and find the same matrix, scales and current calc, and
// the walk must leave every joint's matrix, its scale flag and that state the same, bit for bit. So
// must a walk of chosen joints only (rdjoints, jointmask): there the original walks a tree without the others.
//   repeated_work_bones_test RUNS [FILE]   FILE: the disc's trees, a line each: ARCHIVE \t MODEL \t JOINT:PARENT ...
#define DUSK_GAME_DIAGNOSTICS 1
#include "repeated_work.hpp"
#include <cmath>
#include <fstream>
#include <memory>
#include <sstream>
#include "JSystem/J3DGraphAnimator/J3DJoint.h"
#include "JSystem/J3DGraphAnimator/J3DMtxBuffer.h"
#include "JSystem/J3DGraphBase/J3DDrawBuffer.h"
#include "JSystem/J3DGraphBase/J3DSys.h"
#include "d/d_native_logic.h"

namespace dNativeLogic {
Census census;
unsigned char g_slotBoxes = On, g_jointWalk = On, g_poseWork = Off;  // the short step of a joint is the topic pose's
}  // namespace dNativeLogic
// Data J3DJoint::entryIn names; the test calls nothing of it.
DUSK_GAME_DATA int J3DDrawBuffer::entryNum;
J3DSys::J3DSys() {}
DUSK_GAME_DATA J3DSys j3dSys;
DUSK_GAME_DATA Mtx J3DSys::mCurrentMtx;
DUSK_GAME_DATA Vec J3DSys::mCurrentS;
DUSK_GAME_DATA Vec J3DSys::mParentS;
void J3DMtxCalc::setMtxBuffer(J3DMtxBuffer* buffer) { mMtxBuffer = buffer; }
void J3DMtxBuffer::initialize() {}
void J3DNativeRecursiveCalcMasked(J3DJoint*, unsigned long long);
struct J3DJointFactory {  // the class a joint lets set these
    static void number(J3DJoint& joint, u16 number, bool compensates) { joint.mJntNo = number, joint.mScaleCompensate = compensates; }
};

namespace {
u32 bits(f32 v) {
    u32 b;
    std::memcpy(&b, &v, 4);
    return v == v ? b : 0x7fc00000u;  // any NaN: which one a sum keeps is the compiler's choice
}
u64 seen;
unsigned long long steps, walked, kept, walks, maskedWalks;
void see(u64 v) { seen = (seen ^ v) * 0x100000001b3ull + 1; }
void seeFloats(const void* at, unsigned count) {
    const f32* v = static_cast<const f32*>(at);
    while (count--) see(bits(*v++));
}
void seeState(int what, int joint) {
    steps++;
    see(what), see(joint);
    seeFloats(J3DSys::mCurrentMtx, 12), seeFloats(&J3DSys::mCurrentS, 3), seeFloats(&J3DSys::mParentS, 3);
    see(reinterpret_cast<std::uintptr_t>(J3DJoint::mCurrentMtxCalc));
}
template <class Transform, class Init>
struct Watched : J3DMtxCalcNoAnm<Transform, Init> {
    void calc() override {
        seeState(2, J3DMtxCalc::getJoint()->getJntNo());
        J3DMtxCalcNoAnm<Transform, Init>::calc();
    }
};
Watched<J3DMtxCalcCalcTransformMaya, J3DMtxCalcJ3DSysInitMaya> maya;
Watched<J3DMtxCalcCalcTransformBasic, J3DMtxCalcJ3DSysInitBasic> basic;
Watched<J3DMtxCalcCalcTransformSoftimage, J3DMtxCalcJ3DSysInitBasic> softimage;
J3DMtxCalc* const calcs[] = {&maya, &maya, &maya, &basic, &softimage};

f32 value(Random& r) {
    switch (r.below(40)) {
    case 0: return 0.f;
    case 1: return -0.f;
    case 2: return 1.f;
    case 3: return -1.f;
    case 4: return std::nextafter(1.f, 2.f);
    case 5: return 1e-42f;
    case 6: return -3e30f;
    case 7: return r.below(20) ? 1e-20f : NAN;
    default: return (f32(r.below(200001)) - 100000.f) / 97.f;
    }
}
f32 scale(Random& r) { return r.below(3) ? 1.f : r.below(6) ? f32(1 + r.below(40)) / 16.f : value(r); }

// What a joint's callback does: the actors read the joint's matrix, turn it, and hand it to the
// joint and to the walk; a few change the scales or calculate another model.
enum Habit { turns = 1, scales = 2, another = 4 };
struct Bones {
    std::vector<int> parents;
    std::vector<J3DJoint> joints;
    std::vector<u8> habits[2];
    J3DMtxBuffer buffer;
    std::unique_ptr<Mtx[]> matrices;
    std::vector<u8> flags;
    J3DMtxCalc* calc = &maya;
    Vec size;
    Mtx base;

    // parents[i]: that of joint i, -1 for the first one; order: as the model's file links them.
    void make(Random& r, const std::vector<int>& tree, const std::vector<int>& order, unsigned callbacks);
    void link(const std::vector<int>& order, unsigned long long visit) {
        J3DJoint* top = NULL;
        for (J3DJoint& joint : joints) unlink(joint);
        for (int i : order) {
            if (joints.size() <= 64 && !((visit >> i) & 1)) continue;
            if (parents[i] >= 0) joints[parents[i]].appendChild(&joints[i]);
            else if (top) top->setYounger(&joints[i]), top = &joints[i];
            else top = &joints[i];
        }
    }
    static void unlink(J3DJoint& joint) {
        // appendChild() is all the class offers: a joint without children is a copy of its other fields.
        J3DJoint bare;
        J3DJointFactory::number(bare, joint.getJntNo(), joint.getScaleCompensate());
        bare.setTransformInfo(joint.getTransformInfo());
        bare.setCallBack(joint.getCallBack()), bare.setMtxCalc(joint.getMtxCalc());
        joint = bare;
    }
    void clear() {
        for (unsigned i = 0; i < joints.size(); i++) for (int k = 0; k < 12; k++) (&matrices[i][0][0])[k] = f32(i * 12 + k);
        std::fill(flags.begin(), flags.end(), 9);
    }
    J3DJoint* start(J3DJoint* root) {
        calc->init(size, base);
        J3DMtxCalc::setMtxBuffer(&buffer);
        root->setCurrentMtxCalc(calc);
        return root;
    }
};
Bones *now, *other;
int callback(J3DJoint* joint, int time) {
    const int number = joint->getJntNo();
    seeState(time, number);
    Bones& bones = *now;
    seeFloats(bones.matrices[number], 12);
    const unsigned habit = bones.habits[time][number];
    if (habit & turns) {
        Mtx turned;
        MTXCopy(bones.matrices[number], turned);
        for (int i = 0; i < 3; i++) std::swap(turned[i][0], turned[i][1]), turned[i][0] = -turned[i][0], turned[i][3] += 5.f;
        MTXCopy(turned, bones.matrices[number]);
        MTXCopy(turned, J3DSys::mCurrentMtx);
    }
    if (habit & scales) J3DSys::mCurrentS.x *= 1.5f, J3DSys::mParentS.y = 0.75f;
    if (habit & another) {
        // It leaves its own matrix, scales and calc in the walk, as in the original.
        other->start(&other->joints[0])->recursiveCalc();
        J3DMtxCalc::setMtxBuffer(&bones.buffer);
    }
    return 1;
}
void Bones::make(Random& r, const std::vector<int>& tree, const std::vector<int>& order, unsigned callbacks) {
    parents = tree;
    joints.resize(tree.size());
    flags.resize(tree.size());
    matrices.reset(new Mtx[tree.size()]);
    buffer.mpAnmMtx = matrices.get(), buffer.mpScaleFlagArr = flags.data();
    for (auto& habit : habits) habit.assign(tree.size(), 0);
    for (unsigned i = 0; i < tree.size(); i++) {
        J3DJoint& joint = joints[i];
        J3DJointFactory::number(joint, u16(i), r.below(3) == 0);
        J3DTransformInfo info = {};
        if (r.below(3)) info.mScale = {1.f, 1.f, 1.f};
        else info.mScale = {scale(r), scale(r), scale(r)};
        if (r.below(4)) info.mRotation = {s16(r.next()), s16(r.below(3) ? 0 : r.next()), s16(r.next())};
        info.mTranslate = {value(r), value(r), value(r)};
        joint.setTransformInfo(info);
        if (r.below(100) < callbacks) {
            joint.setCallBack(callback);
            for (auto& habit : habits) habit[i] = u8(r.below(2) * turns | (r.below(6) == 0) * scales | (r.below(12) == 0) * another);
        }
        if (r.below(12) == 0) joint.setMtxCalc(calcs[r.below(5)]);
    }
    if (r.below(2)) joints[order[0]].setMtxCalc(calcs[r.below(5)]);
    calc = calcs[r.below(5)];
    size = {scale(r), scale(r), scale(r)};
    for (int i = 0; i < 12; i++) (&base[0][0])[i] = value(r);
    link(order, ~0ull);
}

struct Left {  // what a walk leaves
    u64 seen;
    unsigned long long steps;
    std::vector<u32> words;
};
template <typename Walk>
Left walk(Bones& bones, unsigned char rule, Walk calculate) {
    dNativeLogic::g_jointWalk = rule;
    now = &bones;
    bones.clear();
    seen = 0, steps = 0;
    calculate();
    Left left = {0, 0, {}};
    seeState(3, J3DMtxCalc::getJoint()->getJntNo());
    left.seen = seen, left.steps = steps;
    for (unsigned i = 0; i < bones.joints.size(); i++) {
        for (int k = 0; k < 12; k++) left.words.push_back(bits((&bones.matrices[i][0][0])[k]));
        left.words.push_back(bones.flags[i]);
    }
    return left;
}
void compare(const Left& a, const Left& b, const char* what, unsigned long long seed) {
    expect(a.steps == b.steps, what, seed, (long long)a.steps, (long long)b.steps);
    expect(a.seen == b.seen, "what a calc or a callback finds", seed);
    expect(a.words == b.words, "what the walk leaves", seed);
}

void world(Random& r, unsigned long long seed, const std::vector<int>& tree, const std::vector<int>& order) {
    using namespace dNativeLogic;
    static const unsigned share[] = {0, 0, 15, 50, 100};
    Bones bones;
    bones.make(r, tree, order, share[r.below(5)]);
    J3DJoint* const root = &bones.joints[order[0]];
    const Left original = walk(bones, Off, [&] { bones.start(root)->recursiveCalc(); });
    compare(original, walk(bones, On, [&] { bones.start(root)->recursiveCalc(); }), "a whole walk", seed);
    walks++;
    for (J3DJoint& joint : bones.joints) {
        walked++;
        kept += &joint == root || joint.getYounger() || joint.getCallBack() || joint.getMtxCalc();
    }
    if (tree.size() > 64) return;
    // The joints of a mask: the original walks a tree that has no others.
    unsigned long long needed = 0;
    for (unsigned n = r.below(5); n; n--) needed |= 1ull << r.below(unsigned(tree.size()));
    const unsigned long long visit = root->nativeRequiredJoints(needed) | 1ull << order[0];
    const Left chosen = walk(bones, On, [&] { J3DNativeRecursiveCalcMasked(bones.start(root), visit); });
    bones.link(order, visit);
    compare(walk(bones, Off, [&] { bones.start(root)->recursiveCalc(); }), chosen, "a walk of chosen joints", seed);
    maskedWalks++;
}

void theOne(Random& r) {
    for (int n = 0; n < 200000; n++) {
        const Vec v = {scale(r), scale(r), scale(r)};
        expect(checkScaleOne(v) == (v.x == 1.f && v.y == 1.f && v.z == 1.f), "a scale of one", n);
    }
}
}  // namespace

int main(int argc, char** argv) {
    const unsigned runs = argc > 1 ? unsigned(std::strtoul(argv[1], nullptr, 10)) : 200;
    Random small(7);
    Bones attached;
    attached.make(small, {-1, 0, 1, 1}, {0, 1, 2, 3}, 0);
    other = &attached;
    theOne(small);
    unsigned models = 0;
    if (argc > 2) {
        std::ifstream file(argv[2]);
        std::string text;
        while (std::getline(file, text) && failures < 10) {
            std::istringstream pairs(text.substr(text.rfind('\t') + 1));
            std::vector<int> tree, order;
            for (int joint, parent; pairs >> joint && pairs.get() == ':' && pairs >> parent; order.push_back(joint)) {
                if (joint >= int(tree.size())) tree.resize(joint + 1, -1);
                tree[joint] = parent;
            }
            if (order.empty() || order.size() != tree.size()) continue;
            models++;
            for (unsigned n = 0; n < runs; n++) {
                Random r(models * 1000ull + n);
                world(r, models * 1000ull + n, tree, order);
            }
        }
        expect(models > 0, "a file with trees", 0);
    } else {
        for (unsigned seed = 1; seed <= runs * 50 && failures < 10; seed++) {
            Random r(seed);
            std::vector<int> tree(1 + r.below(r.below(20) ? 40 : 90), -1), order;
            const unsigned chains = r.below(4);  // how often a joint hangs on the one before it
            for (unsigned i = 0; i < tree.size(); i++) {
                order.push_back(int(i));
                if (i) tree[i] = r.below(4) < chains ? int(i) - 1 : r.below(30) ? int(r.below(i)) : -1;
            }
            world(r, seed, tree, order);
        }
    }
    std::printf("bones: %llu walks of %llu joints (%u models), %llu of them keep the state, %llu walks of chosen joints, %d differences\n",
                walks, walked, models, kept, maskedWalks, failures);
    if (!failures) expect(kept * 10 < walked * 9 && walks >= runs && maskedWalks >= runs / 2, "walks that prove something", 0);
    return finish();
}
