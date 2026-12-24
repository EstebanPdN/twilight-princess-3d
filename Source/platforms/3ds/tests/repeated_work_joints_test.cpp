// Joints nothing reads are not made (logic.txt jointmask and culljoints: m_Do_ext.cpp, with
// J3DJoint.cpp and J3DModel.cpp). The rule's own text, and the joint callbacks of the actors it was
// reviewed for, run in the same random worlds with the rule off (the original's whole calculation
// every time), on, and in its verify mode: ticks with and without a picture, actors that come into
// view and leave it, animations changed with and without a blend before and after the calculation,
// joints read and written by the game at any moment, and a callback's fields written at any moment
// (the two Kargarok kinds turn theirs right after the calculation). The Bulblins also run their own
// rule for the ticks culljoints is off (rdjoints, d_a_e_rd.cpp), and worlds switch culljoints on and
// off as ab=logic:culljoints does. Midna (logic.txt hiddenmidna) has the real tree, callbacks and
// animation heaps: two animations that take turns in one calculation, loaded over the last ones, the
// kept pose changed by the game, and parts that are placed only for a draw. Every matrix the game
// reads and every matrix, scale flag and skin matrix a draw uses must be the same bit for bit, and
// the verify mode must find no difference.
// VERIFY_ONLY: the verify mode alone, which must see a planted fault.
#include "repeated_work.hpp"
#include <cmath>
#include <map>
#include <memory>
#include <new>
#include <utility>
#define DUSK_TARGET_3DS 1
#include "d/d_native_logic.h"

using s8 = std::int8_t;
using BOOL = int;
enum { FALSE, TRUE };
using MtxP = float (*)[4];
typedef float Mtx[3][4];
struct Vec { f32 x, y, z; };
struct SVec { s16 x, y, z; };
struct csXyz {
    s16 x, y, z;
    void set(s16 a, s16 b, s16 c) { *this = {a, b, c}; }
};
struct cXyz {
    f32 x, y, z;
    void set(f32 a, f32 b, f32 c) { *this = {a, b, c}; }
};
struct Quaternion { f32 x, y, z, w; };
struct JAISoundID { u32 id; };
using fpc_ProcID = unsigned;
enum {
    fpcNm_ALINK_e = 1, fpcNm_MIDNA_e, fpcNm_E_RD_e, fpcNm_PLAIN_e,
    fpcNm_B_GG_e, fpcNm_E_BA_e, fpcNm_E_BS_e, fpcNm_E_BU_e, fpcNm_E_CR_e, fpcNm_E_DB_e, fpcNm_E_DD_e, fpcNm_E_DK_e, fpcNm_E_DN_e,
    fpcNm_E_GE_e, fpcNm_E_GI_e, fpcNm_E_GM_e, fpcNm_E_GS_e, fpcNm_E_HB_e, fpcNm_E_HM_e, fpcNm_E_KK_e, fpcNm_E_KR_e, fpcNm_E_MF_e,
    fpcNm_E_MM_e, fpcNm_E_MS_e, fpcNm_E_OC_e, fpcNm_E_OT_e, fpcNm_E_PH_e, fpcNm_E_RB_e, fpcNm_E_S1_e, fpcNm_E_SF_e, fpcNm_E_SH_e,
    fpcNm_E_SM_e, fpcNm_E_ST_e, fpcNm_E_TT_e, fpcNm_E_WB_e, fpcNm_E_WS_e, fpcNm_E_WW_e, fpcNm_E_YR_e,
    fpcNm_NPC_CLERKB_e, fpcNm_NPC_CLERKT_e, fpcNm_NPC_GRM_e, fpcNm_NPC_GRMC_e, fpcNm_NPC_KAKASHI_e, fpcNm_NPC_LEN_e, fpcNm_NPC_TKJ_e,
    fpcNm_NPC_YKW_e,
};
void MTXCopy(const Mtx from, Mtx to) { std::memmove(to, from, sizeof(Mtx)); }
void cMtx_copy(const Mtx from, Mtx to) { MTXCopy(from, to); }
void OSReport(const char*, ...) {}
#define J3D_TICK_PROFILE(a, b)

// ---- what the cut text stands on, small but with the same state and order of writes ----
struct J3DTransformInfo { Vec mScale; SVec mRotation; Vec mTranslate; };
struct J3DAnmTransform {
    int own;
    f32 mFrame = 0;
    const int* data = nullptr;  // in the buffer the game loaded it to
    f32 getFrame() const { return mFrame; }
    void setFrame(f32 f) { mFrame = f; }
    void getTransform(u16 joint, J3DTransformInfo* out) const {
        const f32 frame = mFrame;
        const int id = data != nullptr ? *data : own;
        const f32 t = f32(id * 7 + joint * 3) + frame * 0.25f;
        out->mScale = {(joint + id) % 5 == 0 ? 1.25f : 1.f, 1.f, 1.f};
        out->mRotation = {s16(int(t * 311)), s16(int(t * 97) + joint), s16(int(t * 53) - id)};
        out->mTranslate = {t * 0.5f, 3.f + joint, frame - joint};
    }
};
struct J3DMtxBuffer {
    std::vector<f32> anm, weight;
    std::vector<u8> flags;
    MtxP getAnmMtx(int j) { return reinterpret_cast<MtxP>(&anm[12 * j]); }
    void setAnmMtx(int j, Mtx m) { MTXCopy(m, getAnmMtx(j)); }
    void setScaleFlag(int j, u8 f) { flags[j] = f; }
    u8 getScaleFlag(int j) const { return flags[j]; }
};
struct J3DModel;
struct J3DSys {
    static Mtx mCurrentMtx;
    static Vec mCurrentS, mParentS;
    J3DModel* model = nullptr;
    void setModel(J3DModel* m) { model = m; }
    J3DModel* getModel() { return model; }
    void offFlag(u32) {}
    void setCurrentMtxCalc(void*) {}
} j3dSys;
Mtx J3DSys::mCurrentMtx;
Vec J3DSys::mCurrentS, J3DSys::mParentS;
enum { J3DMdlFlag_SkinPosCpu = 1, J3DMdlFlag_SkinNrmCpu = 2, J3DMdlFlag_UseDefaultJ3D = 4, J3DSysFlag_SkinPosCpu = 1, J3DSysFlag_SkinNrmCpu = 2 };
Vec j3dDefaultScale{1, 1, 1};
Mtx j3dDefaultMtx{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
struct J3DJoint;
struct J3DMtxCalc {
    virtual ~J3DMtxCalc() {}
    virtual void calc() {}
    void init(const Vec& scale, const Mtx& base) {
        J3DSys::mParentS = {1, 1, 1};
        J3DSys::mCurrentS = scale;
        const f32 s[3] = {scale.x, scale.y, scale.z};
        for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++) J3DSys::mCurrentMtx[r][c] = c < 3 ? base[r][c] * s[c] : base[r][c];
    }
    static void setMtxBuffer(J3DMtxBuffer* b) { mMtxBuffer = b; }
    static void setJoint(J3DJoint* j) { mJoint = j; }
    static J3DJoint* getJoint() { return mJoint; }
    static J3DMtxBuffer* mMtxBuffer;
    static J3DJoint* mJoint;
};
J3DMtxBuffer* J3DMtxCalc::mMtxBuffer;
J3DJoint* J3DMtxCalc::mJoint;
typedef int (*J3DJointCallBack)(J3DJoint*, int);
struct J3DJoint {
    J3DJointCallBack mCallBack = nullptr;
    J3DJoint *mChild = nullptr, *mYounger = nullptr;
    J3DMtxCalc* mMtxCalc = nullptr;
    u16 mJntNo = 0;
    J3DTransformInfo mTransformInfo{{1, 1, 1}, {0, 0, 0}, {1, 2, 3}};
    static J3DMtxCalc* mCurrentMtxCalc;
    unsigned long long nativeRequiredJoints(unsigned long long needed) const;
    void recursiveCalc();
    u16 getJntNo() const { return mJntNo; }
    J3DJoint* getYounger() { return mYounger; }
    J3DJoint* getChild() { return mChild; }
    J3DMtxCalc* getMtxCalc() { return mMtxCalc; }
    void setMtxCalc(J3DMtxCalc* c) { mMtxCalc = c; }
    J3DMtxCalc* getCurrentMtxCalc() { return mCurrentMtxCalc; }
    void setCurrentMtxCalc(J3DMtxCalc* c) { mCurrentMtxCalc = c; }
    J3DJointCallBack getCallBack() { return mCallBack; }
    void setCallBack(J3DJointCallBack c) { mCallBack = c; }
    J3DTransformInfo& getTransformInfo() { return mTransformInfo; }
};
J3DMtxCalc* J3DJoint::mCurrentMtxCalc;

