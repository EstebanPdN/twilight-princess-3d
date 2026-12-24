#include "JSystem/JSystem.h" // IWYU pragma: keep

#include "JSystem/J3DGraphAnimator/J3DJoint.h"
#include "JSystem/J3DGraphAnimator/J3DMaterialAnm.h"
#include "JSystem/J3DGraphAnimator/J3DModel.h"
#include "JSystem/J3DGraphBase/J3DDrawBuffer.h"
#include "JSystem/J3DGraphBase/J3DMaterial.h"
#include "JSystem/JMath/JMath.h"
#include "JSystem/JMath/JMATrigonometric.h"
#include "m_Do/m_Do_mtx.h"
#if defined(DUSK_TARGET_3DS)
#include "d/d_native_logic.h"
#include "d/d_tick_profile.h"
#define J3D_ENTRY_PROFILE(var, name) DUSK_TICK_PROFILE(var, name)
// logic.txt jointwalk: only a diagnostics build has the switch.
#if defined(DUSK_GAME_DIAGNOSTICS)
#define DUSK_JOINT_WALK (dNativeLogic::g_jointWalk != dNativeLogic::Off)
#else
#define DUSK_JOINT_WALK true
#endif
#else
#define J3D_ENTRY_PROFILE(var, name)
#endif
#if defined(DUSK_PICA_GAME_DRAW)
#include "JSystem/J3DGraphAnimator/J3DModelData.h"
#include "JSystem/J3DGraphBase/J3DNativeValues.h"
#endif

void J3DMtxCalcJ3DSysInitBasic::init(Vec const& scale, Mtx const& mtx) {
    J3DSys::mCurrentS = scale;
    Vec init = {1.0f, 1.0f, 1.0f};
    J3DSys::mParentS = init;
    JMAMTXApplyScale(mtx, J3DSys::mCurrentMtx, scale.x, scale.y, scale.z);
}

void J3DMtxCalcJ3DSysInitMaya::init(Vec const& scale, Mtx const& mtx) {
    Vec init = {1.0f, 1.0f, 1.0f};
    J3DSys::mParentS = init;
    J3DSys::mCurrentS = scale;
    JMAMTXApplyScale(mtx, J3DSys::mCurrentMtx, scale.x, scale.y, scale.z);
}

DUSK_GAME_DATA J3DMtxBuffer* J3DMtxCalc::mMtxBuffer;

DUSK_GAME_DATA J3DJoint* J3DMtxCalc::mJoint;

#if defined(DUSK_TARGET_3DS)
// MTXConcat(current, local, current) and MTXCopy(current, local) in one: the products and sums
// of C_MTXConcat in its order (its zero makes a minus zero plus), each stored to both places.
static inline void duskConcatJoint(Mtx current, Mtx local) {
    const f32 b00 = local[0][0], b01 = local[0][1], b02 = local[0][2], b03 = local[0][3];
    const f32 b10 = local[1][0], b11 = local[1][1], b12 = local[1][2], b13 = local[1][3];
    const f32 b20 = local[2][0], b21 = local[2][1], b22 = local[2][2], b23 = local[2][3];
    for (int i = 0; i < 3; ++i) {
        f32* const row = current[i];
        const f32 a0 = row[0], a1 = row[1], a2 = row[2], a3 = row[3];
        local[i][0] = row[0] = 0 + a2 * b20 + ((a0 * b00) + (a1 * b10));
        local[i][1] = row[1] = 0 + a2 * b21 + ((a0 * b01) + (a1 * b11));
        local[i][2] = row[2] = 0 + a2 * b22 + ((a0 * b02) + (a1 * b12));
        local[i][3] = row[3] = a3 + (a2 * b23 + (a0 * b03 + (a1 * b13)));
    }
}

// logic.txt posework (I-LOGIC-41): the matrix of a joint of scale one, in both its places.
// J3DGetTranslateRotateMtx, then duskConcatJoint on its answer, without storing and loading the
// twelve values between them: the same products and sums.
static void duskTurnJoint(const J3DTransformInfo& info, Mtx current, Mtx out) {
    const f32 sx = JMASSin(info.mRotation.x), cx = JMASCos(info.mRotation.x);
    const f32 sy = JMASSin(info.mRotation.y), cy = JMASCos(info.mRotation.y);
    const f32 sz = JMASSin(info.mRotation.z), cz = JMASCos(info.mRotation.z);
    const f32 cxsz = cx * sz, sxcz = sx * cz, sxsz = sx * sz, cxcz = cx * cz;
    const f32 b00 = cz * cy, b01 = sxcz * sy - cxsz, b02 = cxcz * sy + sxsz, b03 = info.mTranslate.x;
    const f32 b10 = sz * cy, b11 = sxsz * sy + cxcz, b12 = cxsz * sy - sxcz, b13 = info.mTranslate.y;
    const f32 b20 = -sy, b21 = cy * sx, b22 = cy * cx, b23 = info.mTranslate.z;
    const auto row = [&](f32* now, f32* kept) __attribute__((always_inline)) {
        const f32 a0 = now[0], a1 = now[1], a2 = now[2], a3 = now[3];
        kept[0] = now[0] = 0 + a2 * b20 + ((a0 * b00) + (a1 * b10));
        kept[1] = now[1] = 0 + a2 * b21 + ((a0 * b01) + (a1 * b11));
        kept[2] = now[2] = 0 + a2 * b22 + ((a0 * b02) + (a1 * b12));
        kept[3] = now[3] = a3 + (a2 * b23 + (a0 * b03 + (a1 * b13)));
    };
    row(current[0], out[0]);
    row(current[1], out[1]);
    row(current[2], out[2]);
}

// The same for a joint that does not turn: the parent's basis stays, with the zero signs and the
// order of the sums of C_MTXConcat, whose positive zero comes before each basis dot product.
static void duskShiftJoint(const J3DTransformInfo& transInfo, Mtx out) {
    const auto t = transInfo.mTranslate;
    for (int i = 0; i < 3; ++i) {
        auto& row = J3DSys::mCurrentMtx[i];
        const f32 a = row[0], b = row[1], c = row[2];
        row[0] = 0.0f + a;
        row[1] = 0.0f + b;
        row[2] = 0.0f + c;
        row[3] += c * t.z + (a * t.x + b * t.y);
    }
    MTXCopy(J3DSys::mCurrentMtx, out);
}

static inline bool duskTurns(const J3DTransformInfo& info) {
    return (info.mRotation.x | info.mRotation.y | info.mRotation.z) != 0;
}

static inline void duskOwnMatrix(const J3DTransformInfo& info, Mtx out) {
    if (duskTurns(info)) {
        duskTurnJoint(info, J3DSys::mCurrentMtx, out);
    } else {
        duskShiftJoint(info, out);
    }
}

#if defined(DUSK_GAME_DIAGNOSTICS)
// posework=2: the quick step, then the original's from the same state, whose results stay.
static void duskCheckStep(bool (*quick)(const J3DTransformInfo&), void (*original)(const J3DTransformInfo&),
                          const J3DTransformInfo& info) {
    const u16 jntNo = J3DMtxCalc::getJoint()->getJntNo();
    J3DMtxBuffer* const mtxBuf = J3DMtxCalc::getMtxBuffer();
    struct State {
        Mtx current, own;
        Vec currentS, parentS;
        u32 flag;
    } before, made, wanted;
    const auto take = [&](State& state) {
        std::memset(&state, 0, sizeof(state));
        MTXCopy(J3DSys::mCurrentMtx, state.current);
        MTXCopy(mtxBuf->getAnmMtx(jntNo), state.own);
        state.currentS = J3DSys::mCurrentS;
        state.parentS = J3DSys::mParentS;
        state.flag = mtxBuf->getScaleFlag(jntNo);
    };
    take(before);
    if (!quick(info)) {
        original(info);
        return;
    }
    take(made);
    MTXCopy(before.current, J3DSys::mCurrentMtx);
    J3DSys::mCurrentS = before.currentS;
    J3DSys::mParentS = before.parentS;
    original(info);
    take(wanted);
    dNativeLogic::census.poseChecks++;
    dNativeLogic::census.poseMismatches += std::memcmp(&made, &wanted, sizeof(made)) != 0;
}
#endif