// A joint's matrix from its parent's and the state the tree carries (J3DMtxCalcCalcTransformMaya).
void put(const J3DTransformInfo& t, f32 turn) {
    const int joint = J3DMtxCalc::getJoint()->getJntNo();
    MtxP out = J3DMtxCalc::mMtxBuffer->getAnmMtx(joint);
    J3DMtxCalc::mMtxBuffer->setScaleFlag(joint, t.mScale.x == 1.f);
    const f32 a = turn + f32(t.mRotation.x + 2 * t.mRotation.y + 3 * t.mRotation.z) * 1e-4f, s = std::sin(a), c = std::cos(a);
    const Mtx local{{c * t.mScale.x / J3DSys::mParentS.x, -s, 0, t.mTranslate.x}, {s, c, 0, t.mTranslate.y}, {0, 0, 1, t.mTranslate.z}};
    Mtx made;
    for (int r = 0; r < 3; r++) for (int k = 0; k < 4; k++) {
        made[r][k] = k == 3 ? J3DSys::mCurrentMtx[r][3] : 0.f;
        for (int i = 0; i < 3; i++) made[r][k] += J3DSys::mCurrentMtx[r][i] * local[i][k];
    }
    MTXCopy(made, out);
    MTXCopy(made, J3DSys::mCurrentMtx);
    J3DSys::mParentS = t.mScale;
}
struct J3DMtxCalcCalcTransformMaya { static void calcTransform(const J3DTransformInfo& t) { put(t, 0.f); } };
void mDoExt_setJ3DData(Mtx m, const J3DTransformInfo* t, u16) { put(*t, m[0][0]); }
void JMAEulerToQuat(s16 x, s16 y, s16 z, Quaternion* q) { *q = {x * 1e-3f, y * 1e-3f, z * 1e-3f, 1.f}; }
void JMAQuatLerp(const Quaternion* a, const Quaternion* b, f32 t, Quaternion* out) {
    *out = {a->x + (b->x - a->x) * t, a->y + (b->y - a->y) * t, a->z + (b->z - a->z) * t, a->w + (b->w - a->w) * t};
}
void mDoMtx_quat(Mtx m, const Quaternion* q) { m[0][0] = q->x * 0.5f + q->y * 0.25f + q->z * 0.125f; }

struct J3DJointTree {
    J3DJoint* root = nullptr;
    J3DMtxCalc basic;
    J3DJoint* getRootNode() { return root; }
    J3DMtxCalc* getBasicMtxCalc() { return &basic; }
};
struct J3DModelData {
    std::vector<J3DJoint> joints;
    J3DJointTree tree;
    bool skinned = false;
    u16 getJointNum() const { return u16(joints.size()); }
    J3DJoint* getJointNodePointer(u16 j) { return &joints[j]; }
    J3DJointTree& getJointTree() { return tree; }
    u16 getWEvlpMtxNum() const { return skinned ? 4 : 0; }
    void syncJ3DSysFlags() {}
};
struct NativeCalcTimer { NativeCalcTimer() {} };
struct J3DModel {
    J3DModelData* mModelData = nullptr;
    J3DMtxBuffer* mMtxBuffer = nullptr;
    void *mDeformData = nullptr, *mSkinDeform = nullptr, *mVtxColorCalc = nullptr, *mUnkCalc1 = nullptr, *mUnkCalc2 = nullptr, *mCalcCallBack = nullptr;
    struct { void frameInit() {} } mVertexBuffer;
    Vec mBaseScale{1, 1, 1};
    Mtx mBaseTransformMtx{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
    u32 mNativeCalcSerial = 0;
    u8 mNativeEnvelopePending = 0, mNativeJointState = 0, mNativeJointIndex = 0;
    std::uintptr_t mUserArea = 0;
    static u32 sNativePaintSerial;
    static bool sNativeDeferEnvelope, sNativeTickNoDraw;
    J3DModelData* getModelData() { return mModelData; }
    J3DMtxBuffer* getMtxBuffer() { return mMtxBuffer; }
    bool checkFlag(u32) const { return false; }
    Mtx& getBaseTRMtx() { return mBaseTransformMtx; }
    void setBaseTRMtx(Mtx m) { MTXCopy(m, mBaseTransformMtx); }
    Vec* getBaseScale() { return &mBaseScale; }
    void setBaseScale(const Vec& s) { mBaseScale = s; }
    std::uintptr_t getUserArea() const { return mUserArea; }
    void setUserArea(std::uintptr_t area) { mUserArea = area; }
    MtxP getAnmMtx(int jointNo);
    void setAnmMtx(int jointNo, Mtx m);
    bool nativeCalcPartial(unsigned long long visit);
    void envelope() {  // calcWeightEnvelopeMtx: skin matrices from joints
        mNativeEnvelopePending = 0;
        const int n = mModelData->getJointNum();
        for (int i = 0; i < mModelData->getWEvlpMtxNum(); i++) for (int k = 0; k < 12; k++)
            mMtxBuffer->weight[12 * i + k] = mMtxBuffer->anm[12 * ((i * 7 + 3) % n) + k] * 0.25f + mMtxBuffer->anm[12 * (n - 1 - i) + k] * 0.75f;
    }
    void calc();
    void entry();
    void viewCalc() { if (mNativeEnvelopePending) envelope(); }
};
u32 J3DModel::sNativePaintSerial = 1;
bool J3DModel::sNativeDeferEnvelope, J3DModel::sNativeTickNoDraw;
void dNativeJoints_Access(J3DModel* model, int joint, bool write);
void dNativeJoints_BeforeCalc(J3DModel* model);
void dNativeJoints_BeforePartial(J3DModel* model, unsigned long long visit);
void dNativeJoints_BeforeDraw(J3DModel* model);

struct FrameCtrl {
    f32 frame = 0;
    f32 getFrame() const { return frame; }
    void setFrame(f32 f) { frame = f; }
};
struct mDoExt_McaMorfCallBack1_c { virtual int execute(u16, J3DTransformInfo*) = 0; };
struct mDoExt_McaMorfCallBack2_c { virtual void execute(u16) = 0; };
#include "cut_spans.inc"
struct mDoExt_McaMorfSO : J3DMtxCalc {
    J3DModel* mpModel = nullptr;
    J3DAnmTransform* mpAnm = nullptr;
    FrameCtrl mFrameCtrl;
    J3DTransformInfo* mpTransformInfo = nullptr;
    Quaternion* mpQuat = nullptr;
    f32 mCurMorf = 1.f, mPrevMorf = 1.f, step = 0.f;
    mDoExt_McaMorfCallBack1_c* mpCallback1 = nullptr;
    mDoExt_McaMorfCallBack2_c* mpCallback2 = nullptr;
    bool mTranslate = false, mMorfNone = false;
    Vec mTranslateScale{1, 1, 1};
    J3DModel* getModel() { return mpModel; }
    J3DAnmTransform* getAnm() { return mpAnm; }
    void changeAnm(J3DAnmTransform* anm) { mpAnm = anm; }
    void onMorfNone() { mMorfNone = true; }
    void offMorfNone() { mMorfNone = false; }
    f32 getMorfRatio() const { return mCurMorf; }
    f32 nativeFrame() const { return mFrameCtrl.getFrame(); }
    J3DTransformInfo* getOldTransInfo() { return mpTransformInfo; }
    Quaternion* getOldQuaternion();
    bool nativeHasCallbacks() const { return mpCallback1 != nullptr || mpCallback2 != nullptr; }
    void calc() override;
    void calcOriginal();
    void modelCalc();
    void getTransform(u16, J3DTransformInfo*);
    bool nativeModelCalcPartial(unsigned long long visit);
    void nativeCalcAs(J3DAnmTransform* anm, f32 frame);
    void nativeKeepPose(J3DAnmTransform* anm, f32 frame, unsigned long long mask);
    bool nativeJointRule();
    void nativeModelCalc(NativeJointFields fields);
    void setAnm(J3DAnmTransform* anm, f32 morf) {
        mpAnm = anm;
        mFrameCtrl.setFrame(0.f);
        setMorf(morf);
    }
    void setMorf(f32 morf) {
        mCurMorf = morf > 0.f ? 0.f : 1.f;
        mPrevMorf = morf > 0.f ? 0.f : mPrevMorf;
        step = morf > 0.f ? 1.f / morf : 0.f;
    }
    void play() {
        mPrevMorf = mCurMorf;
        if (mCurMorf < 1.f) mCurMorf = std::min(1.f, mCurMorf + step);
        mFrameCtrl.setFrame(std::fmod(mFrameCtrl.getFrame() + 1.f, 40.f));
    }
};

// ---- the actors ----
struct base_process_class {  // first in the actor, as in the game: g_execProcess is read as one
    s16 profname = 0;
    virtual ~base_process_class() {}
};
struct fopAc_ac_c : base_process_class {
    fpc_ProcID id = 0;
    bool noDraw = false;
    s16 foreign = 0;  // what the joint callback of another of its models reads
    MtxP cullMtx = nullptr;
    mDoExt_McaMorfSO morf;
    J3DModel model;
    J3DMtxBuffer buffer;
    std::vector<J3DTransformInfo> pose;
    std::vector<Quaternion> quat;
    virtual u8* fields() { return nullptr; }  // what the joint callback may read, with what stands beside it
    virtual unsigned fieldBytes() { return 0; }
};
enum { fopAcCnd_NODRAW_e = 4 };
bool fopAcM_CheckCondition(const fopAc_ac_c* a, int) { return a->noDraw; }
MtxP fopAcM_GetMtx(const fopAc_ac_c* a) { return a->cullMtx; }
bool fopAcM_IsActor(void*) { return true; }
fpc_ProcID fpcM_GetID(const void* process) { return static_cast<const fopAc_ac_c*>(process)->id; }
std::map<fpc_ProcID, fopAc_ac_c*> alive;
base_process_class* fpcM_SearchByID(fpc_ProcID id) { const auto at = alive.find(id); return at == alive.end() ? nullptr : at->second; }
bool inEvent;
bool dComIfGp_event_runCheck() { return inEvent; }

// Rotations of a matrix by an angle: any function of both does.
void turn(Mtx m, f32 a, int axis) {
    const f32 s = std::sin(a * 1e-4f), c = std::cos(a * 1e-4f);
    const int p = (axis + 1) % 3, q = (axis + 2) % 3;
    for (int r = 0; r < 3; r++) {
        const f32 x = m[r][p], y = m[r][q];
        m[r][p] = x * c + y * s;
        m[r][q] = y * c - x * s;
    }
}
void cMtx_XrotM(Mtx m, s16 a) { turn(m, a, 0); }
void cMtx_YrotM(Mtx m, s16 a) { turn(m, a, 1); }
void cMtx_ZrotM(Mtx m, s16 a) { turn(m, a, 2); }
Mtx scratch[1];
Mtx* calc_mtx = scratch;
struct mDoMtx_stack_c {
    static Mtx now;
    static MtxP get() { return now; }
    static void copy(const Mtx m) { MTXCopy(m, now); }
    static void XrotM(int a) { turn(now, a, 0); }
    static void YrotM(f32 a) { turn(now, a, 1); }
    static void ZrotM(s16 a) { turn(now, a, 2); }
    static void ZXYrotM(s16 x, s16 y, s16 z) { turn(now, z, 2), turn(now, x, 0), turn(now, y, 1); }
    static void ZXYrotM(const csXyz& a) { ZXYrotM(a.x, a.y, a.z); }
    static void ZXYrotS(s16 x, s16 y, s16 z) { MTXCopy(j3dDefaultMtx, now), ZXYrotM(x, y, z); }
    static void XYZrotM(int x, int y, int z) { turn(now, x, 0), turn(now, y, 1), turn(now, z, 2); }
    static void transS(f32 x, f32 y, f32 z) { MTXCopy(j3dDefaultMtx, now), now[0][3] = x, now[1][3] = y, now[2][3] = z; }
    static void transS(const cXyz& p) { transS(p.x, p.y, p.z); }
    static void scaleM(f32 x, f32 y, f32 z) { for (f32* r : now) r[0] *= x, r[1] *= y, r[2] *= z; }
    static void scaleM(const cXyz& s) { scaleM(s.x, s.y, s.z); }
    static void inverse() { std::swap(now[0][1], now[1][0]), std::swap(now[0][2], now[2][0]), std::swap(now[1][2], now[2][1]); }  // of a turn
    static void concat(const Mtx m) {
        Mtx a;
        MTXCopy(now, a);
        for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++) now[r][c] = a[r][0] * m[0][c] + a[r][1] * m[1][c] + a[r][2] * m[2][c] + (c == 3 ? a[r][3] : 0.f);
    }
};
Mtx mDoMtx_stack_c::now;
s16 nREG_S(int) { return 0; }
s16 TREG_S(int) { return 0; }