// The step of a joint of scale one; false, nothing done, for one the original's must make.
static inline bool duskBasicStep(const J3DTransformInfo& transInfo) {
    if (!checkScaleOne(transInfo.mScale)) {
        return false;
    }
    J3DMtxBuffer* mtxBuf = J3DMtxCalc::getMtxBuffer();
    const u16 jntNo = J3DMtxCalc::getJoint()->getJntNo();
    J3DSys::mCurrentS.x *= transInfo.mScale.x;
    J3DSys::mCurrentS.y *= transInfo.mScale.y;
    J3DSys::mCurrentS.z *= transInfo.mScale.z;
    // Under a scaled parent the original multiplies the joint's own matrix by its scale of one.
    mtxBuf->setScaleFlag(jntNo, checkScaleOne(J3DSys::mCurrentS));
    duskOwnMatrix(transInfo, mtxBuf->getAnmMtx(jntNo));
    return true;
}

void J3DMtxCalcCalcTransformBasic::calcTransform(J3DTransformInfo const& transInfo) {
#if defined(DUSK_GAME_DIAGNOSTICS)
    if (DUSK_POSE_VERIFY) {
        duskCheckStep(duskBasicStep, calcTransformOriginal, transInfo);
        return;
    }
#endif
    if (!DUSK_POSE_WORK || !duskBasicStep(transInfo)) {
        calcTransformOriginal(transInfo);
    }
}