#define FIELDS(first)                                                     \
    u8* fields() override { return reinterpret_cast<u8*>(&this->first); } \
    unsigned fieldBytes() override { return unsigned(reinterpret_cast<u8*>(&beside) + sizeof(beside) - fields()); }
// The Kargaroks read field_0xe96[9] as the field after it, and E_MF its tail joints past the end of
// field_0x742, as the original does.
#pragma clang attribute push(__attribute__((no_sanitize("bounds"))), apply_to = function)
#include "cut_kinds.inc"
#pragma clang attribute pop

// The villagers: the shared step that makes their matrix, the shared callback, and two classes' own part of it.
s16 cM_rad2s(f32 r) { return s16(int(r * 10430.378f)); }
bool cM3d_IsZero(f32 v) { return std::fabs(v) < 32.f * 1.1920929e-07f; }
s16 fopAcM_GetName(const base_process_class* p) { return p->profname; }
struct daNpcT_JntAnm_c {
    cXyz field_0xe4[3];
    s16 beside[2];
    f32 field_0x148;
#include "cut_npc_turns.inc"
};
struct daNpcT_DmgStagger_c {
    csXyz mAngle[2];
    s16 getAngleX(int i) { return mAngle[i].x; }
    s16 getAngleZ(int i) { return mAngle[i].z; }
};
struct daNpcT_c : fopAc_ac_c {
    enum { ANM_PLAY_BCK = 0x400 };
    mDoExt_McaMorfSO* mpMorf[2] = {&morf, nullptr};
    struct {
        J3DAnmTransform* anm;
        f32 frame;
        J3DAnmTransform* getBckAnm() { return anm; }
        f32 getFrame() { return frame; }
        void changeBckOnly(J3DAnmTransform* other) { anm = other; }
    } mBckAnm;
    struct { cXyz pos; } current;
    cXyz scale;
    daNpcT_JntAnm_c mJntAnm;
    daNpcT_DmgStagger_c mStagger;
#include "cut_npc_fields.inc"
    f32 field_0xdfc;
    s16 beside[4];
    virtual BOOL checkChangeJoint(int joint) { return joint == 4; }
    virtual BOOL checkRemoveJoint(int joint) { return joint == 8; }
    virtual s32 getBackboneJointNo() { return 1; }
    virtual s32 getNeckJointNo() { return 3; }
    virtual s32 getHeadJointNo() { return 4; }
    virtual void afterJntAnm(int) {}
    int ctrlJoint(J3DJoint*, J3DModel*);
    void setMtx();
    static int callBack(J3DJoint* joint, int when) {
        J3DModel* model = j3dSys.getModel();
        return when == 0 ? reinterpret_cast<daNpcT_c*>(model->getUserArea())->ctrlJoint(joint, model) : 1;
    }
};
struct daNpc_Len_c : daNpcT_c { void afterJntAnm(int) override; };
struct daNpc_ykW_c : daNpcT_c { void afterJntAnm(int) override; };
struct daNpc_clerkB_c : daNpcT_c {
    csXyz field_0x10f8;
    void afterJntAnm(int) override;
};
#include "cut_npc.inc"

struct e_ba_class : fopAc_ac_c {
    enum { TYPE_NORMAL, TYPE_FIRE };
    mDoExt_McaMorfSO* mpMorf = &morf;
    int mType = TYPE_FIRE;
    u32 mNativeGameplayJoints = 0;
    bool mNativePosePartial = false;
};

// Midna: her callbacks, her rule and the places it is asked from are the game's text; what loads an
// animation is a buffer that is written over, and an object made again in the same memory.
struct JKRHeap {};
struct JKRSolidHeap : JKRHeap {
    alignas(J3DAnmTransform) u8 bytes[sizeof(J3DAnmTransform)];
    void freeAll() { std::memset(bytes, 0xA5, sizeof(bytes)); }
};
JKRHeap *currentHeap, *duskNativeWorkerBlindHeap;
JKRHeap* mDoExt_setCurrentHeap(JKRHeap* heap) { return std::exchange(currentHeap, heap); }
enum { J3DLOADER_UNK_FLAG0 };
struct J3DAnmLoaderDataBase {
    static void* load(const void* buffer, int) {
        return new (static_cast<JKRSolidHeap*>(currentHeap)->bytes) J3DAnmTransform{0, 0.f, static_cast<const int*>(buffer)};
    }
};
int dComIfGp_getAnmArchive() { return 0; }
void readAnmFile(void* buffer, u32, u16 id, int) { *static_cast<int*>(buffer) = id; }
struct dStage_roomControl_c { static const char* getDemoArcName() { return ""; } };
J3DAnmTransform cutscenes[8];  // animations of an archive, each in its own place
void* dComIfG_getObjectIDRes(const char*, u16 id) { return &cutscenes[id % 8]; }
void* dComIfG_getObjectRes(const char*, u16 id) { return &cutscenes[id % 8]; }
bool dMsgObject_isMouthCheck() { return false; }
struct mDoExt_bckAnm {
    J3DAnmTransform* mAnmTransform = nullptr;
    FrameCtrl ctrl;
    J3DAnmTransform* getBckAnm() { return mAnmTransform; }
    void changeBckOnly(J3DAnmTransform* anm) { mAnmTransform = anm; }
    void init(J3DAnmTransform* anm, int, int, f32, s16, s16, bool) { mAnmTransform = anm, ctrl.setFrame(0.f); }
    void play() { ctrl.setFrame(std::fmod(ctrl.getFrame() + 1.f, 30.f)); }
    void setFrame(f32 f) { ctrl.setFrame(f); }
    f32 getFrame() { return ctrl.getFrame(); }
    bool checkFrame(f32 f) { return ctrl.getFrame() == f; }
};
struct World;
void dNativeJoints_BeforeLoad(J3DModel* model);
void mDoExt_destroySolidHeap(JKRSolidHeap*) {}
namespace midna {
struct daMidna_c;
struct daPy_py_c {
    static daMidna_c* actor;
    static daMidna_c* getMidnaActor() { return actor; }
};
daMidna_c* daPy_py_c::actor;
#include "cut_midna_types.inc"
struct daMidna_c : fopAc_ac_c {
#include "cut_midna_class.inc"
    J3DModel worn, *mpModel = nullptr, *mpShadowModel = &model;  // (the wolf's own Midna, not drawn here)
    mDoExt_McaMorfSO* mpMorf = &morf;
    daMidna_McaMorfCB1_c mMorfCB;
    mDoExt_bckAnm mUpperBck, mFaceBck;
    daPy_anmHeap_c mBckHeap[3];
    struct { struct { f32 scale = 1.25f; } m; } hio, *mpHIO = &hio;
    struct { cXyz pos; } current;
    csXyz shape_angle;
    int modelCallBack(int), changeUpperBck(), changeFaceBck(), baseModelCallBack(int);
    BOOL checkNoDrawState(), setUpperAnime(u16, u16), setFaceAnime(u16, u16);
    // The test's own.
    World* world = nullptr;
    int buffers[3];
    JKRSolidHeap heaps[3];
    bool wolf = false, talk = false, looksAt = false;
    Mtx parts[6], whole[JNT_MAX];
    u32 coloured = 0;
    static unsigned long long servedDrawn, servedUndrawn;
    void create(World*), scene(), setAnm(), setHairAngle(), setMatrix(), setRoomInfo(), setNeckAngle(), setBodyPartPos(), setBodyPartMatrix(), execute();
    bool draw();
};
unsigned long long daMidna_c::servedDrawn, daMidna_c::servedUndrawn;
// Her waist takes the fields after the hair's angles for angles of the hair, as the original does while the hair
// points at an enemy.
#pragma clang attribute push(__attribute__((no_sanitize("bounds"))), apply_to = function)
#include "cut_midna.inc"
#pragma clang attribute pop
}  // namespace midna
using midna::daMidna_c;

// The joint callback of a model that is not the one the actor's culling box follows (a helmet).
int foreignCallBack(J3DJoint* joint, int when) {
    J3DModel* model = j3dSys.getModel();
    if (when != 0) return 1;
    MTXCopy(model->getAnmMtx(joint->getJntNo()), *calc_mtx);
    cMtx_YrotM(*calc_mtx, reinterpret_cast<fopAc_ac_c*>(model->getUserArea())->foreign);
    model->setAnmMtx(joint->getJntNo(), *calc_mtx);
    MTXCopy(*calc_mtx, J3DSys::mCurrentMtx);
    return 1;
}

#include "cut_joint.inc"
#include "cut_model.inc"
void J3DModel::setAnmMtx(int jointNo, Mtx m) {
    if (mNativeJointState != 0) dNativeJoints_Access(this, jointNo, true);
    mMtxBuffer->setAnmMtx(jointNo, m);
}
void J3DModel::calc() {
    if (mNativeJointState != 0) dNativeJoints_BeforeCalc(this);
    j3dSys.setModel(this);
    J3DJointTree& tree = mModelData->getJointTree();
    tree.basic.init(mBaseScale, mBaseTransformMtx);
    J3DMtxCalc::setMtxBuffer(mMtxBuffer);
    tree.root->setCurrentMtxCalc(&tree.basic);
    tree.root->recursiveCalc();
    if (sNativeDeferEnvelope && mModelData->getWEvlpMtxNum() != 0) mNativeEnvelopePending = 1;
    else envelope();
}
void J3DModel::entry() {
    if (mNativeJointState != 0) dNativeJoints_BeforeDraw(this);
}
#include "cut_morf.inc"
#include "cut_rule.inc"
unsigned duskNativeLogicTick = 1;  // after the weak declaration of the cut text

#include "cut_ba.inc"

namespace dNativeLogic {
Census census;
Config configNow;
const Config& config() { return configNow; }
void* g_execProcess;
void reportLine(const char*) {}
unsigned long long hotClock() { return 0; }
void noteHot(const char*, int, unsigned long long) {}
}  // namespace dNativeLogic

// ---- the worlds ----
struct Kind {
    s16 prof;
    int joints;
    std::vector<int> early, late;  // joints its execute reads before and after the calculation
    J3DJointCallBack callBack;
};
const Kind kinds[] = {
    {fpcNm_PLAIN_e, 26, {3}, {7, 8}, nullptr},  // of no reviewed profile: jointmask alone
    {fpcNm_E_BA_e, 20, {}, {2, 18}, nullptr},   // (kinds[1]: main)
    {fpcNm_E_RB_e, 9, {}, {}, nullptr},
    {fpcNm_E_MS_e, 22, {}, {9}, nullptr},
    {fpcNm_E_S1_e, 26, {4, 2}, {3, 15, 8}, nullptr},
    {fpcNm_B_GG_e, 36, {5}, {11, 16, 6}, b_gg::callBack},
    {fpcNm_E_BS_e, 19, {1}, {10, 8}, e_bs::callBack},
    {fpcNm_E_BU_e, 18, {}, {0}, e_bu::callBack},
    {fpcNm_E_CR_e, 11, {}, {1}, e_cr::callBack},
    {fpcNm_E_DD_e, 23, {2}, {3, 11, 12}, e_dd::callBack},
    {fpcNm_E_DN_e, 35, {2, 6}, {12, 19, 0}, e_dn::callBack},
    {fpcNm_E_GI_e, 28, {4}, {1, 2, 16}, e_gi::callBack},
    {fpcNm_E_HM_e, 10, {4}, {}, e_hm::callBack},
    {fpcNm_E_KK_e, 22, {1}, {2, 4, 17}, e_kk::callBack},
    {fpcNm_E_KR_e, 33, {1, 12}, {6, 22, 27}, e_kr::callBack},
    {fpcNm_E_MF_e, 35, {2}, {12, 19, 34}, e_mf::callBack},
    {fpcNm_E_OC_e, 29, {17}, {1, 12, 19}, e_oc::callBack},
    {fpcNm_E_PH_e, 8, {}, {2}, e_ph::callBack},
    {fpcNm_E_RD_e, 26, {11, 1, 13}, {13, 2, 22, 12, 10, 24, 19, 11}, e_rd::callBack},
    {fpcNm_E_RD_e, 26, {11, 1, 13}, {15, 6, 11}, e_rd::nodeCallBack_B},  // a leader
    {fpcNm_E_SF_e, 25, {0}, {2, 9, 5}, e_sf::callBack},
    {fpcNm_E_SH_e, 26, {}, {2, 13}, e_sh::callBack},
    {fpcNm_E_ST_e, 33, {1}, {2, 8, 20}, e_st::callBack},
    {fpcNm_E_TT_e, 20, {4, 8, 13, 17}, {9, 0}, e_tt::callBack},
    {fpcNm_E_WB_e, 29, {15}, {10, 24, 6}, e_wb::callBack},
    {fpcNm_E_WW_e, 29, {2}, {1, 5}, e_ww::callBack},
    {fpcNm_E_YR_e, 33, {0, 5}, {11, 13, 6, 22, 27}, e_yr::callBack},
    {fpcNm_NPC_LEN_e, 30, {1, 3}, {4, 22, 25}, daNpcT_c::callBack},
    {fpcNm_NPC_YKW_e, 27, {4}, {4, 1}, daNpcT_c::callBack},
    {fpcNm_NPC_CLERKB_e, 27, {4}, {4, 1}, daNpcT_c::callBack},  // of the classes left out
    {fpcNm_MIDNA_e, midna::JNT_MAX, {}, {}, midna::daMidna_modelCallBack},  // (the last kind: main)
};