void J3DMtxCalcCalcTransformBasic::calcTransformOriginal(J3DTransformInfo const& transInfo) {
#else
void J3DMtxCalcCalcTransformBasic::calcTransform(J3DTransformInfo const& transInfo) {
#endif
    J3DJoint* joint = J3DMtxCalc::getJoint();
    J3DMtxBuffer* mtxBuf = J3DMtxCalc::getMtxBuffer();
    u16 jntNo = joint->getJntNo();

    MtxP anmMtx = mtxBuf->getAnmMtx(jntNo);

    J3DSys::mCurrentS.x *= transInfo.mScale.x;
    J3DSys::mCurrentS.y *= transInfo.mScale.y;
    J3DSys::mCurrentS.z *= transInfo.mScale.z;
    J3DGetTranslateRotateMtx(transInfo, anmMtx);

    if (!checkScaleOne(J3DSys::mCurrentS)) {
        mtxBuf->setScaleFlag(jntNo, 0);
        JMAMTXApplyScale(anmMtx, anmMtx, transInfo.mScale.x, transInfo.mScale.y,
                         transInfo.mScale.z);
    } else {
        mtxBuf->setScaleFlag(jntNo, 1);
    }

    MTXConcat(J3DSys::mCurrentMtx, anmMtx, J3DSys::mCurrentMtx);
    MTXCopy(J3DSys::mCurrentMtx, anmMtx);
}

void J3DMtxCalcCalcTransformSoftimage::calcTransform(J3DTransformInfo const& transInfo) {
    J3DJoint* joint = J3DMtxCalc::getJoint();
    J3DMtxBuffer* mtxBuf = J3DMtxCalc::getMtxBuffer();
    u16 jntNo = joint->getJntNo();

    MtxP anmMtx = mtxBuf->getAnmMtx(jntNo);

    J3DGetTranslateRotateMtx(transInfo.mRotation.x, transInfo.mRotation.y, transInfo.mRotation.z,
                             transInfo.mTranslate.x * J3DSys::mCurrentS.x,
                             transInfo.mTranslate.y * J3DSys::mCurrentS.y,
                             transInfo.mTranslate.z * J3DSys::mCurrentS.z, anmMtx);
    MTXConcat(J3DSys::mCurrentMtx, anmMtx, J3DSys::mCurrentMtx);

    J3DSys::mCurrentS.x *= transInfo.mScale.x;
    J3DSys::mCurrentS.y *= transInfo.mScale.y;
    J3DSys::mCurrentS.z *= transInfo.mScale.z;

    if (!checkScaleOne(J3DSys::mCurrentS)) {
        mtxBuf->setScaleFlag(jntNo, 0);
        JMAMTXApplyScale(J3DSys::mCurrentMtx, anmMtx, J3DSys::mCurrentS.x, J3DSys::mCurrentS.y,
                         J3DSys::mCurrentS.z);
        anmMtx[0][3] = J3DSys::mCurrentMtx[0][3];
        anmMtx[1][3] = J3DSys::mCurrentMtx[1][3];
        anmMtx[2][3] = J3DSys::mCurrentMtx[2][3];
    } else {
        mtxBuf->setScaleFlag(jntNo, 1);
        MTXCopy(J3DSys::mCurrentMtx, anmMtx);
    }
}

#if defined(DUSK_TARGET_3DS)
static inline bool duskMayaStep(const J3DTransformInfo& transInfo) {
    J3DJoint* joint = J3DMtxCalc::getJoint();
    if (!checkScaleOne(transInfo.mScale) || (joint->getScaleCompensate() == 1 && !checkScaleOne(J3DSys::mParentS))) {
        return false;
    }
    J3DMtxBuffer* mtxBuf = J3DMtxCalc::getMtxBuffer();
    const u16 jntNo = joint->getJntNo();
    mtxBuf->setScaleFlag(jntNo, 1);
    J3DSys::mParentS = transInfo.mScale;
    duskOwnMatrix(transInfo, mtxBuf->getAnmMtx(jntNo));
    return true;
}

void J3DMtxCalcCalcTransformMaya::calcTransform(J3DTransformInfo const& transInfo) {
#if defined(DUSK_GAME_DIAGNOSTICS)
    if (DUSK_POSE_VERIFY) {
        duskCheckStep(duskMayaStep, calcTransformOriginal, transInfo);
        return;
    }
#endif
    if (!DUSK_POSE_WORK || !duskMayaStep(transInfo)) {
        calcTransformOriginal(transInfo);
    }
}

void J3DMtxCalcCalcTransformMaya::calcTransformOriginal(J3DTransformInfo const& transInfo) {
#else
void J3DMtxCalcCalcTransformMaya::calcTransform(J3DTransformInfo const& transInfo) {
#endif
    J3DJoint* joint = J3DMtxCalc::getJoint();
    J3DMtxBuffer* mtxBuf = J3DMtxCalc::getMtxBuffer();

    u16 jntNo = joint->getJntNo();

    MtxP anmMtx = mtxBuf->getAnmMtx(jntNo);

#if defined(DUSK_TARGET_3DS)
    // A translation-only joint leaves the parent's basis unchanged. Use
    // the same zero signs and summation order as C_MTXConcat, including
    // its positive zero before each basis dot product.
    if (!(transInfo.mRotation.x | transInfo.mRotation.y | transInfo.mRotation.z) &&
        checkScaleOne(transInfo.mScale) &&
        (joint->getScaleCompensate() != 1 || checkScaleOne(J3DSys::mParentS))) {
        mtxBuf->setScaleFlag(jntNo, 1);
        const auto t = transInfo.mTranslate;
        for (int i = 0; i < 3; ++i) {
            auto& row = J3DSys::mCurrentMtx[i];
            const f32 a = row[0], b = row[1], c = row[2];
            row[0] = 0.0f + a;
            row[1] = 0.0f + b;
            row[2] = 0.0f + c;
            row[3] += c * t.z + (a * t.x + b * t.y);
        }
        MTXCopy(J3DSys::mCurrentMtx, anmMtx);
        J3DSys::mParentS = transInfo.mScale;
        return;
    }
#endif

    J3DGetTranslateRotateMtx(transInfo, anmMtx);

    if (checkScaleOne(transInfo.mScale)) {
        mtxBuf->setScaleFlag(jntNo, 1);
    } else {
        mtxBuf->setScaleFlag(jntNo, 0);
        JMAMTXApplyScale(anmMtx, anmMtx, transInfo.mScale.x, transInfo.mScale.y,
                         transInfo.mScale.z);
    }

    u8 scaleCompensate = joint->getScaleCompensate();
    if (scaleCompensate == 1 && !checkScaleOne(J3DSys::mParentS)) {
        Vec inv;
        inv.x = JMath::fastReciprocal(J3DSys::mParentS.x);
        inv.y = JMath::fastReciprocal(J3DSys::mParentS.y);
        inv.z = JMath::fastReciprocal(J3DSys::mParentS.z);

        anmMtx[0][0] *= inv.x;
        anmMtx[0][1] *= inv.x;
        anmMtx[0][2] *= inv.x;
        anmMtx[1][0] *= inv.y;
        anmMtx[1][1] *= inv.y;
        anmMtx[1][2] *= inv.y;
        anmMtx[2][0] *= inv.z;
        anmMtx[2][1] *= inv.z;
        anmMtx[2][2] *= inv.z;
    }

#if defined(DUSK_TARGET_3DS)
    if (DUSK_JOINT_WALK) {
        duskConcatJoint(J3DSys::mCurrentMtx, anmMtx);
    } else
#endif
    {
        MTXConcat(J3DSys::mCurrentMtx, anmMtx, J3DSys::mCurrentMtx);
        MTXCopy(J3DSys::mCurrentMtx, anmMtx);
    }

    J3DSys::mParentS.x = transInfo.mScale.x;
    J3DSys::mParentS.y = transInfo.mScale.y;
    J3DSys::mParentS.z = transInfo.mScale.z;
}

void J3DJoint::appendChild(J3DJoint* pChild) {
    if (mChild == NULL) {
        mChild = pChild;
        return;
    }
    J3DJoint* curChild = mChild;
    while (curChild->getYounger() != NULL) {
        curChild = curChild->getYounger();
    }
    curChild->setYounger(pChild);
}

J3DJoint::J3DJoint() {
    mCallBackUserData = NULL;
    mCallBack = NULL;
    field_0x8 = NULL;
    mChild = NULL;
    mYounger = NULL;
    mJntNo = 0;
    mKind = 1;
    mScaleCompensate = false;
    J3DTransformInfo* r30 = &mTransformInfo;
    void* r29 = __memcpy(r30, &j3dDefaultTransformInfo, sizeof(J3DTransformInfo));
    mBoundingSphereRadius = 0.0f;
    mMtxCalc = NULL;
    mMesh = NULL;

    Vec init = {0.0f, 0.0f, 0.0f};
    mMin = init;
    Vec init2 = {0.0f, 0.0f, 0.0f};
    mMax = init2;
}

void J3DJoint::entryIn() {
    MtxP anmMtx = j3dSys.getModel()->getAnmMtx(mJntNo);
    j3dSys.getDrawBuffer(0)->setZMtx(anmMtx);
    j3dSys.getDrawBuffer(1)->setZMtx(anmMtx);
#if defined(DUSK_PICA_GAME_DRAW)
    const bool keepValues = j3dSys.getModel()->getModelData()->keepsNativeValues();
#endif
    for (J3DMaterial* mesh = mMesh; mesh != NULL;) {
        if (mesh->getShape()->checkFlag(J3DShpFlag_Visible)) {
            mesh = mesh->getNext();
        } else {
            J3DMatPacket* matPacket = j3dSys.getModel()->getMatPacket(mesh->getIndex());
            J3DShapePacket* shapePacket =
                j3dSys.getModel()->getShapePacket(mesh->getShape()->getIndex());
            if (!matPacket->isLocked()) {
                J3D_ENTRY_PROFILE(calc_profile, "j3d.entry.calc");
                if (mesh->getMaterialAnm()) {
                    mesh->getMaterialAnm()->calc(mesh);
                }
                mesh->calc(anmMtx);
            }
            mesh->setCurrentMtx();
            matPacket->setMaterialAnmID(mesh->getMaterialAnm());
            matPacket->setShapePacket(shapePacket);
#if defined(DUSK_PICA_GAME_DRAW)
            // The original's display list of this model, made here or by diff().
            if (keepValues) j3dNativeValues.keep(j3dSys.getModel(), matPacket);
#endif
            bool isDrawModeOpaTexEdge = mesh->isDrawModeOpaTexEdge() == FALSE;
#if defined(DUSK_TARGET_3DS)
            if (shapePacket->mRoomDetail == J3DShapePacket::originalRoomDetail && shapePacket->mRoomOpacity < 255)
                isDrawModeOpaTexEdge = true; // translucent draw buffer for a fading actor part
#endif
            u8 r24;
            {
                J3D_ENTRY_PROFILE(sort_profile, "j3d.entry.sort");
                r24 = matPacket->entry(j3dSys.getDrawBuffer(isDrawModeOpaTexEdge));
            }
            if (r24) {
                J3D_ENTRY_PROFILE(make_profile, "j3d.entry.makeDL");
                j3dSys.setMatPacket(matPacket);
                J3DDrawBuffer::entryNum++;
                mesh->makeDisplayList();
            }
            mesh = mesh->getNext();
        }
    }
}

DUSK_GAME_DATA J3DMtxCalc* J3DJoint::mCurrentMtxCalc;

#if defined(DUSK_TARGET_3DS)
unsigned long long J3DJoint::nativeRequiredJoints(unsigned long long needed) const {
    unsigned long long included = 0;
    for (const J3DJoint* joint = this; joint != NULL; joint = joint->mYounger) {
        const unsigned long long bit = 1ull << joint->mJntNo;
        const unsigned long long children = joint->mChild ? joint->mChild->nativeRequiredJoints(needed) : 0;
        if ((needed & bit) || children)
            included |= bit | children;
    }
    return included;
}

// MTXCopy (mtx.c) without the call and its tests: the two never overlap.
static inline void duskCopyMtx(const Mtx src, Mtx dst) {
#if defined(__arm__) && defined(__VFP_FP__)
    __asm__ volatile("vldmia %0, {s0-s11}\n\t"
                     "vstmia %1, {s0-s11}"
                     : : "r"(src), "r"(dst)
                     : "d0", "d1", "d2", "d3", "d4", "d5", "memory");
#else
    MTXCopy(src, dst);
#endif
}

// recursiveCalc below, joint for joint: the same calcs and callbacks in the same order, each from
// the same matrix, scales and current calc (I-LOGIC-32). The original puts that state back after
// the children of every joint. Only a younger sibling, the joint's second callback and whoever
// started the walk can read it there; after a last child without a callback and a calc of its own
// nothing does before an ancestor puts back its own, so such a joint keeps nothing. That is 63 %
// of the joints of the disc's models with eight or more. No calc or callback changes the tree.
//
// masked (logic.txt rdjoints, jointmask): the joints of `visit` only (bit = joint number; a set
// closed under parents). A joint outside it is left with its subtree.
template <bool masked>
static void duskWalkJoints(J3DJoint* joint, unsigned long long visit, bool outermost) {
    while (joint != NULL) {
        J3DJoint* const younger = joint->getYounger();
        if (masked && !((visit >> joint->getJntNo()) & 1)) {
            joint = younger;
            continue;
        }
        dNativeLogic::census.j3dJoints++;
        if (DUSK_POSE_WORK) {  // the joint after this one
            __builtin_prefetch(joint->getChild() != NULL ? joint->getChild() : younger);
        }
        J3DMtxCalc* const inherited = joint->getCurrentMtxCalc();
        J3DMtxCalc* const own = joint->getMtxCalc();
        const J3DJointCallBack callback = joint->getCallBack();
        if (younger == NULL && callback == NULL && own == NULL && !outermost) {
            if (inherited != NULL) {
                J3DMtxCalc::setJoint(joint);
                inherited->calc();
            }
            joint = joint->getChild();
            continue;
        }
        Mtx matrix;
        duskCopyMtx(J3DSys::mCurrentMtx, matrix);
        const Vec scale = J3DSys::mCurrentS;
        const Vec parentScale = J3DSys::mParentS;
        if (own != NULL) {
            joint->setCurrentMtxCalc(own);
        }
        J3DMtxCalc* const calc = own != NULL ? own : inherited;
        if (calc != NULL) {
            J3DMtxCalc::setJoint(joint);
            calc->calc();
        }
        if (callback != NULL) {
            (*callback)(joint, 0);
        }
        if (joint->getChild() != NULL) {
            duskWalkJoints<masked>(joint->getChild(), visit, false);
        }
        duskCopyMtx(matrix, J3DSys::mCurrentMtx);
        J3DSys::mCurrentS = scale;
        J3DSys::mParentS = parentScale;
        if (own != NULL && inherited != NULL) {
            joint->setCurrentMtxCalc(inherited);
        }
        if (callback != NULL) {
            (*callback)(joint, 1);
        }
        joint = younger;
    }
}

void J3DNativeRecursiveCalcMasked(J3DJoint* joint, unsigned long long visit) {
    duskWalkJoints<true>(joint, visit, true);
}
#endif

void J3DJoint::recursiveCalc() {
#if defined(DUSK_TARGET_3DS)
    if (DUSK_JOINT_WALK) {
        duskWalkJoints<false>(this, 0, true);
        return;
    }
    dNativeLogic::census.j3dJoints++;
#endif
    J3DMtxCalc* prevMtxCalc = NULL;
    Mtx prevCurrentMtx;
    MTXCopy(J3DSys::mCurrentMtx, prevCurrentMtx);
    Vec current, parent;
    current = J3DSys::mCurrentS;
    parent = J3DSys::mParentS;
    if (getMtxCalc() != NULL) {
        prevMtxCalc = getCurrentMtxCalc();
        J3DMtxCalc* piVar2 = this->getMtxCalc();
        setCurrentMtxCalc(piVar2);
        J3DMtxCalc::setJoint(this);
#if DEBUG
        J3DMtxCalc::setMtxBuffer(J3DMtxCalc::getMtxBuffer());
#endif
        piVar2->calc();
    } else {
        if (getCurrentMtxCalc() != NULL) {
            J3DMtxCalc* uVar6 = getCurrentMtxCalc();
            J3DMtxCalc::setJoint(this);
            uVar6->calc();
        }
    }

    J3DJointCallBack jointCallback = getCallBack();
    if (jointCallback != NULL) {
        (*jointCallback)(this, 0);
    }

    J3DJoint* joint = getChild();
    if (joint != NULL) {
        joint->recursiveCalc();
    }
    MTXCopy(prevCurrentMtx, J3DSys::mCurrentMtx);

    J3DSys::mCurrentS = current;
    J3DSys::mParentS = parent;

    if (prevMtxCalc != NULL) {
        setCurrentMtxCalc(prevMtxCalc);
    }
    if (jointCallback != NULL) {
        (*jointCallback)(this, 1);
    }

    joint = getYounger();
    if (joint != NULL) {
        joint->recursiveCalc();
    }
}