fopAc_ac_c* make(s16 prof) {
    switch (prof) {
    case fpcNm_E_BA_e: return new e_ba_class;
    case fpcNm_B_GG_e: return new daB_GG_c;
    case fpcNm_E_BS_e: return new e_bs_class;
    case fpcNm_E_BU_e: return new e_bu_class;
    case fpcNm_E_CR_e: return new e_cr_class;
    case fpcNm_E_DD_e: return new e_dd_class;
    case fpcNm_E_DN_e: return new e_dn_class;
    case fpcNm_E_GI_e: return new daE_GI_c;
    case fpcNm_E_HM_e: return new daE_HM_c;
    case fpcNm_E_KK_e: return new daE_KK_c;
    case fpcNm_E_KR_e: return new e_kr_class;
    case fpcNm_E_MF_e: return new e_mf_class;
    case fpcNm_E_OC_e: return new daE_OC_c;
    case fpcNm_E_PH_e: return new daE_PH_c;
    case fpcNm_E_RD_e: return new e_rd_class;
    case fpcNm_E_SF_e: return new e_sf_class;
    case fpcNm_E_SH_e: return new e_sh_class;
    case fpcNm_E_ST_e: return new e_st_class;
    case fpcNm_E_TT_e: return new daE_TT_c;
    case fpcNm_E_WB_e: return new e_wb_class;
    case fpcNm_E_WW_e: return new daE_WW_c;
    case fpcNm_E_YR_e: return new e_yr_class;
    case fpcNm_NPC_LEN_e: return new daNpc_Len_c;
    case fpcNm_NPC_YKW_e: return new daNpc_ykW_c;
    case fpcNm_NPC_CLERKB_e: return new daNpc_clerkB_c;
    case fpcNm_MIDNA_e: return new daMidna_c;
    default: return new fopAc_ac_c;
    }
}

struct Trace {
    std::vector<u32> words;
    void add(const void* from, unsigned bytes) {
        const std::size_t at = words.size();
        words.resize(at + bytes / 4);
        std::memcpy(&words[at], from, bytes / 4 * 4);
    }
};

struct World {
    Random random;
    const Kind& kind;
    J3DModelData data;
    std::vector<J3DAnmTransform> clips;
    std::vector<std::unique_ptr<fopAc_ac_c>> actors;
    std::vector<int> still;     // ticks an actor goes on without calculating
    std::vector<bool> visible;
    bool rare;                  // a world where the game sometimes touches a joint it did not touch before
    unsigned quiet;             // the tick from which the last joint is read too (a Keese that catches fire)
    bool odd;                   // a world where a picture may find a Keese's own calculation of an undrawn tick
    bool other;                 // a world of the actors' other models, with a callback of their own
    fpc_ProcID nextId = 1;
    Trace trace;

    World(unsigned long long seed, const Kind& k) : random(seed), kind(k) {
        data.skinned = random.below(2);
        rare = random.below(3) == 0;
        quiet = random.below(3) == 0 ? 80 : 0;
        odd = random.below(3) == 0;
        other = random.below(6) == 0;
        // The Bulblins' own rule knows the joints its file reads, and the callback of their own model.
        if (kind.prof == fpcNm_E_RD_e) rare = other = false;
        const bool isMidna = kind.prof == fpcNm_MIDNA_e;
        if (isMidna) other = false;
        data.joints.resize(kind.joints);
        for (int j = 0; j < kind.joints; j++) data.joints[j].mJntNo = u16(j);
        data.tree.root = &data.joints[0];
        // Limbs off a spine, as the enemies' trees: many joints no read joint hangs from.
        for (int j = 1; j < kind.joints; j++) {
            // (s_md.bmd)
            static const int midnas[midna::JNT_MAX] = {-1, 0, 1, 2, 3, 4, 4, 6, 7, 8, 9, 4, 2, 12, 13, 14, 2, 16, 17, 18, 0, 20, 21, 22, 23, 20, 25, 26, 27};
            J3DJoint& parent = data.joints[isMidna ? midnas[j] : random.below(3) ? j - 1 : random.below(std::min(j, 4))];
            J3DJoint** at = &parent.mChild;
            while (*at != nullptr) at = &(*at)->mYounger;
            *at = &data.joints[j];
        }
        if (isMidna) midna::setCallBacks(&data);
        else for (int j = kind.prof == fpcNm_E_HM_e ? 1 : 0; j < kind.joints; j++) data.joints[j].setCallBack(other ? foreignCallBack : kind.callBack);
        for (int c = 0; c < 5; c++) clips.push_back({int(random.below(90))});
        for (int c = 0; c < 8; c++) cutscenes[c] = {100 + c};
        const int count = isMidna ? 1 : random.below(8) == 0 ? 40 : 1 + random.below(3);  // 40: a crowd, mostly out of view
        actors.resize(count);
        still.assign(count, 0);
        visible.assign(count, false);
        for (int i = 0; i < count; i++) spawn(i);
    }
    ~World() {
        alive.clear();
        midna::daPy_py_c::actor = nullptr;
    }

    void spawn(int i) {
        if (actors[i]) alive.erase(actors[i]->id);
        midna::daPy_py_c::actor = nullptr;
        actors[i].reset();
        actors[i].reset(make(kind.prof));
        fopAc_ac_c& a = *actors[i];
        a.profname = kind.prof;
        a.id = nextId++;
        alive[a.id] = &a;
        a.buffer.anm.assign(12 * kind.joints, 0.f);
        a.buffer.weight.assign(12 * 4, 0.f);
        a.buffer.flags.assign(kind.joints, 0);
        a.pose.resize(kind.joints);
        a.quat.resize(kind.joints);
        std::memset(static_cast<void*>(a.pose.data()), 0, kind.joints * sizeof(J3DTransformInfo));
        a.model.mModelData = &data;
        a.model.mMtxBuffer = &a.buffer;
        a.model.mUserArea = reinterpret_cast<std::uintptr_t>(static_cast<void*>(&a));
        a.cullMtx = kind.prof == fpcNm_MIDNA_e || (!other && random.below(4)) ? a.model.getBaseTRMtx() : nullptr;
        a.morf.mpModel = &a.model;
        a.morf.mpTransformInfo = a.pose.data();
        a.morf.mpQuat = a.quat.data();
        a.morf.setAnm(&clips[0], 0.f);
        if (auto* bat = dynamic_cast<e_ba_class*>(&a)) bat->mNativeGameplayJoints = keeseGameplayJoints(bat);
        if (auto* rider = dynamic_cast<e_rd_class*>(&a)) rider->actor_set = kind.callBack == e_rd::nodeCallBack_B;
        if (auto* midna = dynamic_cast<daMidna_c*>(&a)) midna->create(this);
        writeFields(a, true);
        a.morf.modelCalc();  // the first calculation is made at the creation
        still[i] = 0;
    }

    // A villager's face alone: with a second animation, for the joints from the head to the mouth, or without.
    void face(daNpcT_c& npc, bool second) {
        npc.mAnmFlags = second ? 0x40 | daNpcT_c::ANM_PLAY_BCK : 0x40;
        npc.mBckAnm = {&clips[random.below(unsigned(clips.size()))], f32(random.below(20))};
    }

    // The game writes some of the fields the callback may read, or of those beside them.
    void writeFields(fopAc_ac_c& a, bool all = false) {
        const int count = a.fieldBytes() / 2;
        for (int n = 0; n < count; n++) {
            const s16 value = s16(int(random.below(4001)) - 2000);
            if (all || random.below(6) == 0) std::memcpy(a.fields() + 2 * n, &value, 2);
        }
        if (all || random.below(6) == 0) a.foreign = s16(random.below(4001));
        if (auto* npc = dynamic_cast<daNpcT_c*>(&a)) {
            const auto some = [&](s16* at, int n) { for (; n > 0; n--, at++) if (all || random.below(6) == 0) *at = s16(int(random.below(4001)) - 2000); };
            const auto angle = [&](f32& v) { if (all || random.below(3) == 0) v = f32(int(random.below(2001)) - 1000) * 1e-3f; };
            for (cXyz& turn : npc->mJntAnm.field_0xe4) angle(turn.x), angle(turn.y);
            angle(npc->mJntAnm.field_0x148);
            some(&npc->mStagger.mAngle[0].x, 6), some(&npc->mCurAngle.x, 12), some(&npc->field_0xdcc, 3);
            if (auto* clerk = dynamic_cast<daNpc_clerkB_c*>(npc)) some(&clerk->field_0x10f8.x, 3);
            if (all || random.below(8) == 0) face(*npc, random.below(4) == 0);
            if (all || random.below(8) == 0) npc->field_0xdfc = random.below(2) ? 0.f : 4.f;
        }
        // Fields that choose the joints a callback turns.
        if (auto* slug = dynamic_cast<daE_HM_c*>(&a)) slug->field_0x5d2 = s16(random.below(4));
        if (auto* boar = dynamic_cast<e_wb_class*>(&a)) boar->field_0x688 = random.below(20), boar->leader = s8(random.below(2));
        if (auto* rider = dynamic_cast<e_rd_class*>(&a)) rider->aim_type = s8(random.below(6)), rider->field_0xada = random.below(2) ? rider->field_0xada : s16(0);
        if (auto* lizard = dynamic_cast<e_dn_class*>(&a); lizard && random.below(2)) lizard->death_jnt_rot = 0;
        if (auto* lizard = dynamic_cast<e_mf_class*>(&a); lizard && random.below(2)) lizard->field_0x7ea = 0;
    }

    // The game's own matrix work goes on around a read and a draw: the scratch matrices the joint
    // callbacks use too must stay.
    void setScratch() {
        for (MtxP m : {mDoMtx_stack_c::now, *calc_mtx}) for (int k = 0; k < 12; k++) m[k / 4][k % 4] = f32(trace.words.size() + k);
    }
    void traceScratch() {
        for (MtxP m : {mDoMtx_stack_c::now, *calc_mtx}) trace.add(m, sizeof(Mtx));
    }
    void read(fopAc_ac_c& a, int joint) {
        setScratch();
        trace.add(a.model.getAnmMtx(joint), sizeof(Mtx));
        traceScratch();
    }

    void change(fopAc_ac_c& a) {
        if (auto* bat = dynamic_cast<e_ba_class*>(&a)) finishKeesePose(bat);
        a.morf.setAnm(&clips[random.below(unsigned(clips.size()))], random.below(3) ? f32(1 + random.below(5)) : 0.f);
        if (auto* npc = dynamic_cast<daNpcT_c*>(&a)) face(*npc, random.below(2));  // it starts to speak
    }

    void execute(int i) {
        fopAc_ac_c& a = *actors[i];
        if (auto* midna = dynamic_cast<daMidna_c*>(&a)) return midna->execute();
        for (int j : kind.early) if (random.below(8)) read(a, j);
        if (random.below(3) == 0) writeFields(a);
        if (random.below(12) == 0) change(a);
        a.morf.play();
        if (random.below(3)) {
            Mtx base;
            for (auto& row : base) for (f32& v : row) v = f32(int(random.below(2001)) - 1000) * 1e-3f;
            a.model.setBaseTRMtx(base);
        }
        if (random.below(9) == 0) a.model.setBaseScale({1.f + random.below(3), 1.f, 1.f});
        // An enemy far away and out of view stops calculating (the Tektite), some for longer than a record lasts.
        if (still[i] > 0) still[i]--;
        else if (!visible[i] && random.below(90) == 0) still[i] = random.below(2) ? random.below(4) : 60 + random.below(40);
        const bool rests = odd && !J3DModel::sNativeTickNoDraw && random.below(4) == 0;
        if (still[i] == 0 && !rests) {
            calculate(a);
            // The flying skull's execute goes on from the matrix its jaw's callback leaves.
            if (kind.prof == fpcNm_E_BU_e) trace.add(*calc_mtx, sizeof(Mtx));
        }
        for (int j : kind.late) if (random.below(30) && (j != kind.late.back() || duskNativeLogicTick >= quiet)) read(a, j);
        if (rare && random.below(90) == 0) read(a, random.below(kind.joints));
        if (random.below(50) == 0 && (rare || !kind.late.empty()) && kind.prof != fpcNm_E_RD_e) {
            const int joint = rare ? random.below(kind.joints) : kind.late[random.below(unsigned(kind.late.size()))];
            Mtx m;
            MTXCopy(a.model.getAnmMtx(joint), m);
            m[1][3] += 5.f;
            a.model.setAnmMtx(joint, m);
        }
        if (random.below(2)) writeFields(a);
        if (random.below(20) == 0) change(a);
        if (random.below(4) == 0) MTXCopy(j3dDefaultMtx, a.model.getBaseTRMtx());
    }

    void calculate(fopAc_ac_c& a) {
        if (auto* i_this = dynamic_cast<e_ba_class*>(&a)) {
#include "cut_ba_calc.inc"
        } else if (auto* npc = dynamic_cast<daNpcT_c*>(&a)) {
            npc->current.pos = {f32(random.below(100)), 1.f, f32(random.below(100))};
            npc->scale = {1.f, 1.f + random.below(2), 1.f};
            npc->setMtx();
        } else if (auto* rider = dynamic_cast<e_rd_class*>(&a)) {
            e_rd::daE_RD_NativeModelCalc(rider);
        } else {
            a.morf.modelCalc();
        }
    }

    void picture() {
        const int ticks = 1 + random.below(3);
        for (int t = 0; t < ticks; t++) {
            duskNativeLogicTick++;
            J3DModel::sNativeTickNoDraw = J3DModel::sNativeDeferEnvelope = t + 1 != ticks;
            inEvent = random.below(25) == 0;
            for (int i = 0; i < int(actors.size()); i++) {
                if (random.below(200) == 0) spawn(i);
                dNativeLogic::g_execProcess = actors[i].get();
                execute(i);
                dNativeLogic::g_execProcess = nullptr;
            }
        }
        J3DModel::sNativeTickNoDraw = J3DModel::sNativeDeferEnvelope = false;
        for (int i = 0; i < int(actors.size()); i++) {
            fopAc_ac_c& a = *actors[i];
            if (random.below(still[i] > 4 || (actors.size() == 40 && !visible[i]) ? 90 : 6) == 0) visible[i] = !visible[i];
            a.noDraw = !visible[i];
            auto* midna = dynamic_cast<daMidna_c*>(&a);
            if (midna != nullptr ? !midna->draw() : !visible[i]) continue;
            auto* bat = dynamic_cast<e_ba_class*>(&a);
            if (bat != nullptr && !(odd && random.below(2) == 0)) finishKeesePose(bat);  // or another draws it
            if (auto* rider = dynamic_cast<e_rd_class*>(&a)) e_rd::daE_RD_NativeJointsForDraw(rider);
            if (random.below(2)) read(a, random.below(kind.joints));  // the detail choice reads a joint first
            setScratch();
            a.model.entry();
            a.model.viewCalc();
            traceScratch();
            trace.add(a.buffer.anm.data(), unsigned(a.buffer.anm.size() * 4));
            if (data.skinned) trace.add(a.buffer.weight.data(), unsigned(a.buffer.weight.size() * 4));
            trace.add(a.buffer.flags.data(), unsigned(a.buffer.flags.size()));
        }
        J3DModel::sNativePaintSerial++;
    }
};

// ---- Midna's tick and draw, around what is cut of them ----
namespace midna {
const u16 anyId = 90;
void daMidna_c::create(World* of) {
    world = of;
    for (int i = 0; i < 3; i++) mBckHeap[i].mBuffer = reinterpret_cast<u8*>(&buffers[i]), mBckHeap[i].mAnimeHeap = &heaps[i];
    std::memset(static_cast<void*>(&mHairAngleZ), 0, sizeof(mHairAngleZ)), std::memset(static_cast<void*>(&mHairAngleY), 0, sizeof(mHairAngleY));
    mBackboneAngleZ = mNeckAngle.x = mNeckAngle.y = mNeckAngle.z = 0;
    mStateFlg0 = FLG0_NO_DRAW, mStateFlg1 = mEndResetStateFlg0 = mDemoMode = mSoundID = 0;
    mLeftHandShapeIdx = mRightHandShapeIdx = 0xfe, mJntNo = JNT_HEAD, mFaceBckTimer = field_0x84e = 0;
    for (cXyz& size : mHairScale) size = {1.f, 1.f, 1.f};
    current.pos = {0.f, 0.f, 0.f}, shape_angle = {0, 0, 0};
    mMorfCB.setScale(mHairScale);
    morf.mpCallback1 = &mMorfCB;
    morf.setAnm(static_cast<J3DAnmTransform*>(mBckHeap[0].loadDataIdx(u16(world->random.below(anyId)))), 0.f);
    mUpperBck.init(morf.getAnm(), TRUE, 0, 1.f, 0, -1, false);  // (both animations are one until the first of another)
    mFaceBck.init(morf.getAnm(), TRUE, 0, 1.f, 0, -1, false);
    daPy_py_c::actor = this;
}

// Before the animations: who shows her, a talk with her shadow, a cutscene.
void daMidna_c::scene() {
    Random& random = world->random;
    if (random.below(50) == 0) wolf = random.below(4) == 0;
    if (random.below(50) == 0) talk = random.below(5) == 0;
    mpModel = wolf ? &worn : nullptr;
    mpModel && random.below(8) ? offStateFlg0(FLG0_NO_DRAW) : onStateFlg0(FLG0_NO_DRAW);
    field_0x84e = talk ? 1 + random.below(5) : 0;
    if (random.below(40) == 0) mDemoMode = random.below(3) ? 0 : random.below(2) ? 0x200 : 0xc;
    mDemoMode ? (void)(random.below(4) == 0 && (mDemoMode = 0)) : (void)0;
    current.pos = {f32(random.below(100)), 1.f, f32(random.below(100))};
}

// setAnm: one of the ways her animations change, or none; the kept pose changed after a load.
void daMidna_c::setAnm() {
    Random& random = world->random;
    const auto upper = [&](u16 id, bool scenes) { setUpperAnime(id, scenes ? 0 : 0xffff); };
    switch (random.below(30)) {
    case 0:
    case 1: {
        const bool scenes = random.below(3) == 0;
        const u16 id = u16(random.below(anyId));
        void* loaded = scenes ? mBckHeap[0].loadDataDemoRID(id, 0) : mBckHeap[0].loadDataIdx(id);
        if (loaded == nullptr) break;
        mpMorf->setAnm(static_cast<J3DAnmTransform*>(loaded), random.below(3) ? 5.f : 0.f);
        if (random.below(3) == 0) {  // ANM_S_RETURN, ANM_WLSWIMDIE
            for (int j : {JNT_BACKBONE1, JNT_WAIST}) mpMorf->getOldTransInfo()[j].mTranslate.z += 90.0f, mpMorf->getOldQuaternion()[j].y += 0.5f;
        }
        upper(random.below(2) ? id : u16(random.below(anyId)), scenes);
        break;
    }
    case 2:  // the upper animation alone
        upper(u16(random.below(anyId)), false);
        if (random.below(2)) mpMorf->setMorf(5.0f);
        break;
    case 3:  // a blend, and perhaps the upper animation of the other
        upper(mBckHeap[0].getIdx(), false);
        mpMorf->setMorf(5.0f);
        break;
    case 4:
        if (random.below(4)) break;
        setFaceAnime(u16(random.below(anyId)), 0xffff);
        mJntNo = random.below(2) ? JNT_CHIN : JNT_HEAD;
        break;
    default:
        if (random.below(8) == 0) offStateFlg0(FLG0_UNK_800000);
    }
}

// Reads the head and the hair, and gives the hair the angles and sizes of the next calculation.
void daMidna_c::setHairAngle() {
    Random& random = world->random;
    world->read(*this, JNT_HEAD);
    world->read(*this, JNT_HAIR_1);
    if (checkStateFlg0(FLG0_UNK_200000)) for (int j = JNT_HAIR_2; j <= JNT_HAIR_5; j++) world->read(*this, j);
    if (random.below(30) == 0) looksAt = random.below(4) == 0;
    looksAt ? onStateFlg0(FLG0_UNK_10000000) : offStateFlg0(FLG0_UNK_10000000);
    for (int i = 0; i < 5; i++) {
        mHairAngleZ[i] = s16(random.below(4001)), mHairAngleY[i] = s16(random.below(4001));
        if (random.below(4) == 0) mHairScale[i] = {1.f + random.below(3) * 0.25f, 1.f, 1.f};
    }
}
void daMidna_c::setMatrix() {
    Random& random = world->random;
    Mtx base;
    for (auto& row : base) for (f32& v : row) v = f32(int(random.below(2001)) - 1000) * 1e-3f;
    mpShadowModel->setBaseTRMtx(base);
    shape_angle.y = s16(random.below(4001));
    if (random.below(3) == 0) mBackboneAngleZ = s16(random.below(4001));
}
void daMidna_c::setRoomInfo() {}
void daMidna_c::setNeckAngle() { mNeckAngle.x = s16(world->random.below(4001)), mNeckAngle.y = s16(world->random.below(4001)); }
void daMidna_c::setBodyPartPos() { world->read(*this, JNT_HEAD); }
// Reads what the original reads; the colours of the hair's hand go on only with the wolf's models.
void daMidna_c::setBodyPartMatrix() {
    int part = 0;
    for (int j : {JNT_HAND_L, JNT_HAND_R, JNT_HEAD, JNT_HAIR_5, JNT_HAIR_1, JNT_BACKBONE1}) MTXCopy(mpShadowModel->getAnmMtx(j), parts[part++]);
    if (mpModel != NULL) {
        coloured++;
        for (int j = 0; j < JNT_MAX; j++) MTXCopy(mpShadowModel->getAnmMtx(j), whole[j]);
    }
}

void daMidna_c::execute() {
    Random& random = world->random;
    const unsigned served = dNativeLogic::census.jmServed;
    scene();
#include "cut_midna_play.inc"
    mpMorf->play();
    setAnm();
    setHairAngle();
#include "cut_midna_calc.inc"
    // All her joints are made in a blend, whatever the rule: the pose it starts from is seen here.
    if (mpMorf->getMorfRatio() < 1.0f) world->trace.add(buffer.anm.data(), unsigned(buffer.anm.size() * 4));
    (J3DModel::sNativeTickNoDraw ? servedUndrawn : servedDrawn) += dNativeLogic::census.jmServed - served;
    mEndResetStateFlg0 = random.below(6) == 0 ? ERFLG0_UNK_20 : 0;
    // Others go on: the top of her hair is asked for, or, in some worlds, any joint; her mode and her flags change.
    if (random.below(25) == 0) world->read(*this, JNT_HAIR_5);
    if (world->rare && random.below(40) == 0) world->read(*this, random.below(JNT_MAX));
    if (random.below(30) == 0) mDemoMode = random.below(2) ? 0x200 : 2;
    if (random.below(30) == 0) onStateFlg0(FLG0_NO_HAIR_SCALE);
    else if (random.below(3) == 0) offStateFlg0(FLG0_NO_HAIR_SCALE);
}

bool daMidna_c::draw() {
    // In odd worlds a draw finds her that her execute did not expect: nothing in the game does this.
    if (world->odd && world->random.below(8) == 0) field_0x84e = 4;
    if (checkNoDrawState()) return false;
#include "cut_midna_draw.inc"
    world->trace.add(parts, sizeof(parts));
    if (mpModel != NULL) world->trace.add(whole, sizeof(whole));
    world->trace.add(&coloured, sizeof(coloured));
    return true;
}
}  // namespace midna

struct Totals {
    unsigned long long left, made, owed, late, old, posed, checks, noRoom, unseen[std::size(kinds)], undrawn[std::size(kinds)];
    unsigned long long riders, riderChecks;  // the Bulblins' own rule
    unsigned long long hidden, midnaLater, midnaBlends, unplaced;  // Midna
} totals;

// culljoints like jointmask, or Off, or switched on and off between the pictures.
enum { AsMode = -1, Switched = 3 };
std::vector<u32> play(unsigned long long seed, const Kind& kind, unsigned mode, unsigned* wrong = nullptr, int cull = AsMode) {
    for (auto& s : l_jointSlots) s = JointSlot();
    std::memset(static_cast<void*>(l_jointRecords), 0, sizeof(l_jointRecords));
    std::memset(l_jointChunksUsed, 0, sizeof(l_jointChunksUsed));
    l_jointRecordNext = 0;
    duskNativeLogicTick = 1;
    std::memset(scratch, 0, sizeof(scratch));
    dNativeLogic::census = {};
    dNativeLogic::configNow.jointMask = dNativeLogic::configNow.rdJoints = static_cast<unsigned char>(mode);
    dNativeLogic::configNow.cullJoints = dNativeLogic::configNow.hiddenMidna = static_cast<unsigned char>(cull == AsMode ? mode : dNativeLogic::Off);
    e_rd::s_data = nullptr;
    World world(seed, kind);
    Random turns(seed + 5);
    for (int p = 0; p < 120; p++) {
        if (cull == Switched) dNativeLogic::configNow.cullJoints = dNativeLogic::configNow.hiddenMidna = turns.below(2) ? dNativeLogic::On : dNativeLogic::Off;
        world.picture();
    }
    const dNativeLogic::Census& c = dNativeLogic::census;
    if (wrong != nullptr) *wrong = c.jmMismatches + c.jmCatchMismatches + c.jmLost + c.rdMismatches + c.rdPoseMismatches + c.rdCatchMismatches;
    totals.riders += c.rdPartial;
    totals.riderChecks += c.rdCatchChecks;
    int chunks = 0;
    for (const JointRecord& r : l_jointRecords) chunks += r.model != nullptr ? r.chunks : 0;
    for (u32 used : l_jointChunksUsed) chunks -= __builtin_popcount(used);
    expect(chunks == 0, "room for fields that no record holds", seed, kind.prof, chunks);
    if (kind.prof == fpcNm_MIDNA_e) {
        expect(c.cjAsked + c.cjLearn + c.cjServed + c.cjVerify + c.cjCatchDraw + c.cjCatchRead == 0, "Midna among the counts of culljoints", seed);
        expect(world.odd || c.midnaParts == 0, "a draw found Midna's parts unplaced", seed, c.midnaParts);
        if (mode == dNativeLogic::On) {
            totals.hidden += c.midnaHidden, totals.unplaced += c.midnaParts;
            totals.midnaLater += c.jmCatchDraw + c.jmLateRead + c.jmPoseKept, totals.midnaBlends += c.jmPoseKept;
        }
    }
    if (cull != AsMode) {
        expect(cull == Switched || (c.cjAsked == 0 && (kind.callBack == nullptr || c.jmServed + c.jmVerify == 0)), "culljoints off, and yet", seed, kind.prof);
        return std::move(world.trace.words);
    }
    if (mode == dNativeLogic::On) {
        totals.left += c.jmJointsLeft;
        totals.made += c.jmJointsMade;
        totals.owed += c.jmCatchDraw;
        totals.late += c.jmLateRead;
        totals.old += c.cjOld;
        totals.posed += c.jmPoseKept;
        totals.noRoom += c.jmSize;
        totals.unseen[&kind - kinds] += c.cjServed;
        totals.undrawn[&kind - kinds] += c.jmServed - c.cjServed;
        // Every such read makes the next calculations leave out one joint less.
        expect(c.jmLateRead <= kind.joints * world.actors.size(), "a joint read late again and again", seed, kind.prof, c.jmLateRead);
    } else if (mode == dNativeLogic::Verify) {
        totals.checks += c.jmCatchChecks;
    }
    return std::move(world.trace.words);
}

int main(int argc, char** argv) {
    const int runs = argc > 1 ? std::atoi(argv[1]) : 200;
    int worlds = 0;
    for (int run = 0; run < runs && failures == 0; run++) {
        const int all = int(std::size(kinds));
        for (int k = 0; k < all + 6; k++, worlds++) {
            // More of Midna, and of the Keese, whose execute poses it too.
            const Kind& kind = kinds[k < all ? k : k < all + 3 ? all - 1 : 1];
            const unsigned long long seed = run * 64ull + k + 1;
            const std::vector<u32> original = play(seed, kind, dNativeLogic::Off);
#ifndef VERIFY_ONLY
            const std::vector<u32> served = play(seed, kind, dNativeLogic::On);
            expect(served.size() == original.size() && std::equal(served.begin(), served.end(), original.begin()),
                   "matrices with the rule", seed, kind.prof,
                   std::mismatch(served.begin(), served.begin() + std::min(served.size(), original.size()), original.begin()).first - served.begin());
            const bool rider = kind.prof == fpcNm_E_RD_e;
            if (rider || run % 4 == 0) expect(play(seed, kind, dNativeLogic::On, nullptr, dNativeLogic::Off) == original, "matrices with jointmask alone", seed, kind.prof);
            if (rider || run % 4 == 2) expect(play(seed, kind, dNativeLogic::On, nullptr, Switched) == original, "matrices with culljoints switched", seed, kind.prof);
#endif
            unsigned wrong = 0;
            if (kind.prof == fpcNm_E_RD_e) {
                expect(play(seed, kind, dNativeLogic::Verify, &wrong, dNativeLogic::Off) == original, "matrices in rdjoints' verify mode", seed, kind.prof);
                expect(wrong == 0, "rdjoints' verify mode: values of the rule", seed, kind.prof, wrong);
            }
            const std::vector<u32> verified = play(seed, kind, dNativeLogic::Verify, &wrong);
            expect(wrong == 0, "verify mode: values of the rule", seed, kind.prof, wrong);
            expect(verified == original, "matrices in the verify mode", seed, kind.prof);
        }
    }
#ifdef VERIFY_ONLY
    expect(totals.checks > 0, "nothing was verified", 0);
    std::printf("joints, verify mode alone: %d worlds, %llu late whole calculations compared\n", worlds, totals.checks);
#else
    expect(totals.owed > 0 && totals.late > 0 && totals.old > 0 && totals.posed > 0 && totals.checks > 0 && totals.noRoom > 0 &&
           totals.riders > 0 && totals.riderChecks > 0, "a case of the rule never happened", 0, totals.old, totals.noRoom);
    expect(daMidna_c::servedDrawn > 0 && daMidna_c::servedUndrawn > 0 && totals.unplaced > 0, "a case of Midna's never happened", 0, totals.unplaced);
    for (const Kind& kind : kinds) {
        if (kind.prof == fpcNm_NPC_CLERKB_e || kind.prof == fpcNm_MIDNA_e) continue;
        expect(kind.prof == fpcNm_PLAIN_e || totals.unseen[&kind - kinds] > 0, "never served out of view", 0, kind.prof);
        expect(totals.undrawn[&kind - kinds] > 0, "never served on a tick without a picture", 0, kind.prof);
    }
    std::printf("joints: %d worlds; joints made %llu, left out %llu; whole calculations owed to a draw %llu, to a read %llu, "
                "before a record was given up %llu, without room for the callback's fields %llu; poses kept for a blend %llu; "
                "%llu checked late in the verify mode\n", worlds, totals.made, totals.left, totals.owed, totals.late,
                totals.old, totals.noRoom, totals.posed, totals.checks);
    std::printf("joints: Midna, hidden on %llu ticks, in part on %llu with a picture and %llu without; whole calculations made later %llu "
                "(%llu for a blend); parts placed by a draw nobody expected %llu\n", totals.hidden, daMidna_c::servedDrawn, daMidna_c::servedUndrawn,
                totals.midnaLater, totals.midnaBlends, totals.unplaced);
#endif
    return finish();
}
