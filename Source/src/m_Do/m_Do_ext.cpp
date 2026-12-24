#include "helpers/platform_features.h"
/**
 * m_Do_ext.cpp
 * Model, Animation, and Heap Functions
 */

#include "d/dolzel.h" // IWYU pragma: keep

#include <gf/GFPixel.h>
#include <gx.h>
#include "JSystem/J3DGraphAnimator/J3DMaterialAnm.h"
#include "JSystem/J3DGraphBase/J3DDrawBuffer.h"
#include "JSystem/J3DGraphBase/J3DMaterial.h"
#include "JSystem/J3DGraphLoader/J3DMaterialFactory.h"
#include "JSystem/JKernel/JKRAssertHeap.h"
#include "JSystem/JKernel/JKRExpHeap.h"
#include "JSystem/JKernel/JKRSolidHeap.h"
#include "JSystem/JUtility/JUTCacheFont.h"
#include "JSystem/JUtility/JUTResFont.h"
#include "Z2AudioLib/Z2Creature.h"
#include "d/d_com_inf_game.h"
#include "helpers/native_gx_free.h"
#include "helpers/native_texobj.h"
#if defined(DUSK_PICA_GAME_DRAW)
#include "../../platforms/3ds/native/stage_key.hpp"
#include "../../platforms/3ds/native/game_draw_api.hpp"
#include "../../platforms/3ds/native/lines.hpp"
#include "../../platforms/3ds/native/cloth_list.hpp"
#include "../../platforms/3ds/native/solid_shapes.hpp"
#include "../../platforms/3ds/native/model_requests.hpp"
#include "JSystem/J2DGraph/J2DNative.h"
#include "JSystem/J2DGraph/J2DNativeLook.h"
#include "m_Do/m_Do_graphic.h"
#include "f_op/f_op_view.h"
#include <cmath>
#include "JSystem/JKernel/JKRArchive.h"
#endif
#include "global.h"
#include "m_Do/m_Do_ext.h"
#include "m_Do/m_Do_main.h"
#include "m_Do/m_Do_mtx.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#if defined(DUSK_TARGET_3DS)
#include "../../platforms/3ds/runtime/texture_resources.hpp"
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
#include "../../platforms/3ds/runtime/logic_trial.hpp"
#endif
#include "../../platforms/3ds/runtime/gx_leaf_wire.hpp"
#include "../../platforms/3ds/runtime/gx_stream.hpp"
#include "JSystem/J3DGraphBase/J3DShapeMtx.h"
#include "d/actor/d_a_alink.h"
#include "d/actor/d_a_b_gg.h"
#include "d/actor/d_a_e_bs.h"
#include "d/actor/d_a_e_bu.h"
#include "d/actor/d_a_e_cr.h"
#include "d/actor/d_a_e_dd.h"
#include "d/actor/d_a_e_dn.h"
#include "d/actor/d_a_e_gi.h"
#include "d/actor/d_a_e_hm.h"
#include "d/actor/d_a_e_kk.h"
#include "d/actor/d_a_e_kr.h"
#include "d/actor/d_a_e_mf.h"
#include "d/actor/d_a_e_oc.h"
#include "d/actor/d_a_e_ph.h"
#include "d/actor/d_a_e_rd.h"
#include "d/actor/d_a_e_sf.h"
#include "d/actor/d_a_e_sh.h"
#include "d/actor/d_a_e_st.h"
#include "d/actor/d_a_e_tt.h"
#include "d/actor/d_a_e_wb.h"
#include "d/actor/d_a_e_ww.h"
#include "d/actor/d_a_e_yr.h"
#include "d/d_native_lod.h"
#include "d/d_native_logic.h"
#include "f_pc/f_pc_base.h"
#include "helpers/native_paint_label.h"
#if !defined(DUSK_PICA_GAME_DRAW)
#include "../../platforms/3ds/runtime/model_lod.hpp"
#endif
#include "../../platforms/3ds/runtime/perf_features.hpp"
#include "JSystem/J3DGraphBase/J3DNativeInstances.h"
#include "JSystem/J3DGraphBase/J3DNativeValues.h"
#include "d/d_kankyo.h"
#include "m_Do/m_Do_lib.h"
#endif

#if TARGET_PC
#include "dusk/game_clock.h"
#include "dusk/interp/frame_interpolation.h"
#include "dusk/interp/line.h"
#include "dusk/interp/material.h"
#if !defined(DUSK_TARGET_3DS)
#include "dusk/logging.h"
#endif
#include "dusk/version.hpp"
#endif

DUSK_GAME_DATA u8 mDoExt::CurrentHeapAdjustVerbose;
DUSK_GAME_DATA u8 mDoExt::HeapAdjustVerbose;
DUSK_GAME_DATA u8 mDoExt::HeapAdjustQuiet;

#if TARGET_PC
namespace {
enum InterpKind : u8 {
    LINE_NONE,
    LINE_UNIFORM_WIDTH,
    LINE_PER_POINT_WIDTH,
};
}  // namespace
#endif

static void mDoExt_setJ3DData(Mtx mtx, const J3DTransformInfo* transformInfo, u16 param_2) {
    bool local_28;
    if (cM3d_IsZero(transformInfo->mScale.x - 1.0f) && cM3d_IsZero(transformInfo->mScale.y - 1.0f) && cM3d_IsZero(transformInfo->mScale.z - 1.0f)) {
        j3dSys.getModel()->setScaleFlag(param_2, 1);
        local_28 = true;
    } else {
        j3dSys.getModel()->setScaleFlag(param_2, 0);
        local_28 = false;
    }
    mtx[0][3] = transformInfo->mTranslate.x;
    mtx[1][3] = transformInfo->mTranslate.y;
    mtx[2][3] = transformInfo->mTranslate.z;

    if (!local_28) {
        f32* mtx_p = (f32*)mtx;
        *mtx_p *= transformInfo->mScale.x;
        mtx_p++;
        *mtx_p *= transformInfo->mScale.y;
        mtx_p++;
        *mtx_p *= transformInfo->mScale.z;
        mtx_p += 2;
        *mtx_p *= transformInfo->mScale.x;
        mtx_p++;
        *mtx_p *= transformInfo->mScale.y;
        mtx_p++;
        *mtx_p *= transformInfo->mScale.z;
        mtx_p += 2;
        *mtx_p *= transformInfo->mScale.x;
        mtx_p++;
        *mtx_p *= transformInfo->mScale.y;
        mtx_p++;
        *mtx_p *= transformInfo->mScale.z;
    }
    if (j3dSys.getModel()->getModelData()->getJointNodePointer(param_2)->getScaleCompensate() == 1) {
        f32* mtx_p = (f32*)mtx;
        Vec sp0C;
        sp0C.x = 1.0f / J3DSys::mParentS.x;
        sp0C.y = 1.0f / J3DSys::mParentS.y;
        sp0C.z = 1.0f / J3DSys::mParentS.z;
        *mtx_p++ *= sp0C.x;
        *mtx_p++ *= sp0C.x;
        *mtx_p++ *= sp0C.x;
        UNUSED(*mtx_p++);
        *mtx_p++ *= sp0C.y;
        *mtx_p++ *= sp0C.y;
        *mtx_p++ *= sp0C.y;
        UNUSED(*mtx_p++);
        *mtx_p++ *= sp0C.z;
        *mtx_p++ *= sp0C.z;
        *mtx_p++ *= sp0C.z;
    }
    mDoMtx_concat(J3DSys::mCurrentMtx, mtx, J3DSys::mCurrentMtx);
    j3dSys.getModel()->setAnmMtx(param_2, J3DSys::mCurrentMtx);
    J3DSys::mParentS.x = transformInfo->mScale.x;
    J3DSys::mParentS.y = transformInfo->mScale.y;
    J3DSys::mParentS.z = transformInfo->mScale.z;
}

static BOOL isCurrentSolidHeap() {
    JKRHeap* heap = JKRGetCurrentHeap();
    if (heap->getHeapType() != 'SLID') {
        OS_REPORT_ERROR("ソリッドヒープちゃうがな！\n");
        return FALSE;
    }
    return TRUE;
}

int mDoExt_baseAnm::initPlay(s16 i_frameMax, int i_attribute, f32 i_rate, s16 i_startF,
                             s16 i_endF) {
    mFrameCtrl.setStart(i_startF);

    if (i_endF < 0) {
        mFrameCtrl.init(i_frameMax);
    } else {
        mFrameCtrl.init(i_endF);
    }

    mFrameCtrl.setAttribute(i_attribute);
    mFrameCtrl.setRate(i_rate);

    if (i_rate >= 0.0f) {
        mFrameCtrl.setFrame(i_startF);
    } else {
        mFrameCtrl.setFrame(mFrameCtrl.getEnd());
    }

    mFrameCtrl.setLoop(mFrameCtrl.getFrame());

    return 1;
}

int mDoExt_baseAnm::play() {
    mFrameCtrl.update();
    return isStop();
}

int mDoExt_bpkAnm::init(J3DMaterialTable* i_matTable, J3DAnmColor* i_bpk, int i_anmPlay,
                        int i_attribute, f32 i_rate, s16 i_startF, s16 i_endF) {
    JUT_ASSERT(371, (i_anmPlay == FALSE || getFrameCtrl() != NULL || isCurrentSolidHeap()) && i_matTable != NULL && i_bpk != NULL);

    DUSK_DESKTOP_ONLY(dusk::interp::material::reset(getFrameCtrl()));
    mpAnm = i_bpk;
    mpAnm->searchUpdateMaterialID(i_matTable);

    if (i_anmPlay) {
        return initPlay(mpAnm->getFrameMax(), i_attribute < 0 ? mpAnm->getAttribute() : i_attribute,
                        i_rate, i_startF, i_endF);
    }

    return 1;
}

void mDoExt_bpkAnm::entry(J3DMaterialTable* i_matTable, f32 i_frame) {
    mpAnm->setFrame(i_frame);
    DUSK_DESKTOP_ONLY(dusk::interp::material::bind(mpAnm, getFrameCtrl()));
    i_matTable->entryMatColorAnimator(mpAnm);
}

int mDoExt_btpAnm::init(J3DMaterialTable* i_matTable, J3DAnmTexPattern* i_btp, int i_anmPlay,
                        int i_attribute, f32 i_rate, s16 i_startF, s16 i_endF) {
    JUT_ASSERT(420, (i_anmPlay == FALSE || getFrameCtrl() != NULL || isCurrentSolidHeap()) && i_matTable != NULL && i_btp != NULL);

    mpAnm = i_btp;
    mpAnm->searchUpdateMaterialID(i_matTable);

    if (i_anmPlay) {
        return initPlay(mpAnm->getFrameMax(), i_attribute < 0 ? mpAnm->getAttribute() : i_attribute, i_rate, i_startF, i_endF);
    }

    return 1;
}

void mDoExt_btpAnm::entry(J3DMaterialTable* i_matTable, s16 i_frame) {
    mpAnm->setFrame(i_frame);
    i_matTable->entryTexNoAnimator(mpAnm);
}

int mDoExt_btkAnm::init(J3DMaterialTable* i_matTable, J3DAnmTextureSRTKey* i_btk, int i_anmPlay,
                        int i_attribute, f32 i_rate, s16 i_startF, s16 i_endF) {
    JUT_ASSERT(468, (i_anmPlay == FALSE || getFrameCtrl() != NULL || isCurrentSolidHeap()) && i_matTable != NULL && i_btk != NULL);

    DUSK_DESKTOP_ONLY(dusk::interp::material::reset(getFrameCtrl()));
    mpAnm = i_btk;
    mpAnm->searchUpdateMaterialID(i_matTable);

    if (i_anmPlay) {
        return initPlay(mpAnm->getFrameMax(), i_attribute < 0 ? mpAnm->getAttribute() : i_attribute, i_rate, i_startF, i_endF);
    }

    return 1;
}

void mDoExt_btkAnm::entry(J3DMaterialTable* i_matTable, f32 i_frame) {
    mpAnm->setFrame(i_frame);
    DUSK_DESKTOP_ONLY(dusk::interp::material::bind(mpAnm, getFrameCtrl()));
    i_matTable->entryTexMtxAnimator(mpAnm);
}

int mDoExt_brkAnm::init(J3DMaterialTable* i_matTable, J3DAnmTevRegKey* i_brk, int i_anmPlay,
                        int i_attribute, f32 i_rate, s16 i_startF, s16 i_endF) {
    JUT_ASSERT(516, (i_anmPlay == FALSE || getFrameCtrl() != NULL || isCurrentSolidHeap()) && i_matTable != NULL && i_brk != NULL);

    DUSK_DESKTOP_ONLY(dusk::interp::material::reset(getFrameCtrl()));
    mpAnm = i_brk;
    mpAnm->searchUpdateMaterialID(i_matTable);

    if (i_anmPlay) {
        return initPlay(mpAnm->getFrameMax(), i_attribute < 0 ? mpAnm->getAttribute() : i_attribute, i_rate, i_startF, i_endF);
    }

    return 1;
}

void mDoExt_brkAnm::entry(J3DMaterialTable* i_matTable, f32 i_frame) {
    mpAnm->setFrame(i_frame);
    DUSK_DESKTOP_ONLY(dusk::interp::material::bind(mpAnm, getFrameCtrl()));
    i_matTable->entryTevRegAnimator(mpAnm);
}

void dummy3(J3DModel* i_model, void* i_bva, bool i_modify) {
    JUT_ASSERT(0, (i_modify || isCurrentSolidHeap()) && i_model != NULL && i_bva != NULL);
}

int mDoExt_bckAnm::init(J3DAnmTransform* i_bck, int i_play, int i_attr, f32 i_rate,
                        s16 i_startF, s16 i_endF, bool i_modify) {
    JUT_ASSERT(614, (i_modify || isCurrentSolidHeap()) && i_bck != NULL);
    mAnmTransform = i_bck;
    if (!i_modify) {
        mAnm = JKR_NEW J3DMtxCalcAnimation<J3DMtxCalcAnimationAdaptorDefault<J3DMtxCalcCalcTransformMaya>, J3DMtxCalcJ3DSysInitMaya>(mAnmTransform);
        if (!mAnm) {
            return 0;
        }
    } else {
        mAnm->setAnmTransform(mAnmTransform);
    }
    if (i_play) {
        return initPlay(mAnmTransform->getFrameMax(), i_attr < 0 ? mAnmTransform->getAttribute() : i_attr, i_rate, i_startF, i_endF);
    }
    return 1;
}

void mDoExt_bckAnm::changeBckOnly(J3DAnmTransform* i_bck) {
    mAnmTransform = i_bck;
    JUT_ASSERT(646, mAnm != 0);
    mAnm->setAnmTransform(mAnmTransform);
}

void dummy4(J3DModel* i_model, void* i_bxa, bool i_modify) {
    JUT_ASSERT(0, (i_modify || isCurrentSolidHeap()) && i_model != NULL && i_bxa != NULL);
}

void mDoExt_bckAnm::entry(J3DModelData* i_modelData, f32 i_frame) {
    mAnmTransform->setFrame(i_frame);
    i_modelData->getJointNodePointer(0)->setMtxCalc(mAnm);
}

void mDoExt_bckAnm::entryJoint(J3DModelData* i_modelData, u16 i_jntNo, f32 i_frame) {
    mAnmTransform->setFrame(i_frame);
    i_modelData->getJointNodePointer(i_jntNo)->setMtxCalc(mAnm);
}

int mDoExt_blkAnm::init(J3DDeformData* i_deformData, J3DAnmCluster* i_blk, int i_anmPlay,
                        int i_attribute, f32 i_rate, s16 i_start, s16 param_6) {
    JUT_ASSERT(747, (i_anmPlay == FALSE || getFrameCtrl() != NULL || isCurrentSolidHeap()) && i_deformData != NULL && i_blk != NULL);

    mpAnm = i_blk;
    i_deformData->setAnm(mpAnm);

    if (i_anmPlay) {
        return initPlay(mpAnm->getFrameMax(), i_attribute < 0 ? mpAnm->getAttribute() : i_attribute, i_rate, i_start, param_6);
    }

    return 1;
}

static void mDoExt_changeMaterial(J3DModel* i_model) {
    J3DModelData* model_data = i_model->getModelData();

    for (u16 i = 0; i < model_data->getMaterialNum(); i++) {
        model_data->getMaterialNodePointer(i)->change();
    }
}

void mDoExt_modelTexturePatch(J3DModelData* i_modelData) {
    j3dSys.setTexture(i_modelData->getTexture());

#if !defined(DUSK_PICA_GAME_DRAW)
    for (u16 i = 0; i < i_modelData->getMaterialNum(); i++) {
        J3DMaterial* mat = i_modelData->getMaterialNodePointer(i);
        J3DTevBlock* tev = mat->getTevBlock();
        J3DDisplayListObj* dlObj = mat->getSharedDisplayListObj();

        BOOL ret = OSDisableInterrupts();
#if defined(DUSK_TARGET_3DS)
        dlObj->mNativeMaterialRevision = 0;
#endif
        GDInitGDLObj(&J3DDisplayListObj::sGDLObj, dlObj->getDisplayList(0),
                     dlObj->getDisplayListSize());
        GDSetCurrent(&J3DDisplayListObj::sGDLObj);
        tev->patchTexNoAndTexCoordScale();
        OSRestoreInterrupts(ret);
        GDSetCurrent(NULL);
    }
#endif
}

static void dummy1(J3DModel* model, J3DMaterial* material) {
    J3DMatPacket* packet = model->getMatPacket(0);
    packet->beginPatch();
    material->getTevBlock()->patch();
    material->getColorBlock()->patchLight();
    material->getTexGenBlock();
    material->getPEBlock()->patch();
    packet->endPatch();
}

static inline void modelMtxErrorCheck(J3DModel* i_model) {
#if DEBUG
    if (i_model->getBaseTRMtx()[0][0] == FLT_MAX) {
        i_model->getBaseTRMtx()[0][0] = 1.0f;
        JUT_WARN(883, "%s", "Model Matrix Not Initialize !\n");
    }
#endif
}

#if defined(DUSK_TARGET_3DS)
// Native level of detail, rule "parts" (include/d/d_native_lod.h): the parts
// of an ordinary actor's model too small on the top screen are not entered.
// The game's own hidden shapes stay as they are; the shapes this rule hides
// are shown again right after the entry (the model data is shared by every
// instance of the model).
namespace {
struct LodPicture {
    unsigned picture = 0;
    float unitPixels = 208.0f;
    bool event = false;
    const void* player = nullptr;
    const void* horse = nullptr;
    const void* lockon = nullptr;
    const void* owner = nullptr;
    bool ownerEligible = false;
};
LodPicture l_lodPicture;
#if !defined(DUSK_PICA_GAME_DRAW)
unsigned mirrorMeshCandidates{}, mirrorMeshSelected{};
unsigned linkBodyCandidates{}, linkBodySelected{};

float linkBodyPixelLimit(J3DShape* shape) {
    const auto* material = shape->getMaterial();
    const char* name = material != NULL ? material->mMaterialName : NULL;
    if (name == NULL)
        return 0.0f;
    if (std::strcmp(name, "wl_body_m") == 0)
        return 1.75f;  // The wolf's head contour is part of its body mesh.
    // The six body resources also carry some hands, ears and equipment.
    // Keep their original lists, together with the Zora face mask.
    static constexpr const char* bodyMaterials[] = {
        "al_upbody_m", "al_lowbody_m", "al_pants_m", "al_skirt_m", "al_inner_m",
        "al_boots_m", "al_armL_m", "al_armR_m", "al_arm_m", "al_eri_m",
        "bl_upbody_m", "bl_lowbody_m", "bl_skin_m",
        "zl_body_m", "zl_up_armor_m", "zl_low_armor_m", "zl_bootsA_m",
        "zl_bootsB_m", "zl_uroko_m", "zl_arm_m",
        "ml_body_m", "ml_armor_m", "ml_arm_m", "ml_leg_m", "ml_boots_m",
        "blS_upbody_m", "blS_lowbody_m",
    };
    for (const char* body : bodyMaterials) {
        if (std::strcmp(name, body) == 0)
            return 2.25f;
    }
    return 0.0f;
}
#endif

bool lodOwnerEligible() {
    LodPicture& p = l_lodPicture;
    const void* owner = dNativeLod::drawOwner;
    if (owner != p.owner) {
        p.owner = owner;
        p.ownerEligible = owner != NULL && !p.event && owner != p.player && owner != p.horse &&
                          owner != p.lockon && dNativeLod::drawOwnerName != fpcNm_BG_e &&
                          fopAc_IsActor(const_cast<void*>(owner));
    }
    return p.ownerEligible;
}

f32 lodColumnScale2(const Mtx m) {
    const f32 a = m[0][0] * m[0][0] + m[1][0] * m[1][0] + m[2][0] * m[2][0];
    const f32 b = m[0][1] * m[0][1] + m[1][1] * m[1][1] + m[2][1] * m[2][1];
    const f32 c = m[0][2] * m[0][2] + m[1][2] * m[1][2] + m[2][2] * m[2][2];
    return a > b ? (a > c ? a : c) : (b > c ? b : c);
}

// Where a shape of i_model lies for the picture: the radius of its bound
// (world units), the camera depth of the bound's near edge and the scale
// that turns its model units into world units. Skinned shapes: their boxes
// are bind-pose extents in the model's space, which the base matrix and
// scale place in the world; the root joint's animated offset widens the
// bound. False for shapes whose size is not known (billboards face the
// camera, empty boxes).
struct LodModelPlace {
    Mtx base;
    f32 baseScale2;
    f32 rootOffset;
};
void lodModelPlace(J3DModel* i_model, LodModelPlace& o_place) {
    MTXCopy(i_model->getBaseTRMtx(), o_place.base);
    const Vec& baseScale = *i_model->getBaseScale();
    for (int r = 0; r < 3; r++) {
        o_place.base[r][0] *= baseScale.x;
        o_place.base[r][1] *= baseScale.y;
        o_place.base[r][2] *= baseScale.z;
    }
    o_place.baseScale2 = lodColumnScale2(o_place.base);
    MtxP root = i_model->getAnmMtx(0);
    const f32 rx = root[0][3] - o_place.base[0][3], ry = root[1][3] - o_place.base[1][3],
              rz = root[2][3] - o_place.base[2][3];
    o_place.rootOffset = std::sqrt(rx * rx + ry * ry + rz * rz);
}
bool lodShapeBound(J3DModel* i_model, J3DModelData* data, J3DShape* shape, LodModelPlace& place, MtxP view,
                   f32& o_radius, f32& o_depth, f32& o_scale, bool radial = false, f32* boxDepth = nullptr) {
    const Vec& mn = *shape->getMin();
    const Vec& mx = *shape->getMax();
    const f32 dx = mx.x - mn.x, dy = mx.y - mn.y, dz = mx.z - mn.z;
    const f32 half = 0.5f * std::sqrt(dx * dx + dy * dy + dz * dz);
    if (!(half > 0.0f) || !(half < 1.0e7f)) {
        return false;
    }
    const Vec center = {(mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f, (mn.z + mx.z) * 0.5f};
    J3DShapeMtx* shapeMtx = shape->getShapeMtx(0);
    const u32 type = shapeMtx->getType();
    MtxP at;
    f32 slack = 0.0f;
    if (shape->getMtxGroupNum() == 1 && (type == 'SMTX' || type == 'SMCV')) {
        const u16 drw = shapeMtx->getUseMtxIndex(0);
        if (drw < data->getDrawMtxNum() && data->getDrawMtxFlag(drw) == 0 &&
            data->getDrawMtxIndex(drw) < data->getJointNum())
        {
            // One joint: the box is the part's extent in that joint's space.
            at = i_model->getAnmMtx(data->getDrawMtxIndex(drw));
            o_scale = std::sqrt(lodColumnScale2(at));
            o_radius = half * o_scale;
        } else {
            at = place.base;
            o_scale = std::sqrt(place.baseScale2);
            o_radius = 1.5f * half * o_scale;
            slack = place.rootOffset;
        }
    } else if (type == 'SMML' || type == 'SMMC' || type == 'SMTX' || type == 'SMCV') {
        at = place.base;
        o_scale = std::sqrt(place.baseScale2);
        o_radius = 1.5f * half * o_scale;
        slack = place.rootOffset;
    } else {
        return false;
    }
    const f32 wx = at[0][0] * center.x + at[0][1] * center.y + at[0][2] * center.z + at[0][3];
    const f32 wy = at[1][0] * center.x + at[1][1] * center.y + at[1][2] * center.z + at[1][3];
    const f32 wz = at[2][0] * center.x + at[2][1] * center.y + at[2][2] * center.z + at[2][3];
    const f32 z = view[2][0] * wx + view[2][1] * wy + view[2][2] * wz + view[2][3];
    if (radial) {
        const f32 x = view[0][0] * wx + view[0][1] * wy + view[0][2] * wz + view[0][3];
        const f32 y = view[1][0] * wx + view[1][1] * wy + view[1][2] * wz + view[1][3];
        o_depth = std::sqrt(x*x + y*y + z*z) - o_radius - slack;
    } else {
        o_depth = -z - o_radius - slack;
    }
    if (boxDepth != nullptr) {
        // Project the authored box along the direction the camera actually
        // looks. Preserve the animated shape's expansion and root slack.
        const f32 halfExtents[] = {dx * 0.5f, dy * 0.5f, dz * 0.5f};
        f32 reach = 0.0f;
        for (unsigned k = 0; k < 3; ++k) {
            const f32 alongView = view[2][0] * at[0][k] + view[2][1] * at[1][k] + view[2][2] * at[2][k];
            reach += std::fabs(alongView) * halfExtents[k];
        }
        *boxDepth = -z - (slack > 0.0f || at == place.base ? 1.5f : 1.0f) * reach - slack;
    }
    return true;
}

// Hides the visible shapes of i_model that project under the parts threshold;
// returns how many, their indices in o_hidden.
int lodHideParts(J3DModel* i_model, u16* o_hidden, int i_capacity) {
    const dNativeLod::Config& cfg = dNativeLod::config();
    if (cfg.partPixels <= 0.0f || dNativeLod::drawOwnerName == fpcNm_BG_e) {
        return 0;
    }
    J3DModelData* data = i_model->getModelData();
    const u16 shapeNum = data->getShapeNum();
    if (shapeNum == 0 || shapeNum > i_capacity || data->getJointNum() == 0) {
        return 0;
    }
    const bool eligible = i_model->getMtxCalcMode() == 0 && lodOwnerEligible();
    const bool fadeParts = dusk::native::features::on(dusk::native::features::Id::fade) && cfg.actorFade > 0.f;
    MtxP view = j3dSys.getViewMtx();
    const f32 unitPixels = l_lodPicture.unitPixels;
    LodModelPlace place;
    if (eligible) lodModelPlace(i_model, place);
    int hidden = 0;
    for (u16 i = 0; i < shapeNum; i++) {
        // Actor and room models own separate shape packets. Reuse their detail
        // opacity byte so every GX route receives the same per-instance value.
        J3DShapePacket* packet = i_model->getShapePacket(i);
        if (packet->mRoomDetail != J3DShapePacket::originalRoomDetail) continue;
        const unsigned previous = packet->mRoomOpacity;
        packet->mRoomOpacity = 255;
        if (!eligible) continue;
        J3DShape* shape = data->getShapeNodePointer(i);
        if (shape == NULL || shape->checkFlag(J3DShpFlag_Visible) || shape->checkFlag(J3DShpFlag_NoMtx) ||
            shape->getMtxGroupNum() == 0)
        {
            continue;
        }
        f32 radius, depth, scale;
        if (!lodShapeBound(i_model, data, shape, place, view, radius, depth, scale, fadeParts)) {
            continue;
        }
        if (fadeParts && radius > 0.f && depth > 1.f) {
            const float limit = radius * unitPixels / cfg.partPixels;
            const unsigned opacity = unsigned(255.f * dNativeLod::fadeRamp(depth, limit, cfg.actorFade) + .5f);
            packet->mRoomOpacity = u8(dNativeLod::fadeWithHysteresis(opacity, previous));
        }
        if (fadeParts ? packet->mRoomOpacity == 0 : dNativeLod::partTooSmall(radius, depth, unitPixels, cfg.partPixels)) {
            shape->hide();
            o_hidden[hidden++] = i;
            dNativeLod::census.partShapes++;
            dNativeLod::census.partGroups += shape->getMtxGroupNum();
        }
    }
    return hidden;
}

#if !defined(DUSK_PICA_GAME_DRAW)
// Census of rule "levels": the indices of a shape with levels as entered,
// and what its coarsest level within 0.75, 1.5 and 3 pixels would save (the
// limit's own choice, no hysteresis), for the log's "levels" line.
unsigned lodSavedIndices(const dusk::native::model_lod::Shape& lod, unsigned level) {
    unsigned saved = 0;
    for (unsigned g = 0; level != 0 && g < lod.groups; g++) {
        for (unsigned b = 0; b < lod.group[g].batches; b++) {
            const dusk::native::model_lod::Batch& batch = lod.group[g].batch[b];
            if (batch.count[level - 1] != 0 && batch.count[level - 1] < batch.fullIndices) {
                saved += batch.fullIndices - batch.count[level - 1];
            }
        }
    }
    return saved;
}
void lodCountLevels(const dusk::native::model_lod::Shape& lod, f32 unitPixels, int owner) {
    static const f32 limits[3] = {0.75f, 1.5f, 3.0f};
    unsigned full = 0;
    for (unsigned g = 0; g < lod.groups; g++) {
        for (unsigned b = 0; b < lod.group[g].batches; b++) {
            full += lod.group[g].batch[b].fullIndices;
        }
    }
    dNativeLod::census.levelIndices[owner] += full;
    for (int l = 0; l < 3; l++) {
        const unsigned level = dNativeLod::chooseLevel(lod.error.data(), lod.levels, unitPixels, limits[l], lod.levels);
        dNativeLod::census.levelSaved[owner][l] += lodSavedIndices(lod, level);
    }
}

// Rules "levels" and "shadowlevels" (d_native_lod.h): the shape packets of
// an entered model get the shape's levels and the level for the scene. The
// painter uses them for this draw phase only (J3DPacket.cpp), so a model
// entered another way, or not this time, is drawn whole.
void lodChooseLevels(J3DModel* i_model) {
    namespace features = dusk::native::features;
    namespace model_lod = dusk::native::model_lod;
    const bool scene = features::on(features::Id::modelLod), shadow = features::on(features::Id::shadowLod);
    if (!scene && !shadow) {
        return;
    }
    J3DModelData* data = i_model->getModelData();
    const model_lod::Model* levels = model_lod::find(data);
    if (levels == NULL || levels->shapes != data->getShapeNum() || data->getJointNum() == 0) {
        return;
    }
    const dNativeLod::Config& cfg = dNativeLod::config();
    const LodPicture& p = l_lodPicture;
    const void* owner = dNativeLod::drawOwner;
    const bool demo = owner != NULL && p.event && dNativeLod::drawOwnerName == fpcNm_DEMO00_e;
    const bool mirrorLink = features::mirrorChamber && !p.event && owner != NULL && owner == p.player;
    const bool mirrorChain = features::mirrorChamber && !p.event && dNativeLod::drawOwnerName == fpcNm_Obj_MirrorChain_e;
    const bool mirrorMesh = mirrorChain && features::on(features::More::mirrorLod);
    const auto* link = owner != NULL && owner == p.player && dNativeLod::drawOwnerName == fpcNm_ALINK_e
                           ? static_cast<const daAlink_c*>(owner) : NULL;
    const bool linkBody = features::on(features::More::linkBodyLod) && link != NULL &&
                          (!p.event || link->isPlayingSumou()) && link->isShadowProfileBody(i_model);
    const bool beastBody = features::mirrorChamber && features::on(features::More::beastBodyLod) &&
                          dNativeLod::drawOwnerName == fpcNm_E_S1_e && owner != NULL && owner != p.lockon &&
                          !p.event && levels->shapes == 2;
    const float limit = demo ? cfg.demoLevelPixels : cfg.levelPixels * (mirrorChain ? 2.0f : 1.0f);
    const bool eligible = scene && limit > 0.0f && i_model->getMtxCalcMode() == 0 && (owner != p.player || mirrorLink) &&
                          (dNativeLod::drawOwnerName == fpcNm_BG_e ||
                           (owner != NULL && (demo || !p.event) && fopAc_IsActor(const_cast<void*>(owner))));
    MtxP view = j3dSys.getViewMtx();
    LodModelPlace place;
    lodModelPlace(i_model, place);
    model_lod::Counters& counted = model_lod::counters();
    // Census: room models, ordinary actors, Link or an actor during an event.
    const int censusOwner = dNativeLod::drawOwnerName == fpcNm_BG_e ? 0 : eligible && !demo ? 1 : 2;
    for (u16 i = 0; i < levels->shapes; i++) {
        J3DShapePacket* packet = i_model->getShapePacket(i);
        const model_lod::Shape& lod = levels->shape[i];
        J3DShape* shape = data->getShapeNodePointer(i);
        if (lod.levels == 0 || shape == NULL || shape->checkFlag(J3DShpFlag_Visible)) {
            continue;
        }
        packet->mNativeLodShape = &lod;
        packet->mNativeLodPhase = dNativeLod::drawPhase;
        unsigned level = 0;
        const bool mirrorPart = mirrorMesh && i == 0 && !lod.protectedRim && lod.error[0] > 0.0f && lod.error[0] <= 18.0f;
        const unsigned previous = packet->mNativeLod;
        const unsigned previousOriginal = previous & (model_lod::mirrorSceneOnly | model_lod::linkBodySelection)
                                              ? (previous >> 4) & 3u : previous;
        f32 radius, depth, scale, boxDepth = 0.0f;
        const float bodyLimit = linkBody && scene && i_model->getMtxCalcMode() == 0 && !lod.foliage && !lod.protectedRim
                                    ? linkBodyPixelLimit(shape) : 0.0f;
        const bool measured = (eligible || cfg.census || bodyLimit > 0.0f) &&
            lodShapeBound(i_model, data, shape, place, view, radius, depth, scale, false,
                          mirrorPart ? &boxDepth : nullptr);
        const bool bound = measured && depth > 1.0f;
        if (eligible && bound) {
            level = dNativeLod::chooseLevel(lod.error.data(), lod.levels, scale * p.unitPixels / depth,
                                            limit, previousOriginal);
            // s2.bmd shape 0 is the alpha-tested marks. Leave it, the locked
            // target and enemies near the camera on the ordinary detail rules.
            if (beastBody && i == 1 && depth > 650.0f && level == 0 &&
                dNativeLod::chooseLevel(lod.error.data(), 1, scale * p.unitPixels / depth, 3.0f, previousOriginal))
                level = 1;
        }
        unsigned selection = level;
        if (eligible && measured && mirrorPart) {
            ++mirrorMeshCandidates;
            // The first reduction keeps the joints and material seams. Use
            // the original when its projected error becomes visible close up.
            if (level == 0 && boxDepth > 1.0f &&
                dNativeLod::chooseLevel(lod.error.data(), 1, scale * p.unitPixels / boxDepth,
                                       3.5f, (previous & model_lod::mirrorSceneOnly) != 0)) {
                selection = model_lod::mirrorSceneOnly | (level << 4) | 1;
                level = 1;
                ++mirrorMeshSelected;
            }
        }
        if (bodyLimit > 0.0f && bound) {
            ++linkBodyCandidates;
            // Close to the camera a whole model unit spans more than a
            // pixel. Keep the normal body there, and on invalid bounds.
            if (depth > scale * p.unitPixels) {
                const unsigned previousBody = previous & model_lod::linkBodySelection ? previous & 15u : level;
                const unsigned bodyLevel = dNativeLod::chooseLevel(lod.error.data(), lod.levels,
                    scale * p.unitPixels / depth, bodyLimit, u8(previousBody));
                if (bodyLevel > level) {
                    selection = model_lod::linkBodySelection | (level << 4) | bodyLevel;
                    level = bodyLevel;
                    ++linkBodySelected;
                }
            }
        }
        if (cfg.census && bound) {
            lodCountLevels(lod, scale * p.unitPixels / depth, censusOwner);
        }
        packet->mNativeLod = u8(selection);
        counted.shapesSeen++;
        counted.shapesReduced += level != 0;
        counted.levelChoices[level]++;
    }
}
#endif
void lodCountEntered(J3DModel* i_model, bool i_tiny) {
    J3DModelData* data = i_model->getModelData();
    unsigned shapes = 0, groups = 0;
    for (u16 i = 0; i < data->getShapeNum(); i++) {
        J3DShape* shape = data->getShapeNodePointer(i);
        if (shape != NULL && !shape->checkFlag(J3DShpFlag_Visible)) {
            shapes++;
            groups += shape->getMtxGroupNum();
        }
    }
    if (i_tiny) {
        dNativeLod::census.actorGroups += groups;
        return;
    }
    dNativeLod::census.shapes += shapes;
    dNativeLod::census.groups += groups;
    const short name = dNativeLod::drawOwnerName;
    if (name >= 0 && name < 800) {
        dNativeLod::census.groupsByProc[name] += groups;
    }
}
}  // namespace

static bool mDoExt_entry(J3DModel* i_model) {
#if defined(DUSK_PICA_GAME_DRAW)
    i_model->mNativeShadowSlot &= ~dusk::pica::shadowOnly;
#endif
    if (dNativeLod::drawOwnerTiny) {
        // Rule "actor": the draw method of a tiny actor runs, its models
        // are not entered.
        if (dNativeLod::config().census) {
            lodCountEntered(i_model, true);
        }
        return false;
    }
    u16 hidden[128];
    const int count = lodHideParts(i_model, hidden, 128);
#if !defined(DUSK_PICA_GAME_DRAW)
    lodChooseLevels(i_model);
#endif
    if (dNativeLod::config().census) {
        lodCountEntered(i_model, false);
    }
    // Rule "fade": a model drawn with an opacity under 255 goes to the
    // translucent list of the list it was meant for, whose packets are drawn
    // back to front after every opaque list, the water and the shadows: it
    // blends over what lies behind it, and its depth (kept, so its own faces
    // hide each other) cuts nothing drawn later behind it.
    const unsigned fade = dNativeLod::drawOwnerFade == 255 && i_model->mNativeFade == 255 ?
                              255u : dNativeLod::fadeWithHysteresis(dNativeLod::drawOwnerFade, i_model->mNativeFade);
    i_model->mNativeFade = u8(fade);
    if (dNativeLod::drawOwnerName == fpcNm_NPC_ZRA_e && lodOwnerEligible() &&
        dusk::native::features::on(dusk::native::features::Id::modelLod)) {
        // The original Zora is 230 units tall. Use the near side of its
        // 330-unit bounding sphere, including the actor's model scale.
        const auto base = i_model->getBaseTRMtx();
        const auto& viewZ = j3dSys.getViewMtx()[2];
        const float depth = -(viewZ[0]*base[0][3] + viewZ[1]*base[1][3] + viewZ[2]*base[2][3] + viewZ[3]);
        const Vec& scale = *i_model->getBaseScale();
        const float size = std::sqrt(lodColumnScale2(base)) *
                           std::max({std::abs(scale.x), std::abs(scale.y), std::abs(scale.z)});
        const float edge = depth - 330.0f * size;
        const float threshold = i_model->mNativeFarSheen ? 26.0f : 22.0f;
        i_model->mNativeFarSheen = size > 0 && edge * threshold > 230.0f * size * l_lodPicture.unitPixels;
    } else {
        i_model->mNativeFarSheen = false;
    }
    i_model->mNativeFadePhase = dNativeLod::drawPhase;
    if (fade != 255) {
        dNativeLod::census.fadedModels++;
        J3DDrawBuffer* const opaque = j3dSys.getDrawBuffer(0);
        j3dSys.setDrawBuffer(j3dSys.getDrawBuffer(1), 0);
        i_model->entry();
        j3dSys.setDrawBuffer(opaque, 0);
    } else {
        i_model->entry();
    }
    J3DModelData* data = i_model->getModelData();
    for (int i = 0; i < count; i++) {
        data->getShapeNodePointer(hidden[i])->show();
    }
    return true;
}

#if defined(DUSK_PICA_GAME_DRAW)
void mDoExt_nativeLinesReport();
#if defined(DUSK_GAME_DIAGNOSTICS)
// A/B "perpiece" (dev_console.cpp), set between pictures: the actors' own
// code for every piece, a light setup and an entry each.
bool mDoExt_nativePerPiece;
#endif
#endif
// Instance batches (m_Do_ext.h mDoExt_nativeInstancesUpdateDL and the 3D line
// runs of mDoExt_3DlineMat1_c::nativeDrawRun; the J3D side is
// JSystem/J3DGraphBase/J3DNativeInstances.h). Game thread only.
namespace {
// sdmc:/3ds/zeldatp/batch-instances.txt, read once: "0" off (the original
// per-model code and one strip per line material), "v" verify (every model of
// a batch also gets its light and differed list as the original code gives
// them, and those lists are compared with the carrier's; the native build has
// no lists and compares what each light setup leaves in the materials),
// anything else or no file: on. Native play builds: on, without the switch.
#if defined(DUSK_PICA_GAME_DRAW) && !defined(DUSK_GAME_DIAGNOSTICS)
constexpr int nativeInstancesMode() { return 1; }
#else
int nativeInstancesMode() {
    static const int mode = [] {
        int value = 1;
        if (FILE* file = std::fopen("sdmc:/3ds/zeldatp/batch-instances.txt", "rb")) {
            char text[8] = {};
            (void)std::fread(text, 1, sizeof(text) - 1, file);
            std::fclose(file);
            value = text[0] == '0' ? 0 : (text[0] == 'v' || text[0] == 'V') ? 2 : 1;
        }
        OSReport("Native instance batches: %s (SD switch batch-instances.txt: 0 off, v verify)\n",
                 value == 0 ? "off" : value == 2 ? "verify" : "on");
        return value;
    }();
#if defined(DUSK_PICA_GAME_DRAW)
    if (mDoExt_nativePerPiece) {
        return 0;
    }
#endif
    return mode;
}
#endif

struct NativeInstanceCounts {
    unsigned pictures, batches, models, refused, verified, differed, lineRuns, lineMaterials;
    const char* refusal;
};
NativeInstanceCounts l_nativeInstances;

bool nativeMaterialAnimated(const J3DMaterialAnm* anm) {
    if (anm == NULL) {
        return false;
    }
    if (anm->hasMaterialAnimation()) {
        return true;
    }
    for (int i = 0; i < 8; i++) {
        if (anm->getTexNoAnm(i).getAnmFlag()) {
            return true;
        }
    }
    return false;
}

const char* nativeInstancesRefusal(J3DModel* const* models, int count, dKy_tevstr_c* tevStr) {
    if (count < 2 || count > J3DNativeInstances::maxModels) {
        return "count";
    }
    // dKy_setLight_nowroom_actor scales the room lights by the move ratio on
    // every call for these types: per-model calls compound, one call would not.
    if (tevStr == NULL || tevStr->Type == 9 || tevStr->Type == 10) {
        return "light type";
    }
    // The parts rule decides model by model.
    if (dNativeLod::config().partPixels > 0.0f) {
        return "lod parts";
    }
    // The models of a fading owner go to the translucent list, sorted each at
    // its own depth (mDoExt_entry).
    if (dNativeLod::drawOwnerFade != 255) {
        return "fade";
    }
    if (models[0] == NULL) {
        return "model";
    }
    J3DModelData* data = models[0]->getModelData();
    if (data == NULL || data->getShapeNum() == 0 || data->getMaterialNum() == 0) {
        return "model";
    }
    for (int i = 0; i < count; i++) {
        J3DModel* model = models[i];
        if (model == NULL || model->getModelData() != data) {
            return "model";
        }
        if (model->checkFlag(J3DMdlFlag_SkinPosCpu | J3DMdlFlag_SkinNrmCpu | J3DMdlFlag_EnableLOD) ||
            model->getMtxCalcMode() == 2) {
            return "model flags";
        }
        // Arrays the CPU rewrites per model, or a calc callback (it could
        // read what the other models' code changed in between).
        if (model->mDeformData != NULL || model->mSkinDeform != NULL || model->mVtxColorCalc != NULL ||
            model->mUnkCalc1 != NULL || model->mUnkCalc2 != NULL || model->mCalcCallBack != NULL) {
            return "model calc";
        }
        for (int k = 0; k < i; k++) {
            if (models[k] == model) {
                return "model twice";
            }
        }
    }
    for (u16 i = 0; i < data->getMaterialNum(); i++) {
        J3DMaterial* material = data->getMaterialNodePointer(i);
        // dRes_info_c gives every material of a loaded model an empty
        // J3DMaterialAnm (all tracks off): its calc changes nothing, so only a
        // track that is on refuses the batch.
        if (nativeMaterialAnimated(material->getMaterialAnm())) {
            return "material animation";
        }
        // The batch is drawn where the last model's entry is, which is where
        // the original draws them all only in lists that keep a model's
        // entries together in reverse order (by material, or unsorted).
        const int sort = j3dSys.getDrawBuffer(material->isDrawModeOpaTexEdge() == FALSE)->getSortMode();
        if (sort != J3DDrawBufSortMode_Mat && sort != J3DDrawBufSortMode_MatAnm && sort != J3DDrawBufSortMode_Non) {
            return "draw list";
        }
    }
    for (u16 i = 0; i < data->getShapeNum(); i++) {
        if (const char* why = J3DNativeInstancesShapeRefusal(data->getShapeNodePointer(i))) {
            return why;
        }
    }
    return NULL;
}

#if defined(DUSK_PICA_GAME_DRAW)
// Verify: all that setLightTevColorType_MAJI leaves in the materials of
// `data`. The painter shows the whole set with the values of the carrier's
// entry (J3DNativeValues.h), so one call draws as one per model when no later
// call of the set changes this.
u32 nativeLightState(J3DModelData* data) {
    u32 hash = 2166136261u;
    const auto add = [&hash](const void* p, size_t size) {
        for (const u8* at = static_cast<const u8*>(p); at != NULL && size != 0; at++, size--) {
            hash = (hash ^ *at) * 16777619u;
        }
    };
    for (u16 i = 0; i < data->getMaterialNum(); i++) {
        J3DMaterial* material = data->getMaterialNodePointer(i);
        add(material->getColorBlock()->getAmbColor(0), sizeof(J3DGXColor));
        add(material->getTevColor(0), sizeof(J3DGXColorS10));
        add(material->getTevKColor(0), sizeof(J3DGXColor));
        add(material->getTevKColor(1), sizeof(J3DGXColor));
        for (u32 n = 0; n < 8; n++) {
            J3DLightObj* light = material->getColorBlock()->getLight(n);
            add(light != NULL ? light->getLightInfo() : NULL, sizeof(J3DLightInfo));
        }
        add(material->getFog() != NULL ? material->getFog()->getFogInfo() : NULL, sizeof(J3DFogInfo));
    }
    return hash;
}
#else
// Verify: the differed lists of `model` (made as the original code makes
// them) are the bytes the carrier's give every model of the batch.
bool nativeSameDifferedLists(J3DModel* model, J3DModel* carrier) {
    J3DModelData* data = carrier->getModelData();
    for (u16 i = 0; i < data->getShapeNum(); i++) {
        J3DDisplayListObj* a = model->getShapePacket(i)->getDisplayListObj();
        J3DDisplayListObj* b = carrier->getShapePacket(i)->getDisplayListObj();
        if ((a == NULL) != (b == NULL)) {
            return false;
        }
        if (a != NULL && (a->getDisplayListSize() != b->getDisplayListSize() ||
                          std::memcmp(a->getDisplayList(0), b->getDisplayList(0), a->getDisplayListSize()) != 0)) {
            return false;
        }
    }
    return true;
}
#endif

// Every draw phase: a new picture for the J3D side, and its report when due.
void nativeInstancesPicture() {
    J3DNativeInstancesBeginPicture();
#if defined(DUSK_PICA_GAME_DRAW)
    j3dNativeValues.begin();
#endif
    NativeInstanceCounts& c = l_nativeInstances;
    if (!dNativeLod::reportDue(c.pictures)) {
        return;
    }
#if defined(DUSK_PICA_GAME_DRAW)
    mDoExt_nativeLinesReport();
    // J3DNativeValues.h. Without room a model shows the values of another.
    static u32 valuesKept, valuesFull;
    if (const J3DNativeValueStore& v = j3dNativeValues; v.kept != valuesKept || v.full != valuesFull) {
        OSReport("Native material values, last %u pictures, per picture: kept %.1f, without room %.1f; fullest picture "
                 "%u of %u bytes\n",
                 c.pictures, f32(v.kept - valuesKept) / c.pictures, f32(v.full - valuesFull) / c.pictures, v.most,
                 u32(J3DNativeValueStore::capacity));
        valuesKept = v.kept;
        valuesFull = v.full;
    }
#else
    if (mirrorMeshCandidates != 0) {
        OSReport("Native Mirror scene mesh: %u eligible, %u lower meshes chosen\n",
                 mirrorMeshCandidates, mirrorMeshSelected);
        mirrorMeshCandidates = mirrorMeshSelected = 0;
    }
    if (linkBodyCandidates != 0) {
        OSReport("Native Link body LOD: %u shapes eligible, %u lower meshes chosen\n",
                 linkBodyCandidates, linkBodySelected);
        linkBodyCandidates = linkBodySelected = 0;
    }
#endif
    if (nativeInstancesMode() != 0) {
        J3DNativeInstanceStats& s = J3DNativeInstancesStats();
        const f32 n = 1.0f / c.pictures;
#if defined(DUSK_PICA_GAME_DRAW)
        OSReport("Native instance batches, last %u pictures, per picture: batches %.1f of %.1f models, drawn %.1f "
                 "models in %.1f records, one by one %.1f (last: %s); refused %.1f (last: %s); verify light setups %u "
                 "differed %u\n",
                 c.pictures, c.batches * n, c.models * n, s.instances * n, s.draws * n, s.alone * n,
                 s.why != NULL ? s.why : "-", c.refused * n, c.refusal != NULL ? c.refusal : "-", c.verified,
                 c.differed);
#else
        u32 lists = 0, bytes = 0, capacity = 0;
        J3DNativeInstancesStore(lists, bytes, capacity);
        OSReport("Native instance batches, last %u pictures, per picture: batches %.1f of %.1f models, drawn %.1f "
                 "models in %.1f draws (%.1f draws saved), one by one %.1f (last: %s); refused %.1f (last: %s); "
                 "lists made %u kept %u, %u/%u bytes, store emptied %u\n",
                 c.pictures, c.batches * n, c.models * n, s.instances * n, s.draws * n,
                 (s.instances - s.draws) * n, s.alone * n, s.why != NULL ? s.why : "-", c.refused * n,
                 c.refusal != NULL ? c.refusal : "-", s.listsMade, lists, bytes, capacity, s.recycled);
        // A second line: OSReport cuts one line at its buffer size.
        OSReport("Native instance batches, per picture: 3D line runs %.1f of %.1f materials (%.1f draws saved); "
                 "verify models %u differed %u\n",
                 c.lineRuns * n, c.lineMaterials * n, (c.lineMaterials - c.lineRuns) * n, c.verified,
                 c.differed);
#endif
    }
    J3DNativeInstanceStats& s = J3DNativeInstancesStats();
    s.draws = s.instances = s.alone = s.listsMade = s.recycled = 0;
    c = NativeInstanceCounts{};
}
}  // namespace

#if defined(DUSK_PICA_GAME_DRAW)
void mDoExt_prepareNativeInstances() {
    // First use otherwise occurs during a batch or the first periodic
    // report. Keep nativeInstancesMode as the sole owner of the SD option.
    (void)nativeInstancesMode();
}
#if defined(DUSK_GAME_DIAGNOSTICS)
// The painter's counts since the last call, for that A/B's blocks.
void mDoExt_nativeInstancesTake(unsigned& records, unsigned& pieces, unsigned& alone) {
    u32(&block)[3] = J3DNativeInstancesStats().block;
    records = block[0];
    pieces = block[1];
    alone = block[2];
    block[0] = block[1] = block[2] = 0;
}
// A/B "sharedvalues", from the next draw phase on: B paints every model with
// the values the last one of its data left (J3DNativeValues.h).
void mDoExt_nativeSharedValues(bool shared) {
    j3dNativeValues.off = shared;
}
void mDoExt_nativeValuesCount(unsigned& kept, unsigned& full, unsigned& most) {
    kept = j3dNativeValues.kept;
    full = j3dNativeValues.full;
    most = j3dNativeValues.most;
}
#endif
#endif

bool mDoExt_nativeInstancesUpdateDL(J3DModel* const* models, int count, dKy_tevstr_c* tevStr,
                                    J3DNativeInstances* batch) {
    const int mode = nativeInstancesMode();
    const char* why = mode == 0 ? "off" : nativeInstancesRefusal(models, count, tevStr);
    if (why == NULL) {
        batch->models = models;
        batch->count = u16(count);
        if (!J3DNativeInstancesRegister(models[count - 1], batch)) {
            why = "carriers";
        }
    }
    if (why != NULL) {
        if (mode != 0) {
            l_nativeInstances.refused++;
            l_nativeInstances.refusal = why;
        }
        return false;
    }
    J3DModel* carrier = models[count - 1];
    J3DModelData* data = carrier->getModelData();
#if defined(DUSK_PICA_GAME_DRAW)
    u32 lit = 0;
    for (int i = 0; i < count; i++) {
        if (mode == 2) {
            // As the original code, a light setup for every model.
            g_env_light.setLightTevColorType_MAJI(models[i], tevStr);
            const u32 state = nativeLightState(data);
            if (i == 0) {
                lit = state;
            } else {
                l_nativeInstances.verified++;
                l_nativeInstances.differed += state != lit;
            }
        }
        if (i != count - 1) {
            models[i]->calc();
            // Entered opaque, as far as the fade's hysteresis goes (mDoExt_entry).
            models[i]->mNativeFade = 255;
        }
    }
    if (mode != 2) {
        g_env_light.setLightTevColorType_MAJI(carrier, tevStr);
    }
    mDoExt_modelUpdateDL(carrier);
#else
    // mDoExt_modelUpdateDL's branch: diff() writes the differed lists.
    const bool differed = data->getMaterialNodePointer(0)->getSharedDisplayListObj() != NULL && !data->isLocked();
    for (int i = 0; i < count - 1; i++) {
        J3DModel* model = models[i];
        if (mode == 2) {
            // The original code for this model but its entry (and viewCalc,
            // which only the entered packets read).
            g_env_light.setLightTevColorType_MAJI(model, tevStr);
            model->calc();
            if (differed) {
                model->calcMaterial();
                model->diff();
            }
        } else {
            model->calc();
        }
    }
    g_env_light.setLightTevColorType_MAJI(carrier, tevStr);
    mDoExt_modelUpdateDL(carrier);
    if (mode == 2 && differed) {
        for (int i = 0; i < count - 1; i++) {
            l_nativeInstances.verified++;
            if (!nativeSameDifferedLists(models[i], carrier)) {
                l_nativeInstances.differed++;
            }
        }
    }
#endif
    l_nativeInstances.batches++;
    l_nativeInstances.models += count;
    return true;
}

void dNativeLod::beginDrawPhase() {
    nativeInstancesPicture();
    LodPicture& p = l_lodPicture;
    p.picture++;
    p.unitPixels = dNativeLod::pixelsPerUnit(mDoLib_clipper::getFovyRate());
    p.event = dComIfGp_event_runCheck() != FALSE;
    p.player = dComIfGp_getPlayer(0);
    p.horse = dComIfGp_getHorseActor();
    p.lockon = dComIfGp_getAttention() != NULL ? dComIfGp_getAttention()->LockonTarget(0) : NULL;
    p.owner = reinterpret_cast<const void*>(1);  // no process has this address
    p.ownerEligible = false;
    dNativeLod::drawPhase++;
    dNativeLod::unitPixels = p.unitPixels;
    dNativeLod::nearer = 1.0f / dNativeLod::viewZoom(dNativeLod::config(), p.unitPixels);

    const dNativeLod::Config& cfg = dNativeLod::config();
    if (!cfg.census) {
        return;
    }
    dNativeLod::Census& c = dNativeLod::census;
    c.eventPictures += p.event;
    if (!dNativeLod::reportDue(c.pictures)) {
        return;
    }
    const f32 n = 1.0f / c.pictures;
    const unsigned skinDone = J3DModel::sNativeEnvelopeCount[0];
    const unsigned skinDeferred = J3DModel::sNativeEnvelopeCount[1];
    const unsigned skinLate = J3DModel::sNativeEnvelopeCount[2];
    OSReport("Native LOD, last %u pictures, per picture: entered shapes %.1f groups %.1f; parts rule "
             "left out shapes %.1f groups %.1f; actor rule %.1f actors groups %.1f; other casters' model "
             "shadows %.1f, %.1f made blobs; grass/flowers tested %.1f thinned %.1f; skin matrices made "
             "%.1f deferred %.1f (%.1f of them at draw); event pictures %u\n",
             c.pictures, c.shapes * n, c.groups * n, c.partShapes * n, c.partGroups * n, c.actors * n,
             c.actorGroups * n,
             (c.shadowKept + c.shadowBlobs) * n, c.shadowBlobs * n, c.foliageTested * n,
             c.foliageHidden * n, skinDone * n, skinDeferred * n, skinLate * n, c.eventPictures);
    OSReport("Native LOD bg rule, per picture: room shapes tested %.1f, left out by size %.1f (%.1f of them not by the "
             "other measure, depth or distance); far plane: actors faded %.2f, left out %.2f\n",
             c.bgTested * n, c.bgHidden * n, c.bgOtherMeasure * n, c.farFaded * n, c.farHidden * n);
#if !defined(DUSK_PICA_GAME_DRAW)
    OSReport("Native LOD levels, per picture: indices of shapes with levels room %.0f actors %.0f Link/event %.0f; "
             "saved at 0.75/1.5/3 px: room %.0f/%.0f/%.0f actors %.0f/%.0f/%.0f Link/event %.0f/%.0f/%.0f\n",
             c.levelIndices[0] * n, c.levelIndices[1] * n, c.levelIndices[2] * n, c.levelSaved[0][0] * n,
             c.levelSaved[0][1] * n, c.levelSaved[0][2] * n, c.levelSaved[1][0] * n, c.levelSaved[1][1] * n,
             c.levelSaved[1][2] * n, c.levelSaved[2][0] * n, c.levelSaved[2][1] * n, c.levelSaved[2][2] * n);
#endif
    // A line of its own: OSReport cuts a line past its buffer.
    if (c.fadingActors != 0 || c.fadedModels != 0 || c.fadedShadows != 0) {
        OSReport("Native LOD fade, per picture: fading actors %.1f, models %.1f, shadows made faded blobs %.1f\n",
                 c.fadingActors * n, c.fadedModels * n, c.fadedShadows * n);
    }
    char line[256];
    int at = std::snprintf(line, sizeof(line), "Native LOD groups by process (f_pc_name.h ids):");
    for (int rank = 0; rank < 14 && at < int(sizeof(line)) - 16; rank++) {
        int best = 0;
        for (int i = 1; i < 800; i++) {
            if (c.groupsByProc[i] > c.groupsByProc[best]) {
                best = i;
            }
        }
        if (c.groupsByProc[best] == 0) {
            break;
        }
        at += std::snprintf(line + at, sizeof(line) - at, " %d=%.1f", best, c.groupsByProc[best] * n);
        c.groupsByProc[best] = 0;
    }
    OSReport("%s\n", line);
    c = dNativeLod::Census{};
#if !defined(DUSK_PICA_GAME_DRAW)
    dusk::native::model_lod::report();
#endif
    J3DModel::sNativeEnvelopeCount[0] = J3DModel::sNativeEnvelopeCount[1] =
        J3DModel::sNativeEnvelopeCount[2] = 0;
}
#else
static bool mDoExt_entry(J3DModel* i_model) {
    i_model->entry();
    return true;
}
#endif

static bool mDoExt_modelDiff(J3DModel* i_model) {
    modelMtxErrorCheck(i_model);
    i_model->calcMaterial();
    i_model->diff();
#if TARGET_PC
    if (!dusk::game_clock::is_sim_frame()) {
        return false;
    }
#endif
    return mDoExt_entry(i_model);
}

void mDoExt_modelUpdate(J3DModel* i_model) {
    modelMtxErrorCheck(i_model);

    J3DModelData* model_data = i_model->getModelData();

    if (model_data->getMaterialNodePointer(0)->getSharedDisplayListObj() != NULL &&
        !model_data->isLocked())
    {
        i_model->calc();
        mDoExt_modelDiff(i_model);
    } else {
        // J3DModel::update(): calc() and entry().
        i_model->calc();
        mDoExt_entry(i_model);
        i_model->lock();
    }

    i_model->viewCalc();
}

void mDoExt_modelUpdateDL(J3DModel* i_model) {
    modelMtxErrorCheck(i_model);

    J3DModelData* model_data = i_model->getModelData();

    if (model_data->getMaterialNodePointer(0)->getSharedDisplayListObj() != NULL &&
        !model_data->isLocked())
    {
        i_model->calc();
        mDoExt_modelDiff(i_model);
    } else {
        i_model->unlock();
        // J3DModel::update(): calc() and entry().
        i_model->calc();
        mDoExt_entry(i_model);
        i_model->lock();
    }

    i_model->viewCalc();
}

#if defined(DUSK_PICA_GAME_DRAW)
void mDoExt_modelShadowDL(J3DModel* i_model) {
    mDoExt_modelUpdateDL(i_model);
    i_model->mNativeShadowSlot |= dusk::pica::shadowOnly;
}
#endif

static bool enterModelDisplayList(J3DModel* i_model) {
#if TARGET_PC
    if (!dusk::game_clock::is_sim_frame()) {
        // FRAME INTERP NOTE: This fixes issue #355 where some lights would flicker.
        // This is likely better solved by updating J3DMaterial::needsInterpCallBack,
        // but it's unclear what exactly needs to be added.
        i_model->calcMaterial();
        i_model->diff();
        return false;
    }
#endif

    modelMtxErrorCheck(i_model);

    J3DModelData* model_data = i_model->getModelData();

    bool entered;
    if (model_data->getMaterialNodePointer(0)->getSharedDisplayListObj() != NULL &&
        !model_data->isLocked())
    {
        entered = mDoExt_modelDiff(i_model);
    } else {
        i_model->unlock();
        entered = mDoExt_entry(i_model);
        i_model->lock();
    }

    i_model->viewCalc();
    return entered;
}

void mDoExt_modelEntryDL(J3DModel* i_model) {
    enterModelDisplayList(i_model);
}

void mDoExt_btkAnmRemove(J3DModelData* i_modelData) {
    for (u16 i = 0; i < i_modelData->getMaterialNum(); i++) {
        J3DMaterialAnm* matAnm = i_modelData->getMaterialNodePointer(i)->getMaterialAnm();

        if (matAnm != NULL) {
            for (u16 j = 0; (int)j < 8; j++) {
                matAnm->setTexMtxAnm(j, NULL);
            }
        }
    }
}

void mDoExt_brkAnmRemove(J3DModelData* i_modelData) {
    for (u16 i = 0; i < i_modelData->getMaterialNum(); i++) {
        J3DMaterialAnm* matAnm = i_modelData->getMaterialNodePointer(i)->getMaterialAnm();

        if (matAnm != NULL) {
            for (u16 j = 0; (int)j < 4; j++) {
                matAnm->setTevColorAnm(j, NULL);
                matAnm->setTevKColorAnm(j, NULL);
            }
        }
    }
}

// this needs a lot of work still
static void dummy2() {
    FORCE_DONT_INLINE;
    FORCE_DONT_INLINE;
    FORCE_DONT_INLINE;
    FORCE_DONT_INLINE;
    FORCE_DONT_INLINE;
    FORCE_DONT_INLINE;
    FORCE_DONT_INLINE;
    FORCE_DONT_INLINE;
    FORCE_DONT_INLINE;
    FORCE_DONT_INLINE;
    FORCE_DONT_INLINE;
    FORCE_DONT_INLINE;
    FORCE_DONT_INLINE;
    FORCE_DONT_INLINE;

    ((J3DMaterial*)NULL)->getMaterialMode();

    J3DGXColor gxColor;
    J3DColorChan colorChan;
    J3DTexCoord texCoord;
    J3DGXColorS10 gxColorS10;
    J3DTevStageInfo tevStageInfo;
    J3DTevStage* stage_p = NULL;
    stage_p->setTevStageInfo(tevStageInfo);
    J3DTevStage tevStage;
    J3DIndTevStage indStage;
    J3DIndTevStage indTevStage;
    J3DTevOrder tevOrder;
    J3DTevSwapModeTable tevSwapModeTable;
    J3DIndTexOrder indTexOrder;

    J3DIndTexMtx* indTexMtx = JKR_NEW J3DIndTexMtx();
    J3DIndTexCoordScale* indTexCoordScale = JKR_NEW J3DIndTexCoordScale();
    J3DColorBlock* colorBlock = NULL;
    colorBlock->setColorChanNum((u8)NULL);
    colorBlock->setMatColor(0, gxColor);
    colorBlock->setColorChan(0, colorChan);
    colorBlock->setAmbColor(0, gxColor);

    J3DTexGenBlock* texGenBlock = NULL;
    texGenBlock->setTexGenNum((u32)NULL);
    texGenBlock->setTexCoord(0, NULL);

    J3DTevBlock* tevBlock = NULL;
    tevBlock->setTevStageNum((u8)0);
    tevBlock->setTevColor(0, J3DGXColorS10());
    tevBlock->setTevKColor(0, gxColor);
    tevBlock->setTevOrder(0, tevOrder);
    tevBlock->setTevKColorSel(0, (u8)0);
    tevBlock->setTevKAlphaSel(0, (u8)0);
    tevBlock->setTevSwapModeTable(0, tevSwapModeTable);
    tevBlock->setTexNo(0, (u16)0);
    tevBlock->setTevStage(0, tevStage);
    tevBlock->setIndTevStage(0, indTevStage);

    J3DIndBlock* indBlock = NULL;
    indBlock->setIndTexStageNum(0);
    indBlock->setIndTexMtx(0, *indTexMtx);
    indBlock->setIndTexCoordScale(0, *indTexCoordScale);

    J3DPEBlock* peBlock = NULL;
    J3DAlphaComp alphaComp;
    peBlock->setAlphaComp(alphaComp);
    J3DBlend blend;
    peBlock->setBlend(blend);
    J3DZMode zMode;
    peBlock->setZMode(zMode);
    u8 compLoc = 0;
    peBlock->setZCompLoc(compLoc);

    colorBlock->getColorChanNum();
    colorBlock->getMatColor(0);
    colorBlock->getColorChan(0);
    colorBlock->getAmbColor(0);

    texGenBlock->getTexGenNum();
    texGenBlock->getTexCoord(0);
    texGenBlock->getTexMtx(0);

    tevBlock->getTevStageNum();
    tevBlock->getTevColor(0);
    tevBlock->getTevKColor(0);
    tevBlock->getTevOrder(0);
    tevBlock->getTevKColorSel(0);
    tevBlock->getTevKAlphaSel(0);
    tevBlock->getTevSwapModeTable(0);
    tevBlock->getTexNo(0);
    tevBlock->getTevStage(0);
    tevBlock->getIndTevStage(0);

    indBlock = NULL;
    indBlock->getIndTexStageNum();
    indBlock->getIndTexOrder(0);
    indBlock->getIndTexMtx(0);
    indBlock->getIndTexCoordScale(0);

    indTexOrder.getMap();
    indTexOrder.getCoord();

    peBlock = NULL;
    peBlock->getFog();
    peBlock->getAlphaComp();
    peBlock->getBlend();
    peBlock->getZMode();
    peBlock->getZCompLoc();

    ((J3DMaterial*)NULL)->setMaterialAnm(NULL);
}

int mDoExt_invisibleModel::create(J3DModel* i_model, u8 param_1) {
    J3DModelData* model_data = i_model->getModelData();

    mpPackets = JKR_NEW_ARRAY(mDoExt_invJntPacket, model_data->getJointNum());
    if (mpPackets == NULL) {
        return 0;
    }

    mModel = i_model;
    mDoExt_invJntPacket* packet = mpPackets;

    for (u16 i = 0; i < model_data->getJointNum(); i++) {
        packet->setJoint(mModel, i, param_1);
        packet++;
    }

    return 1;
}

void mDoExt_invisibleModel::entryJoint(cXyz* param_0) {
    J3DModelData* modelData = mModel->getModelData();
    mDoExt_invJntPacket* packet = mpPackets;

    if (param_0 == NULL) {
        cXyz tmp;
        for (u16 i = 0; i < modelData->getJointNum(); i++) {
            MtxP anmMtx = mModel->getAnmMtx(i);
            tmp.set(anmMtx[0][3], anmMtx[1][3], anmMtx[2][3]);
            dComIfGd_entryZSortListZxlu(packet, tmp);
            packet++;
        }
    } else {
        for (u16 i = 0; i < modelData->getJointNum(); i++) {
            dComIfGd_entryZSortListZxlu(packet, *param_0);
            packet++;
        }
    }
}

void mDoExt_invisibleModel::entryDL(cXyz* param_0) {
    J3DDrawBuffer* buffer0 = j3dSys.getDrawBuffer(0);
    J3DDrawBuffer* buffer1 = j3dSys.getDrawBuffer(1);
    dComIfGd_setListZxlu();
#if defined(DUSK_TARGET_3DS)
    // The joint depth pass replays the material packet built by model entry.
    // An omitted model has no matching color pass and may have an empty list.
    if (enterModelDisplayList(mModel)) {
        entryJoint(param_0);
#if defined(DUSK_PICA_GAME_DRAW)
        dusk::pica::solidShapes.enter(mModel);
#endif
    }
#else
    mDoExt_modelEntryDL(mModel);
    entryJoint(param_0);
#endif
    j3dSys.setDrawBuffer(buffer0, 0);
    j3dSys.setDrawBuffer(buffer1, 1);
}

void mDoExt_setupShareTexture(J3DModelData* i_modelData, J3DModelData* i_shareModelData) {
    JUT_ASSERT(1547, i_modelData != NULL && i_shareModelData != NULL);
    J3DTexture* texture = i_modelData->getTexture();
    JUT_ASSERT(1549, texture != NULL);
    JUTNameTab* textureName = i_modelData->getTextureName();
    JUT_ASSERT(1551, textureName != NULL);
    J3DTexture* shareTexture = i_shareModelData->getTexture();
    JUT_ASSERT(1553, shareTexture != NULL);
    JUTNameTab* shareTextureName = i_shareModelData->getTextureName();
    JUT_ASSERT(1555, shareTextureName != NULL)

    bool bvar = false;
#if defined(DUSK_PICA_GAME_DRAW)
    // The native bank for this model was converted with the shared model's
    // images (Tools/3ds/compile_native_assets.py): its identity names each
    // (slot, shared slot) pair in this loop's order and the shared source.
    auto nativeSource = i_modelData->getNativeSource();
    const auto& nativeShare = i_shareModelData->getNativeSource();
#endif
    for (u16 i = 0; i < texture->getNum(); i++) {
        if (texture->getResTIMG(i)->imageOffset == 0) {
            for (u16 j = 0; j < shareTexture->getNum(); j++) {
                if (!strcmp(textureName->getName(i), shareTextureName->getName(j))) {
                    JUT_ASSERT(1564, shareTexture->getResTIMG(j)->imageOffset != 0);
#if defined(DUSK_PICA_GAME_DRAW)
                    (void)dusk::pica::includeShareImage(nativeSource, i, j, nativeShare);
#endif
                    texture->setResTIMG(i, *shareTexture->getResTIMG(j));
                    bvar = true;
                }
            }
        }
    }
#if defined(DUSK_PICA_GAME_DRAW)
    if (bvar) {
        dusk::pica::models::holdToo(i_modelData->getNativeSource(), nativeSource);
        i_modelData->setNativeSource(nativeSource);
    }
#endif

    if (bvar) {
        j3dSys.setTexture(texture);

#if !defined(DUSK_PICA_GAME_DRAW)
        for (u16 i = 0; i < i_modelData->getMaterialNum(); i++) {
            J3DMaterial* mat = i_modelData->getMaterialNodePointer(i);
            J3DTevBlock* tevBlock = mat->getTevBlock();
            JUT_ASSERT(1577, tevBlock != NULL);
            J3DDisplayListObj* dlObj = mat->getSharedDisplayListObj();

            BOOL ret = OSDisableInterrupts();
#if defined(DUSK_TARGET_3DS)
            dlObj->mNativeMaterialRevision = 0;
#endif
            GDInitGDLObj(&J3DDisplayListObj::sGDLObj, dlObj->getDisplayList(0),
                         dlObj->getDisplayListSize());
            GDSetCurrent(&J3DDisplayListObj::sGDLObj);
            tevBlock->patchTexNoAndTexCoordScale();
            OSRestoreInterrupts(ret);
            GDSetCurrent(NULL);
        }
#endif
    }
}

static const char* dummy3() {
    // MWCC ignores mapping of some japanese characters using the
    // byte 0x5C (ASCII '\'). This is why this string is hex-encoded.

    // "ソリッドヒープちゃうがな！\n"
    // "This isn't a solid heap! \n"
    return "\x83\x5C\x83\x8A\x83\x62\x83\x68\x83\x71\x81\x5B\x83\x76\x82\xBF\x82\xE1\x82\xA4\x82"
        "\xAA\x82\xC8\x81\x49\x0A";
}

void mDoExt_setupStageTexture(J3DModelData* i_modelData) {
    J3DTexture* texture_p = i_modelData->getTexture();

    if (texture_p != NULL) {
        JUTNameTab* tex_name_p = i_modelData->getTextureName();
        if (tex_name_p != NULL) {
            bool set_timg = false;
#if defined(DUSK_PICA_GAME_DRAW)
            // data.twilight names what this model is with the stage's images;
            // one it does not name takes a hash of them, image by image.
            auto* info = dComIfG_getStageResInfo("Stg_00");
            auto* archive = info ? info->getArchive() : nullptr;
            auto source = i_modelData->getNativeSource();
            const bool named = archive && dusk::pica::knownSources.staged &&
                               dusk::pica::knownSources.staged(source, archive->mEntryNum);
#endif

            for (u16 i = 0; i < texture_p->getNum(); i++) {
                if (texture_p->getResTIMG(i)->imageOffset == 0) {
                    char res_name[64];
                    snprintf(res_name, sizeof(res_name), "%s.bti", tex_name_p->getName(i));
                    OS_REPORT("%d:設定テクスチャー名<%s>\n", i, res_name);

                    ResTIMG* timg = (ResTIMG*)dComIfG_getStageRes(res_name);
                    JUT_ASSERT(1623, timg != NULL);
#if defined(DUSK_PICA_GAME_DRAW)
                    const unsigned bytes = (archive && timg) ? archive->getExpandedResSize(timg) : 0;
                    if (bytes < 32 || bytes > (16u << 20) || (!named &&
                        !dusk::pica::includeStageImage(source, i, {reinterpret_cast<const std::byte*>(timg), bytes}))) {
                        i_modelData->setNativeSource({});
                        return;
                    }
#endif
                    texture_p->setResTIMG(i, *timg);
                    set_timg = true;
                }
            }

            if (set_timg) {
                j3dSys.setTexture(texture_p);

#if defined(DUSK_PICA_GAME_DRAW)
                dusk::pica::models::holdToo(i_modelData->getNativeSource(), source);
                i_modelData->setNativeSource(source);
                ++(named ? dusk::pica::knownSources.variants : dusk::pica::knownSources.variantHashes);
#else
                for (u16 i = 0; i < i_modelData->getMaterialNum(); i++) {
                    J3DMaterial* mat_p = i_modelData->getMaterialNodePointer(i);
                    J3DTevBlock* block_p = mat_p->getTevBlock();

                    if (block_p != NULL) {
                        J3DDisplayListObj* dlObj_p = mat_p->getSharedDisplayListObj();

                        if (dlObj_p != NULL) {
                            BOOL state = OSDisableInterrupts();

#if defined(DUSK_TARGET_3DS)
                            dlObj_p->mNativeMaterialRevision = 0;
#endif
                            GDInitGDLObj(&J3DDisplayListObj::sGDLObj, dlObj_p->getDisplayList(0),
                                         dlObj_p->getDisplayListSize());
                            GDSetCurrent(&J3DDisplayListObj::sGDLObj);
                            block_p->patchTexNoAndTexCoordScale();

                            OSRestoreInterrupts(state);
                            GDSetCurrent(NULL);
                        }
                    }
                }
#endif
            }
        }
    }
}

static JKRAssertHeap* AssertHeap;

JKRAssertHeap* mDoExt_createAssertHeap(JKRHeap* parentHeap) {
    JUT_ASSERT(1666, AssertHeap == NULL);
    AssertHeap = JKRAssertHeap::create(parentHeap);
    JKRHEAP_NAME(AssertHeap, "Assert");
    return AssertHeap;
}

JKRAssertHeap* mDoExt_getAssertHeap() {
    return AssertHeap;
}

static JKRExpHeap* DbPrintHeap;

JKRExpHeap* mDoExt_createDbPrintHeap(u32 heapSize, JKRHeap* parentHeap) {
    JUT_ASSERT(1693, DbPrintHeap == NULL || heapSize == 0);
    DbPrintHeap = JKRExpHeap::create(heapSize, parentHeap, true);
    JKRHEAP_NAME(DbPrintHeap, "DbPrintHeap");
    return DbPrintHeap;
}

JKRExpHeap* mDoExt_getDbPrintHeap() {
    return DbPrintHeap;
}

DUSK_GAME_DATA JKRExpHeap* gameHeap;
static intptr_t safeGameHeapSize = -1;

JKRExpHeap* mDoExt_createGameHeap(u32 heapSize, JKRHeap* parentHeap) {
    JUT_ASSERT(1739, gameHeap == NULL || heapSize == 0);
    gameHeap = JKRExpHeap::create(heapSize, parentHeap, true);
    JKRHEAP_NAME(gameHeap, "gameHeap");
    gameHeap->setAllocationMode(JKRExpHeap::ALLOC_MODE_1);
    return gameHeap;
}

JKRExpHeap* mDoExt_getGameHeap() {
    return gameHeap;
}

void mDoExt_setSafeGameHeapSize() {
    if (safeGameHeapSize < 0) {
        safeGameHeapSize = mDoExt_getGameHeap()->getTotalUsedSize();
        OS_REPORT("++++++++++++++++++++++++++++++ GameHeap Rock !!\n");
        mDoExt_getGameHeap()->dump();
        mDoExt_getGameHeap()->changeGroupID(7);
    }
}

void dummy5() {
    JUT_ASSERT(0, safeGameHeapSize >= 0);
    OS_REPORT("++++++++++++++++++++++++++++++ safeGameHeapSize <%x>\n", safeGameHeapSize);
}

size_t mDoExt_getSafeGameHeapSize() {
    return safeGameHeapSize;
}

DUSK_GAME_DATA JKRExpHeap* zeldaHeap;
DUSK_GAME_DATA intptr_t safeZeldaHeapSize = -1;

JKRExpHeap* mDoExt_createZeldaHeap(u32 heapSize, JKRHeap* parentHeap) {
    JUT_ASSERT(1815, zeldaHeap == NULL || heapSize == 0);
    zeldaHeap = JKRExpHeap::create(heapSize, parentHeap, true);
    JKRHEAP_NAME(zeldaHeap, "zeldaHeap");
    return zeldaHeap;
}

JKRExpHeap* mDoExt_getZeldaHeap() {
    return zeldaHeap;
}

void mDoExt_setSafeZeldaHeapSize() {
    if (safeGameHeapSize < 0) {
        safeGameHeapSize = mDoExt_getGameHeap()->getTotalUsedSize();
        OS_REPORT("++++++++++++++++++++++++++++++ ZeldaHeap Rock !!\n");
        mDoExt_getGameHeap()->dump();
        mDoExt_getGameHeap()->changeGroupID(7);
    }
}

void mDoExt_addSafeZeldaHeapSize(intptr_t size) {
    JUT_ASSERT(1869, safeZeldaHeapSize >= 0);
    safeZeldaHeapSize -= size;
    OS_REPORT("++++++++++++++++++++++++++++++ addSafeZeldaHeapSize <%x>\n", -size);
    mDoExt_getZeldaHeap()->changeGroupID(mDoExt_getZeldaHeap()->getCurrentGroupId() + 1);
}

intptr_t mDoExt_getSafeZeldaHeapSize() {
    return safeZeldaHeapSize;
}

DUSK_GAME_DATA JKRExpHeap* commandHeap;
DUSK_GAME_DATA intptr_t safeCommandHeapSize = -1;

JKRExpHeap* mDoExt_createCommandHeap(u32 heapSize, JKRHeap* parentHeap) {
    JUT_ASSERT(1894, commandHeap == 0 || heapSize == 0);
    commandHeap = JKRExpHeap::create(heapSize, parentHeap, true);
    JKRHEAP_NAME(commandHeap, "commandHeap");
    return commandHeap;
}

JKRExpHeap* mDoExt_getCommandHeap() {
    return commandHeap;
}

void mDoExt_setSafeCommandHeapSize() {
    if (safeCommandHeapSize < 0) {
        safeCommandHeapSize = mDoExt_getGameHeap()->getTotalUsedSize();
        OS_REPORT("++++++++++++++++++++++++++++++ CommandHeap Rock !!\n");
        mDoExt_getGameHeap()->dump();
        mDoExt_getGameHeap()->changeGroupID(7);
    }
}

intptr_t mDoExt_getSafeCommandHeapSize() {
    return safeCommandHeapSize;
}

DUSK_GAME_DATA JKRExpHeap* archiveHeap;
DUSK_GAME_DATA intptr_t safeArchiveHeapSize = -1;

JKRExpHeap* mDoExt_createArchiveHeap(u32 heapSize, JKRHeap* parentHeap) {
    JUT_ASSERT(1966, archiveHeap == 0 || heapSize == 0);
    archiveHeap = JKRExpHeap::create(heapSize, parentHeap, true);
    JKRHEAP_NAME(archiveHeap, "archiveHeap");
    archiveHeap->setAllocationMode(JKRExpHeap::ALLOC_MODE_1);
    return archiveHeap;
}

void mDoExt_setSafeArchiveHeapSize() {
    if (safeArchiveHeapSize < 0) {
        safeArchiveHeapSize = mDoExt_getArchiveHeap()->getTotalUsedSize();
        OS_REPORT("++++++++++++++++++++++++++++++ ArchiveHeap Rock !!\n");
        mDoExt_getArchiveHeap()->dump();
        mDoExt_getArchiveHeap()->changeGroupID(7);
    }
}

void dummy6() {
    JUT_ASSERT(0, safeArchiveHeapSize >= 0);
    OS_REPORT("++++++++++++++++++++++++++++++ safeArchiveHeapSize <%x>\n", safeArchiveHeapSize);
}

intptr_t mDoExt_getSafeArchiveHeapSize() {
    return safeArchiveHeapSize;
}

JKRExpHeap* mDoExt_getArchiveHeap() {
    JKRExpHeap* heap = archiveHeap;
    return heap;
}

JKRExpHeap* mDoExt_getArchiveHeapPtr() {
    return archiveHeap;
}

static JKRExpHeap* j2dHeap;
DUSK_GAME_DATA intptr_t safeJ2dHeapSize = -1;

JKRExpHeap* mDoExt_createJ2dHeap(u32 heapSize, JKRHeap* parentHeap) {
    JUT_ASSERT(2059, j2dHeap == 0 || heapSize == 0);
    j2dHeap = JKRExpHeap::create(heapSize, parentHeap, true);
    JKRHEAP_NAME(j2dHeap, "j2dHeap");
    j2dHeap->setAllocationMode(JKRExpHeap::ALLOC_MODE_1);
    return j2dHeap;
}

void mDoExt_setSafeJ2dHeapSize() {
    if (safeJ2dHeapSize < 0) {
        safeJ2dHeapSize = mDoExt_getJ2dHeap()->getTotalUsedSize();
        OS_REPORT("++++++++++++++++++++++++++++++ j2dHeap Rock !!\n");
        mDoExt_getJ2dHeap()->dump();
        mDoExt_getJ2dHeap()->changeGroupID(7);
    }
}

void dummy7() {
    JUT_ASSERT(0, safeJ2dHeapSize >= 0);
    OS_REPORT("++++++++++++++++++++++++++++++ safeJ2dHeapSize <%x>\n", safeJ2dHeapSize);
}

intptr_t mDoExt_getSafeJ2dHeapSize() {
    return safeJ2dHeapSize;
}

JKRExpHeap* mDoExt_getJ2dHeap() {
    JKRExpHeap* heap = j2dHeap;
    return heap;
}

static JKRExpHeap* HostIOHeap;

JKRHeap* mDoExt_createHostIOHeap(u32 heapSize, JKRHeap* parentHeap) {
    JUT_ASSERT(2142, HostIOHeap == 0 || heapSize == 0);
    HostIOHeap = JKRExpHeap::create(heapSize, parentHeap, true);
    JKRHEAP_NAME(HostIOHeap, "HostIOHeap");
    return HostIOHeap;
}

JKRExpHeap* mDoExt_getHostIOHeap() {
    return HostIOHeap;
}

static JKRHeap* situationHeap;

void dummy8(u32 heapSize) {
    int situationHeapLocked = 0;
    JUT_ASSERT(0, situationHeap == 0 || heapSize == 0);
    JUT_ASSERT(0, situationHeapLocked == 0);
    JUT_ASSERT(0, situationHeap);
    JUT_ASSERT(0, situationHeapLocked);
    JKRHeap* heap = NULL;
    JUT_ASSERT(0, heap == situationHeap);
}

static JKRHeap* mDoExt_SaveCurrentHeap;

JKRSolidHeap* mDoExt_createSolidHeap(u32 i_size, JKRHeap* i_parent, u32 i_alignment) {
    if (i_parent == NULL) {
        i_parent = JKRGetCurrentHeap();
    }

    JKRSolidHeap* createdHeap;
    if (i_size == 0 || i_size == -1) {
        #if DEBUG
        if (mDoExt::HeapAdjustVerbose) {
            // "mDoExt_createSolidHeap size not set"
            OS_REPORT("\x1b[44mmDoExt_createSolidHeap サイズ未設定\n\x1b[m");
            // "Ensure that the maximum available space is allocated %08x"
            OS_REPORT("最大空き容量確保します %08x\n\x1b[m", i_parent->getFreeSize());
        }
        #endif
        createdHeap = JKRCreateSolidHeap(-1, i_parent, false);
    } else {
        u32 solidHeapSize = ALIGN_NEXT(sizeof(JKRSolidHeap), 0x10);
        i_size = ALIGN_NEXT(i_size, 0x10);
        i_size += solidHeapSize;

        if (0x10 < i_alignment) {
            i_size = (i_alignment - 0x10 + i_size);
        }
        createdHeap = JKRCreateSolidHeap(i_size, i_parent, false);
    }

    if (createdHeap != NULL) {
        JKRSetErrorFlag(createdHeap, true);
        #if DEBUG
        if (mDoExt::HeapAdjustVerbose != 0) {
            u32 solidHeapSize = createdHeap->getHeapSize();
            OS_REPORT(
                "JKRCreateSolidHeap %08x i_size=%08x solidHeapSize=%08x\n",
                createdHeap,
                i_size,
                solidHeapSize
            );
        }
        #endif
    }

#if DEBUG
    if (createdHeap == NULL) {
        OS_WARNING(
            "mDoExt_createMaxSolidHeap : ソリッドヒープ%fKの確保に失敗 連続空き容量=%fK 残り空き容量=%f\n",
            i_size / 1024.0f,
            i_parent->getFreeSize() / 1024.0f,
            i_parent->getTotalFreeSize() / 1024.0f
        );
        static BOOL displayed = FALSE;
        if (displayed == FALSE) {
            displayed = TRUE;
            i_parent->dump_sort();
        }
        return createdHeap;
    }
#endif

    return createdHeap;
}

JKRSolidHeap* mDoExt_createSolidHeapFromGame(u32 i_size, u32 i_alignment) {
    return mDoExt_createSolidHeap(i_size, mDoExt_getGameHeap(), i_alignment);
}

JKRSolidHeap* mDoExt_createSolidHeapFromSystem(u32 i_size, u32 i_alignment) {
    return mDoExt_createSolidHeap(i_size, mDoExt_getZeldaHeap(), i_alignment);
}

JKRSolidHeap* mDoExt_createSolidHeapToCurrent(JKRHeap** o_heap, u32 i_size, JKRHeap* i_parent,
                                              u32 i_alignment) {
    if (o_heap != NULL) {
        *o_heap = JKRGetCurrentHeap();
    }

    JKRSolidHeap* resultHeap = mDoExt_createSolidHeap(i_size, i_parent, i_alignment);
    if (resultHeap != NULL) {
        mDoExt_setCurrentHeap(resultHeap);
    }

    return resultHeap;
}

JKRSolidHeap* mDoExt_createSolidHeapToCurrent(u32 i_size, JKRHeap* i_parent, u32 i_alignment) {
    JUT_ASSERT(2427, OSGetCurrentThread() == &mainThread);
    JUT_ASSERT(2428, mDoExt_SaveCurrentHeap == NULL);
    JKRSolidHeap* heap =
        mDoExt_createSolidHeapToCurrent(&mDoExt_SaveCurrentHeap, i_size, i_parent, i_alignment);
    if (mDoExt::CurrentHeapAdjustVerbose) {
        // "Saving the current heap %08x"
        OS_REPORT("カレントヒープを保存 %08x\n", mDoExt_SaveCurrentHeap);
    }
    return heap;
}

JKRSolidHeap* mDoExt_createSolidHeapFromGameToCurrent(JKRHeap** o_heap, u32 i_size,
                                                      u32 i_alignment) {
    JKRExpHeap* gameHeap = mDoExt_getGameHeap();
    JKRSolidHeap* solidHeap =
        mDoExt_createSolidHeapToCurrent(o_heap, i_size, gameHeap, i_alignment);
    return solidHeap;
}

JKRSolidHeap* mDoExt_createSolidHeapFromGameToCurrent(u32 i_size, u32 i_alignment) {
    JKRExpHeap* gameHeap = mDoExt_getGameHeap();
    JKRSolidHeap* solidHeap = mDoExt_createSolidHeapToCurrent(i_size, gameHeap, i_alignment);
    return solidHeap;
}

u32 mDoExt_adjustSolidHeap(JKRSolidHeap* i_heap) {
    if (i_heap == NULL) {
        return -1;
    }

    JKRHeap* parentHeap = i_heap->getParent();
    if (parentHeap == NULL || parentHeap->getHeapType() != 'EXPH') {
        // "Can't adjust because parent heap isn't Exp %08x %08x\n"
        OSReport_Error("親ヒープがExpでないのでアジャストできません %08x %08x\n", i_heap,
                       parentHeap);
        return -1;
    }

    u32 estimatedSize = i_heap->getHeapSize();
    s32 result = i_heap->adjustSize();
    if (result < 0) {
        // "adjustSize failure %08x\n"
        OSReport_Error("adjustSize失敗 %08x\n", i_heap);
        return -1;
    }
    u32 actualSize = i_heap->getHeapSize();

    #if DEBUG
    if (mDoExt::HeapAdjustVerbose) {
        // "\x1B[33mSolid heap estimate: %08x actual: %08x\n\x1B[m"
        OS_REPORT("\x1B[33mソリッドヒープの見積もり %08x 実際 %08x\n\x1B[m", estimatedSize, actualSize);

        if (estimatedSize > 0x400 && estimatedSize > (actualSize + 0x400)) {
            // "\x1B[33mThe estimate is %x bytes too large (%5.2f times). This could lead to degraded memory efficiency.\n\x1B[m"
            OS_REPORT("\x1B[33m見積もりが %x バイト大きい(%5.2f倍)です。メモリ効率悪化が懸念されます。\n\x1B[m", estimatedSize - actualSize, (f32)estimatedSize / (f32)actualSize);
        } else if (estimatedSize >= (actualSize + 0x20)) {
            // "\x1B[36mThe estimate is %x bytes too large. That's pretty good.\n\x1B[m"
            OS_REPORT("\x1B[36m見積もりが %x バイト大きいです。だいぶいい感じです。\n\x1B[m", estimatedSize - actualSize);
        } else {
            // "\x1B[32mThe estimate is spot on! Perfect.\n\x1B[m"
            OS_REPORT("\x1B[32m見積もりが、ジャストミート！完璧です。\n\x1B[m");
        }
    }

    if (mDoExt::HeapAdjustVerbose) {
        OS_REPORT("JKRSolidHeap::adjustSize %08x (%08x bytes)\n", (u32)i_heap, result);
    }
    #endif

    // this probably indicates that 0x80 is some constant, maybe from a sizeof(JKRSolidHeap)
    // with alignment?
    u32 r25 = 0x80;
    if (result >= r25) {
        return result - r25;
    }

    return result;
}

u32 mDoExt_adjustSolidHeapToSystem(JKRSolidHeap* i_heap) {
    u32 result = mDoExt_adjustSolidHeap(i_heap);
    mDoExt_restoreCurrentHeap();
    return result;
}

void mDoExt_destroySolidHeap(JKRSolidHeap* i_heap) {
    JKRDestroySolidHeap(i_heap);
    if (g_printOtherHeapDebug) {
        // "Solid heap destruction"
        OS_REPORT("mDoExt_destroySolidHeap ソリッドヒープ破壊 %08x\n", i_heap);
    }
}

void mDoExt_destroyExpHeap(JKRExpHeap* i_heap) {
    ASSERTLINE(2576, i_heap != mDoExt_getCurrentHeap());
    JKRDestroyExpHeap(i_heap);
#if DEBUG
    if (mDoExt::HeapAdjustVerbose) {
        OS_REPORT("mDoExt_destroyExpHeap Expヒープ破壊 %08x\n", i_heap);
    }
#endif
}

JKRHeap* mDoExt_setCurrentHeap(JKRHeap* heap) {
    JUT_ASSERT(2594, heap != NULL);
    JKRHeap* result = JKRSetCurrentHeap(heap);
    if (mDoExt::CurrentHeapAdjustVerbose) {
        // "Changing the current heap to the specified heap %08x->%08x"
        OS_REPORT("カレントヒープを指定ヒープに変更 %08x->%08x\n", result, heap);
    }
    return result;
}

JKRHeap* mDoExt_getCurrentHeap() {
    return JKRGetCurrentHeap();
}

void mDoExt_restoreCurrentHeap() {
    JUT_ASSERT(2711, OSGetCurrentThread() == &mainThread);
    JUT_ASSERT(2712, mDoExt_SaveCurrentHeap != FALSE);
    JKRHeap* result = JKRSetCurrentHeap(mDoExt_SaveCurrentHeap);
    if (mDoExt::CurrentHeapAdjustVerbose) {
        // "The current heap has been restored %08x->%08x"
        OS_REPORT("カレントヒープを復帰しました %08x->%08x\n", result, mDoExt_SaveCurrentHeap);
    }
    mDoExt_SaveCurrentHeap = NULL;
}

int mDoExt_resIDToIndex(JKRArchive* p_archive, u16 id) {
    JKRArchive::SDIFileEntry* res = p_archive->findIdResource(id);

    if (res == NULL) {
        return -1;
    }

    return res - p_archive->mFiles;
}

void mDoExt_MtxCalcAnmBlendTbl::calc() {
    u16 jntNo = getJoint()->getJntNo();
    j3dSys.setCurrentMtxCalc(this);
    if (mNum == 1) {
        J3DTransformInfo info1;
        mAnmRatio->getAnmTransform()->getTransform(jntNo, &info1);
        J3DMtxCalcCalcTransformMaya::calcTransform(info1);
        return;
    }
    J3DTransformInfo info2;
    Quaternion quat1;
    Quaternion quat2;
    Quaternion quat3;
    mAnmRatio->getAnmTransform()->getTransform(jntNo, &info2);
    JMAEulerToQuat(info2.mRotation.x, info2.mRotation.y, info2.mRotation.z, &quat1);
    f32 f30 = mAnmRatio->getRatio();
    quat3 = quat1;
    for (int i = 1; i < mNum; i++) {
        if (mAnmRatio[i].getAnmTransform() != NULL) {
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
            auto& layer=dusk::native::logic_trial::layers;
            const bool empty=layer.test(mAnmRatio[i].getRatio()==0.f);
            if(empty&&layer.mode==1)continue;
            dusk::native::logic_trial::Pose before;
            if(empty)before=decltype(before)::get(info2,quat1);
#endif
            J3DTransformInfo info3;
            mAnmRatio[i].getAnmTransform()->getTransform(jntNo, &info3);
            f32 ratio = mAnmRatio[i].getRatio();
            f30 = 1.0f - ratio;
            JMAEulerToQuat(info3.mRotation.x, info3.mRotation.y, info3.mRotation.z, &quat2);
            JMAQuatLerp(&quat1, &quat2, ratio, &quat3);
            quat1 = quat3;
            info2.mTranslate.x = info2.mTranslate.x * f30 + info3.mTranslate.x * ratio;
            info2.mTranslate.y = info2.mTranslate.y * f30 + info3.mTranslate.y * ratio;
            info2.mTranslate.z = info2.mTranslate.z * f30 + info3.mTranslate.z * ratio;
            info2.mScale.x = info2.mScale.x * f30 + info3.mScale.x * ratio;
            info2.mScale.y = info2.mScale.y * f30 + info3.mScale.y * ratio;
            info2.mScale.z = info2.mScale.z * f30 + info3.mScale.z * ratio;
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
            if(empty)layer.check(before.values==decltype(before)::get(info2,quat3).values);
#endif
        }
    }
    Mtx mtx;
    mDoMtx_quat(mtx, &quat3);
    mDoExt_setJ3DData(mtx, &info2, jntNo);
}


void mDoExt_MtxCalcAnmBlendTblOld::calc() {
    J3DJoint* joint = getJoint();
    u16 jntNo = joint->getJntNo();
    j3dSys.setCurrentMtxCalc(this);
    J3DModelData* modelData = j3dSys.getModel()->getModelData();
#if defined(DUSK_TARGET_3DS)
    const u16 jointCount = modelData->getJointNum();
    auto sample = [joint, jntNo, jointCount](J3DAnmTransform* animation, J3DTransformInfo& pose) {
        // A shorter clip cannot describe this rig. Its owner can still sample
        // its root motion independently. Use the model's authored local pose.
        if (animation->field_0x1e < jointCount) {
            pose = joint->getTransformInfo();
        } else {
            animation->getTransform(jntNo, &pose);
        }
    };
#endif
    J3DTransformInfo info1;
    Quaternion quat1;
    Quaternion quat2;
    Quaternion quat3;
#if defined(DUSK_TARGET_3DS)
    sample(mAnmRatio->getAnmTransform(), info1);
#else
    mAnmRatio->getAnmTransform()->getTransform(jntNo, &info1);
#endif
    JMAEulerToQuat(info1.mRotation.x, info1.mRotation.y, info1.mRotation.z, &quat1);
    f32 var_f31;
    f32 var_f30 = mAnmRatio[0].getRatio();
    quat3 = quat1;
    for (int i = 1; i < mNum; i++) {
        if (mAnmRatio[i].getAnmTransform()) {
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
            auto& layer=dusk::native::logic_trial::layers;
            const bool empty=layer.test(mAnmRatio[i].getRatio()==0.f);
            if(empty&&layer.mode==1)continue;
            dusk::native::logic_trial::Pose before;
            if(empty)before=decltype(before)::get(info1,quat1);
#endif
            J3DTransformInfo info2;
#if defined(DUSK_TARGET_3DS)
            sample(mAnmRatio[i].getAnmTransform(), info2);
#else
            mAnmRatio[i].getAnmTransform()->getTransform(jntNo, &info2);
#endif
            var_f31 = mAnmRatio[i].getRatio();
            var_f30 = 1.0f - var_f31;
            JMAEulerToQuat(info2.mRotation.x, info2.mRotation.y, info2.mRotation.z, &quat2);
            JMAQuatLerp(&quat1, &quat2, var_f31, &quat3);
            quat1 = quat3;
            info1.mTranslate.x = info1.mTranslate.x * var_f30 + info2.mTranslate.x * var_f31;
            info1.mTranslate.y = info1.mTranslate.y * var_f30 + info2.mTranslate.y * var_f31;
            info1.mTranslate.z = info1.mTranslate.z * var_f30 + info2.mTranslate.z * var_f31;
            info1.mScale.x = info1.mScale.x * var_f30 + info2.mScale.x * var_f31;
            info1.mScale.y = info1.mScale.y * var_f30 + info2.mScale.y * var_f31;
            info1.mScale.z = info1.mScale.z * var_f30 + info2.mScale.z * var_f31;
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
            if(empty)layer.check(before.values==decltype(before)::get(info1,quat3).values);
#endif
        }
    }

    J3DTransformInfo* oldTransInfo = mOldFrame->getOldFrameTransInfo(jntNo);
    Quaternion* oldQuat = mOldFrame->getOldFrameQuaternion(jntNo);
    if (mOldFrame->getOldFrameFlg()) {
        if (mOldFrame->getOldFrameRate() > 0.0f && mOldFrame->getOldFrameStartJoint() <= jntNo && mOldFrame->getOldFrameEndJoint() > jntNo) {
            var_f30 = mOldFrame->getOldFrameRate();
            var_f31 = 1.0f - var_f30;
            JMAQuatLerp(oldQuat, &quat1, var_f31, &quat3);
            info1.mTranslate.x = info1.mTranslate.x * var_f31 + oldTransInfo->mTranslate.x * var_f30;
            info1.mTranslate.y = info1.mTranslate.y * var_f31 + oldTransInfo->mTranslate.y * var_f30;
            info1.mTranslate.z = info1.mTranslate.z * var_f31 + oldTransInfo->mTranslate.z * var_f30;
            info1.mScale.x = info1.mScale.x * var_f31 + oldTransInfo->mScale.x * var_f30;
            info1.mScale.y = info1.mScale.y * var_f31 + oldTransInfo->mScale.y * var_f30;
            info1.mScale.z = info1.mScale.z * var_f31 + oldTransInfo->mScale.z * var_f30;
        }
    } else if (jntNo == modelData->getJointNum() - 1) {
        mOldFrame->onOldFrameFlg();
    }
    Mtx mtx;
    mDoMtx_quat(mtx, &quat3);
    mDoExt_setJ3DData(mtx, &info1, jntNo);
    *oldQuat = quat3;
    *oldTransInfo = info1;
    if (jntNo == modelData->getJointNum() - 1) {
        mOldFrame->decOldFrameMorfCounter();
    }
}

void mDoExt_MtxCalcOldFrame::initOldFrameMorf(f32 param_0, u16 frameStartJoint, u16 frameEndJoint) {
    if (param_0 > 0.0f) {
        mOldFrameMorfCounter = param_0;
        field_0x8 = 1.0f / param_0;
        mOldFrameRate = 1.0f;
        field_0x10 = 1.0f;
        field_0x14 = 1.0f;
        decOldFrameMorfCounter();
    } else {
        mOldFrameMorfCounter = 0.0f;
        field_0x8 = 0.0f;
        mOldFrameRate = 0.0f;
        field_0x10 = 0.0f;
        field_0x14 = 0.0f;
    }

    mOldFrameStartJoint = frameStartJoint;
    mOldFrameEndJoint = frameEndJoint;
}

void mDoExt_MtxCalcOldFrame::decOldFrameMorfCounter() {
    if (mOldFrameMorfCounter > 0.0f) {

        mOldFrameMorfCounter -= 1.0f;
        if (mOldFrameMorfCounter <= 0.0f) {
            mOldFrameMorfCounter = 0.0f;
            field_0x8 = 0.0f;
            mOldFrameRate = 0.0f;
        }

        field_0x14 = field_0x10;
        field_0x10 = mOldFrameMorfCounter * field_0x8;

        if (field_0x14 > 0.0f) {
            mOldFrameRate = 1.0f - (field_0x14 - field_0x10) / field_0x14;
        } else {
            mOldFrameRate = 0.0f;
        }
    }
}

mDoExt_morf_c::mDoExt_morf_c() {
    mpModel = NULL;
    mpAnm = NULL;
    mpTransformInfo = NULL;
    mpQuat = NULL;
}

mDoExt_morf_c::~mDoExt_morf_c() {
    /* empty function */
}

void mDoExt_morf_c::setMorf(f32 i_morf) {
    if (mPrevMorf < 0.0f || i_morf == 0.0f) {
        mCurMorf = 1.0f;
    } else {
        mCurMorf = 0.0f;
        mMorfStep = 0.0f;
        field_0x34 = 1.0f / i_morf;
    }

    mPrevMorf = mCurMorf;
}

void mDoExt_morf_c::frameUpdate() {
    if (mCurMorf < 1.0f) {
        mPrevMorf = mCurMorf;

        if (field_0x34 < 0.0f) {
            cLib_chaseF(&mMorfStep, 1.0f, -field_0x34);
            mCurMorf += mMorfStep * ((1.0f - mCurMorf) * mMorfStep);
        } else {
            cLib_chaseF(&mCurMorf, 1.0f, field_0x34);
        }
    }

    mFrameCtrl.update();
}

#if defined(DUSK_TARGET_3DS)
// logic.txt posework (I-LOGIC-41), the quaternions of the pose a morph keeps.
// Only a blend reads them, so a calc outside one owes them: a mark behind the
// kept rotation, in one of the two bytes that hold nothing, says that the
// quaternion is the one of that rotation and not made yet.
enum { QuatMade, QuatOwed, QuatToCheck };
static u8& quatMark(J3DTransformInfo* info) {
    return reinterpret_cast<u8*>(&info->mRotation + 1)[0];
}

static __attribute__((noinline)) void makeOwedQuat(J3DTransformInfo* info, Quaternion* quat) {
#if defined(DUSK_GAME_DIAGNOSTICS)
    dNativeLogic::census.poseQuats++;
    const Quaternion made = *quat;
#endif
    JMAEulerToQuat(info->mRotation.x, info->mRotation.y, info->mRotation.z, quat);
#if defined(DUSK_GAME_DIAGNOSTICS)
    if (quatMark(info) == QuatToCheck) {  // posework=2 made it at the calc too
        dNativeLogic::census.poseChecks++;
        dNativeLogic::census.poseMismatches += std::memcmp(&made, quat, sizeof(made)) != 0;
    }
#endif
    quatMark(info) = QuatMade;
}

// ratio >= 1.0f by its bits: from 1.0f to infinity.
static inline bool morfDone(const f32& ratio) {
    return *reinterpret_cast<const u32*>(&ratio) - 0x3F800000 <= 0x7F800000 - 0x3F800000;
}
#endif

// The quaternion of a joint's pose, kept for a blend to start from.
static inline void keepQuat(J3DTransformInfo* info, Quaternion* quat) {
#if defined(DUSK_TARGET_3DS)
    if (DUSK_POSE_WORK && !DUSK_POSE_VERIFY) {
        quatMark(info) = QuatOwed;
        return;
    }
    quatMark(info) = DUSK_POSE_VERIFY ? QuatToCheck : QuatMade;
#endif
    JMAEulerToQuat(info->mRotation.x, info->mRotation.y, info->mRotation.z, quat);
}

// The blend that starts from it.
static inline void blendQuat(J3DTransformInfo* info, const Quaternion* to, f32 ratio, Quaternion* quat) {
#if defined(DUSK_TARGET_3DS)
    if (quatMark(info) != QuatMade) {
        makeOwedQuat(info, quat);
    }
#endif
    JMAQuatLerp(quat, to, ratio, quat);
}

mDoExt_McaMorf::mDoExt_McaMorf(J3DModelData* modelData, mDoExt_McaMorfCallBack1_c* callback1,
                                   mDoExt_McaMorfCallBack2_c* callback2, J3DAnmTransform* anmTransform,
                                   int param_4, f32 param_5, int param_6, int param_7, int param_8,
                                   void* param_9, u32 param_10, u32 param_11) {
    field_0x50 = false;
    field_0x51 = false;
    field_0x52 = false;
    create(modelData, callback1, callback2, anmTransform, param_4, param_5, param_6, param_7, param_8, param_9, param_10, param_11);
}

mDoExt_McaMorf::~mDoExt_McaMorf() {
    if (field_0x50 && mpSound != NULL) {
        mpSound->stopAnime();
    }
}

int mDoExt_McaMorf::create(J3DModelData* modelData, mDoExt_McaMorfCallBack1_c* callback1,
                           mDoExt_McaMorfCallBack2_c* callback2, J3DAnmTransform* anmTransform,
                           int param_4, f32 param_5, int param_6, int param_7, int param_8,
                           void* param_9, u32 param_10, u32 param_11) {
    mpModel = NULL;
    mpSound = NULL;
    mpTransformInfo = NULL;
    mpQuat = NULL;
    if (!modelData) {
        return 0;
    }
    if (modelData->getMaterialNodePointer(0)->getSharedDisplayListObj() && param_10 == 0) {
        if (modelData->isLocked()) {
            param_10 = 0x20000;
        } else {
            param_10 = 0x80000;
        }
    }
    mpModel = mDoExt_J3DModel__create(modelData, param_10, param_11);
    if (!mpModel) {
        return 0;
    }
    if (param_10 != 0x80000) {
        mDoExt_changeMaterial(mpModel);
    }
    if (param_9 == NULL && anmTransform) {
        param_9 = ((mDoExt_transAnmBas*)anmTransform)->getBas();
        if (param_9) {
            param_8 = 1;
        }
    }
    if (param_8) {
        mpSound = JKR_NEW mDoExt_zelAnime();
        if (!mpSound) {
            goto cleanup;
        }
    }
    setAnm(anmTransform, param_4, 0.0f, param_5, param_6, param_7, param_9);
    mPrevMorf = -1.0f;
    mpTransformInfo = JKR_NEW_ARRAY(J3DTransformInfo, modelData->getJointNum());
    if (!mpTransformInfo) {
        goto cleanup;
    }
    mpQuat = JKR_NEW_ARRAY(Quaternion, modelData->getJointNum());
    if (mpQuat) {
        J3DTransformInfo* info = mpTransformInfo;
        Quaternion* quat = mpQuat;
        J3DModelData* r23 = mpModel->getModelData();
        int jointNum = r23->getJointNum();
        for (int i = 0; i < jointNum; i++) {
            J3DJoint* joint = r23->getJointNodePointer(i);
            J3DTransformInfo& transInfo = joint->getTransformInfo();
            *info = transInfo;
            keepQuat(info, quat);
            info++;
            quat++;
        }
        mpCallback1 = callback1;
        mpCallback2 = callback2;
        return 1;
    }
    cleanup:
    if (mpSound) {
        mpSound->stopAnime();
        mpSound = NULL;
    }
    if (mpTransformInfo) {
        mpTransformInfo = NULL;
    }
    if (mpQuat) {
        mpQuat = NULL;
    }
    if (mpModel) {
        mpModel = NULL;
    }
    return 0;
}

#if defined(DUSK_TARGET_3DS)
// The branch of the original (below) for a pose outside a blend, without the
// registers and the stack a blend needs.
void mDoExt_McaMorf::calc() {
    if (!DUSK_POSE_WORK || mpAnm == NULL || !morfDone(mCurMorf) || mpTransformInfo == NULL || mpModel == NULL) {
        calcOriginal();
        return;
    }
    const u16 jntNo = getJoint()->getJntNo();
    J3DTransformInfo* const pose = &mpTransformInfo[jntNo];
    j3dSys.setCurrentMtxCalc(this);
    if (field_0x51) {
        getTransform(jntNo, pose);
    } else {
        mpAnm->getTransform(jntNo, pose);
    }
    if (mpCallback1 != NULL) {
        mpCallback1->execute(jntNo, pose);
    }
    keepQuat(pose, &mpQuat[jntNo]);
    J3DMtxCalcCalcTransformMaya::calcTransform(*pose);
    if (mpCallback2 != NULL) {
        mpCallback2->execute(jntNo);
    }
}

void mDoExt_McaMorf::calcOriginal() {
#else
void mDoExt_McaMorf::calc() {
#endif
    if (mpModel == NULL) {
        return;
    }

    u16 jntNo = getJoint()->getJntNo();
    j3dSys.setCurrentMtxCalc(this);

    J3DTransformInfo sp48;
    J3DTransformInfo sp28;
    J3DTransformInfo* var_r29;
    if (mpTransformInfo == NULL) {
        var_r29 = &sp48;
    } else {
        var_r29 = &mpTransformInfo[jntNo];
    }

    Quaternion sp18;
    Quaternion* var_r27;
    if (mpQuat == NULL) {
        var_r27 = &sp18;
    } else {
        var_r27 = &mpQuat[jntNo];
    }

    if (mpAnm == NULL) {
        *var_r29 = mpModel->getModelData()->getJointNodePointer(jntNo)->getTransformInfo();
        if (mpCallback1 != NULL) {
            mpCallback1->execute(jntNo, var_r29);
        }

        keepQuat(var_r29, var_r27);
        J3DMtxCalcCalcTransformMaya::calcTransform(*var_r29);
    } else if (mCurMorf >= 1.0f || mpTransformInfo == NULL || mpQuat == NULL) {
        getTransform(jntNo, var_r29);
        if (mpCallback1 != NULL) {
            mpCallback1->execute(jntNo, var_r29);
        }
        keepQuat(var_r29, var_r27);
        J3DMtxCalcCalcTransformMaya::calcTransform(*var_r29);
    } else {
        f32 var_f31;
        if (field_0x52) {
            var_f31 = 1.0f;
        } else {
            var_f31 = (mCurMorf - mPrevMorf) / (1.0f - mPrevMorf);
        }
        f32 var_f30 = 1.0f - var_f31;

        Quaternion sp8;
        getTransform(jntNo, &sp28);

        if (mpCallback1 != NULL) {
            mpCallback1->execute(jntNo, &sp28);
        }

        JMAEulerToQuat(sp28.mRotation.x, sp28.mRotation.y, sp28.mRotation.z, &sp8);
        blendQuat(var_r29, &sp8, var_f31, var_r27);

        Mtx sp68;
        mDoMtx_quat(sp68, var_r27);

        var_r29->mTranslate.x = var_r29->mTranslate.x * var_f30 + sp28.mTranslate.x * var_f31;
        var_r29->mTranslate.y = var_r29->mTranslate.y * var_f30 + sp28.mTranslate.y * var_f31;
        var_r29->mTranslate.z = var_r29->mTranslate.z * var_f30 + sp28.mTranslate.z * var_f31;
        var_r29->mScale.x = var_r29->mScale.x * var_f30 + sp28.mScale.x * var_f31;
        var_r29->mScale.y = var_r29->mScale.y * var_f30 + sp28.mScale.y * var_f31;
        var_r29->mScale.z = var_r29->mScale.z * var_f30 + sp28.mScale.z * var_f31;
        mDoExt_setJ3DData(sp68, var_r29, jntNo);
    }

    if (mpCallback2 != NULL) {
        mpCallback2->execute(jntNo);
    }
}

void mDoExt_McaMorf::setAnm(J3DAnmTransform* param_0, int param_1, f32 param_2, f32 param_3,
                                f32 param_4, f32 param_5, void* param_6) {
    mpAnm = param_0;
    setStartFrame(param_4);
    if (param_5 < 0.0f) {
        if (!mpAnm) {
            mFrameCtrl.init(0);
        } else {
            mFrameCtrl.init(mpAnm->getFrameMax());
        }
    } else {
        mFrameCtrl.init((s16)param_5);
    }
    if (param_0 && param_1 < 0) {
        param_1 = param_0->getAttribute();
    }
    setPlayMode(param_1);
    setPlaySpeed(param_3);
    if (param_3 >= 0.0f) {
        setFrame(param_4);
    } else {
        setFrame(getEndFrame());
    }
    setLoopFrame(getFrame());
    setMorf(param_2);
    if (mpSound) {
        if (param_6 == NULL && param_0) {
            param_6 = ((mDoExt_transAnmBas*)param_0)->getBas();
        }
        mpSound->field_0x48 = param_6;
        if (mpSound->field_0x48) {
            mpSound->initAnime(param_6, getPlaySpeed() >= 0.0f, getLoopFrame(), 0.0f);
        } else {
            mpSound->stopAnime();
        }
    }
}

u32 mDoExt_McaMorf::play(Vec* param_0, u32 param_1, s8 param_2) {
    frameUpdate();
    if (mpSound != NULL && mpSound->field_0x48 != NULL && param_0 != NULL) {
        mpSound->updateAnime(getFrame(), getPlaySpeed());
        mpSound->framework(param_1, param_2);
        field_0x50 = true;
    }
    return isStop();
}

void mDoExt_McaMorf::entryDL() {
    if (mpModel != NULL) {
        mDoExt_modelEntryDL(mpModel);
    }
}

void mDoExt_McaMorf::modelCalc() {
    if (mpModel != NULL) {
        if (mpAnm != NULL) {
            mpAnm->setFrame(mFrameCtrl.getFrame());
        }

        mpModel->getModelData()->getJointNodePointer(0)->setMtxCalc(this);
        mpModel->calc();
    }
}

void mDoExt_McaMorf::getTransform(u16 param_0, J3DTransformInfo* param_1) {
    mpAnm->getTransform(param_0, param_1);
    if (field_0x51) {
        if (param_0 == 0) {
            param_1->mTranslate.x *= mTranslateScale.x;
            param_1->mTranslate.y *= mTranslateScale.y;
            param_1->mTranslate.z *= mTranslateScale.z;
        } else {
            J3DTransformInfo& info = mpModel->getModelData()->getJointNodePointer(param_0)->getTransformInfo();
            param_1->mTranslate.x = info.mTranslate.x;
            param_1->mTranslate.y = info.mTranslate.y;
            param_1->mTranslate.z = info.mTranslate.z;
        }
    }
}

mDoExt_McaMorfSO::mDoExt_McaMorfSO(J3DModelData* param_0, mDoExt_McaMorfCallBack1_c* param_1,
                                   mDoExt_McaMorfCallBack2_c* param_2, J3DAnmTransform* param_3,
                                   int param_4, f32 param_5, int param_6, int param_7,
                                   Z2Creature* param_8, u32 i_modelFlag, u32 i_differedDlistFlag) {
    mTranslate = false;
    mMorfNone = false;
    create(param_0, param_1, param_2, param_3, param_4, param_5, param_6, param_7, param_8,
           i_modelFlag, i_differedDlistFlag);
}

mDoExt_McaMorfSO::~mDoExt_McaMorfSO() {
    stopZelAnime();
}

int mDoExt_McaMorfSO::create(J3DModelData* i_modelData, mDoExt_McaMorfCallBack1_c* param_1,
                             mDoExt_McaMorfCallBack2_c* param_2, J3DAnmTransform* param_3,
                             int param_4, f32 param_5, int param_6, int param_7,
                             Z2Creature* i_sound, u32 i_modelFlag, u32 i_differedDlistFlag) {
    mpModel = NULL;
    mpTransformInfo = NULL;
    mpQuat = NULL;
    mpSound = NULL;

    if (i_modelData == NULL) {
        return 0;
    }

    if (i_modelData->getMaterialNodePointer(0)->getSharedDisplayListObj() != NULL &&
        i_modelFlag == 0)
    {
        if (i_modelData->isLocked()) {
            i_modelFlag = 0x20000;
        } else {
            i_modelFlag = 0x80000;
        }
    }

    mpModel = mDoExt_J3DModel__create(i_modelData, i_modelFlag, i_differedDlistFlag);
    if (mpModel == NULL) {
        return 0;
    }

    if (i_modelFlag != 0x80000) {
        mDoExt_changeMaterial(mpModel);
    }

    mpSound = i_sound;

    if (param_3 != NULL) {
        mpBas = ((mDoExt_transAnmBas*)param_3)->getBas();
    }

    setAnm(param_3, param_4, 0.0f, param_5, param_6, param_7);
    mPrevMorf = -1.0f;

    mpTransformInfo = JKR_NEW_ARRAY(J3DTransformInfo, i_modelData->getJointNum());
    if (mpTransformInfo != NULL) {
        mpQuat = JKR_NEW_ARRAY(Quaternion, i_modelData->getJointNum());

        if (mpQuat != NULL) {
            J3DTransformInfo* transInfo_p = mpTransformInfo;
            Quaternion* quat = mpQuat;
            J3DModelData* modelData = mpModel->getModelData();
            int jointNum = modelData->getJointNum();

            for (int i = 0; i < jointNum; i++) {
                J3DJoint* joint = modelData->getJointNodePointer(i);
                J3DTransformInfo& transInfo = joint->getTransformInfo();;
                *transInfo_p = transInfo;
                keepQuat(transInfo_p, quat);

                transInfo_p++;
                quat++;
            }

            mpCallback1 = param_1;
            mpCallback2 = param_2;
            return 1;
        }
    }

    if (mpTransformInfo != NULL) {
        mpTransformInfo = NULL;
    }

    if (mpQuat != NULL) {
        mpQuat = NULL;
    }

    if (mpModel != NULL) {
        mpModel = NULL;
    }

    return 0;
}

#if defined(DUSK_TARGET_3DS)
// As mDoExt_McaMorf::calc.
void mDoExt_McaMorfSO::calc() {
    if (!DUSK_POSE_WORK || mpAnm == NULL || !morfDone(mCurMorf) || mpTransformInfo == NULL || mpModel == NULL) {
        calcOriginal();
        return;
    }
    const u16 jnt_no = getJoint()->getJntNo();
    J3DTransformInfo* const pose = &mpTransformInfo[jnt_no];
    j3dSys.setCurrentMtxCalc(this);
    if (mTranslate) {
        getTransform(jnt_no, pose);
    } else {
        mpAnm->getTransform(jnt_no, pose);
    }
    if (mpCallback1 != NULL) {
        mpCallback1->execute(jnt_no, pose);
    }
    keepQuat(pose, &mpQuat[jnt_no]);
    J3DMtxCalcCalcTransformMaya::calcTransform(*pose);
    if (mpCallback2 != NULL) {
        mpCallback2->execute(jnt_no);
    }
}

void mDoExt_McaMorfSO::calcOriginal() {
#else
void mDoExt_McaMorfSO::calc() {
#endif
    if (mpModel != NULL) {
        u16 jnt_no = getJoint()->getJntNo();
        j3dSys.setCurrentMtxCalc(this);

        J3DTransformInfo trans;
        J3DTransformInfo* trans_p;
        if (mpTransformInfo == NULL) {
            trans_p = &trans;
        } else {
            trans_p = &mpTransformInfo[jnt_no];
        }

        Quaternion quat;
        Quaternion* quat_p;
        if (mpQuat == NULL) {
            quat_p = &quat;
        } else {
            quat_p = &mpQuat[jnt_no];
        }

        if (mpAnm == NULL) {
            *trans_p = mpModel->getModelData()->getJointNodePointer(jnt_no)->getTransformInfo();

            if (mpCallback1 != NULL) {
                mpCallback1->execute(jnt_no, trans_p);
            }

            keepQuat(trans_p, quat_p);
            J3DMtxCalcCalcTransformMaya::calcTransform(*trans_p);
        } else if (mCurMorf >= 1.0f || mpTransformInfo == NULL || mpQuat == NULL) {
            getTransform(jnt_no, trans_p);

            if (mpCallback1 != NULL) {
                mpCallback1->execute(jnt_no, trans_p);
            }

            keepQuat(trans_p, quat_p);
            J3DMtxCalcCalcTransformMaya::calcTransform(*trans_p);
        } else {
            f32 lerp_factor;
            if (mMorfNone) {
                lerp_factor = 1.0f;
            } else {
                lerp_factor = (mCurMorf - mPrevMorf) / (1.0f - mPrevMorf);
            }
            f32 inv_lerp_factor = 1.0f - lerp_factor;

            J3DTransformInfo trans2;
            getTransform(jnt_no, &trans2);

            if (mpCallback1 != NULL) {
                mpCallback1->execute(jnt_no, &trans2);
            }

            Quaternion quat2;
            JMAEulerToQuat(trans2.mRotation.x, trans2.mRotation.y, trans2.mRotation.z, &quat2);
            blendQuat(trans_p, &quat2, lerp_factor, quat_p);

            Mtx mtx;
            mDoMtx_quat(mtx, quat_p);

            trans_p->mTranslate.x = trans_p->mTranslate.x * inv_lerp_factor
                                    + trans2.mTranslate.x * lerp_factor;
            trans_p->mTranslate.y = trans_p->mTranslate.y * inv_lerp_factor
                                    + trans2.mTranslate.y * lerp_factor;
            trans_p->mTranslate.z = trans_p->mTranslate.z * inv_lerp_factor
                                    + trans2.mTranslate.z * lerp_factor;
            trans_p->mScale.x = trans_p->mScale.x * inv_lerp_factor
                                + trans2.mScale.x * lerp_factor;
            trans_p->mScale.y = trans_p->mScale.y * inv_lerp_factor
                                + trans2.mScale.y * lerp_factor;
            trans_p->mScale.z = trans_p->mScale.z * inv_lerp_factor
                                + trans2.mScale.z * lerp_factor;

            mDoExt_setJ3DData(mtx, trans_p, jnt_no);
        }

        if (mpCallback2 != NULL) {
            mpCallback2->execute(jnt_no);
        }
    }
}

void mDoExt_McaMorfSO::setAnm(J3DAnmTransform* i_anm, int i_attr, f32 i_morf, f32 i_rate,
                              f32 i_start, f32 i_end) {
    mpAnm = i_anm;
    setStartFrame(i_start);

    if (i_end < 0.0f) {
        if (mpAnm == NULL) {
            mFrameCtrl.init(0);
        } else {
            mFrameCtrl.init(mpAnm->getFrameMax());
        }
    } else {
        mFrameCtrl.init((s16)i_end);
    }

    if (i_anm != NULL && i_attr < 0) {
        i_attr = i_anm->getAttribute();
    }

    setPlayMode(i_attr);
    setPlaySpeed(i_rate);

    if (i_rate >= 0.0f) {
        setFrame(i_start);
    } else {
        setFrame(getEndFrame());
    }

    setLoopFrame(getFrame());
    setMorf(i_morf);

    if (mpSound != NULL) {
        if (i_anm != NULL) {
            mpBas = static_cast<mDoExt_transAnmBas*>(i_anm)->getBas();
        } else {
            mpBas = NULL;
        }

        if (mpBas != NULL) {
            mpSound->initAnime(mpBas, getPlaySpeed() >= 0.0f, getLoopFrame(), getFrame());
        }
    }
}

int mDoExt_McaMorfSO::play(u32 param_0, s8 param_1) {
#if defined(DUSK_TARGET_3DS)
    // The last tick made no pose: a blend goes on from the last pose made, or
    // it falls behind and jumps at its end.
    const f32 last_pose = mPrevMorf;
    frameUpdate();
    if (mNativePoseSkipped) {
        mPrevMorf = last_pose;
    }
#else
    frameUpdate();
#endif

    if (mpSound != NULL) {
        mpSound->framework(param_0, param_1);

        if (mpBas != NULL) {
            mpSound->updateAnime(getFrame(), getPlaySpeed());
        }
    }

    return isStop();
}

void mDoExt_McaMorfSO::updateDL() {
    if (mpModel != NULL) {
        if (mpAnm != NULL) {
            mpAnm->setFrame(mFrameCtrl.getFrame());
        }

        mpModel->getModelData()->getJointNodePointer(0)->setMtxCalc(this);
        mDoExt_modelUpdateDL(mpModel);
        mPrevMorf = mCurMorf;
    }
}

void mDoExt_McaMorfSO::entryDL() {
    if (mpModel != NULL) {
        mDoExt_modelEntryDL(mpModel);
    }
}

void mDoExt_McaMorfSO::modelCalc() {
    if (mpModel != NULL) {
#if defined(DUSK_TARGET_3DS)
        // logic.txt jointmask (below): the rule made, verified or learned the
        // calc of this tick.
        if (nativeJointRule()) {
            return;
        }
#endif
        if (mpAnm != NULL) {
            mpAnm->setFrame(mFrameCtrl.getFrame());
        }

        mpModel->getModelData()->getJointNodePointer(0)->setMtxCalc(this);
        mpModel->calc();
    }
}

#if defined(DUSK_TARGET_3DS)
Quaternion* mDoExt_McaMorfSO::getOldQuaternion() {
    if (mpModel != NULL && mpTransformInfo != NULL && mpQuat != NULL) {
        const u16 joints = mpModel->getModelData()->getJointNum();
        for (u16 jnt = 0; jnt < joints; jnt++) {
            if (quatMark(&mpTransformInfo[jnt]) != QuatMade) {
                makeOwedQuat(&mpTransformInfo[jnt], &mpQuat[jnt]);
            }
        }
    }
    return mpQuat;
}

// The pose calc() keeps outside a blend (its second branch; the first, without
// an animation, keeps the joint's own transform), joint by joint.
bool mDoExt_McaMorfSO::nativePose(J3DTransformInfo* o_info, Quaternion* o_quat, u16 i_capacity) {
    if (mpModel == NULL || o_info == NULL || o_quat == NULL || nativeHasCallbacks() ||
        mpModel->getModelData()->getJointNum() > i_capacity)
    {
        return false;
    }
    if (mpAnm != NULL) {
        mpAnm->setFrame(mFrameCtrl.getFrame());
    }
    J3DModelData* data = mpModel->getModelData();
    const u16 joints = data->getJointNum();
    for (u16 jnt = 0; jnt < joints; jnt++) {
        J3DTransformInfo* info = &o_info[jnt];
        if (mpAnm == NULL) {
            *info = data->getJointNodePointer(jnt)->getTransformInfo();
        } else {
            getTransform(jnt, info);
        }
        JMAEulerToQuat(info->mRotation.x, info->mRotation.y, info->mRotation.z, &o_quat[jnt]);
    }
    return true;
}

bool mDoExt_McaMorfSO::nativeModelCalcPartial(unsigned long long visit) {
    if (mpModel == NULL || mpAnm == NULL || mCurMorf < 1.0f) {
        return false;
    }
    mpAnm->setFrame(mFrameCtrl.getFrame());
    mpModel->getModelData()->getJointNodePointer(0)->setMtxCalc(this);
    return mpModel->nativeCalcPartial(visit);
}

void mDoExt_McaMorfSO::nativeCalcAs(J3DAnmTransform* anm, f32 frame) {
    J3DAnmTransform* const anmNow = mpAnm;
    const f32 frameNow = mFrameCtrl.getFrame();
    const f32 curNow = mCurMorf;
    const f32 prevNow = mPrevMorf;
    const bool noneNow = mMorfNone;  // (a villager's joint callback turns it on and off)
    mpAnm = anm;
    mFrameCtrl.setFrame(frame);
    mCurMorf = 1.0f;
    modelCalc();
    mpAnm = anmNow;
    mFrameCtrl.setFrame(frameNow);
    mCurMorf = curNow;
    mPrevMorf = prevNow;
    mMorfNone = noneNow;
}

void mDoExt_McaMorfSO::nativeKeepPose(J3DAnmTransform* anm, f32 frame, unsigned long long mask) {
    if (mpModel == NULL || mpTransformInfo == NULL || mpQuat == NULL || anm == NULL) {
        return;
    }
    J3DAnmTransform* const anmNow = mpAnm;
    const f32 frameNow = anm->getFrame();  // (a villager sets its second animation before this)
    mpAnm = anm;
    anm->setFrame(frame);
    const u16 joints = mpModel->getModelData()->getJointNum();
    for (u16 jnt = 0; jnt < joints && jnt < 64; jnt++) {
        if ((mask >> jnt) & 1) {
            // calc()'s branch outside a blend, without the matrix.
            J3DTransformInfo* info = &mpTransformInfo[jnt];
            getTransform(jnt, info);
            JMAEulerToQuat(info->mRotation.x, info->mRotation.y, info->mRotation.z, &mpQuat[jnt]);
        }
    }
    anm->setFrame(frameNow);
    mpAnm = anmNow;
}

// ---- logic.txt jointmask (include/d/d_native_logic.h), package logic 2026-12-03 ----
// J3DModel::mNativeJointState: 0 none, 1 watched (reads after a learning or
// verify calc are checked), 2 a partial calc pending (record), 3 watched after
// a culljoints calc (as 1 until the draw phase), 4 watched after a verify calc
// whose record is still to be checked (record).
extern "C" {
extern unsigned duskNativeLogicTick __attribute__((weak));
}
//
// On a logic tick whose picture is not drawn, a morph's model makes only the
// joints the game reads before the model's next calc (and their parents, and
// the root, whose matrix moving collision may hold by pointer). Learned per
// slot (model data and the profile whose execute calcs it); every read goes
// through J3DModel::getAnmMtx/setAnmMtx, which ask dNativeJoints_Access while
// the model is watched (state 1) or a partial calc is pending (state 2).
namespace {
// A sampled verify calc costs three whole ones: one in 64.
enum { kJointSlots = 64, kJointRecords = 96, kJointLearn = 8, kJointWarm = 8, kJointSample = 64 };
struct JointSlot {
    // Key: model data, executing profile and joint count. A model data freed
    // with its archive and another loaded at the same address with another
    // joint count takes the slot again; the report never reads the data.
    J3DModelData* data;
    s16 prof;
    u16 jointNum;
    bool banned, noGain, ready;
    bool callbacks;          // a joint has a callback: taken only where the fields it reads are named
    u8 learned;              // whole calcs whose reads were recorded
    u32 served, verified;    // partial calcs served, verify calcs
    unsigned long long read; // joints read (learning), then the set made
    unsigned long long visit;
    u32 checks, mismatches;  // since start (report)
    u8 banReason;            // 1 joints differ, 4 draw calc differs, 5 pose differs
};
JointSlot l_jointSlots[kJointSlots];
// The fields of the actor its joint callbacks read, as they were at the calc of a record, side by
// side in chunks of one store. E_KR and E_YR turn their angles again after the calc, in the same
// execute: a whole calc owed to that tick's draw would show the joints one tick ahead of the
// original.
enum { kJointChunk = 32, kJointChunks = 128, kJointFieldChunks = 7 };
u8 l_jointChunks[kJointChunks][kJointChunk];
u32 l_jointChunksUsed[kJointChunks / 32];
struct JointRecord {
    J3DModel* model;
    mDoExt_McaMorfSO* morf;
    J3DAnmTransform* anm;
    f32 frame;
    Vec scale;
    Mtx base;
    unsigned long long visit;
    u32 tick;
    u8 slot;
    bool deferEnvelope;
    bool cull;          // culljoints: the actor was not drawn in the last picture
    u8 chunks;          // those of `chunk` in use: the callbacks' fields, 0 none
    u8 chunk[kJointFieldChunks];
    s16 prof;
    NativeJointFields fields;  // what names them; NULL: cullFields
    void* actor;
    fpc_ProcID owner;   // the process whose execute made the calc
};
JointRecord l_jointRecords[kJointRecords];
#if defined(DUSK_GAME_DIAGNOSTICS)
// ab=logic:culljoints (dev_console.cpp DLJOINTS): calcs of unseen actors made
// in part, the joints they left out, whole calcs owed after all.
struct {
    unsigned calcs, left, owed;
} l_cullBlock;
#endif
unsigned l_jointRecordNext;
bool l_jointInRule;  // the rule's own whole calcs go the original way
NativeJointFields l_jointFields;  // given for the calc under way (nativeModelCalc)
u32 jointTick() { return &duskNativeLogicTick ? duskNativeLogicTick : 0; }

unsigned long long allJoints(J3DModelData* data) {
    const u16 joints = data->getJointNum();
    return joints >= 64 ? ~0ull : (1ull << joints) - 1;
}
int popCount(unsigned long long v) {
    int n = 0;
    for (; v != 0; v &= v - 1) n++;
    return n;
}

unsigned l_jointSlotResets;

JointSlot* jointSlot(J3DModelData* data, s16 prof, int* index) {
    const u16 jointNum = data->getJointNum();
    for (int pass = 0; pass < 2; pass++) {
    for (int i = 0; i < kJointSlots; i++) {
        JointSlot& e = l_jointSlots[i];
        const bool same = e.data == data && e.prof == prof;
        if (same && e.jointNum == jointNum) {
            *index = i;
            return &e;
        }
        if (e.data == NULL || same) {
            e = JointSlot();
            e.data = data;
            e.prof = prof;
            e.jointNum = jointNum;
            // Joint callbacks run inside the calc and may keep what they read:
            // such a model data is never taken (its calc stays whole), but
            // where culljoints knows what they read (cullFields).
            for (u16 j = 0; j < data->getJointNum(); j++) {
                if (data->getJointNodePointer(j)->getCallBack() != NULL) e.callbacks = true;
            }
            *index = i;
            return &e;
        }
    }
    // Full: first take back the slots that never learned (banned for their
    // joint callbacks; a crowd of NPCs has one model data each),
    // else start the table again. A pending partial calc keeps its inputs in
    // its record, so it is still made whole exactly.
    if (pass == 0) {
        bool freed = false;
        for (int i = 0; i < kJointSlots; i++) {
            JointSlot& e = l_jointSlots[i];
            // (Such a slot never set a model's state: nothing points to it.)
            if (e.served == 0 && e.verified == 0 && e.learned == 0 && e.banReason == 0) {
                e = JointSlot();
                freed = true;
            }
        }
        if (!freed) {
            for (int i = 0; i < kJointSlots; i++) l_jointSlots[i] = JointSlot();
            l_jointSlotResets++;
        }
    }
    }
    return NULL;
}

void banSlot(int slot, u8 reason) {
    JointSlot& e = l_jointSlots[slot];
    if (!e.banned) {
        e.banned = true;
        e.banReason = reason;
        if (dNativeLogic::census.jmMismatches < 8) {
            OSReport("Native logic jointmask: profile %d model data %p banned (reason %u)\n", int(e.prof),
                     (void*)e.data, unsigned(reason));
        }
    }
}

// The morph's original modelCalc, past the rule.
void wholeCalc(mDoExt_McaMorfSO* morf) {
    const bool outer = l_jointInRule;
    l_jointInRule = true;
    morf->modelCalc();
    l_jointInRule = outer;
}

void dropRecord(JointRecord& r) {
    for (; r.chunks != 0; r.chunks--) {
        const unsigned chunk = r.chunk[r.chunks - 1];
        l_jointChunksUsed[chunk / 32] &= ~(1u << chunk % 32);
    }
    r.model = NULL;
}

int cullFields(s16 prof, void* actor, NativeJointSpan* o_spans);

// A record's fields between the actor and `bytes`, one after another; their size.
unsigned moveFields(const NativeJointSpan* spans, int count, u8* bytes, bool toActor) {
    unsigned size = 0;
    for (int i = 0; i < count; i++) {
        if (toActor) std::memcpy(spans[i].at, bytes + size, spans[i].size);
        else std::memcpy(bytes + size, spans[i].at, spans[i].size);
        size += spans[i].size;
    }
    return size;
}

// The fields a new record's callbacks read, kept; false when the store has no room for them.
bool keepFields(JointRecord& r, const NativeJointSpan* spans, int count) {
    unsigned size = 0;
    for (int i = 0; i < count; i++) size += spans[i].size;
    u8 bytes[kJointFieldChunks * kJointChunk];
    if (size > sizeof(bytes)) return false;
    moveFields(spans, count, bytes, false);
    for (unsigned at = 0; at < size; at += kJointChunk) {
        unsigned word = 0;
        while (word < kJointChunks / 32 && l_jointChunksUsed[word] == ~0u) word++;
        if (word == kJointChunks / 32) {
            dropRecord(r);
            return false;
        }
        const unsigned bit = __builtin_ctz(~l_jointChunksUsed[word]);
        l_jointChunksUsed[word] |= 1u << bit;
        r.chunk[r.chunks++] = u8(word * 32 + bit);
        std::memcpy(l_jointChunks[word * 32 + bit], bytes + at, kJointChunk);
    }
    return true;
}

// Whether a record is of culljoints, for its own counts (Midna's are in the jointmask line alone).
bool ofCullJoints(const JointRecord& r) {
    return r.cull && r.prof != fpcNm_MIDNA_e;
}

// The whole calc of a recorded partial tick: its animation, frame, base matrix,
// scale and joint callback inputs; the joints the partial calc made keep what
// they hold now (the game may have written them), the others get the recorded
// tick's values.
void catchUp(J3DModel* model, JointRecord& r) {
    model->mNativeJointState = 0;
    model->mNativeJointIndex = 0;
    J3DModelData* data = model->getModelData();
    const u16 joints = data->getJointNum();
    Mtx kept[64];
    u8 flagsKept[64];
    J3DMtxBuffer* buffer = model->getMtxBuffer();
    for (u16 j = 0; j < joints; j++) {
        if ((r.visit >> j) & 1) {
            MTXCopy(buffer->getAnmMtx(j), kept[j]);
            flagsKept[j] = buffer->getScaleFlag(j);
        }
    }
    Mtx baseNow;
    MTXCopy(model->getBaseTRMtx(), baseNow);
    const Vec scaleNow = *model->getBaseScale();
    const f32 anmFrameNow = r.anm->getFrame();
    J3DAnmTransform* const morfAnm = r.morf->getAnm();
    const f32 morfAnmFrameNow = morfAnm != NULL ? morfAnm->getFrame() : 0.0f;
    // The joint callbacks' scratch, which whoever reads the joint may be using.
    Mtx stackNow, scratchNow;
    MTXCopy(mDoMtx_stack_c::get(), stackNow);
    MTXCopy(*calc_mtx, scratchNow);
    model->setBaseTRMtx(r.base);
    model->setBaseScale(r.scale);
    NativeJointSpan spans[kNativeJointSpans];
    u8 fieldsNow[kJointFieldChunks * kJointChunk];
    int fields = 0;
    if (r.chunks != 0) {
        fields = r.fields != NULL ? r.fields(r.actor, spans) : cullFields(r.prof, r.actor, spans);
        moveFields(spans, fields, fieldsNow, false);
        u8 bytes[kJointFieldChunks * kJointChunk];
        for (unsigned i = 0; i < r.chunks; i++) std::memcpy(bytes + i * kJointChunk, l_jointChunks[r.chunk[i]], kJointChunk);
        moveFields(spans, fields, bytes, true);
    }
    // Skin matrices: made by that calc from the joints as it left them, or by
    // viewCalc from the final joints when the recorded tick deferred them (rule
    // "skin"), whatever this tick does.
    const bool deferNow = J3DModel::sNativeDeferEnvelope;
    J3DModel::sNativeDeferEnvelope = r.deferEnvelope;
    const bool outer = l_jointInRule;
    l_jointInRule = true;
    r.morf->nativeCalcAs(r.anm, r.frame);
    l_jointInRule = outer;
    J3DModel::sNativeDeferEnvelope = deferNow;
    moveFields(spans, fields, fieldsNow, true);
    MTXCopy(stackNow, mDoMtx_stack_c::get());
    MTXCopy(scratchNow, *calc_mtx);
    model->setBaseTRMtx(baseNow);
    model->setBaseScale(scaleNow);
    r.anm->setFrame(anmFrameNow);
    if (morfAnm != NULL) morfAnm->setFrame(morfAnmFrameNow);
    for (u16 j = 0; j < joints; j++) {
        if ((r.visit >> j) & 1) {
            MTXCopy(kept[j], buffer->getAnmMtx(j));
            buffer->setScaleFlag(j, flagsKept[j]);
        }
    }
#if defined(DUSK_GAME_DIAGNOSTICS)
    l_cullBlock.owed += ofCullJoints(r);
#endif
    dropRecord(r);
}

JointRecord* recordOf(J3DModel* model) {
    const unsigned index = model->mNativeJointIndex;
    if (index == 0 || index > kJointRecords) return NULL;
    JointRecord& r = l_jointRecords[index - 1];
    return r.model == model ? &r : NULL;
}

// Verify: the whole calc a catch-up would make, against the matrices the
// original's calc left. Made at the model's next calc or draw, the last moment
// the rule could owe it, so what the game wrote after the calc shows.
void checkCatchUp(J3DModel* model, JointRecord& r) {
    JointSlot& slot = l_jointSlots[r.slot];
    if (slot.data != model->getModelData() || slot.banned) {
        dropRecord(r);
        return;
    }
    const int slotIndex = r.slot;
    const unsigned long long visit = r.visit;
    J3DMtxBuffer* const buffer = model->getMtxBuffer();
    mDoExt_McaMorfSO* const morf = r.morf;
    J3DTransformInfo* const info = morf->getOldTransInfo();
    Quaternion* const quat = morf->getOldQuaternion();
    const u16 joints = model->getModelData()->getJointNum();
    Mtx all[64];
    J3DTransformInfo infoKept[64];
    Quaternion quatKept[64];
    for (u16 j = 0; j < joints; j++) MTXCopy(buffer->getAnmMtx(j), all[j]);
    if (info != NULL && quat != NULL) {
        std::memcpy(infoKept, info, joints * sizeof(J3DTransformInfo));
        std::memcpy(quatKept, quat, joints * sizeof(Quaternion));
    }
    // Joints the game would not have written yet: start from stale matrices so
    // a catch-up that does not make them shows.
    for (u16 j = 0; j < joints; j++) {
        if (!((visit >> j) & 1)) std::memset(buffer->getAnmMtx(j), 0, sizeof(Mtx));
    }
    const bool pose = info != NULL && quat != NULL && morf->nativeHasCallbacks();  // (settle: it is that calc's)
    if (pose) {
        std::memset(static_cast<void*>(info), 0, joints * sizeof(J3DTransformInfo));
        std::memset(static_cast<void*>(quat), 0, joints * sizeof(Quaternion));
    }
    const u8 envelopeBefore = model->mNativeEnvelopePending;
    catchUp(model, r);
    model->mNativeEnvelopePending = envelopeBefore;
    bool same = true;
    if (pose) {
        morf->getOldQuaternion();
        same = std::memcmp(info, infoKept, joints * sizeof(J3DTransformInfo)) == 0 &&
               std::memcmp(quat, quatKept, joints * sizeof(Quaternion)) == 0;
    }
    if (info != NULL && quat != NULL) {
        std::memcpy(info, infoKept, joints * sizeof(J3DTransformInfo));
        std::memcpy(quat, quatKept, joints * sizeof(Quaternion));
    }
    dNativeLogic::census.jmCatchChecks++;
    for (u16 j = 0; j < joints; j++) {
        if (std::memcmp(all[j], buffer->getAnmMtx(j), sizeof(Mtx)) != 0) same = false;
        MTXCopy(all[j], buffer->getAnmMtx(j));
    }
    if (!same) {
        dNativeLogic::census.jmCatchMismatches++;
        slot.mismatches++;
        banSlot(slotIndex, 4);
    }
}

// The end of a watch (states 1, 3 and 4).
void endWatch(J3DModel* model) {
    if (model->mNativeJointState == 4) {
        if (JointRecord* r = recordOf(model)) checkCatchUp(model, *r);
    }
    model->mNativeJointState = 0;
    model->mNativeJointIndex = 0;
}

// A pending partial calc is settled before the model's next calc: a blend that
// starts reads the pose the last calc kept, which the partial calc did not
// keep for the joints it left out.
void settle(J3DModel* model) {
    if (model->mNativeJointState == 2) {
        JointRecord* r = recordOf(model);
        if (r == NULL) {
            dNativeLogic::census.jmLost++;
        } else {
            if (r->morf->getMorfRatio() < 1.0f) {
                dNativeLogic::census.jmPoseKept++;
                if (r->morf->nativeHasCallbacks()) {
                    catchUp(model, *r);  // Midna's joints are of two animations, her hair scaled
                } else {
                    r->morf->nativeKeepPose(r->anm, r->frame, allJoints(model->getModelData()) & ~r->visit);
                }
            }
            dropRecord(*r);
        }
    }
    endWatch(model);
}

JointRecord* newRecord() {
    // A record still pending after 64 ticks belongs to a model that was not
    // calculated or drawn again (E_TT far away). It is given up when the
    // process that made the calc is gone, and its model with it. While that
    // process lives the model may come into view without another calc: the whole
    // calc is made first when the model and morph are surely the actor's own
    // (the model its culling box follows), else the record is kept.
    for (unsigned n = 0; n < kJointRecords; n++) {
        const unsigned i = (l_jointRecordNext + n) % kJointRecords;
        JointRecord& r = l_jointRecords[i];
        if (r.model != NULL) {
            if (jointTick() - r.tick <= 64) continue;
            if (base_process_class* owner = fpcM_SearchByID(r.owner)) {
                if (!fopAcM_IsActor(owner) || r.morf->getModel() != r.model ||
                    fopAcM_GetMtx((fopAc_ac_c*)owner) != r.model->getBaseTRMtx() ||
                    r.model->mNativeJointState != 2 || recordOf(r.model) != &r)
                {
                    r.tick = jointTick();  // asked again 64 ticks later
                    continue;
                }
                catchUp(r.model, r);
                dNativeLogic::census.cjOld++;
            }
            dropRecord(r);
        }
        l_jointRecordNext = (i + 1) % kJointRecords;
        return &r;
    }
    return NULL;
}

// culljoints (include/d/d_native_logic.h): the profiles reviewed for it, and the fields of the
// actor their joint callbacks read; -1 for any other profile, 0 for one without a callback.
// - Every read of a joint matrix outside the calc goes through getAnmMtx (it
//   is learned or caught up). Their emitters copy the matrix they are given
//   (setGlobalSRTMatrix, setGlobalRTMatrix); nothing keeps its address.
// - The joint callbacks (nodeCallBack, ctrlJoint) only rotate their own joint
//   by these fields (the debug registers are the constant 0), and write that
//   joint's matrix and J3DSys::mCurrentMtx; their scratch (mDoMtx_stack_c,
//   calc_mtx) is written again before any read after the calc, but by E_BU
//   (jointsAlways). So a joint left out loses nothing but its own matrix.
int cullFields(s16 prof, void* actor, NativeJointSpan* o_spans) {
    int count = 0;
    const auto take = [&](auto& first, auto& last) { o_spans[count++] = nativeJointSpan(first, last); };
    switch (prof) {
    case fpcNm_E_BA_e:
    case fpcNm_E_DB_e:
    case fpcNm_E_DK_e:
    case fpcNm_E_GE_e:
    case fpcNm_E_GM_e:
    case fpcNm_E_GS_e:
    case fpcNm_E_HB_e:
    case fpcNm_E_MM_e:
    case fpcNm_E_MS_e:
    case fpcNm_E_OT_e:
    case fpcNm_E_RB_e:
    case fpcNm_E_S1_e:
    case fpcNm_E_SM_e:
    case fpcNm_E_WS_e:
        return 0;
    case fpcNm_B_GG_e: {
        daB_GG_c* a = (daB_GG_c*)actor;
        take(a->field_0x6be, a->mArmL2Rot);
        return count;
    }
    case fpcNm_E_BS_e: {
        e_bs_class* a = (e_bs_class*)actor;
        take(a->field_0x6aa, a->field_0x6b2);
        return count;
    }
    case fpcNm_E_BU_e: {
        e_bu_class* a = (e_bu_class*)actor;
        take(a->jaw_rot, a->jaw_rot);
        return count;
    }
    case fpcNm_E_CR_e: {
        e_cr_class* a = (e_cr_class*)actor;
        take(a->head_rot, a->head_rot);
        return count;
    }
    case fpcNm_E_DD_e: {
        e_dd_class* a = (e_dd_class*)actor;
        take(a->field_0x6b8, a->field_0x6bc);
        return count;
    }
    case fpcNm_E_DN_e: {
        e_dn_class* a = (e_dn_class*)actor;
        take(a->field_0x6f6, a->field_0x6fa);
        take(a->field_0x762, a->field_0x830);
        return count;
    }
    case fpcNm_E_GI_e: {
        daE_GI_c* a = (daE_GI_c*)actor;
        take(a->field_0x67e, a->field_0x67e);
        return count;
    }
    case fpcNm_E_HM_e: {
        daE_HM_c* a = (daE_HM_c*)actor;
        take(a->field_0x5c0, a->field_0x5d2);
        return count;
    }
    case fpcNm_E_KK_e: {
        daE_KK_c* a = (daE_KK_c*)actor;
        take(a->field_0x758, a->field_0x758);
        return count;
    }
    case fpcNm_E_KR_e: {
        e_kr_class* a = (e_kr_class*)actor;
        take(a->field_0xe7c, a->field_0xebc);
        return count;
    }
    case fpcNm_E_MF_e: {
        // (Its tail joints index field_0x742 past its end, into the fields up to field_0x806.)
        e_mf_class* a = (e_mf_class*)actor;
        take(a->field_0x6d6, a->field_0x6da);
        take(a->field_0x742, a->field_0x812);
        return count;
    }
    case fpcNm_E_OC_e: {
        daE_OC_c* a = (daE_OC_c*)actor;
        take(a->field_0x6d0, a->field_0x6d2);
        return count;
    }
    case fpcNm_E_PH_e: {
        daE_PH_c* a = (daE_PH_c*)actor;
        take(a->mHeadRotX, a->mHeadRotY);
        return count;
    }
    case fpcNm_E_RD_e: {
        // (Without this rule d_a_e_rd.cpp has its own for the ordinary ones, `rdjoints`.)
        e_rd_class* a = (e_rd_class*)actor;
        take(a->aim_type, a->head_angle_y);
        take(a->field_0xa32, a->field_0xa32);
        take(a->field_0xabc, a->field_0xade);
        return count;
    }
    case fpcNm_E_SF_e: {
        e_sf_class* a = (e_sf_class*)actor;
        take(a->mHeadAngleY, a->mHeadBobAngleY);
        return count;
    }
    case fpcNm_E_SH_e: {
        e_sh_class* a = (e_sh_class*)actor;
        take(a->field_0x6ac, a->field_0x6ae);
        return count;
    }
    case fpcNm_E_ST_e: {
        e_st_class* a = (e_st_class*)actor;
        take(a->mStFeet, a->mStFeet);
        return count;
    }
    case fpcNm_E_TT_e: {
        daE_TT_c* a = (daE_TT_c*)actor;
        take(a->mFootJoints, a->mFootJoints);
        return count;
    }
    case fpcNm_E_WB_e: {
        e_wb_class* a = (e_wb_class*)actor;
        take(a->field_0x688, a->field_0x688);
        take(a->field_0x6d8, a->field_0x6de);
        take(a->body_angle, a->leader);
        return count;
    }
    case fpcNm_E_WW_e: {
        daE_WW_c* a = (daE_WW_c*)actor;
        take(a->field_0x67c, a->field_0x67e);
        return count;
    }
    case fpcNm_E_YR_e: {
        e_yr_class* a = (e_yr_class*)actor;
        take(a->field_0xe84, a->field_0xec4);
        return count;
    }
    default:
        return -1;
    }
}
// Joints made whoever reads them: E_BU's execute goes on with the calc_mtx its jaw's callback leaves,
// and the callback of Midna's right hand (19) puts back the animation her waist and legs (20 on) move by.
unsigned long long jointsAlways(const JointSlot& slot) {
    return 1ull | (slot.prof == fpcNm_E_BU_e ? 1ull << 17 : 0) |
           (slot.prof == fpcNm_MIDNA_e && slot.read >> 20 != 0 ? 1ull << 19 : 0);
}

// The joints of the slot's calcs from now on: those read, their parents and the root.
void setVisit(JointSlot& slot) {
    J3DJoint* root = slot.data->getJointTree().getRootNode();
    const unsigned long long all = allJoints(slot.data);
    slot.visit = root != NULL ? root->nativeRequiredJoints(slot.read | jointsAlways(slot)) : all;
    slot.ready = true;
    // Fewer than a quarter of the joints left out: not worth it.
    slot.noGain = popCount(all & ~slot.visit) * 4 < int(slot.jointNum);
}

// The record of a calc made now with the joints of `visit`; false (nothing
// kept) when the fields its callbacks read find no room.
bool fillRecord(JointRecord& r, mDoExt_McaMorfSO* morf, unsigned long long visit, int slot, bool cull,
                NativeJointFields named, const NativeJointSpan* spans, int fields)
{
    J3DModel* model = morf->getModel();
    if (!keepFields(r, spans, l_jointSlots[slot].callbacks ? fields : 0)) return false;
    r.model = model;
    r.morf = morf;
    r.anm = morf->getAnm();
    r.frame = morf->nativeFrame();
    r.scale = *model->getBaseScale();
    MTXCopy(model->getBaseTRMtx(), r.base);
    r.visit = visit;
    r.tick = jointTick();
    r.slot = u8(slot);
    r.deferEnvelope = J3DModel::sNativeDeferEnvelope;
    r.cull = cull;
    r.prof = l_jointSlots[slot].prof;
    r.fields = named;
    r.actor = dNativeLogic::g_execProcess;
    r.owner = fpcM_GetID(dNativeLogic::g_execProcess);
    return true;
}
}  // namespace

bool mDoExt_McaMorfSO::nativeJointRule() {
    J3DModel* model = mpModel;
    if (l_jointInRule) {
        return false;
    }
    if (model->mNativeJointState != 0) {
        settle(model);
    }
    if (dNativeLogic::g_execProcess == NULL) {
        return false;
    }
    const s16 prof = ((base_process_class*)dNativeLogic::g_execProcess)->profname;
    // culljoints: the executing actor's own model, reviewed. On a drawing tick
    // its joints are left out while the last picture did not show it; on any
    // other tick this is what lets jointmask take a model with callbacks.
    fopAc_ac_c* const actor = (fopAc_ac_c*)dNativeLogic::g_execProcess;
    // Midna names her fields only while nothing shows her (d_a_midna.cpp).
    const bool midna = prof == fpcNm_MIDNA_e;
    const unsigned cullMode = midna ? dNativeLogic::config().hiddenMidna : dNativeLogic::config().cullJoints;
    const NativeJointFields named = l_jointFields;
    NativeJointSpan spans[kNativeJointSpans];
    int fields = -1;
    if (cullMode != dNativeLogic::Off) {
        fields = named != NULL ? named(actor, spans) : cullFields(prof, actor, spans);
        if (fields >= 0 && fopAcM_GetMtx(actor) != model->getBaseTRMtx()) {
            fields = -1;
        }
    }
    const bool cull = !J3DModel::sNativeTickNoDraw;
    if (cull && (fields < 0 || !(midna || fopAcM_CheckCondition(actor, fopAcCnd_NODRAW_e)))) {
        return false;
    }
    unsigned mode = cull ? cullMode : dNativeLogic::config().jointMask;
    if (mode == dNativeLogic::Off) {
        return false;
    }
    if (fields > 0) {
        mode = cullMode;
    }
    dNativeLogic::Census& census = dNativeLogic::census;
    const bool unseen = cull && !midna;  // (culljoints' own counts)
    census.jmAsked++;
    census.cjAsked += unseen;
    if ((prof == fpcNm_E_RD_e && fields < 0 && dNativeLogic::config().rdJoints != dNativeLogic::Off) ||
        (midna && fields < 0) || prof == fpcNm_ALINK_e)
    {
        census.jmOff++;
        return false;
    }
    if (mpAnm == NULL || mCurMorf < 1.0f || (nativeHasCallbacks() && named == NULL)) {
        census.jmBlend++;
        return false;
    }
    J3DModelData* data = model->getModelData();
    if (model->mDeformData || model->mSkinDeform || model->mVtxColorCalc || model->mUnkCalc1 || model->mUnkCalc2 ||
        model->mCalcCallBack != NULL || model->checkFlag(J3DMdlFlag_SkinPosCpu | J3DMdlFlag_SkinNrmCpu))
    {
        census.jmShape++;
        return false;
    }
    int slotIndex = -1;
    JointSlot* slot = data->getJointNum() <= 64 ? jointSlot(data, prof, &slotIndex) : NULL;
    if (slot == NULL) {
        census.jmSize++;
        return false;
    }
    if (dComIfGp_event_runCheck()) {
        census.jmEvent++;
        return false;
    }
    if (slot->banned || slot->noGain || (slot->callbacks && fields <= 0)) {
        census.jmBanned++;
        return false;
    }
    if (slot->learned < kJointLearn) {
        // Learning: the whole calc, then its reads are recorded.
        wholeCalc(this);
        slot->learned++;
        model->mNativeJointState = cull ? 3 : 1;
        model->mNativeJointIndex = u8(slotIndex + 1);
        census.jmLearn++;
        census.cjLearn += unseen;
        return true;
    }
    if (!slot->ready) {
        setVisit(*slot);
        if (slot->noGain) {
            census.jmBanned++;
            return false;
        }
    }
    const unsigned long long visit = slot->visit;
    const bool verify = mode == dNativeLogic::Verify || slot->verified < kJointWarm ||
                        (slot->served + slot->verified) % kJointSample == 0;
    JointRecord* record = newRecord();
    if (record != NULL && !fillRecord(*record, this, visit, slotIndex, cull, named, spans, fields)) {
        record = NULL;
    }
    if (!verify && record == NULL) {
        census.jmSize++;
        wholeCalc(this);
        return true;
    }
    if (verify) {
        // The partial calc, then the original's whole calc, which stays:
        // the joints made must be the same bit for bit, and the pose a blend
        // start would keep; the whole calc a catch-up would make from the
        // record is compared later (checkCatchUp).
        slot->verified++;
        census.jmVerify++;
        census.cjVerify += unseen;
        const u16 joints = data->getJointNum();
        Mtx made[64];
        if (!nativeModelCalcPartial(visit)) {
            if (record != NULL) dropRecord(*record);
            wholeCalc(this);
            return true;
        }
        for (u16 j = 0; j < joints; j++) {
            if ((visit >> j) & 1) MTXCopy(model->getMtxBuffer()->getAnmMtx(j), made[j]);
        }
        wholeCalc(this);
        census.jmChecks++;
        slot->checks++;
        bool same = true;
        for (u16 j = 0; j < joints; j++) {
            if (((visit >> j) & 1) && std::memcmp(made[j], model->getMtxBuffer()->getAnmMtx(j), sizeof(Mtx)) != 0) {
                same = false;
            }
        }
        if (!same) {
            census.jmMismatches++;
            slot->mismatches++;
            banSlot(slotIndex, 1);
        }
        // The pose kept for the joints left out (checkCatchUp looks at Midna's).
        if (mpTransformInfo != NULL && getOldQuaternion() != NULL && !nativeHasCallbacks()) {
            J3DTransformInfo infoNow[64];
            Quaternion quatNow[64];
            std::memcpy(infoNow, mpTransformInfo, joints * sizeof(J3DTransformInfo));
            std::memcpy(quatNow, mpQuat, joints * sizeof(Quaternion));
            nativeKeepPose(mpAnm, mFrameCtrl.getFrame(), allJoints(data) & ~visit);
            mpAnm->setFrame(mFrameCtrl.getFrame());
            if (std::memcmp(infoNow, mpTransformInfo, joints * sizeof(J3DTransformInfo)) != 0 ||
                std::memcmp(quatNow, mpQuat, joints * sizeof(Quaternion)) != 0)
            {
                census.jmMismatches++;
                slot->mismatches++;
                banSlot(slotIndex, 5);
            }
            std::memcpy(mpTransformInfo, infoNow, joints * sizeof(J3DTransformInfo));
            std::memcpy(mpQuat, quatNow, joints * sizeof(Quaternion));
        }
        // Reads after this calc of a joint the partial calc leaves out.
        model->mNativeJointState = record != NULL ? 4 : cull ? 3 : 1;
        model->mNativeJointIndex = u8((record != NULL ? record - l_jointRecords : slotIndex) + 1);
        return true;
    }
    if (!nativeModelCalcPartial(visit)) {
        dropRecord(*record);
        wholeCalc(this);
        return true;
    }
    slot->served++;
    census.jmServed++;
    census.cjServed += unseen;
    const int made = popCount(visit & allJoints(data));
    census.jmJointsMade += made;
    census.jmJointsLeft += data->getJointNum() - made;
#if defined(DUSK_GAME_DIAGNOSTICS)
    l_cullBlock.calcs += unseen;
    l_cullBlock.left += unseen ? data->getJointNum() - made : 0;
#endif
    model->mNativeJointState = 2;
    model->mNativeJointIndex = u8(record - l_jointRecords + 1);
    return true;
}

void mDoExt_McaMorfSO::nativeModelCalc(NativeJointFields fields) {
    l_jointFields = fields;
    modelCalc();
    l_jointFields = NULL;
}

// A joint read after a calc of the slot: its next partial calcs make it too. True: they did not.
static bool learnRead(J3DModel* model, JointSlot& slot, unsigned long long bit) {
    if (slot.data != model->getModelData()) return false;
    slot.read |= bit;
    if (!slot.ready || (slot.visit & bit)) return false;
    setVisit(slot);
    return true;
}

// J3DModel::getAnmMtx / setAnmMtx of a watched or pending model.
void dNativeJoints_Access(J3DModel* model, int joint, bool write) {
    const unsigned long long bit = joint >= 0 && joint < 64 ? 1ull << joint : ~0ull;
    (void)write;
    if (model->mNativeJointState != 0 && model->mNativeJointState != 2) {
        JointRecord* const checked = model->mNativeJointState == 4 ? recordOf(model) : NULL;
        const bool cull = model->mNativeJointState == 3 || (checked != NULL && checked->cull);
        if ((cull && dNativeLogic::g_execProcess == NULL) || (model->mNativeJointState == 4 && checked == NULL)) {
            // culljoints: the watch after a learning or verify calc ends at the
            // draw phase (a draw's reads are not learned, as at its hooks).
            endWatch(model);
            return;
        }
        const unsigned index = checked != NULL ? checked->slot + 1u : model->mNativeJointIndex;
        if (index == 0 || index > kJointSlots) return;
        dNativeLogic::census.jmReadMismatches += learnRead(model, l_jointSlots[index - 1], bit);
        // The rule would have made the whole calc now: what the game writes there from here on stays.
        if (checked != NULL) checked->visit |= bit;
        return;
    }
    if (model->mNativeJointState == 2) {
        JointRecord* r = recordOf(model);
        if (r == NULL) {
            dNativeLogic::census.jmLost++;
            model->mNativeJointState = 0;
            model->mNativeJointIndex = 0;
            return;
        }
        if (!(r->visit & bit)) {
            if (r->cull && dNativeLogic::g_execProcess == NULL) {
                // culljoints: a read in the draw phase (the level-of-detail
                // choice reads joints before the entry) is a draw of the
                // model, as for jointmask's draw hooks: the whole calc first,
                // and no ban (draw reads are not learned).
                dNativeLogic::census.cjCatchDraw += ofCullJoints(*r);
                dNativeLogic::census.jmCatchDraw++;
                catchUp(model, *r);
                return;
            }
            // A joint the partial calc left out: the whole calc first.
            dNativeLogic::census.jmLateRead++;
            dNativeLogic::census.cjCatchRead += ofCullJoints(*r);
            learnRead(model, l_jointSlots[r->slot], bit);
            catchUp(model, *r);
        }
    }
}

void dNativeJoints_BeforeCalc(J3DModel* model) {
    settle(model);
}

#if defined(DUSK_GAME_DIAGNOSTICS)
void dNativeJoints_takeBlock(unsigned& calcs, unsigned& left, unsigned& owed) {
    calcs = l_cullBlock.calcs;
    left = l_cullBlock.left;
    owed = l_cullBlock.owed;
    l_cullBlock = {};
}
#endif

// A partial calc the rule does not make itself (E_BA on an undrawn tick): the
// joints it makes are newer than a pending calc, which still owes the others;
// the skin matrices wait for the draw (nativeCalcPartial).
void dNativeJoints_BeforePartial(J3DModel* model, unsigned long long visit) {
    if (model->mNativeJointState == 2) {
        if (JointRecord* r = recordOf(model)) {
            r->visit |= visit;
            r->deferEnvelope = true;
            return;
        }
        dNativeLogic::census.jmLost++;
    }
    endWatch(model);
}

// A draw (calcMaterial, entry, viewCalc) of a model whose last calc was
// partial gets the whole calc of that tick; reads in the draw are not learned.
void dNativeJoints_BeforeDraw(J3DModel* model) {
    if (model->mNativeJointState == 2) {
        JointRecord* r = recordOf(model);
        if (r != NULL) {
            dNativeLogic::census.cjCatchDraw += ofCullJoints(*r);
            catchUp(model, *r);
            dNativeLogic::census.jmCatchDraw++;
            return;
        }
        dNativeLogic::census.jmLost++;
    }
    endWatch(model);
}

// The animation the model's last calc read is about to be overwritten in its buffer (Midna's animation
// heaps): what that calc still owes, or a verify calc still compares, is made from it first.
void dNativeJoints_BeforeLoad(J3DModel* model) {
    if (model->mNativeJointState == 2 || model->mNativeJointState == 4) {
        dNativeJoints_BeforeDraw(model);
    }
}

// Census: the slots, banned ones first.
void dNativeJoints_Report() {
    char line[480];
    int at = std::snprintf(line, sizeof(line),
                           "Native logic jointmask slots (table restarts %u; profile:joints made/all served verified checks/mismatches flags):",
                           l_jointSlotResets);
    for (int i = 0; i < kJointSlots && at < int(sizeof(line)) - 48; i++) {
        const JointSlot& e = l_jointSlots[i];
        if (e.data == NULL || (e.served == 0 && e.verified == 0 && !e.banned && !e.callbacks)) continue;
        at += std::snprintf(line + at, sizeof(line) - at, " %d:%d/%d %u %u %u/%u%s%s", int(e.prof),
                            popCount(e.visit & (e.jointNum >= 64 ? ~0ull : (1ull << e.jointNum) - 1)), int(e.jointNum), unsigned(e.served),
                            unsigned(e.verified), unsigned(e.checks), unsigned(e.mismatches),
                            e.banned ? "B" : (e.callbacks && e.served == 0 && e.verified == 0 ? "c" : ""), e.noGain ? "n" : "");
        if (e.banReason) at += std::snprintf(line + at, sizeof(line) - at, "%u", unsigned(e.banReason));
    }
    dNativeLogic::reportLine(line);
}
#endif

void mDoExt_McaMorfSO::getTransform(u16 param_0, J3DTransformInfo* param_1) {
    mpAnm->getTransform(param_0, param_1);
    if (mTranslate) {
        if (param_0 == 0) {
            param_1->mTranslate.x *= mTranslateScale.x;
            param_1->mTranslate.y *= mTranslateScale.y;
            param_1->mTranslate.z *= mTranslateScale.z;
        } else {
            J3DTransformInfo& info = mpModel->getModelData()->getJointNodePointer(param_0)->getTransformInfo();
            param_1->mTranslate.x = info.mTranslate.x;
            param_1->mTranslate.y = info.mTranslate.y;
            param_1->mTranslate.z = info.mTranslate.z;
        }
    }
}

void mDoExt_McaMorfSO::stopZelAnime() {
    if (mpSound != NULL) {
        mpSound->deleteObject();
    }
}

mDoExt_McaMorf2::mDoExt_McaMorf2(J3DModelData* param_0, mDoExt_McaMorfCallBack1_c* param_1,
                                 mDoExt_McaMorfCallBack2_c* param_2, J3DAnmTransform* param_3,
                                 J3DAnmTransform* param_4, int param_5, f32 param_6, int param_7,
                                 int param_8, Z2Creature* param_9, u32 param_10, u32 param_11) {
    create(param_0, param_1, param_2, param_3, param_4, param_5, param_6, param_7, param_8, param_9,
           param_10, param_11);
}

mDoExt_McaMorf2::~mDoExt_McaMorf2() {
    stopZelAnime();
}

 int mDoExt_McaMorf2::create(J3DModelData* param_0, mDoExt_McaMorfCallBack1_c* param_1,
                                 mDoExt_McaMorfCallBack2_c* param_2, J3DAnmTransform* param_3,
                                 J3DAnmTransform* param_4, int param_5, f32 param_6, int param_7,
                                 int param_8, Z2Creature* param_9, u32 param_10, u32 param_11) {
    mpModel = NULL;
    mpTransformInfo = NULL;
    mpQuat = NULL;
    mpSound = NULL;

    if (param_0 == NULL) {
        return 0;
    }

    if (param_0->getMaterialNodePointer(0)->getSharedDisplayListObj() != NULL && param_10 == 0) {
        if (param_0->isLocked()) {
            param_10 = 0x20000;
        } else {
            param_10 = 0x80000;
        }
    }

    mpModel = mDoExt_J3DModel__create(param_0, param_10, param_11);
    if (mpModel == NULL) {
        return 0;
    }

    if (param_10 != 0x80000) {
        mDoExt_changeMaterial(mpModel);
    }

    mpSound = param_9;

    setAnm(param_3, param_4, 0.0f, param_5, 0.0f, param_6, param_7, param_8);
    mPrevMorf = -1.0f;

    mpTransformInfo = JKR_NEW_ARRAY(J3DTransformInfo, param_0->getJointNum());
    if (mpTransformInfo == NULL) {
        ERROR_EXIT();
        return 0;
    }

    mpQuat = JKR_NEW_ARRAY(Quaternion, param_0->getJointNum());
    if (mpQuat == NULL) {
        ERROR_EXIT();
        return 0;
    }

    J3DTransformInfo* var_r29 = mpTransformInfo;
    Quaternion* var_r26 = mpQuat;
    J3DModelData* model_data = mpModel->getModelData();
    int sp3C = model_data->getJointNum();

    for (int i = 0; i < sp3C; i++) {
        J3DJoint* sp30 = model_data->getJointNodePointer(i);
        J3DTransformInfo* sp2C = &sp30->getTransformInfo();

        *var_r29 = *sp2C;
        keepQuat(var_r29, var_r26);

        var_r29++;
        var_r26++;
    }

    mpCallback1 = param_1;
    mpCallback2 = param_2;
    return 1;
}

void mDoExt_McaMorf2::ERROR_EXIT() {
    if (mpTransformInfo != NULL) {
        mpTransformInfo = NULL;
    }

    if (mpQuat != NULL) {
        mpQuat = NULL;
    }

    if (mpModel != NULL) {
        mpModel = NULL;
    }
}

void mDoExt_McaMorf2::calc() {
    if (mpModel != NULL) {
        u16 jnt_no = J3DMtxCalc::getJoint()->getJntNo();
        j3dSys.setCurrentMtxCalc(this);

        J3DTransformInfo spF0[2];
        Mtx spC0;

        J3DTransformInfo spA0;
        J3DTransformInfo sp80;
        J3DTransformInfo* var_r30;
        if (mpTransformInfo == NULL) {
            var_r30 = &spA0;
        } else {
            var_r30 = &mpTransformInfo[jnt_no];
        }

        Quaternion sp60[2];
        Quaternion sp40[2];

        Quaternion sp30;
        Quaternion sp20;
        Quaternion* var_r27;
        f32 var_f31;
        f32 var_f30;
        f32 var_f29;
        f32 sp18[2];
        f32 sp10[2];
        if (mpQuat == NULL) {
            var_r27 = &sp30;
        } else {
            var_r27 = &mpQuat[jnt_no];
        }

        if (mpAnm == NULL) {
            *var_r30 = mpModel->getModelData()->getJointNodePointer(jnt_no)->getTransformInfo();

            if (mpCallback1 != NULL) {
                mpCallback1->execute(jnt_no, var_r30);
            }

            keepQuat(var_r30, var_r27);
            J3DMtxCalcCalcTransformMaya::calcTransform(*var_r30);
        } else if (mCurMorf >= 1.0f || mpTransformInfo == NULL || mpQuat == NULL) {
            mpAnm->getTransform(jnt_no, &spF0[0]);
            if (field_0x40 == NULL) {
                if (mpCallback1 != NULL) {
                    mpCallback1->execute(jnt_no, &spF0[0]);
                }

                J3DMtxCalcCalcTransformMaya::calcTransform(spF0[0]);
                *var_r30 = spF0[0];
                keepQuat(var_r30, var_r27);
            } else {
                field_0x40->getTransform(jnt_no, &spF0[1]);

                sp18[0] = 1.0f - mAnmRate;
                sp18[1] = mAnmRate;

                var_r30->mScale.x = spF0[0].mScale.x * sp18[0]
                                    + spF0[1].mScale.x * sp18[1];
                var_r30->mScale.y = spF0[0].mScale.y * sp18[0]
                                    + spF0[1].mScale.y * sp18[1];
                var_r30->mScale.z = spF0[0].mScale.z * sp18[0]
                                    + spF0[1].mScale.z * sp18[1];
                var_r30->mTranslate.x = spF0[0].mTranslate.x * sp18[0]
                                    + spF0[1].mTranslate.x * sp18[1];
                var_r30->mTranslate.y = spF0[0].mTranslate.y * sp18[0]
                                        + spF0[1].mTranslate.y * sp18[1];
                var_r30->mTranslate.z = spF0[0].mTranslate.z * sp18[0]
                                        + spF0[1].mTranslate.z * sp18[1];

                for (int i = 0; i < 2; i++) {
                    JMAEulerToQuat(spF0[i].mRotation.x, spF0[i].mRotation.y, spF0[i].mRotation.z, &sp60[i]);
                }

                var_f29 = sp18[1] / (sp18[0] + sp18[1]);
                JMAQuatLerp(&sp60[0], &sp60[1], var_f29, var_r27);
#if defined(DUSK_TARGET_3DS)
                quatMark(var_r30) = QuatMade;
#endif

                mDoMtx_quat(spC0, var_r27);
                mDoExt_setJ3DData(spC0, var_r30, jnt_no);
            }
        } else if (field_0x40 == NULL) {
            var_f31 = (mCurMorf - mPrevMorf) / (1.0f - mPrevMorf);
            var_f30 = 1.0f - var_f31;

            mpAnm->getTransform(jnt_no, &sp80);
            if (mpCallback1 != NULL) {
                mpCallback1->execute(jnt_no, &sp80);
            }

            JMAEulerToQuat(sp80.mRotation.x, sp80.mRotation.y, sp80.mRotation.z, &sp20);
            blendQuat(var_r30, &sp20, var_f31, var_r27);
            mDoMtx_quat(spC0, var_r27);

            var_r30->mTranslate.x = var_r30->mTranslate.x * var_f30
                                    + sp80.mTranslate.x * var_f31;
            var_r30->mTranslate.y = var_r30->mTranslate.y * var_f30
                                    + sp80.mTranslate.y * var_f31;
            var_r30->mTranslate.z = var_r30->mTranslate.z * var_f30
                                    + sp80.mTranslate.z * var_f31;
            var_r30->mScale.x = var_r30->mScale.x * var_f30
                                + sp80.mScale.x * var_f31;
            var_r30->mScale.y = var_r30->mScale.y * var_f30
                                + sp80.mScale.y * var_f31;
            var_r30->mScale.z = var_r30->mScale.z * var_f30
                                + sp80.mScale.z * var_f31;

            mDoExt_setJ3DData(spC0, var_r30, jnt_no);
        } else {
            mpAnm->getTransform(jnt_no, &spF0[0]);
            field_0x40->getTransform(jnt_no, &spF0[1]);

            sp10[0] = 1.0f - mAnmRate;
            sp10[1] = mAnmRate;

            sp80.mScale.x = spF0[0].mScale.x * sp10[0]
                                + spF0[1].mScale.x * sp10[1];
            sp80.mScale.y = spF0[0].mScale.y * sp10[0]
                                + spF0[1].mScale.y * sp10[1];
            sp80.mScale.z = spF0[0].mScale.z * sp10[0]
                                + spF0[1].mScale.z * sp10[1];
            sp80.mTranslate.x = spF0[0].mTranslate.x * sp10[0]
                                + spF0[1].mTranslate.x * sp10[1];
            sp80.mTranslate.y = spF0[0].mTranslate.y * sp10[0]
                                    + spF0[1].mTranslate.y * sp10[1];
            sp80.mTranslate.z = spF0[0].mTranslate.z * sp10[0]
                                    + spF0[1].mTranslate.z * sp10[1];

            for (int i = 0; i < 2; i++) {
                JMAEulerToQuat(spF0[i].mRotation.x, spF0[i].mRotation.y, spF0[i].mRotation.z, &sp40[i]);
            }

            var_f31 = sp10[1] / (sp10[0] + sp10[1]);
            JMAQuatLerp(&sp40[0], &sp40[1], var_f31, &sp20);

            var_f31 = (mCurMorf - mPrevMorf) / (1.0f - mPrevMorf);
            var_f30 = 1.0f - var_f31;
            blendQuat(var_r30, &sp20, var_f31, var_r27);

            var_r30->mTranslate.x = var_r30->mTranslate.x * var_f30
                                    + sp80.mTranslate.x * var_f31;
            var_r30->mTranslate.y = var_r30->mTranslate.y * var_f30
                                    + sp80.mTranslate.y * var_f31;
            var_r30->mTranslate.z = var_r30->mTranslate.z * var_f30
                                    + sp80.mTranslate.z * var_f31;
            var_r30->mScale.x = var_r30->mScale.x * var_f30
                                + sp80.mScale.x * var_f31;
            var_r30->mScale.y = var_r30->mScale.y * var_f30
                                + sp80.mScale.y * var_f31;
            var_r30->mScale.z = var_r30->mScale.z * var_f30
                                + sp80.mScale.z * var_f31;

            mDoMtx_quat(spC0, var_r27);
            mDoExt_setJ3DData(spC0, var_r30, jnt_no);
        }

        if (mpCallback2 != NULL) {
            mpCallback2->execute(jnt_no);
        }
    }
}

void mDoExt_McaMorf2::setAnm(J3DAnmTransform* param_0, J3DAnmTransform* param_1, f32 param_2,
                             int i_attr, f32 i_morf, f32 i_speed, f32 i_start, f32 i_end) {
    mpAnm = param_0;
    field_0x40 = param_1;
    mAnmRate = param_2;

    setStartFrame(i_start);

    if (i_end < 0.0f) {
        if (mpAnm == NULL) {
            mFrameCtrl.init(0);
        } else {
            mFrameCtrl.init(mpAnm->getFrameMax());
        }
    } else {
        mFrameCtrl.init((s16)i_end);
    }

    if (i_attr < 0) {
        i_attr = param_0->getAttribute();
    }

    setPlayMode(i_attr);
    setPlaySpeed(i_speed);

    if (i_speed >= 0.0f) {
        setFrame(i_start);
    } else {
        setFrame(getEndFrame());
    }

    setLoopFrame(getFrame());
    setMorf(i_morf);

    if (mpSound != NULL) {
        if (param_2 < 0.5f) {
            mpBas = ((mDoExt_transAnmBas*)param_0)->getBas();
        } else {
            mpBas = ((mDoExt_transAnmBas*)param_1)->getBas();
        }

        if (mpBas != NULL) {
            mpSound->initAnime(mpBas, getPlaySpeed() >= 0.0f, getLoopFrame(), getFrame());
        }
    }
}

void mDoExt_McaMorf2::setAnmRate(f32 param_0) {
    void* pBas = NULL;
    mAnmRate = param_0;
    if (mpSound != NULL) {
        if (mAnmRate < 0.5f) {
            if (mpAnm != NULL) {
                pBas = ((mDoExt_transAnmBas*)mpAnm)->getBas();
            }
        } else if (field_0x40 != NULL) {
            pBas = ((mDoExt_transAnmBas*)field_0x40)->getBas();
        }
        if (pBas != mpBas) {
            if (pBas != NULL) {
                mpBas = pBas;
                mpSound->initAnime(mpBas, getPlaySpeed() >= 0.0f, getLoopFrame(), getFrame());
            } else {
                mpBas = NULL;
            }
        }
    }
}

int mDoExt_McaMorf2::play(u32 param_0, s8 param_1) {
    frameUpdate();

    if (mpSound != NULL) {
        mpSound->framework(param_0, param_1);

        if (mpBas != NULL) {
            mpSound->updateAnime(getFrame(), getPlaySpeed());
        }
    }

    return isStop();
}

void mDoExt_McaMorf2::entryDL() {
    if (mpModel != NULL) {
        mDoExt_modelEntryDL(mpModel);
    }
}

void mDoExt_McaMorf2::modelCalc() {
    if (mpModel != NULL) {
        if (mpAnm != NULL) {
            mpAnm->setFrame(mFrameCtrl.getFrame());
        }

        if (field_0x40 != NULL) {
            field_0x40->setFrame(mFrameCtrl.getFrame());
        }

        mpModel->getModelData()->getJointNodePointer(0)->setMtxCalc(this);
        mpModel->calc();
    }
}

void mDoExt_McaMorf2::stopZelAnime() {
    if (mpSound != NULL) {
        mpSound->deleteObject();
    }
}

void mDoExt_offCupOnAupPacket::draw() {
#if defined(DUSK_PICA_GAME_DRAW)
    // Colour/alpha update switches for the GX passes around invisible models:
    // native draws state their own pixel operations.
#else
    GFSetBlendModeEtc(GX_BM_NONE, GX_BL_ZERO, GX_BL_ZERO, GX_LO_CLEAR, 0, 1, 1);
#endif
}

void mDoExt_onCupOffAupPacket::draw() {
#if defined(DUSK_PICA_GAME_DRAW)
    // See mDoExt_offCupOnAupPacket::draw.
#else
    GFSetBlendModeEtc(GX_BM_NONE, GX_BL_ZERO, GX_BL_ZERO, GX_LO_CLEAR, 1, 0, 1);
#endif
}

#if defined(DUSK_PICA_GAME_DRAW)
// The joint's shapes depth only, so the model's translucent pass shows its
// front surfaces (Midna's shadow form, d_a_demo00): game::setShapePixel.
// field_0x16 set: each material's own state (its alpha compare and cull),
// then GFSetZMode(1, GX_LEQUAL, 1) and no colour or alpha update; last the
// shape's differed list, whose Z mode, where an actor wrote it, may leave the
// depth alone (Twilit Bloat as it fades). Clear: l_invisibleMat (alpha compare
// ALWAYS, GX_CULL_BACK, the same updates).
void mDoExt_invJntPacket::draw() {
    J3DModelData* modelData = field_0x10->getModelData();
    J3DJoint* joint = modelData->getJointNodePointer(field_0x14);
    j3dSys.setTexture(modelData->getTexture());
    dusk::pica::game::setShapePixel(field_0x16 ? 1 : 2);
    for (J3DMaterial* mesh = joint->getMesh(); mesh != NULL; mesh = mesh->getNext()) {
        if (field_0x16) {
            J3DShapePacket* shapePkt = field_0x10->getMatPacket(mesh->getIndex())->getShapePacket();
            for (; shapePkt != NULL; shapePkt = (J3DShapePacket*)shapePkt->getNextPacket()) {
                const u32 written = shapePkt->getNativePixels();
                if (written != dusk::pica::ownPixels && !dusk::pica::writtenDepth(written)) continue;
                if (!shapePkt->getShape()->checkFlag(1) && !J3DNativeDepthWithColour(*shapePkt)) {
                    J3DNativeShapePacketDraw(*shapePkt);
                }
            }
        } else {
            J3DShape* shape = mesh->getShape();
            if (!shape->checkFlag(1)) {
                J3DNativeShapePacketDraw(*field_0x10->getShapePacket(shape->getIndex()));
            }
        }
    }
    // The run ends with the override still set: queued records took it.
    J3DNativeLooseFinish();
    dusk::pica::game::setShapePixel(0);
}
#else
void mDoExt_invJntPacket::draw() {
    J3DShape::resetVcdVatCache();

    if (field_0x16) {
        J3DModelData* sp20 = field_0x10->getModelData();
#if TARGET_PC
        j3dSys.setTexture(sp20->getTexture());
#endif
        J3DJoint* sp1C = sp20->getJointNodePointer(field_0x14);

        for (J3DMaterial* mesh = sp1C->getMesh(); mesh != NULL; mesh = mesh->getNext()) {
            mesh->load();
            J3DMatPacket* sp18 = field_0x10->getMatPacket(mesh->getIndex());
            sp18->callDL();
            DUSK_GX_ONLY(GFSetZMode(1, GX_LEQUAL, 1));
            DUSK_GX_ONLY(GFSetBlendModeEtc(GX_BM_NONE, GX_BL_ZERO, GX_BL_ZERO, GX_LO_CLEAR, 0, 0, 1));

            J3DShapePacket* shapePkt = sp18->getShapePacket();
            JUT_ASSERT(5011, shapePkt != NULL);
            shapePkt->getShape()->loadPreDrawSetting();

            do {
                if (!shapePkt->getShape()->checkFlag(1)) {
                    if (shapePkt->getDisplayListObj() != NULL) {
                        shapePkt->getDisplayListObj()->callDL();
                    }

                    shapePkt->drawFast();
                }

                shapePkt = (J3DShapePacket*)shapePkt->getNextPacket();
            } while (shapePkt != NULL);
        }
    } else {
        ATTRIBUTE_ALIGN(32) static u8 l_invisibleMat[] = {
            0x10, 0x00, 0x00, 0x10, 0x0E, 0x00, 0x00, 0x04, 0x00, 0x10, 0x00, 0x00, 0x10, 0x10, 0x00,
            0x00, 0x04, 0x00, 0x61, 0x28, 0x38, 0x00, 0x00, 0x61, 0xC0, 0x08, 0xFF, 0xFC, 0x61, 0xC1,
            0x08, 0xFF, 0xF0, 0x61, 0xF3, 0x7F, 0x00, 0x00, 0x61, 0x43, 0x00, 0x00, 0x41, 0x61, 0x40,
            0x00, 0x00, 0x17, 0x61, 0xEE, 0x00, 0x00, 0x00, 0x61, 0xEF, 0x00, 0x00, 0x00, 0x61, 0xF0,
            0x00, 0x00, 0x00, 0x61, 0xF1, 0x00, 0x00, 0x00, 0x61, 0xF2, 0x00, 0x00, 0x00, 0x61, 0x41,
            0x00, 0x00, 0x04, 0x10, 0x00, 0x00, 0x10, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00,
            0x10, 0x09, 0x00, 0x00, 0x00, 0x01, 0x61, 0x00, 0x00, 0x40, 0x10, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
        };

        DUSK_GX_ONLY(GXCallDisplayList(l_invisibleMat, 0x80));

        J3DModelData* sp14 = field_0x10->getModelData();
        J3DJoint* sp10 = sp14->getJointNodePointer(field_0x14);
        J3DMaterial* mesh = sp10->getMesh();

        sp14->getShapeNodePointer(0)->loadPreDrawSetting();

        for (; mesh != NULL; mesh = mesh->getNext()) {
            J3DShape* spC = mesh->getShape();
            if (!spC->checkFlag(1)) {
                J3DShapePacket* shapePkt = field_0x10->getShapePacket(spC->getIndex());
                shapePkt->drawFast();
            }
        }
    }

    J3DShape::resetVcdVatCache();
    DUSK_GX_ONLY(GFSetBlendModeEtc(GX_BM_NONE, GX_BL_ZERO, GX_BL_ZERO, GX_LO_CLEAR, 1, 0, 1));
}
#endif

int mDoExt_3Dline_c::init(u16 param_0, int param_1, BOOL param_2) {
    field_0x0 = JKR_NEW_ARRAY(cXyz, param_0);
    if (field_0x0 == NULL) {
        return 0;
    }

    if (param_1 != 0) {
        field_0x4 = JKR_NEW_ARRAY(f32, param_0);
        if (field_0x4 == NULL) {
            return 0;
        }
    } else {
        field_0x4 = NULL;
    }

    int sp20 = param_0 * 2;

    field_0x8[0] = JKR_NEW_ARRAY(cXyz, sp20);
    if (field_0x8[0] == NULL) {
        return 0;
    }

    field_0x8[1] = JKR_NEW_ARRAY(cXyz, sp20);
    if (field_0x8[1] == NULL) {
        return 0;
    }

    field_0x10[0] = JKR_NEW_ARRAY(mDoExt_3Dline_field_0x10_c, sp20);
    if (field_0x10[0] == NULL) {
        return 0;
    }

    field_0x10[1] = JKR_NEW_ARRAY(mDoExt_3Dline_field_0x10_c, sp20);
    if (field_0x10[1] == NULL) {
        return 0;
    }

    if (param_2) {
        field_0x18[0] = JKR_NEW_ARRAY(cXy, sp20);
        if (field_0x18[0] == NULL) {
            return 0;
        }

        field_0x18[1] = JKR_NEW_ARRAY(cXy, sp20);
        if (field_0x18[1] == NULL) {
            return 0;
        }

        cXy* tex0 = field_0x18[0];
        cXy* tex1 = field_0x18[1];
        for (s32 i = 0; i < param_0; i++) {
            tex0[0].x = 0.0f;
            tex1[0].x = 0.0f;

            tex0[1].x = 1.0f;
            tex1[1].x = 1.0f;

            tex0 += 2;
            tex1 += 2;
        }
    }

    return 1;
}

int mDoExt_3DlineMat0_c::init(u16 param_0, u16 param_1, int param_2) {
    field_0x10 = param_0;
    field_0x12 = param_1;

    field_0x18 = JKR_NEW_ARRAY(mDoExt_3Dline_c, param_0);
    if (field_0x18 == NULL) {
        return 0;
    }

    for (int i = 0; i < param_0; i++) {
        if (!field_0x18[i].init(param_1, param_2, FALSE)) {
            return 0;
        }
    }

    field_0x4 = NULL;
    field_0x16 = 0;
#if TARGET_PC && !defined(DUSK_TARGET_3DS)
    mInterpWidth = 0.0f;
    mInterpTaper = 0;
    mInterpKind = LINE_NONE;
    dusk::interp::line::reset(this);
#endif
    return 1;
}

ATTRIBUTE_ALIGN(32) static u8 l_matDL[132] = {
    0x08, 0x30, 0x3C, 0xF3, 0xCF, 0x00, 0x10, 0x00, 0x00, 0x10, 0x18, 0x3C, 0xF3, 0xCF, 0x00,
    0x10, 0x00, 0x00, 0x10, 0x0E, 0x00, 0x00, 0x7F, 0x32, 0x10, 0x00, 0x00, 0x10, 0x10, 0x00,
    0x00, 0x05, 0x00, 0x10, 0x00, 0x00, 0x10, 0x0C, 0xFF, 0xFF, 0xFF, 0xFF, 0x61, 0x28, 0x38,
    0x00, 0x00, 0x61, 0xC0, 0x28, 0xF6, 0xAF, 0x61, 0xC1, 0x08, 0xFF, 0xE0, 0x61, 0x43, 0x00,
    0x00, 0x41, 0x61, 0x40, 0x00, 0x00, 0x17, 0x61, 0x41, 0x00, 0x00, 0x0C, 0x61, 0xF3, 0x7F,
    0x00, 0x00, 0x10, 0x00, 0x00, 0x10, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x10,
    0x09, 0x00, 0x00, 0x00, 0x01, 0x61, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

#if defined(DUSK_TARGET_3DS)
// One line as direct vertices inside an open triangle strip: position, normal
// and, with `tex`, texture coordinate. `joinBefore` repeats the first vertex
// and `joinAfter` the last one: with both, two lines are tied by four
// triangles without area, and since a line has an even number of vertices the
// next one starts on an even place of the strip and keeps its winding.
// Written in blocks: the GX vertex calls cost a call chain per value (2,100
// vertices of lines took 8 ms of a picture in Ordon Spring through them).
// The second painter (platforms/3ds/runtime/gx_front_wrap.cpp): raw
// command bytes, written for its front thread or into the stream at once.
extern "C" void duskNativeStreamWrite(const void* data, unsigned size);
static void nativeLineStrip(const cXyz* pos, const mDoExt_3Dline_field_0x10_c* nrm, const cXy* tex, int vertices,
                            bool joinBefore, bool joinAfter) {
    u8 bytes[23 * 48];
    unsigned used = 0;
    const int last = vertices + (joinAfter ? 1 : 0);
    for (int k = joinBefore ? -1 : 0; k < last; k++) {
        const int j = k < 0 ? 0 : k >= vertices ? vertices - 1 : k;
        const float position[3] = {pos[j].x, pos[j].y, pos[j].z};
        const s8 normal[3] = {nrm[j].x, nrm[j].y, nrm[j].z};
        const float st[2] = {tex != NULL ? tex[j].x : 0.0f, tex != NULL ? tex[j].y : 0.0f};
        used += dusk::native::gx::lineVertexWire(bytes + used, position, normal, tex != NULL ? st : NULL);
        if (used + 23 > sizeof(bytes) || k + 1 == last) {
            duskNativeStreamWrite(bytes, used);
            used = 0;
        }
    }
}
// Lines of `vertices` vertices each that fit one strip: the count of a GXBegin
// is 16 bits wide, and a strip of 21,000 vertices is 62,994 triangle corners.
static int nativeLinesPerStrip(int vertices) {
    return vertices + 2 < 21000 ? 21000 / (vertices + 2) : 1;
}
#endif

void mDoExt_3DlineMat0_c::setMaterial() {
#if defined(DUSK_PICA_GAME_DRAW)
    // Native: mDoExt_3DlineMatSortPacket::draw draws the lines (nativeLines).
#else
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    j3dSys.reinitGX();
    GXSetNumIndStages(0);
    dKy_setLight_again();
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_INDEX16);
    GXSetVtxDesc(GX_VA_NRM, GX_INDEX16);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_CLR_RGBA, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_NRM, GX_CLR_RGB, GX_RGB8, 6);
    dKy_GxFog_set();
    GXCallDisplayList(l_matDL, 0x80);
    GXLoadPosMtxImm(j3dSys.getViewMtx(), GX_PNMTX0);
    GXLoadNrmMtxImm(cMtx_getIdentity(), GX_PNMTX0);
#endif
}

void mDoExt_3DlineMat0_c::draw() {
#if defined(DUSK_PICA_GAME_DRAW)
    // Native lines are drawn only by mDoExt_3DlineMatSortPacket::draw
    // (nativePicaDraw after nativeLines::begin); a draw outside it flips the
    // double buffer as the original does.
    field_0x16 ^= (u8)1;
#else
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    GXSetTevColor(GX_TEVREG2, field_0x8);

    if (field_0xc != NULL) {
        dKy_Global_amb_set(field_0xc);
    }

    mDoExt_3Dline_c* var_r28 = field_0x18;
    int var_r26 = (field_0x14 << 1) & 0xFFFF;

#if defined(DUSK_TARGET_3DS)
    // One strip for all the lines of this material (see
    // mDoExt_3DlineMat1_c::draw).
    if (field_0x10 > 0 && var_r26 >= 3) {
        GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
        GXSetVtxDesc(GX_VA_NRM, GX_DIRECT);
        const int linesPerStrip = nativeLinesPerStrip(var_r26);
        for (int first = 0; first < field_0x10; first += linesPerStrip) {
            const int count = field_0x10 - first < linesPerStrip ? field_0x10 - first : linesPerStrip;
            GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, u16(count * var_r26 + (count - 1) * 2));
            for (int i = 0; i < count; i++) {
                nativeLineStrip(var_r28[first + i].field_0x8[field_0x16], var_r28[first + i].field_0x10[field_0x16], NULL, var_r26,
                                i > 0, i + 1 < count);
            }
            GXEnd();
        }
    }
#else
    for (int i = 0; i < field_0x10; i++) {
        GXSETARRAY(GX_VA_POS, var_r28->field_0x8[field_0x16], sizeof(cXyz) * var_r26, sizeof(cXyz), true);
        GXSETARRAY(GX_VA_NRM, var_r28->field_0x10[field_0x16], 3 * var_r26, 3, true);

        GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, var_r26);
        for (u16 j = 0; j < (u16)var_r26; j++) {
            GXPosition1x16(j);
            GXNormal1x16(j);

            GXPosition1x16(++j);
            GXNormal1x16(j);
        }
        GXEnd();
        var_r28++;
    }
#endif

#if TARGET_PC && !defined(DUSK_TARGET_3DS)
    if (!dusk::interp::is_enabled())
#endif
    {
        field_0x16 ^= (u8)1;
    }
#endif
}

#if defined(DUSK_PICA_GAME_DRAW)
// logic.txt lines (I-LOGIC-39). The strips of a material and the light of their vertices are made by the
// thread that draws (native/lines.hpp): update() notes the eye and the width's scale, and the packet's draw
// sends the points as they are then. Nothing moves a point in between: its actor writes it while it executes,
// or in its draw before update(), and the painter follows the draw phase at once (f_pc_manager.cpp). Verify
// makes the strips as well, and flush() compares each corner it sends with what the points give.
namespace nativeLines {
enum Form : u8 { Strips, Points, Both };
#if defined(DUSK_GAME_DIAGNOSTICS)
// A/B logic:lines: what the updates and the packet's draw take of the game thread, either way (DLLINES).
bool timed = false;
unsigned long long ticks = 0;
unsigned sentMaterials = 0, sentPoints = 0;
struct Clock {
    const unsigned long long start = timed ? dNativeLogic::hotClock() : 0;
    ~Clock() {
        if (timed) ticks += dNativeLogic::hotClock() - start;
    }
};
#else
struct Clock {
    ~Clock() {}
};
#endif
}  // namespace nativeLines

bool mDoExt_3DlineMat_c::nativeNote(int lines, int points, f32 scale) {
    const int mode = dNativeLogic::config().lines;
    if (mode == dNativeLogic::Off || !dusk::pica::linestrips::fits(lines, points, mInterpKind == LINE_PER_POINT_WIDTH)) {
        mNativeForm = nativeLines::Strips;
        return false;
    }
    mNativeForm = mode == dNativeLogic::On ? nativeLines::Points : nativeLines::Both;
    mNativeEye = dComIfGd_getView()->lookat.eye;
    mNativeScale = scale;
    return mode == dNativeLogic::On;
}
#define NATIVE_LINES_CLOCK nativeLines::Clock linesClock
#else
#define NATIVE_LINES_CLOCK (void)0
#endif

void mDoExt_3DlineMat0_c::update(int param_0, f32 param_1, GXColor& param_2, u16 param_3,
                                     dKy_tevstr_c* param_4) {
    NATIVE_LINES_CLOCK;
#if defined(DUSK_TARGET_3DS)
    // Rule "fade": the strand narrows with its actor's opacity, as material 1 does (Skulltula
    // threads, hair, fishing line): it no longer stays whole while the body fades.
    const float widthScale = dNativeLod::drawOwnerFade / 255.f;
#else
    constexpr float widthScale = 1.f;
#endif
    field_0x8 = param_2;
    field_0xc = param_4;

    if (param_0 < 0) {
        field_0x14 = field_0x12;
    } else if (param_0 > field_0x12) {
        field_0x14 = field_0x12;
    } else {
        field_0x14 = (u16)param_0;
    }

#if TARGET_PC
    mInterpWidth = param_1;
    mInterpTaper = param_3;
    mInterpKind = LINE_UNIFORM_WIDTH;
#endif

#if defined(DUSK_PICA_GAME_DRAW)
    if (nativeNote(field_0x10, field_0x14, widthScale)) {
        return;
    }
#endif

    view_class* sp_2c = dComIfGd_getView();

    mDoExt_3Dline_c* sp_28 = field_0x18;

    f32 local_f30 = param_3 != 0 ? param_1 / param_3 : 0.0f;

    u32 sp_24 = (field_0x14 << 1) * 12;
    u32 sp_20 = (field_0x14 << 1) * 3;

    cXyz sp_12c;
    cXyz sp_120;
    cXyz sp_114;
    cXyz sp_108;

    cXyz* local_r27;
    cXyz* local_r26;
    cXyz* sp_1c;

    mDoExt_3Dline_field_0x10_c* local_r30;
    mDoExt_3Dline_field_0x10_c* local_r29;
    mDoExt_3Dline_field_0x10_c* sp_18;

    for (s32 sp_14 = 0; sp_14 < field_0x10; sp_14++) {
        local_r27 = sp_28->field_0x0;

        sp_1c = sp_28->field_0x8[field_0x16];
        local_r26 = sp_1c;
        sp_18 = sp_28->field_0x10[field_0x16];
        local_r30 = sp_18;

        local_r29 = local_r30 + 1;

        f32 local_f31 = param_1;

        sp_120 = local_r27[1] - local_r27[0];
        sp_12c = local_r27[0] - sp_2c->lookat.eye;
        sp_120 = sp_120.outprod(sp_12c);
        sp_120.normalizeZP();

        local_r30->x = sp_120.x * 64.0f;
        local_r30->y = sp_120.y * 64.0f;
        local_r30->z = sp_120.z * 64.0f;
        local_r29->x = -local_r30->x;
        local_r29->y = -local_r30->y;
        local_r29->z = -local_r30->z;

        sp_120 *= local_f31 * widthScale;
        *local_r26++ = *local_r27 + sp_120;
        *local_r26++ = *local_r27 - sp_120;
        local_r27++;
        sp_114 = *local_r27 + sp_120;
        sp_108 = *local_r27 - sp_120;

        for (s32 local_r19 = field_0x14 - 2; local_r19 > 0; local_r19--) {
            if (local_r19 < param_3) {
                local_f31 -= local_f30;
            }

            sp_120 = local_r27[1] - local_r27[0];
            sp_12c = local_r27[0] - sp_2c->lookat.eye;
            sp_120 = sp_120.outprod(sp_12c);
            sp_120.normalizeZP();

            local_r30 += 2;
            local_r29 += 2;

            local_r30->x = sp_120.x * 64.0f;
            local_r30->y = sp_120.y * 64.0f;
            local_r30->z = sp_120.z * 64.0f;
            local_r29->x = -local_r30->x;
            local_r29->y = -local_r30->y;
            local_r29->z = -local_r30->z;

            sp_120 *= local_f31 * widthScale;
            sp_114 += *local_r27 + sp_120;
            sp_108 += *local_r27 - sp_120;
            *local_r26++ = sp_114 * 0.5f;
            *local_r26++ = sp_108 * 0.5f;

            local_r27++;

            sp_114 = *local_r27 + sp_120;
            sp_108 = *local_r27 - sp_120;
        }
        local_r29 += 1;
        local_r29->x = local_r30->x;
        local_r29->y = local_r30->y;
        local_r29->z = local_r30->z;
        local_r30 += 1;
        local_r29 += 1;
        local_r29->x = local_r30->x;
        local_r29->y = local_r30->y;
        local_r29->z = local_r30->z;
        if (param_3 != 0) {
            *local_r26++ = *local_r27;
            *local_r26 = *local_r27;
        } else {
            *local_r26++ = sp_114;
            *local_r26 = sp_108;
        }
        DCStoreRangeNoSync(sp_1c, sp_24);
        DCStoreRangeNoSync(sp_18, sp_20);
        sp_28++;
    }
}

void mDoExt_3DlineMat0_c::update(int param_0, GXColor& param_2, dKy_tevstr_c* param_4) {
    NATIVE_LINES_CLOCK;
#if defined(DUSK_TARGET_3DS)
    // Rule "fade": the strand narrows with its actor's opacity, as material 1 does (Skulltula
    // threads, hair, fishing line): it no longer stays whole while the body fades.
    const float widthScale = dNativeLod::drawOwnerFade / 255.f;
#else
    constexpr float widthScale = 1.f;
#endif
    field_0x8 = param_2;
    field_0xc = param_4;

    if (param_0 < 0) {
        field_0x14 = field_0x12;
    } else if (param_0 > field_0x12) {
        field_0x14 = field_0x12;
    } else {
        field_0x14 = (u16)param_0;
    }

    IF_DUSK(mInterpKind = LINE_PER_POINT_WIDTH);

#if defined(DUSK_PICA_GAME_DRAW)
    if (nativeNote(field_0x10, field_0x14, widthScale)) {
        return;
    }
#endif

    view_class* sp_34 = dComIfGd_getView();

    mDoExt_3Dline_c* sp_30 = field_0x18;

    u32 sp_2c = (field_0x14 << 1) * 12;
    u32 sp_28 = (field_0x14 << 1) * 3;

    cXyz sp_12c;
    cXyz sp_120;
    cXyz sp_114;
    cXyz sp_108;

    cXyz* local_r27;
    cXyz* sp_24;
    cXyz* sp_20;

    mDoExt_3Dline_field_0x10_c* local_r30;
    mDoExt_3Dline_field_0x10_c* local_r29;
    mDoExt_3Dline_field_0x10_c* sp_1c;
    f32* size_p;

    for (s32 sp_14 = 0; sp_14 < field_0x10; sp_14++) {
        local_r27 = sp_30->field_0x0;

        size_p = sp_30->field_0x4;

        JUT_ASSERT(5445, size_p != NULL);

        sp_20 = sp_30->field_0x8[field_0x16];
        sp_24 = sp_20;
        sp_1c = sp_30->field_0x10[field_0x16];
        local_r30 = sp_1c;

        local_r29 = local_r30 + 1;

        sp_120 = local_r27[1] - local_r27[0];
        sp_12c = local_r27[0] - sp_34->lookat.eye;
        sp_120 = sp_120.outprod(sp_12c);
        sp_120.normalizeZP();

        local_r30->x = sp_120.x * 64.0f;
        local_r30->y = sp_120.y * 64.0f;
        local_r30->z = sp_120.z * 64.0f;
        local_r29->x = -local_r30->x;
        local_r29->y = -local_r30->y;
        local_r29->z = -local_r30->z;

        sp_120 *= *size_p * widthScale;
        *sp_24++ = *local_r27 + sp_120;
        *sp_24++ = *local_r27 - sp_120;
        local_r27++;
        size_p++;
        sp_114 = *local_r27 + sp_120;
        sp_108 = *local_r27 - sp_120;

        for (s32 local_r19 = field_0x14 - 2; local_r19 > 0; local_r19--) {
            sp_120 = local_r27[1] - local_r27[0];
            sp_12c = local_r27[0] - sp_34->lookat.eye;
            sp_120 = sp_120.outprod(sp_12c);
            sp_120.normalizeZP();

            local_r30 += 2;
            local_r29 += 2;

            local_r30->x = sp_120.x * 64.0f;
            local_r30->y = sp_120.y * 64.0f;
            local_r30->z = sp_120.z * 64.0f;
            local_r29->x = -local_r30->x;
            local_r29->y = -local_r30->y;
            local_r29->z = -local_r30->z;

            sp_120 *= *size_p * widthScale;
            sp_114 += *local_r27 + sp_120;
            sp_108 += *local_r27 - sp_120;
            *sp_24++ = sp_114 * 0.5f;
            *sp_24++ = sp_108 * 0.5f;

            local_r27++;
            size_p++;

            sp_114 = *local_r27 + sp_120;
            sp_108 = *local_r27 - sp_120;
        }
        local_r29 += 1;
        local_r29->x = local_r30->x;
        local_r29->y = local_r30->y;
        local_r29->z = local_r30->z;
        local_r30 += 1;
        local_r29 += 1;
        local_r29->x = local_r30->x;
        local_r29->y = local_r30->y;
        local_r29->z = local_r30->z;
        *sp_24++ = sp_114;
        *sp_24 = sp_108;
        DCStoreRangeNoSync(sp_20, sp_2c);
        DCStoreRangeNoSync(sp_1c, sp_28);
        sp_30++;
    }
}

int mDoExt_3DlineMat1_c::init(u16 param_0, u16 param_1, ResTIMG* param_2, int param_3) {
#if defined(DUSK_TARGET_3DS)
    mNativeTextureResource=param_2;
#endif
    mNumLines = param_0;
    field_0x32 = param_1;
    mpLines = JKR_NEW_ARRAY(mDoExt_3Dline_c, param_0);
    if (mpLines == NULL) {
        return 0;
    }

    for (s32 iVar2 = 0; iVar2 < param_0; iVar2++) {
        if (mpLines[iVar2].init(param_1, param_3, TRUE) == 0) {
            return 0;
        }
    }

    field_0x4 = 0;
    mIsDrawn = 0;
#if TARGET_PC && !defined(DUSK_TARGET_3DS)
    mInterpWidth = 0.0f;
    mInterpTaper = 0;
    mInterpKind = LINE_NONE;
    dusk::interp::line::reset(this);
#endif

    dtexobj::init(&mTextureObject, (void*)((intptr_t)param_2 + param_2->imageOffset), param_2->width,
                 param_2->height, (GXTexFmt)param_2->format, (GXTexWrapMode)param_2->wrapS,
                 (GXTexWrapMode)param_2->wrapT, param_2->mipmapCount > 1 ? GX_TRUE : GX_FALSE);
    dtexobj::initLOD(&mTextureObject, (GXTexFilter)param_2->minFilter,
                    (GXTexFilter)param_2->magFilter, param_2->minLOD * 0.125f,
                    param_2->maxLOD * 0.125f, param_2->LODBias * 0.01f, (u8)param_2->biasClamp,
                    (u8)param_2->doEdgeLOD, (GXAnisotropy)param_2->maxAnisotropy);

    return 1;
}

ATTRIBUTE_ALIGN(32) static u8 l_mat1DL[141] = {
    0x10, 0x00, 0x00, 0x10, 0x40, 0xFF, 0xFF, 0x42, 0x80, 0x08, 0x30, 0x3C, 0xF3, 0xCF, 0x00, 0x10,
    0x00, 0x00, 0x10, 0x18, 0x3C, 0xF3, 0xCF, 0x00, 0x10, 0x00, 0x00, 0x10, 0x0E, 0x00, 0x00, 0x7F,
    0x32, 0x10, 0x00, 0x00, 0x10, 0x10, 0x00, 0x00, 0x05, 0x00, 0x10, 0x00, 0x00, 0x10, 0x0C, 0xFF,
    0xFF, 0xFF, 0xFF, 0x61, 0x28, 0x38, 0x00, 0x40, 0x61, 0xC0, 0x28, 0xFA, 0x8F, 0x61, 0xC1, 0x08,
    0xFF, 0xF0, 0x61, 0x43, 0x00, 0x00, 0x41, 0x61, 0x40, 0x00, 0x00, 0x17, 0x61, 0x41, 0x00, 0x00,
    0x0C, 0x61, 0xF3, 0x7F, 0x00, 0x00, 0x10, 0x00, 0x00, 0x10, 0x3F, 0x00, 0x00, 0x00, 0x01, 0x10,
    0x00, 0x00, 0x10, 0x09, 0x00, 0x00, 0x00, 0x01, 0x61, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

void mDoExt_3DlineMat1_c::setMaterial() {
#if defined(DUSK_PICA_GAME_DRAW)
    // Native: mDoExt_3DlineMatSortPacket::draw draws the lines (nativeLines).
#else
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    j3dSys.reinitGX();
    GXSetNumIndStages(0);
    dKy_setLight_again();
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_INDEX16);
    GXSetVtxDesc(GX_VA_NRM, GX_INDEX16);
    GXSetVtxDesc(GX_VA_TEX0, GX_INDEX16);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_CLR_RGBA, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_NRM, GX_CLR_RGB, GX_RGB8, 6);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_CLR_RGBA, GX_F32, 0);
    dKy_GxFog_set();
    GXCallDisplayList(l_mat1DL, 0x80);
    GXLoadPosMtxImm(j3dSys.getViewMtx(), GX_PNMTX0);
    GXLoadNrmMtxImm(cMtx_getIdentity(), GX_PNMTX0);
#endif
}

void mDoExt_3DlineMat1_c::draw() {
#if defined(DUSK_PICA_GAME_DRAW)
    // See mDoExt_3DlineMat0_c::draw.
    mIsDrawn ^= (u8)1;
#else
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
#if defined(DUSK_TARGET_3DS)
    if(!dusk::native::retainArchiveTextureForLifetime(mNativeTextureResource))
        OSPanic(__FILE__,__LINE__,"Native 3D-line texture: %s",dusk::native::textureResourceFailure());
#endif
    GXLoadTexObj(&mTextureObject, GX_TEXMAP0);
    GXSetTexCoordScaleManually(GX_TEXCOORD0, 1, GXGetTexObjWidth(&mTextureObject), GXGetTexObjHeight(&mTextureObject));
    GXSetTevColor(GX_TEVREG2, mColor);
    if (mpTevStr != NULL) {
        dKy_Global_amb_set(mpTevStr);
    }
    mDoExt_3Dline_c* lines = mpLines;
    u16 vert_num = field_0x34 << 1;
#if defined(DUSK_TARGET_3DS)
    // One strip with direct attributes for all the lines of this material,
    // instead of one indexed strip per line. A strip is a complete draw on
    // the 3DS (93 of them a picture in Ordon Spring, 0.3 ms each in Azahar),
    // and every line has arrays of its own, so indexed vertices cannot share
    // a draw. Two lines are tied by repeating the last vertex of one and the
    // first of the next (nativeLineStrip). A triangle list did the same in
    // one draw with three times the vertices, and one long rope then cost
    // 1.2 ms more than its strip (Death Mountain, 100 vertices).
    if (mNumLines > 0 && vert_num >= 3) {
        GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
        GXSetVtxDesc(GX_VA_NRM, GX_DIRECT);
        GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
        const int linesPerStrip = nativeLinesPerStrip(vert_num);
        for (int first = 0; first < mNumLines; first += linesPerStrip) {
            const int count = mNumLines - first < linesPerStrip ? mNumLines - first : linesPerStrip;
            GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, u16(count * vert_num + (count - 1) * 2));
            for (int i = 0; i < count; i++) {
                nativeLineStrip(lines[first + i].field_0x8[mIsDrawn], lines[first + i].field_0x10[mIsDrawn],
                                lines[first + i].field_0x18[mIsDrawn], vert_num, i > 0, i + 1 < count);
            }
            GXEnd();
        }
    }
#else
    for (s32 i = 0; i < mNumLines; i++) {
        GXSETARRAY(GX_VA_POS, lines->field_0x8[mIsDrawn], vert_num * sizeof(cXyz), sizeof(cXyz), true);
        GXSETARRAY(GX_VA_NRM, lines->field_0x10[mIsDrawn],
                   vert_num * sizeof(mDoExt_3Dline_field_0x10_c),
                   sizeof(mDoExt_3Dline_field_0x10_c), true);
        GXSETARRAY(GX_VA_TEX0, lines->field_0x18[mIsDrawn], vert_num * sizeof(cXy), sizeof(cXy), true);
        GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, vert_num);

        u16 j = 0;
        while (j < vert_num) {
            GXPosition1x16(j);
            GXNormal1x16(j);
            GXTexCoord1x16(j);
            GXPosition1x16(++j);
            GXNormal1x16(j);
            GXTexCoord1x16(j);
            j++;
        }
        GXEnd();
        lines++;
    }
#endif
    GXSetTexCoordScaleManually(GX_TEXCOORD0, 0, 0, 0);
#if TARGET_PC && !defined(DUSK_TARGET_3DS)
    if (!dusk::interp::is_enabled())
#endif
    {
        mIsDrawn ^= (u8)1;
    }
#endif
}

#if defined(DUSK_TARGET_3DS)
// The texture object is a handle of its own in each material (the port tags
// its storage), made by init() from the BTI alone: the same BTI is the same
// image, format, wrap and filter.
bool mDoExt_3DlineMat1_c::nativeSameDraw(const mDoExt_3DlineMat1_c& other) const {
    return mNativeTextureResource != NULL && other.mNativeTextureResource == mNativeTextureResource &&
           other.mpTevStr == mpTevStr && other.mColor.r == mColor.r && other.mColor.g == mColor.g &&
           other.mColor.b == mColor.b && other.mColor.a == mColor.a;
}

// The materials of a run set the same texture, texture scale, colour and
// ambient (what draw() sets before its lines and after them), so their lines
// are one strip, tied as nativeLineStrip ties the lines of one material:
// every line has an even number of vertices, the joins are triangles without
// area and each line keeps its winding. The bridge's rope materials (one per
// plank and the side ropes) were one draw each. Lines in the original order;
// each material's double-buffer index flips as its draw() flips it.
mDoExt_3DlineMat_c* mDoExt_3DlineMat1_c::nativeDrawRun() {
#if defined(DUSK_PICA_GAME_DRAW)
    // Native: the sort packet draws every material (nativeLines); runs are
    // a GX-path batching only.
    draw();
    return field_0x4;
#else
    struct LineRef {
        const cXyz* pos;
        const mDoExt_3Dline_field_0x10_c* nrm;
        const cXy* tex;
        int vertices;
    };
    static LineRef lines[512];
    const int id = getMaterialID();
    mDoExt_3DlineMat_c* end = field_0x4;
    int materials = 1;
    int count = 0;
    bool fits = true;
    for (mDoExt_3DlineMat1_c* mat = this;;) {
        const int vertices = mat->field_0x34 << 1;
        if (mat->mNumLines > 0 && vertices >= 3) {
            for (int i = 0; i < mat->mNumLines; i++) {
                if (count == 512) {
                    fits = false;
                    break;
                }
                const mDoExt_3Dline_c& line = mat->mpLines[i];
                lines[count].pos = line.field_0x8[mat->mIsDrawn];
                lines[count].nrm = line.field_0x10[mat->mIsDrawn];
                lines[count].tex = line.field_0x18[mat->mIsDrawn];
                lines[count].vertices = vertices;
                count++;
            }
        }
        if (!fits || end == NULL || end->getMaterialID() != id ||
            !nativeSameDraw(*static_cast<mDoExt_3DlineMat1_c*>(end))) {
            break;
        }
        mat = static_cast<mDoExt_3DlineMat1_c*>(end);
        end = end->field_0x4;
        materials++;
    }
    if (materials == 1 || !fits) {
        draw();
        return field_0x4;
    }
    l_nativeInstances.lineRuns++;
    l_nativeInstances.lineMaterials += materials;

    // draw() of the first material, for the lines of all of them.
    if(!dusk::native::retainArchiveTextureForLifetime(mNativeTextureResource))
        OSPanic(__FILE__,__LINE__,"Native 3D-line texture: %s",dusk::native::textureResourceFailure());
    GXLoadTexObj(&mTextureObject, GX_TEXMAP0);
    GXSetTexCoordScaleManually(GX_TEXCOORD0, 1, GXGetTexObjWidth(&mTextureObject), GXGetTexObjHeight(&mTextureObject));
    GXSetTevColor(GX_TEVREG2, mColor);
    if (mpTevStr != NULL) {
        dKy_Global_amb_set(mpTevStr);
    }
    if (count > 0) {
        GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
        GXSetVtxDesc(GX_VA_NRM, GX_DIRECT);
        GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    }
    // Strips of at most 21,000 vertices (nativeLinesPerStrip).
    for (int first = 0; first < count;) {
        int total = lines[first].vertices;
        int last = first + 1;
        while (last < count && total + 2 + lines[last].vertices <= 21000) {
            total += 2 + lines[last].vertices;
            last++;
        }
        GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, u16(total));
        for (int i = first; i < last; i++) {
            nativeLineStrip(lines[i].pos, lines[i].nrm, lines[i].tex, lines[i].vertices, i > first, i + 1 < last);
        }
        GXEnd();
        first = last;
    }
    GXSetTexCoordScaleManually(GX_TEXCOORD0, 0, 0, 0);
    mDoExt_3DlineMat_c* mat = this;
    for (int i = 0; i < materials; i++, mat = mat->field_0x4) {
        static_cast<mDoExt_3DlineMat1_c*>(mat)->mIsDrawn ^= (u8)1;
    }
    return end;
#endif
}
#endif

void mDoExt_3DlineMat1_c::update(int param_0, f32 param_1, GXColor& param_2, u16 param_3, dKy_tevstr_c* param_4) {
    NATIVE_LINES_CLOCK;
#if defined(DUSK_TARGET_3DS)
    // Scale the generated ribbon only. Keep source widths, UVs and physics intact.
    const float widthScale = dNativeLod::drawOwnerFade / 255.f;
#else
    constexpr float widthScale = 1.f;
#endif
    mColor = param_2;
    this->mpTevStr = param_4;
    if (param_0 < 0) {
        field_0x34 = field_0x32;
    } else if (param_0 > field_0x32) {
        field_0x34 = field_0x32;
    } else {
        field_0x34 = param_0;
    }

#if TARGET_PC
    mInterpWidth = param_1;
    mInterpTaper = param_3;
    mInterpKind = LINE_UNIFORM_WIDTH;
#endif

#if defined(DUSK_PICA_GAME_DRAW)
    if (nativeNote(mNumLines, field_0x34, widthScale)) {
        return;
    }
#endif

    view_class* sp_3c = dComIfGd_getView();
    mDoExt_3Dline_c* sp_38 = mpLines;
    f32 local_f27 = param_3 != 0 ? param_1 / param_3 : 0.0f;

    u32 sp_34 = (field_0x34 << 1) * 12;
    u32 sp_30 = (field_0x34 << 1) * 3;
    u32 sp_2c = (field_0x34 << 1) * 8;

    cXyz sp_13c;
    cXyz sp_130;
    cXyz sp_124;
    cXyz sp_118;

    cXyz* local_r27;
    cXyz* sp_28;
    cXyz* sp_24;

    mDoExt_3Dline_field_0x10_c* local_r30;
    mDoExt_3Dline_field_0x10_c* local_r28;
    mDoExt_3Dline_field_0x10_c* sp_20;

    cXy* sp_1c;
    cXy* sp_18;

    f32 local_f29;
    f32 local_f31 = 0.0f;

    for (s32 sp_14 = 0; sp_14 < mNumLines; sp_14++) {
        local_r27 = sp_38[0].field_0x0;
        sp_24 = sp_38->field_0x8[mIsDrawn];
        sp_28 = sp_24;

        sp_20 = sp_38->field_0x10[mIsDrawn];
        local_r30 = sp_20;
        local_r28 = local_r30 + 1;

        sp_18 = sp_38->field_0x18[mIsDrawn];
        sp_1c = sp_18;

        local_f29 = param_1;

        sp_1c++->y = local_f31;
        sp_1c++->y = local_f31;

        sp_130 = local_r27[1] - local_r27[0];
        f32 local_f30 = sp_130.abs();

        if (param_1 < 8.0f) {
            local_f31 += local_f30 * 0.1f;
        } else {
            local_f31 += local_f30 * 0.02f * (8.0f / param_1);
        }

        sp_13c = *local_r27 - sp_3c->lookat.eye;
        sp_130 = sp_130.outprod(sp_13c);
        sp_130.normalizeZP();

        local_r30->x = sp_130.x * 64.0f;
        local_r30->y = sp_130.y * 64.0f;
        local_r30->z = sp_130.z * 64.0f;
        local_r28->x = -local_r30->x;
        local_r28->y = -local_r30->y;
        local_r28->z = -local_r30->z;

        sp_130 *= local_f29 * widthScale;
        *sp_28++ = *local_r27 + sp_130;
        *sp_28++ = *local_r27 - sp_130;
        local_r27++;
        sp_124 = *local_r27 + sp_130;
        sp_118 = *local_r27 - sp_130;

        for (s32 sp_10 = field_0x34 - 2; sp_10 > 0; sp_10--) {
            if (sp_10 < param_3) {
                local_f29 -= local_f27;
            }

            sp_1c++->y = local_f31;
            sp_1c++->y = local_f31;

            sp_130 = local_r27[1] - local_r27[0];
            local_f30 = sp_130.abs();

            if (param_1 < 8.0f) {
                local_f31 += local_f30 * 0.1f;
            } else {
                local_f31 += local_f30 * 0.02f * (8.0f / param_1);
            }

            sp_13c = local_r27[0] - sp_3c->lookat.eye;
            sp_130 = sp_130.outprod(sp_13c);
            sp_130.normalizeZP();

            local_r30 += 2;
            local_r28 += 2;

            local_r30->x = sp_130.x * 64.0f;
            local_r30->y = sp_130.y * 64.0f;
            local_r30->z = sp_130.z * 64.0f;
            local_r28->x = -local_r30->x;
            local_r28->y = -local_r30->y;
            local_r28->z = -local_r30->z;

            sp_130 *= local_f29 * widthScale;
            sp_124 += *local_r27 + sp_130;
            sp_118 += *local_r27 - sp_130;
            *sp_28++ = sp_124 * 0.5f;
            *sp_28++ = sp_118 * 0.5f;

            local_r27++;
            sp_124 = local_r27[0] + sp_130;
            sp_118 = local_r27[0] - sp_130;
        }

        sp_1c++->y = local_f31;
        sp_1c->y = local_f31;

        local_r28 += 1;
        local_r28->x = local_r30->x;
        local_r28->y = local_r30->y;
        local_r28->z = local_r30->z;
        local_r30 += 1;
        local_r28 += 1;
        local_r28->x = local_r30->x;
        local_r28->y = local_r30->y;
        local_r28->z = local_r30->z;

        if (param_3 != 0) {
            *sp_28++ = *local_r27;
            *sp_28 = *local_r27;
        } else {
            *sp_28++ = sp_124;
            *sp_28 = sp_118;
        }
        DCStoreRangeNoSync(sp_24, sp_34);
        DCStoreRangeNoSync(sp_20, sp_30);
        DCStoreRangeNoSync(sp_18, sp_2c);
        sp_38++;
    }
}

#if !TARGET_PC
#include "assets/l_mat2DL__d_a_grass.h"
#endif

void mDoExt_3DlineMat2_c::setMaterial() {
#if defined(DUSK_PICA_GAME_DRAW)
    // No material 2 is ever made (its display list is not even present in
    // this port); the sort packet leaves it out natively.
#else
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    j3dSys.reinitGX();
    GXSetNumIndStages(0);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_INDEX16);
    GXSetVtxDesc(GX_VA_NRM, GX_INDEX16);
    GXSetVtxDesc(GX_VA_TEX0, GX_INDEX16);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_NRM, GX_NRM_XYZ, GX_RGB8, 6);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_CLR_RGBA, GX_F32, 0);
    dKy_GxFog_set();
    GXCallDisplayList(NULL, 0x80); // DEBUG NONMATCHING - this is supposed to reference l_mat2DL
    GXLoadPosMtxImm(j3dSys.getViewMtx(), 0);
    GXLoadNrmMtxImm(cMtx_getIdentity(), 0);
#endif
}

void mDoExt_3DlineMat1_c::update(int param_0, GXColor& param_2, dKy_tevstr_c* param_4) {
    NATIVE_LINES_CLOCK;
#if defined(DUSK_TARGET_3DS)
    // Scale the generated ribbon only. Keep source widths, UVs and physics intact.
    const float widthScale = dNativeLod::drawOwnerFade / 255.f;
#else
    constexpr float widthScale = 1.f;
#endif
    mColor = param_2;
    this->mpTevStr = param_4;
    if (param_0 < 0) {
        field_0x34 = field_0x32;
    } else if (param_0 > field_0x32) {
        field_0x34 = field_0x32;
    } else {
        field_0x34 = param_0;
    }

    IF_DUSK(mInterpKind = LINE_PER_POINT_WIDTH);

#if defined(DUSK_PICA_GAME_DRAW)
    if (nativeNote(mNumLines, field_0x34, widthScale)) {
        return;
    }
#endif

    view_class* stack_3c = dComIfGd_getView();
    mDoExt_3Dline_c* sp_38 = mpLines;
    f32 local_f30;
    f32 local_f29;

    u32 sp_34 = (field_0x34 << 1) * 12;
    u32 sp_30 = (field_0x34 << 1) * 3;
    u32 sp_2c = (field_0x34 << 1) * 8;
    cXyz sp_13c;
    cXyz sp_130;
    cXyz sp_124;
    cXyz sp_118;
    cXyz* local_r27;
    cXyz* sp_28;
    cXyz* sp_24;
    mDoExt_3Dline_field_0x10_c* local_r30;
    mDoExt_3Dline_field_0x10_c* local_r28;
    mDoExt_3Dline_field_0x10_c* sp_20;
    cXy* sp_1c;
    cXy* sp_18;
    f32 local_f31 = 0.0f;
    f32* size_p;
    for (s32 sp_14 = 0; sp_14 < mNumLines; sp_14++) {
        local_r27 = sp_38[0].field_0x0;
        size_p = sp_38->field_0x4;
        JUT_ASSERT(5875, size_p != NULL);
        sp_24 = sp_38->field_0x8[mIsDrawn];
        sp_28 = sp_24;
        sp_20 = sp_38->field_0x10[mIsDrawn];
        local_r30 = sp_20;
        local_r28 = local_r30 + 1;
        sp_18 = sp_38->field_0x18[mIsDrawn];
        sp_1c = sp_18;
        sp_1c++->y = local_f31;
        sp_1c++->y = local_f31;
        sp_130 = local_r27[1] - local_r27[0];
        local_f30 = sp_130.abs();
        local_f31 += local_f30 * 0.1f;
        sp_13c = local_r27[0] - stack_3c->lookat.eye;
        sp_130 = sp_130.outprod(sp_13c);
        sp_130.normalizeZP();
        local_r30->x = sp_130.x * 64.0f;
        local_r30->y = sp_130.y * 64.0f;
        local_r30->z = sp_130.z * 64.0f;
        local_r28->x = -local_r30->x;
        local_r28->y = -local_r30->y;
        local_r28->z = -local_r30->z;
        sp_130 *= *size_p * widthScale;
        *sp_28++ = local_r27[0] + sp_130;
        *sp_28++ = local_r27[0] - sp_130;
        local_r27++;
        size_p++;
        sp_124 = local_r27[0] + sp_130;
        sp_118 = local_r27[0] - sp_130;
        for (s32 sp_10 = field_0x34 - 2; sp_10 > 0; sp_10--) {
            sp_1c++->y = local_f31;
            sp_1c++->y = local_f31;
            sp_130 = local_r27[1] - local_r27[0];
            local_f30 = sp_130.abs();
            local_f31 += local_f30 * 0.1f;
            sp_13c = local_r27[0] - stack_3c->lookat.eye;
            sp_130 = sp_130.outprod(sp_13c);
            sp_130.normalizeZP();
            local_r30 += 2;
            local_r28 += 2;
            local_r30->x = sp_130.x * 64.0f;
            local_r30->y = sp_130.y * 64.0f;
            local_r30->z = sp_130.z * 64.0f;
            local_r28->x = -local_r30->x;
            local_r28->y = -local_r30->y;
            local_r28->z = -local_r30->z;
            sp_130 *= *size_p * widthScale;
            sp_124 += local_r27[0] + sp_130;
            sp_118 += local_r27[0] - sp_130;
            *sp_28++ = sp_124 * 0.5f;
            *sp_28++ = sp_118 * 0.5f;
            local_r27++;
            size_p++;
            sp_124 = local_r27[0] + sp_130;
            sp_118 = local_r27[0] - sp_130;
        }

        sp_1c++->y = local_f31;
        sp_1c->y = local_f31;

        local_r28 += 1;
        local_r28->x = local_r30->x;
        local_r28->y = local_r30->y;
        local_r28->z = local_r30->z;
        local_r30 += 1;
        local_r28 += 1;
        local_r28->x = local_r30->x;
        local_r28->y = local_r30->y;
        local_r28->z = local_r30->z;

        *sp_28++ = sp_124;
        *sp_28 = sp_118;
        DCStoreRangeNoSync(sp_24, sp_34);
        DCStoreRangeNoSync(sp_20, sp_30);
        DCStoreRangeNoSync(sp_18, sp_2c);
        sp_38 += 1;
    }
}

#if TARGET_PC && !defined(DUSK_TARGET_3DS)
namespace {

template <typename Material>
void refresh_3dline_geometry(Material* material, dusk::interp::line::Points points, u8 kind,
                             f32 width, u16 taper, GXColor& color, dKy_tevstr_c* tevStr) {
    if (!dusk::interp::is_enabled()) {
        return;
    }

    dusk::interp::line::write(material, points);
    if (kind == LINE_UNIFORM_WIDTH) {
        material->update(points.point_count, width, color, taper, tevStr);
    } else if (kind == LINE_PER_POINT_WIDTH) {
        material->update(points.point_count, color, tevStr);
    }
}

}  // namespace

void mDoExt_3DlineMat0_c::captureInterpPoints() {
    dusk::interp::line::capture(this, {field_0x18, field_0x10, field_0x14});
}

void mDoExt_3DlineMat0_c::refreshGeometryForPresentation() {
    refresh_3dline_geometry(this, {field_0x18, field_0x10, field_0x14}, mInterpKind,
                            mInterpWidth, mInterpTaper, field_0x8, field_0xc);
}

void mDoExt_3DlineMat1_c::captureInterpPoints() {
    dusk::interp::line::capture(this, {mpLines, mNumLines, field_0x34});
}

void mDoExt_3DlineMat1_c::refreshGeometryForPresentation() {
    refresh_3dline_geometry(this, {mpLines, mNumLines, field_0x34}, mInterpKind,
                            mInterpWidth, mInterpTaper, mColor, mpTevStr);
}
#endif

void mDoExt_3DlineMatSortPacket::setMat(mDoExt_3DlineMat_c* i_3DlineMat) {
    if (mp3DlineMat == NULL) {
        dComIfGd_getListPacket()->entryImm(this, 0);
    }
    i_3DlineMat->field_0x4 = mp3DlineMat;
    mp3DlineMat = i_3DlineMat;
    DUSK_DESKTOP_ONLY(i_3DlineMat->captureInterpPoints());
}

#if defined(DUSK_PICA_GAME_DRAW)
// Native PICA 3D lines. The line materials (l_matDL, l_mat1DL) light channel 0
// with lights 2..7 (GX_DF_CLAMP, spot and distance attenuation, material
// colour white, ambient from dKy_Global_amb_set or black after reinitGX), the
// normal matrix is the identity while positions go through the view matrix,
// and one stage makes clamp(4 * colour register 2 * light) (material 0) or
// clamp(4 * light * texture 0) (material 1); opaque, depth LEQUAL with
// update, no culling, the world fog of dKy_GxFog_set. The light is GX vertex
// lighting, so it is computed here per vertex with the same equations and
// carried as the vertex colour; the stage is one native combiner with scale 4.
// The world fog of dKy_GxFog_set (GxFogSet_Sub and GxXFog_set) as a native
// per-draw fog, for flat draws in the scene camera's view space.
void mDoExt_nativeWorldFog(dusk::pica::LinearFog& fog) {
    namespace pica = dusk::pica;
    dKyd_xfog_table_set(g_env_light.mFogAdjTableType);
    fog.supplied = true;
    fog.enabled = true;
    fog.start = g_env_light.mFogNear;
    fog.end = g_env_light.mFogFar;
    if (!(fog.end - fog.start >= 0.01f)) {
        fog.enabled = false;
    }
    const auto clamp = [](s16 v) { return u32(v < 0 ? 0 : v > 255 ? 255 : v); };
    fog.color = clamp(g_env_light.fog_col.r) | (clamp(g_env_light.fog_col.g) << 8) |
                (clamp(g_env_light.fog_col.b) << 16) | 0xff000000u;
    fog.radial = fog.enabled && g_env_light.mFogAdjEnable != 0;
    fog.curve = pica::FogCurve::linear;
    fog.center = f32(g_env_light.mFogAdjCenter);
    for (int i = 0; i < 10; i++) {
        fog.radius[i] = f32(g_env_light.mXFogTbl.r[i]) / 64.0f;
    }
}

namespace nativeLines {
namespace pica = dusk::pica;
struct Statistics {
    unsigned draws, vertices, materials, fallbacks, refusedImage, refusedDraw;
};
Statistics stats{};
Statistics shown{};
dKy_nativeLight lights[6];
int lightCount = 0;
f32 ambient[3] = {0.0f, 0.0f, 0.0f};
Mtx view;
pica::game::FlatDraw pass{};
pica::CompiledSource programs[2]{};
int materialId = 0;
constexpr unsigned maxVertices = 252;
pica::Vertex vertices[maxVertices];
u16 indices[maxVertices * 3];
unsigned used = 0, usedIndices = 0;
// The vertices of the open strip in the buffer (its triangles need two).
unsigned stripLength = 0;
pica::game::FlatDraw draw{};
// A refused draw of the open material (counted).
bool failed = false;
// The record of a material's points (native/lines.hpp): begin() writes the view and the lights.
pica::LineFrame frame{};
// Verify: the corners the open material's points give.
struct Check {
    pica::Vertex* vertices;
    u16* indices;
    unsigned next, count;
    bool same;
} check{};

bool compile(int id) {
    pica::NativeProgram program;
    pica::Stage& s = program.stages[0];
    s = pica::Stage{};
    s.rgbFunction = pica::Combine::modulate;
    if (id == 0) {
        s.rgb = {pica::Source::primary, pica::Source::constant, pica::Source::primary};
        s.constantBindings = {1, 2, 3, 0};
        program.textureMask = 0;
    } else {
        s.rgb = {pica::Source::primary, pica::Source::texture0, pica::Source::primary};
        program.textureMask = 1;
    }
    s.rgbScale = 2;
    s.alphaFunction = pica::Combine::replace;
    s.alpha = {pica::Source::primary, pica::Source::primary, pica::Source::primary};
    program.stageCount = 1;
    program.perDrawFog = true;
    pica::SourcePixel pixel{};
    pixel.depthTest = true;
    pixel.depthCompare = 3;
    pixel.depthWrite = true;
    pixel.cull = 0;
    pixel.colorWrite = true;
    pixel.alphaWrite = false;
    pica::SourceError error;
    return pica::game::compileFlatNative(program, pixel, programs[id], &error) && !programs[id].nothing;
}

// setMaterial of material `id` (0 or 1): false leaves the packet out (counted).
bool begin(int id) {
    if (id != 0 && id != 1) {
        ++stats.fallbacks;
        return false;
    }
    if (!pica::game::frameActive() || !pica::game::prepareFlatCamera(pass) || !compile(id)) {
        ++stats.fallbacks;
        return false;
    }
    materialId = id;
    MTXCopy(j3dSys.getViewMtx(), view);
    // GX_LIGHT2..7 (the channel's light mask in both display lists).
    lightCount = dKy_nativeGlobalLights(lights, 6, 0xfc);
    static_assert(sizeof(pica::LineLight) == offsetof(dKy_nativeLight, mask) && std::size(lights) == pica::maxLineLights);
    std::memcpy(static_cast<void*>(&frame.view), view, sizeof(frame.view));
    for (int i = 0; i < lightCount; i++) {
        std::memcpy(static_cast<void*>(&frame.lights[i]), &lights[i], sizeof(pica::LineLight));
    }
    frame.lightCount = u8(lightCount);
    ambient[0] = ambient[1] = ambient[2] = 0.0f;
    mDoExt_nativeWorldFog(pass.fog);
    pass.material = programs[id].material;
    return true;
}

void setAmbient(dKy_tevstr_c* tevStr) {
    if (tevStr != NULL) {
        const GXColor c = dKy_Global_amb_color(tevStr);
        ambient[0] = c.r / 255.0f;
        ambient[1] = c.g / 255.0f;
        ambient[2] = c.b / 255.0f;
    }
}

// Verify: the corners about to be sent against the next ones the points give.
void compare() {
    for (unsigned i = 0; i < usedIndices; i++, check.next++) {
        pica::Vertex old = vertices[indices[i]];
        for (f32& value : old.position) value = pica::game::settleFlat(value);
        for (f32& value : old.uv[0]) value = pica::game::settleFlat(value);
        check.same = check.same && check.next < check.count &&
                     std::memcmp(&old, &check.vertices[check.indices[check.next]], sizeof(old)) == 0;
    }
}

void flush() {
    if (check.vertices != NULL) {
        compare();
    }
    if (usedIndices != 0 && !failed) {
        if (pica::game::drawFlat(draw, {vertices, used}, {indices, usedIndices})) {
            ++stats.draws;
            stats.vertices += used;
        } else {
            ++stats.refusedDraw;
        }
    }
    used = 0;
    usedIndices = 0;
}

inline u8 unit(f32 v) {
    return u8(v <= 0.0f ? 0 : v >= 1.0f ? 255 : int(v * 255.0f + 0.5f));
}

void addVertex(const cXyz& p, const mDoExt_3Dline_field_0x10_c& n, const cXy* uv, const pica::images::View* image) {
    if (used == maxVertices) {
        // The strip goes on in the next draw from its last two vertices.
        const pica::Vertex a = vertices[used - 2], b = vertices[used - 1];
        const unsigned open = stripLength;
        flush();
        if (open >= 2) {
            vertices[0] = a;
            vertices[1] = b;
            used = 2;
            stripLength = 2;
        } else {
            stripLength = 0;
        }
    }
    pica::Vertex& v = vertices[used];
    const f32 x = view[0][0] * p.x + view[0][1] * p.y + view[0][2] * p.z + view[0][3];
    const f32 y = view[1][0] * p.x + view[1][1] * p.y + view[1][2] * p.z + view[1][3];
    const f32 z = view[2][0] * p.x + view[2][1] * p.y + view[2][2] * p.z + view[2][3];
    v.position = {x, y, z};
    v.normal = {0.0f, 0.0f, 0.0f};
    // GX lighting: the normal (RGB8, 6 fraction bits) through the identity
    // normal matrix, light positions in view space.
    const f32 nx = n.x * (1.0f / 64.0f), ny = n.y * (1.0f / 64.0f), nz = n.z * (1.0f / 64.0f);
    f32 r = ambient[0], g = ambient[1], b = ambient[2];
    for (int i = 0; i < lightCount; i++) {
        const dKy_nativeLight& l = lights[i];
        f32 lx = l.position[0] - x, ly = l.position[1] - y, lz = l.position[2] - z;
        const f32 d2 = lx * lx + ly * ly + lz * lz;
        const f32 d = std::sqrt(d2);
        if (d > 0.0f) {
            const f32 inv = 1.0f / d;
            lx *= inv;
            ly *= inv;
            lz *= inv;
        }
        f32 diffuse = nx * lx + ny * ly + nz * lz;
        if (diffuse <= 0.0f) {
            continue;
        }
        f32 cosine = lx * l.direction[0] + ly * l.direction[1] + lz * l.direction[2];
        cosine = cosine < 0.0f ? 0.0f : cosine;
        f32 angle = l.angle[0] + l.angle[1] * cosine + l.angle[2] * cosine * cosine;
        angle = angle < 0.0f ? 0.0f : angle;
        const f32 falloff = l.distance[0] + l.distance[1] * d + l.distance[2] * d2;
        const f32 attenuation = falloff != 0.0f ? angle / falloff : 0.0f;
        diffuse *= attenuation;
        r += diffuse * l.color[0];
        g += diffuse * l.color[1];
        b += diffuse * l.color[2];
    }
    v.color = {unit(r), unit(g), unit(b), 255};
    if (uv != NULL && image != NULL) {
        v.uv[0] = {uv->x * image->scaleU, 1.0f - uv->y * image->scaleV};
    } else {
        v.uv[0] = {0.0f, 0.0f};
    }
    if (++stripLength >= 3) {
        indices[usedIndices++] = u16(used - 2);
        indices[usedIndices++] = u16(used - 1);
        indices[usedIndices++] = u16(used);
    }
    used++;
}

void addLine(const cXyz* pos, const mDoExt_3Dline_field_0x10_c* nrm, const cXy* tex, int count,
             const pica::images::View* image) {
    stripLength = 0;
    for (int j = 0; j < count; j++) {
        addVertex(pos[j], nrm[j], tex != NULL ? &tex[j] : NULL, image);
    }
}

// Verify: the open material's strips are sent.
void endCheck() {
    if (check.vertices != NULL) {
        ++dNativeLogic::census.lineChecks;
        if (!check.same || check.next != check.count) {
            ++dNativeLogic::census.lineMismatches;
        }
        std::free(check.vertices);
        std::free(check.indices);
        check = {};
    }
}

void report() {
    if (stats.draws != shown.draws || stats.fallbacks != shown.fallbacks || stats.refusedImage != shown.refusedImage ||
        stats.refusedDraw != shown.refusedDraw) {
        OSReport("Native PICA 3D lines (total): draws=%u vertices=%u materials=%u left out=%u refused image=%u "
                 "draw=%u\n",
                 stats.draws, stats.vertices, stats.materials, stats.fallbacks, stats.refusedImage, stats.refusedDraw);
        shown = stats;
    }
}
}  // namespace nativeLines

bool mDoExt_3DlineMat_c::nativeDrawPoints(const mDoExt_3Dline_c* lines, int count, int points, const f32* uvScale) {
    using namespace nativeLines;
    if (mNativeForm == Strips) {
        return false;
    }
    pica::LineFrame& f = frame;
    f.eye = {mNativeEye.x, mNativeEye.y, mNativeEye.z};
    f.ambient = {ambient[0], ambient[1], ambient[2]};
    f.sized = mInterpKind == LINE_PER_POINT_WIDTH;
    f.width = f.sized ? 0.0f : mInterpWidth;
    f.taper = f.sized ? 0 : mInterpTaper;
    f.step = f.taper != 0 ? f.width / f.taper : 0.0f;
    f.scale = mNativeScale;
    f.textured = uvScale != NULL;
    if (f.textured) {
        f.uvScale = {uvScale[0], uvScale[1]};
        // The coordinate's run along a line, as update() has it for each kind.
        f.run = {0.1f, 1.0f};
        if (!f.sized && !(f.width < 8.0f)) {
            f.run = {0.02f, 8.0f / f.width};
        }
    }
    f.lines = u16(count);
    f.points = u16(points);
    const auto fill = [](void* context, std::byte* out) {
        const auto* line = static_cast<const mDoExt_3Dline_c*>(context);
        const size_t places = sizeof(cXyz) * frame.points, sizes = frame.sized ? sizeof(f32) * frame.points : 0;
        for (int i = 0; i < frame.lines; i++, line++, out += places + sizes) {
            std::memcpy(out, line->field_0x0, places);
            if (sizes != 0) {
                std::memcpy(out + places, line->field_0x4, sizes);
            }
        }
    };
    void* const context = const_cast<mDoExt_3Dline_c*>(lines);
    ++dNativeLogic::census.lineMaterials;
    dNativeLogic::census.linePoints += count * points;
    if (mNativeForm == Points) {
#if defined(DUSK_GAME_DIAGNOSTICS)
        ++sentMaterials;
        sentPoints += count * points;
#endif
        if (pica::game::drawLines(nativeLines::draw, f, fill, context)) {
            ++stats.draws;
            stats.vertices += pica::linestrips::vertexCount(f);
        } else {
            ++stats.refusedDraw;
        }
        return true;
    }
    const unsigned corners = pica::linestrips::indexCount(f);
    auto* kept = static_cast<std::byte*>(std::malloc(pica::linestrips::pointBytes(f)));
    check = {static_cast<pica::Vertex*>(std::malloc(sizeof(pica::Vertex) * pica::linestrips::vertexCount(f))),
             static_cast<u16*>(std::malloc(sizeof(u16) * corners)), 0, corners, true};
    if (kept != NULL && check.vertices != NULL && check.indices != NULL) {
        fill(context, kept);
        pica::linestrips::expand(f, kept, check.vertices, check.indices);
    } else {
        // No memory for the check: not counted as one.
        std::free(check.vertices);
        std::free(check.indices);
        check = {};
    }
    std::free(kept);
    return false;
}

bool mDoExt_3DlineMat0_c::nativePicaDraw() {
    nativeLines::setAmbient(field_0xc);
    nativeLines::draw = nativeLines::pass;
    nativeLines::draw.parameters.colors[0] =
        u32(field_0x8.r) | (u32(field_0x8.g) << 8) | (u32(field_0x8.b) << 16) | (u32(field_0x8.a) << 24);
    nativeLines::draw.parameters.suppliedMask = 1;
    nativeLines::failed = false;
    const int vertices = (field_0x14 << 1) & 0xFFFF;
    if (field_0x10 > 0 && vertices >= 3 && !nativeDrawPoints(field_0x18, field_0x10, field_0x14, NULL)) {
        for (int i = 0; i < field_0x10; i++) {
            nativeLines::addLine(field_0x18[i].field_0x8[field_0x16], field_0x18[i].field_0x10[field_0x16], NULL,
                                 vertices, NULL);
        }
        nativeLines::flush();
        nativeLines::endCheck();
    }
    ++nativeLines::stats.materials;
    field_0x16 ^= (u8)1;
    return true;
}

bool mDoExt_3DlineMat1_c::nativePicaDraw() {
    if (!dusk::native::retainArchiveTextureForLifetime(mNativeTextureResource))
        OSPanic(__FILE__, __LINE__, "Native 3D-line texture: %s", dusk::native::textureResourceFailure());
    // Asked for at every draw: the image cache gives the place of an image
    // nobody has asked for in three pictures to a new one.
    dusk::pica::images::View view;
    dusk::pica::Sampler sampler;
    j2dnative::Map map{};
    map.image = mNativeTextureResource;
    map.wrapS = mNativeTextureResource->wrapS;
    map.wrapT = mNativeTextureResource->wrapT;
    map.minFilter = mNativeTextureResource->minFilter;
    map.magFilter = mNativeTextureResource->magFilter;
    if (!j2dnative::bindMap(map, view, sampler)) {
        ++nativeLines::stats.refusedImage;
        mIsDrawn ^= (u8)1;
        return false;
    }
    nativeLines::setAmbient(mpTevStr);
    nativeLines::draw = nativeLines::pass;
    nativeLines::draw.textures[0] = view.texture;
    nativeLines::draw.samplers[0] = sampler;
    nativeLines::draw.samplerMask = 1;
    nativeLines::failed = false;
    const int vertices = field_0x34 << 1;
    const f32 uvScale[2] = {view.scaleU, view.scaleV};
    if (mNumLines > 0 && vertices >= 3 && !nativeDrawPoints(mpLines, mNumLines, field_0x34, uvScale)) {
        for (int i = 0; i < mNumLines; i++) {
            nativeLines::addLine(mpLines[i].field_0x8[mIsDrawn], mpLines[i].field_0x10[mIsDrawn],
                                 mpLines[i].field_0x18[mIsDrawn], vertices, &view);
        }
        nativeLines::flush();
        nativeLines::endCheck();
    }
    ++nativeLines::stats.materials;
    mIsDrawn ^= (u8)1;
    return true;
}

void mDoExt_nativeLine0(const GXColor& color, dKy_tevstr_c* tevstr) {
    nativeLines::setAmbient(tevstr);
    nativeLines::draw = nativeLines::pass;
    nativeLines::draw.parameters.colors[0] =
        u32(color.r) | (u32(color.g) << 8) | (u32(color.b) << 16) | (u32(color.a) << 24);
    nativeLines::draw.parameters.suppliedMask = 1;
    nativeLines::failed = false;
}

void mDoExt_nativeLineStrip(const cXyz* pos, const mDoExt_3Dline_field_0x10_c* nrm, int count) {
    nativeLines::addLine(pos, nrm, NULL, count, NULL);
}

void mDoExt_nativeLineFlush() {
    nativeLines::flush();
    ++nativeLines::stats.materials;
}

void mDoExt_nativeLinesReport() {
    nativeLines::report();
}
#if defined(DUSK_GAME_DIAGNOSTICS)
void mDoExt_nativeLinesTime(bool on) {
    nativeLines::timed = on;
    nativeLines::ticks = 0;
    nativeLines::sentMaterials = nativeLines::sentPoints = 0;
}
void mDoExt_nativeLinesTake(unsigned& materials, unsigned& points, unsigned long long& ticks) {
    materials = nativeLines::sentMaterials;
    points = nativeLines::sentPoints;
    ticks = nativeLines::ticks;
}
#endif

// The fog dKy_GxFog_tevstr_set loads: the tevstr's start, end and colour
// (GX_FOG_PERSP_LIN, the colour truncated to 8 bits as GXColor takes it)
// with the world's range adjustment (GxXFog_set).
static void nativeTevstrFog(dusk::pica::LinearFog& fog, f32 start, f32 end, const GXColorS10& color) {
    mDoExt_nativeWorldFog(fog);
    fog.start = start;
    fog.end = end;
    fog.enabled = fog.end - fog.start >= 0.01f;
    fog.radial = fog.enabled && g_env_light.mFogAdjEnable != 0;
    fog.color = u32(u8(color.r)) | (u32(u8(color.g)) << 8) | (u32(u8(color.b)) << 16) | 0xff000000u;
}

void mDoExt_nativeClothState(mDoExt_nativeCloth& cloth, dKy_tevstr_c* tevstr, bool tevstrLight0) {
    cloth.tevstr = tevstr;
    cloth.tevstrLight0 = tevstrLight0;
    if (tevstrLight0) {
        cloth.light0 = *tevstr->mLightObj.getLightInfo();
    }
    cloth.fogStart = tevstr->mFogStartZ;
    cloth.fogEnd = tevstr->mFogEndZ;
    cloth.fogColor = tevstr->FogCol;
}

namespace nativeCloth {
// GX vertex lighting of channel 0 (GX_DF_CLAMP, GX_AF_SPOT, material and
// ambient from registers): light positions in view space, the normal through
// the normal matrix without renormalizing, as the hardware does.
struct Lights {
    dKy_nativeLight light[8];
    int count;
    f32 ambient[3];
};

void collect(Lights& out, const mDoExt_nativeCloth& cloth) {
    out.count = 0;
    const bool tevstrLight0 = cloth.tevstrLight0;
    if (tevstrLight0) {
        // dKy_setLight_mine: the tevstr light in GX_LIGHT0 (view space).
        const J3DLightInfo& info = cloth.light0;
        if (info.mColor.r != 0 || info.mColor.g != 0 || info.mColor.b != 0) {
            dKy_nativeLight& l = out.light[out.count++];
            l.mask = GX_LIGHT0;
            l.position[0] = info.mLightPosition.x;
            l.position[1] = info.mLightPosition.y;
            l.position[2] = info.mLightPosition.z;
            // GXInitLightDir keeps the negated direction.
            l.direction[0] = -info.mLightDirection.x;
            l.direction[1] = -info.mLightDirection.y;
            l.direction[2] = -info.mLightDirection.z;
            l.color[0] = info.mColor.r / 255.0f;
            l.color[1] = info.mColor.g / 255.0f;
            l.color[2] = info.mColor.b / 255.0f;
            l.angle[0] = info.mCosAtten.x;
            l.angle[1] = info.mCosAtten.y;
            l.angle[2] = info.mCosAtten.z;
            l.distance[0] = info.mDistAtten.x;
            l.distance[1] = info.mDistAtten.y;
            l.distance[2] = info.mDistAtten.z;
        }
    }
    // dKy_setLight_again: the global lights (GX_LIGHT0 only when the tevstr
    // light does not replace it).
    out.count += dKy_nativeGlobalLights(out.light + out.count, 8 - out.count, tevstrLight0 ? 0xfe : 0xff);
    // dKy_Global_amb_set (after settingTevStruct).
    const GXColor amb = dKy_Global_amb_color(cloth.tevstr);
    out.ambient[0] = amb.r / 255.0f;
    out.ambient[1] = amb.g / 255.0f;
    out.ambient[2] = amb.b / 255.0f;
}

inline u8 unit(f32 v) {
    return u8(v <= 0.0f ? 0 : v >= 1.0f ? 255 : int(v * 255.0f + 0.5f));
}

// The lit colour (material white) of a vertex: position and normal in model
// space, `m` the position and normal matrix (GXLoadPosMtxImm and
// GXLoadNrmMtxImm of the same matrix, or `n` for the normals).
u32 light(const Lights& set, const f32 (*m)[4], const f32 (*n)[4], const cXyz& p, const cXyz& q) {
    const f32 x = m[0][0] * p.x + m[0][1] * p.y + m[0][2] * p.z + m[0][3];
    const f32 y = m[1][0] * p.x + m[1][1] * p.y + m[1][2] * p.z + m[1][3];
    const f32 z = m[2][0] * p.x + m[2][1] * p.y + m[2][2] * p.z + m[2][3];
    const f32 nx = n[0][0] * q.x + n[0][1] * q.y + n[0][2] * q.z;
    const f32 ny = n[1][0] * q.x + n[1][1] * q.y + n[1][2] * q.z;
    const f32 nz = n[2][0] * q.x + n[2][1] * q.y + n[2][2] * q.z;
    f32 r = set.ambient[0], g = set.ambient[1], b = set.ambient[2];
    for (int i = 0; i < set.count; i++) {
        const dKy_nativeLight& l = set.light[i];
        f32 lx = l.position[0] - x, ly = l.position[1] - y, lz = l.position[2] - z;
        const f32 d2 = lx * lx + ly * ly + lz * lz;
        const f32 d = std::sqrt(d2);
        if (d > 0.0f) {
            const f32 inv = 1.0f / d;
            lx *= inv;
            ly *= inv;
            lz *= inv;
        }
        f32 diffuse = nx * lx + ny * ly + nz * lz;
        if (diffuse <= 0.0f) {
            continue;
        }
        f32 cosine = lx * l.direction[0] + ly * l.direction[1] + lz * l.direction[2];
        cosine = cosine < 0.0f ? 0.0f : cosine;
        f32 angle = l.angle[0] + l.angle[1] * cosine + l.angle[2] * cosine * cosine;
        angle = angle < 0.0f ? 0.0f : angle;
        const f32 falloff = l.distance[0] + l.distance[1] * d + l.distance[2] * d2;
        diffuse *= falloff != 0.0f ? angle / falloff : 0.0f;
        r += diffuse * l.color[0];
        g += diffuse * l.color[1];
        b += diffuse * l.color[2];
    }
    return (u32(unit(r)) << 24) | (u32(unit(g)) << 16) | (u32(unit(b)) << 8) | 0xffu;
}

// The indexed draw's list and corners (allocated at the first indexed draw).
struct Scratch {
    dusk::pica::cloth::Indexed list;
    j2dnative::Corner corners[dusk::pica::cloth::Indexed::maxUnique];
    // The list the corners were built from (mDoExt_nativeCloth::sameCorners).
    const u8* displayList;
    u32 displayListSize;
    bool built;
};
Scratch* scratch;
u32 statDraws, statLit, statDrains;
u64 statTicks, statDrawTicks, statDrainTicks;

#if defined(DUSK_GAME_DIAGNOSTICS)
extern "C" unsigned long long svcGetSystemTick(void);
// The flat draws of a cloth draw, timed, with the queue drains inside them.
template <class Draw>
bool timedFlat(Draw&& draw) {
    unsigned drains;
    unsigned long long drainTicks;
    dusk::pica::game::flatDrainCounts(drains, drainTicks);
    const unsigned long long start = svcGetSystemTick();
    const bool ok = draw();
    statDrawTicks += svcGetSystemTick() - start;
    unsigned drainsAfter;
    unsigned long long drainTicksAfter;
    dusk::pica::game::flatDrainCounts(drainsAfter, drainTicksAfter);
    statDrains += drainsAfter - drains;
    statDrainTicks += drainTicksAfter - drainTicks;
    return ok;
}
#else
template <class Draw>
bool timedFlat(Draw&& draw) {
    return draw();
}
#endif

// 0: a list the indexed form does not hold (draw corner by corner);
// 1: drawn; 2: refused (counted by the 2D statistics).
int drawIndexed(const mDoExt_nativeCloth& cloth, const Lights& lights, const j2dnative::Look& look) {
    if (scratch == NULL) {
        scratch = static_cast<Scratch*>(std::malloc(sizeof(Scratch)));
        if (scratch == NULL) {
            return 0;
        }
        scratch->built = false;
    }
    Scratch& s = *scratch;
    const bool reuse = cloth.sameCorners && s.built && s.displayList == cloth.displayList &&
                       s.displayListSize == cloth.displayListSize;
    if (!reuse) {
        s.built = false;
        if (!dusk::pica::cloth::index(s.list, cloth.displayList, cloth.displayListSize)) {
            return 0;
        }
        const f32 (*n)[4] = cloth.normalMatrix != NULL ? cloth.normalMatrix : cloth.matrix;
        for (u32 u = 0; u < s.list.unique; u++) {
            const u8* k = s.list.key[u];
            j2dnative::Corner& c = s.corners[u];
            const cXyz& p = cloth.pos[k[0]];
            c.x = p.x;
            c.y = p.y;
            c.z = p.z;
            c.color = light(lights, cloth.matrix, n, p, cloth.nrm[k[1]]);
            c.s = cloth.uv[k[2] * 2];
            c.t = cloth.uv[k[2] * 2 + 1];
        }
        statLit += s.list.unique;
        s.displayList = cloth.displayList;
        s.displayListSize = cloth.displayListSize;
        s.built = true;
    }
    if (s.list.indices == 0) {
        return 1;
    }
    return timedFlat([&] {
               return j2dnative::drawWorldIndexed(look.program, cloth.matrix, s.corners, s.list.unique, s.list.index,
                                                  s.list.indices, look.fog);
           })
               ? 1
               : 2;
}
}  // namespace nativeCloth

bool mDoExt_nativeClothIndexed = true;

#if defined(DUSK_GAME_DIAGNOSTICS)
extern "C" unsigned long long svcGetSystemTick(void);
void mDoExt_nativeClothTake(u32& draws, u32& lit, u64& ticks, u64& drawTicks, u32& drains, u64& drainTicks) {
    draws = nativeCloth::statDraws;
    lit = nativeCloth::statLit;
    ticks = nativeCloth::statTicks;
    drawTicks = nativeCloth::statDrawTicks;
    drains = nativeCloth::statDrains;
    drainTicks = nativeCloth::statDrainTicks;
    nativeCloth::statDraws = nativeCloth::statLit = nativeCloth::statDrains = 0;
    nativeCloth::statTicks = nativeCloth::statDrawTicks = nativeCloth::statDrainTicks = 0;
}
#endif

static bool nativeClothDraw(const mDoExt_nativeCloth& cloth);

bool mDoExt_nativeClothDraw(const mDoExt_nativeCloth& cloth) {
#if defined(DUSK_GAME_DIAGNOSTICS)
    const u64 start = svcGetSystemTick();
    const bool ok = nativeClothDraw(cloth);
    nativeCloth::statTicks += svcGetSystemTick() - start;
    ++nativeCloth::statDraws;
    return ok;
#else
    return nativeClothDraw(cloth);
#endif
}

static bool nativeClothDraw(const mDoExt_nativeCloth& cloth) {
    namespace pica = dusk::pica;
    nativeCloth::Lights lights;
    nativeCloth::collect(lights, cloth);
    pica::LinearFog fog{};
    nativeTevstrFog(fog, cloth.fogStart, cloth.fogEnd, cloth.fogColor);

    j2dnative::Look look;
    const GXColor white = {0xff, 0xff, 0xff, 0xff};
    look.stages(1);
    look.texgens(1);  // GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY
    look.channel(true, true);
    look.order(0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    // reinitGX: registers and konstants white; the draw's own after.
    look.color(GX_TEVREG1, white);
    look.color(GX_TEVREG2, white);
    look.konst(1, white);
    look.konst(2, white);
    look.konst(3, white);
    look.color(GX_TEVREG0, cloth.reg0);
    look.konst(0, cloth.konst0);
    look.konstColorSel(0, GX_TEV_KCSEL_K0);
    look.konstAlphaSel(0, GX_TEV_KASEL_K3_A);
    look.colorIn(0, GX_CC_KONST, GX_CC_TEXC, GX_CC_RASC, GX_CC_C0);
    look.colorOp(0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_4, true, GX_TEVPREV);
    look.alphaIn(0, GX_CA_ZERO, GX_CA_KONST, GX_CA_TEXA, GX_CA_ZERO);
    look.alphaOp(0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, true, GX_TEVPREV);
    look.map(0, cloth.image);
    if (cloth.palette != NULL) {
        look.palette(0, cloth.palette);
    }
    // reinitPixelProc: no blend, colour update only; the draw's alpha test,
    // depth LEQUAL with update and cull.
    look.blend(GX_BM_NONE, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    look.alphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
    look.zmode(true, GX_LEQUAL, true);
    look.cull(cloth.cull);
    look.withFog(&fog);

    if (mDoExt_nativeClothIndexed) {
        const int drawn = nativeCloth::drawIndexed(cloth, lights, look);
        if (drawn != 0) {
            return drawn == 1;
        }
    } else if (nativeCloth::scratch != NULL) {
        nativeCloth::scratch->built = false;
    }

    // The display list: GX_TRIANGLESTRIP / GX_TRIANGLES / GX_TRIANGLEFAN of
    // 8-bit position, normal and texture indices, as triangles in the same
    // winding (a strip's odd triangles swap their first two corners).
    constexpr u32 capacity = 120;
    j2dnative::Corner corners[capacity];
    u32 count = 0;
    bool ok = true;
    const f32 (*n)[4] = cloth.normalMatrix != NULL ? cloth.normalMatrix : cloth.matrix;
    const auto corner = [&](const u8* v) {
        j2dnative::Corner& c = corners[count++];
        const cXyz& p = cloth.pos[v[0]];
        c.x = p.x;
        c.y = p.y;
        c.z = p.z;
        c.color = nativeCloth::light(lights, cloth.matrix, n, p, cloth.nrm[v[1]]);
        ++nativeCloth::statLit;
        c.s = cloth.uv[v[2] * 2];
        c.t = cloth.uv[v[2] * 2 + 1];
    };
    const u8* dl = cloth.displayList;
    const u8* end = dl + cloth.displayListSize;
    while (dl + 3 <= end) {
        const u8 op = dl[0] & 0xf8;
        if (op != GX_TRIANGLESTRIP && op != GX_TRIANGLES && op != GX_TRIANGLEFAN) {
            break;  // GX_NOP padding
        }
        const u32 vertices = (u32(dl[1]) << 8) | dl[2];
        const u8* v = dl + 3;
        dl = v + vertices * 3;
        if (dl > end) {
            return false;
        }
        const u32 triangles = op == GX_TRIANGLES ? vertices / 3 : vertices >= 3 ? vertices - 2 : 0;
        for (u32 t = 0; t < triangles; t++) {
            if (count + 3 > capacity) {
                ok &= nativeCloth::timedFlat([&] {
                    return j2dnative::drawWorld(look.program, cloth.matrix, corners, count,
                                                j2dnative::Primitive::triangles, look.fog);
                });
                count = 0;
            }
            if (op == GX_TRIANGLES) {
                corner(v + (t * 3) * 3);
                corner(v + (t * 3 + 1) * 3);
                corner(v + (t * 3 + 2) * 3);
            } else if (op == GX_TRIANGLEFAN) {
                corner(v);
                corner(v + (t + 1) * 3);
                corner(v + (t + 2) * 3);
            } else if ((t & 1) == 0) {
                corner(v + t * 3);
                corner(v + (t + 1) * 3);
                corner(v + (t + 2) * 3);
            } else {
                corner(v + (t + 1) * 3);
                corner(v + t * 3);
                corner(v + (t + 2) * 3);
            }
        }
    }
    if (count != 0) {
        ok &= nativeCloth::timedFlat([&] {
            return j2dnative::drawWorld(look.program, cloth.matrix, corners, count, j2dnative::Primitive::triangles,
                                        look.fog);
        });
    }
    return ok;
}
#endif

void mDoExt_3DlineMatSortPacket::draw() {
    DUSK_PAINT_LABEL(duskPaintLabelLines);
#if defined(DUSK_PICA_GAME_DRAW)
    {
        NATIVE_LINES_CLOCK;
        const int id = mp3DlineMat->getMaterialID();
        if (!nativeLines::begin(id)) {
            // Counted (nativeLines::report): no frame, no camera, a program
            // the compiler refused, or material 2 (never made). The double
            // buffers flip as the original's draws flip them.
            for (mDoExt_3DlineMat_c* lineMat = mp3DlineMat; lineMat != NULL; lineMat = lineMat->field_0x4) {
                lineMat->draw();
            }
            return;
        }
        for (mDoExt_3DlineMat_c* lineMat = mp3DlineMat; lineMat != NULL; lineMat = lineMat->field_0x4) {
            // False: refused (counted, e.g. an image that did not convert).
            lineMat->nativePicaDraw();
        }
    }
#else
    mp3DlineMat->setMaterial();
    mDoExt_3DlineMat_c* lineMat = mp3DlineMat;
#if defined(DUSK_TARGET_3DS)
    // Materials 1 and 2 (mDoExt_3DlineMat2_c draws as 1): runs that set the
    // same state are one strip (nativeDrawRun; batch-instances.txt 0: off).
    const int id = lineMat->getMaterialID();
    if ((id == 1 || id == 2) && nativeInstancesMode() != 0) {
        do {
            lineMat = static_cast<mDoExt_3DlineMat1_c*>(lineMat)->nativeDrawRun();
        } while (lineMat != NULL);
        J3DShape::resetVcdVatCache();
        return;
    }
#endif
    do {
        lineMat->draw();
        lineMat = lineMat->field_0x4;
    } while (lineMat != NULL);
    J3DShape::resetVcdVatCache();
#endif
}

#if defined(DUSK_PICA_GAME_DRAW)
// Native PICA debug shapes (d_debug_viewer). The packets below set their look
// with GX calls before a few vertices; here it is written down: one stage
// that outputs colour register 0 (or register 0 times the lit channel),
// blending SRCALPHA/INVSRCALPHA, alpha always, depth LEQUAL with update when
// clipZ (none otherwise), no fog. GX draws lines and points with a width in
// sixths of an EFB pixel; the PICA has neither, so they become quads of the
// same width in screen space (the scene camera's projection).
namespace nativeDebug {
void look(j2dnative::Look& l, const GXColor& color, bool clipZ, u8 cull, bool lit) {
    l.clear();
    l.channel(lit, lit);
    l.stages(1);
    l.order(0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    l.color(GX_TEVREG0, color);
    if (lit) {
        l.colorIn(0, GX_CC_ZERO, GX_CC_RASC, GX_CC_C0, GX_CC_ZERO);
    } else {
        l.colorIn(0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    }
    l.alphaIn(0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    l.add(0);
    l.program.pixel = dusk::pica::blendedPixel();
    l.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    l.alphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
    l.zmode(clipZ, GX_LEQUAL, clipZ);
    l.cull(cull);
    l.noFog();
}

inline void mul(const f32 (*m)[4], f32 x, f32 y, f32 z, f32 out[3]) {
    out[0] = m[0][0] * x + m[0][1] * y + m[0][2] * z + m[0][3];
    out[1] = m[1][0] * x + m[1][1] * y + m[1][2] * z + m[1][3];
    out[2] = m[2][0] * x + m[2][1] * y + m[2][2] * z + m[2][3];
}

// A view-space point moved by (px, py) EFB pixels on the screen, at its depth.
bool shift(const f32 v[3], f32 px, f32 py, j2dnative::Corner& out) {
    view_class* view = dComIfGd_getView();
    if (view == NULL) {
        return false;
    }
    const Mtx44& p = view->projMtx;
    const f32 w = p[3][0] * v[0] + p[3][1] * v[1] + p[3][2] * v[2] + p[3][3];
    if (!(w > 0.0f) || p[0][0] == 0.0f || p[1][1] == 0.0f) {
        return false;
    }
    out.x = v[0] + px * 2.0f / mDoGph_gInf_c::getWidth() * w / p[0][0];
    out.y = v[1] - py * 2.0f / mDoGph_gInf_c::getHeight() * w / p[1][1];
    out.z = v[2];
    return true;
}

// The screen position (EFB pixels, y down) of a view-space point.
bool screen(const f32 v[3], f32& sx, f32& sy) {
    view_class* view = dComIfGd_getView();
    if (view == NULL) {
        return false;
    }
    const Mtx44& p = view->projMtx;
    const f32 w = p[3][0] * v[0] + p[3][1] * v[1] + p[3][2] * v[2] + p[3][3];
    if (!(w > 0.0f)) {
        return false;
    }
    const f32 x = (p[0][0] * v[0] + p[0][1] * v[1] + p[0][2] * v[2] + p[0][3]) / w;
    const f32 y = (p[1][0] * v[0] + p[1][1] * v[1] + p[1][2] * v[2] + p[1][3]) / w;
    sx = (x * 0.5f + 0.5f) * mDoGph_gInf_c::getWidth();
    sy = (0.5f - y * 0.5f) * mDoGph_gInf_c::getHeight();
    return true;
}

// GX_LINES of `count` points through `mtx` (positions to view space), each
// segment a quad `width` sixths of a pixel wide.
template <u32 N>
void lines(const j2dnative::Look& l, const f32 (*mtx)[4], const cXyz* points, int count, u8 width) {
    j2dnative::Mesh<N> mesh;
    const f32 half = width / 6.0f * 0.5f;
    for (int i = 0; i + 1 < count; i += 2) {
        f32 a[3], b[3], ax, ay, bx, by;
        mul(mtx, points[i].x, points[i].y, points[i].z, a);
        mul(mtx, points[i + 1].x, points[i + 1].y, points[i + 1].z, b);
        if (!screen(a, ax, ay) || !screen(b, bx, by)) {
            continue;
        }
        f32 dx = bx - ax, dy = by - ay;
        const f32 len = std::sqrt(dx * dx + dy * dy);
        if (len > 0.0f) {
            dx /= len;
            dy /= len;
        } else {
            dx = 1.0f;
            dy = 0.0f;
        }
        const f32 nx = -dy * half, ny = dx * half;
        j2dnative::Corner c[4];
        if (!shift(a, nx, ny, c[0]) || !shift(b, nx, ny, c[1]) || !shift(b, -nx, -ny, c[2]) ||
            !shift(a, -nx, -ny, c[3])) {
            continue;
        }
        for (int k = 0; k < 4; k++) {
            mesh.pos(c[k].x, c[k].y, c[k].z);
        }
    }
    mesh.drawWorld(l, cMtx_getIdentity(), j2dnative::Primitive::quads);
}

// A GX point of `size` sixths of a pixel: a square on the screen.
void point(const j2dnative::Look& l, const f32 (*mtx)[4], const cXyz& p, u8 size) {
    f32 v[3];
    mul(mtx, p.x, p.y, p.z, v);
    const f32 half = size / 6.0f * 0.5f;
    j2dnative::Corner c[4];
    if (!shift(v, -half, -half, c[0]) || !shift(v, half, -half, c[1]) || !shift(v, half, half, c[2]) ||
        !shift(v, -half, half, c[3])) {
        return;
    }
    j2dnative::Mesh<4> mesh;
    for (int k = 0; k < 4; k++) {
        mesh.pos(c[k].x, c[k].y, c[k].z);
    }
    mesh.drawWorld(l, cMtx_getIdentity(), j2dnative::Primitive::quads);
}

// GX_COLOR0 lit by GX_LIGHT0 (GX_DF_CLAMP, GX_AF_NONE), material and
// ambient registers as the packets leave them unset: white and black here.
// Positions and normals through the packet's matrices, the normal not
// renormalized (GX does not).
struct Light {
    dKy_nativeLight light;
    int count;
    Light() { count = dKy_nativeGlobalLights(&light, 1, GX_LIGHT0); }
    u32 color(const f32 v[3], const f32 n[3]) const {
        f32 r = 0.0f, g = 0.0f, b = 0.0f;
        if (count > 0) {
            f32 lx = light.position[0] - v[0], ly = light.position[1] - v[1], lz = light.position[2] - v[2];
            const f32 d = std::sqrt(lx * lx + ly * ly + lz * lz);
            if (d > 0.0f) {
                lx /= d;
                ly /= d;
                lz /= d;
            }
            f32 diffuse = n[0] * lx + n[1] * ly + n[2] * lz;
            diffuse = diffuse < 0.0f ? 0.0f : diffuse;
            r = diffuse * light.color[0];
            g = diffuse * light.color[1];
            b = diffuse * light.color[2];
        }
        const auto unit = [](f32 x) { return u32(x <= 0.0f ? 0 : x >= 1.0f ? 255 : int(x * 255.0f + 0.5f)); };
        return (unit(r) << 24) | (unit(g) << 16) | (unit(b) << 8) | 0xff;
    }
};

// One lit corner: position and normal (object space) through `pos`/`nrm`.
template <u32 N>
void litCorner(j2dnative::Mesh<N>& mesh, const Light& light, const f32 (*pos)[4], const f32 (*nrm)[4], f32 x, f32 y,
               f32 z, f32 nx, f32 ny, f32 nz) {
    f32 v[3], n[3];
    mul(pos, x, y, z, v);
    n[0] = nrm[0][0] * nx + nrm[0][1] * ny + nrm[0][2] * nz;
    n[1] = nrm[1][0] * nx + nrm[1][1] * ny + nrm[1][2] * nz;
    n[2] = nrm[2][0] * nx + nrm[2][1] * ny + nrm[2][2] * nz;
    mesh.pos(v[0], v[1], v[2]);
    mesh.color(light.color(v, n));
}

// GXDrawSphere(numMajor, numMinor) (GXDraw.cpp): one strip per band.
void sphere(const j2dnative::Look& l, const f32 (*pos)[4], const f32 (*nrm)[4], u8 numMajor, u8 numMinor) {
    const Light light;
    const f32 majorStep = 3.1415927f / numMajor;
    const f32 minorStep = 6.2831855f / numMinor;
    for (int i = 0; i < numMajor; i++) {
        const f32 a = i * majorStep, b = a + majorStep;
        const f32 r0 = sinf(a), r1 = sinf(b), z0 = cosf(a), z1 = cosf(b);
        j2dnative::Mesh<2 * (32 + 1)> mesh;
        for (int j = 0; j <= numMinor; j++) {
            const f32 c = j * minorStep;
            const f32 x = cosf(c), y = sinf(c);
            litCorner(mesh, light, pos, nrm, x * r1, y * r1, z1, x * r1, y * r1, z1);
            litCorner(mesh, light, pos, nrm, x * r0, y * r0, z0, x * r0, y * r0, z0);
        }
        mesh.drawWorld(l, cMtx_getIdentity(), j2dnative::Primitive::triangleStrip);
    }
}

// GXDrawCylinder(numEdges) (GXDraw.cpp): side strip and two caps.
void cylinder(const j2dnative::Look& l, const f32 (*pos)[4], const f32 (*nrm)[4], u8 numEdges) {
    const Light light;
    f32 x[33], y[33];
    for (int i = 0; i <= numEdges; i++) {
        const f32 angle = (3.1415927f * (2.0f * i)) / numEdges;
        x[i] = cosf(angle);
        y[i] = sinf(angle);
    }
    j2dnative::Mesh<2 * 33> side;
    for (int i = 0; i <= numEdges; i++) {
        litCorner(side, light, pos, nrm, x[i], y[i], -1.0f, x[i], y[i], 0.0f);
        litCorner(side, light, pos, nrm, x[i], y[i], 1.0f, x[i], y[i], 0.0f);
    }
    side.drawWorld(l, cMtx_getIdentity(), j2dnative::Primitive::triangleStrip);
    j2dnative::Mesh<34> top;
    litCorner(top, light, pos, nrm, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f);
    for (int i = 0; i <= numEdges; i++) {
        litCorner(top, light, pos, nrm, x[i], -y[i], 1.0f, 0.0f, 0.0f, 1.0f);
    }
    top.drawWorld(l, cMtx_getIdentity(), j2dnative::Primitive::triangleFan);
    j2dnative::Mesh<34> bottom;
    litCorner(bottom, light, pos, nrm, 0.0f, 0.0f, -1.0f, 0.0f, 0.0f, -1.0f);
    for (int i = 0; i <= numEdges; i++) {
        litCorner(bottom, light, pos, nrm, x[i], y[i], -1.0f, 0.0f, 0.0f, -1.0f);
    }
    bottom.drawWorld(l, cMtx_getIdentity(), j2dnative::Primitive::triangleFan);
}
}  // namespace nativeDebug
#endif

#if DEBUG || !__MWERKS__
mDoExt_cube8pPacket::mDoExt_cube8pPacket(cXyz* i_points, const GXColor& i_color) {
    cXyz* pnt_array = mPoints;

    for (int i = 0; i < 8; i++) {
        *(pnt_array)++ = *(i_points)++;
    }

    DCStoreRangeNoSync(mPoints, sizeof(cXyz) * 8);
    mColor = i_color;
}

void drawCube(MtxP mtx, cXyz* pos, const GXColor& color) {
#if defined(DUSK_PICA_GAME_DRAW)
    static const u8 order[14] = {4, 6, 5, 7, 3, 6, 2, 4, 0, 5, 1, 3, 0, 2};
    j2dnative::Look look;
    nativeDebug::look(look, color, true, GX_CULL_BACK, false);
    j2dnative::Mesh<14> mesh;
    for (int i = 0; i < 14; i++) {
        mesh.pos(pos[order[i]].x, pos[order[i]].y, pos[order[i]].z);
    }
    mesh.drawWorld(look, mtx, j2dnative::Primitive::triangleStrip);
#else
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    GXSETARRAY(GX_VA_POS, pos, sizeof(cXyz) * 8, sizeof(cXyz), true);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_INDEX8);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT_NULL, GX_DF_CLAMP,
                  GX_AF_NONE);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevColor(GX_TEVREG0, color);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_ENABLE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_ENABLE, GX_TEVPREV);
    GXSetZMode(GX_ENABLE, GX_LEQUAL, GX_ENABLE);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
    GXSetCullMode(GX_CULL_BACK);
    GXSetClipMode(GX_CLIP_ENABLE);
    GXLoadPosMtxImm(mtx, 0);
    GXSetCurrentMtx(0);

    GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, 14);
    GXPosition1x8(4);
    GXPosition1x8(6);
    GXPosition1x8(5);
    GXPosition1x8(7);
    GXPosition1x8(3);
    GXPosition1x8(6);
    GXPosition1x8(2);
    GXPosition1x8(4);
    GXPosition1x8(0);
    GXPosition1x8(5);
    GXPosition1x8(1);
    GXPosition1x8(3);
    GXPosition1x8(0);
    GXPosition1x8(2);
    GXEnd();
#endif
}

void mDoExt_cube8pPacket::draw() {
    drawCube(j3dSys.getViewMtx(), mPoints, mColor);
}

mDoExt_cubePacket::mDoExt_cubePacket(cXyz& i_position, cXyz& i_size, csXyz& i_angle, const GXColor& i_color) {
    mPosition = i_position;
    mSize = i_size;
    mAngle = i_angle;
    mColor = i_color;
}

void mDoExt_cubePacket::draw() {
    static cXyz l_pos[8] = {
        cXyz(-1.0f, 1.0f, -1.0f), cXyz(1.0f, 1.0f, -1.0f),   cXyz(-1.0f, 1.0f, 1.0f),
        cXyz(1.0f, 1.0f, 1.0f),   cXyz(-1.0f, -1.0f, -1.0f), cXyz(1.0f, -1.0f, -1.0f),
        cXyz(-1.0f, -1.0f, 1.0f), cXyz(1.0f, -1.0f, 1.0f),
    };

    mDoMtx_stack_c::transS(mPosition.x, mPosition.y, mPosition.z);
    mDoMtx_stack_c::XYZrotM(mAngle.x, mAngle.y, mAngle.z);
    mDoMtx_stack_c::scaleM(mSize.x, mSize.y, mSize.z);
    mDoMtx_stack_c::revConcat(j3dSys.getViewMtx());
    drawCube(mDoMtx_stack_c::get(), l_pos, mColor);
}

mDoExt_quadPacket::mDoExt_quadPacket(cXyz* i_points, const GXColor& i_color, u8 i_clipZ) {
    cXyz* pnt_array = mPoints;

    for (int i = 0; i < 4; i++) {
        *(pnt_array)++ = *(i_points)++;
    }

    DCStoreRangeNoSync(mPoints, sizeof(cXyz) * 4);
    mColor = i_color;
    mClipZ = i_clipZ;
}

void mDoExt_quadPacket::draw() {
#if defined(DUSK_PICA_GAME_DRAW)
    j2dnative::Look look;
    nativeDebug::look(look, mColor, mClipZ, GX_CULL_BACK, false);
    j2dnative::Mesh<4> mesh;
    for (int i = 0; i < 4; i++) {
        mesh.pos(mPoints[i].x, mPoints[i].y, mPoints[i].z);
    }
    mesh.drawWorld(look, j3dSys.getViewMtx(), j2dnative::Primitive::quads);
#else
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    GXSETARRAY(GX_VA_POS, mPoints, sizeof(mPoints), sizeof(cXyz), true);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_INDEX8);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT_NULL, GX_DF_CLAMP,
                  GX_AF_NONE);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevColor(GX_TEVREG0, mColor);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_ENABLE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_ENABLE, GX_TEVPREV);

    if (mClipZ) {
        GXSetZMode(GX_ENABLE, GX_LEQUAL, GX_ENABLE);
    } else {
        GXSetZMode(GX_DISABLE, GX_LEQUAL, GX_DISABLE);
    }

    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
    GXSetCullMode(GX_CULL_BACK);
    GXSetClipMode(GX_CLIP_ENABLE);
    GXLoadPosMtxImm(j3dSys.getViewMtx(), 0);
    GXSetCurrentMtx(0);

    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition1x8(0);
    GXPosition1x8(1);
    GXPosition1x8(2);
    GXPosition1x8(3);
    GXEnd();
#endif
}

mDoExt_trianglePacket::mDoExt_trianglePacket(cXyz* i_points, const GXColor& i_color, u8 i_clipZ) {
    cXyz* pnt_array = mPoints;

    for (int i = 0; i < 3; i++) {
        *(pnt_array)++ = *(i_points)++;
    }

    DCStoreRangeNoSync(mPoints, sizeof(cXyz) * 3);
    mColor = i_color;
    mClipZ = i_clipZ;
}

void mDoExt_trianglePacket::draw() {
#if defined(DUSK_PICA_GAME_DRAW)
    j2dnative::Look look;
    nativeDebug::look(look, mColor, mClipZ, GX_CULL_NONE, false);
    j2dnative::Mesh<3> mesh;
    for (int i = 0; i < 3; i++) {
        mesh.pos(mPoints[i].x, mPoints[i].y, mPoints[i].z);
    }
    mesh.drawWorld(look, j3dSys.getViewMtx(), j2dnative::Primitive::triangles);
#else
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    j3dSys.reinitGX();

    GXSETARRAY(GX_VA_POS, mPoints, sizeof(mPoints), sizeof(cXyz), true);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_INDEX8);
    GXLoadPosMtxImm(j3dSys.getViewMtx(), 0);
    GXSetCurrentMtx(0);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT_NULL, GX_DF_CLAMP, GX_AF_NONE);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevColor(GX_TEVREG0, mColor);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_ENABLE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_ENABLE, GX_TEVPREV);
    GXSetZCompLoc(GX_ENABLE);

    if (mClipZ) {
        GXSetZMode(GX_ENABLE, GX_LEQUAL, GX_ENABLE);
    } else {
        GXSetZMode(GX_DISABLE, GX_LEQUAL, GX_DISABLE);
    }

    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
    GXSetFog(GX_FOG_NONE, 0.0f, 0.0f, 0.0f, 0.0f, g_clearColor);
    GXSetFogRangeAdj(GX_DISABLE, 0, NULL);
    GXSetCullMode(GX_CULL_NONE);
    GXSetDither(GX_ENABLE);
    GXSetClipMode(GX_CLIP_ENABLE);
    GXSetNumIndStages(0);

    GXBegin(GX_TRIANGLES, GX_VTXFMT0, 3);
    GXPosition1x8(0);
    GXPosition1x8(1);
    GXPosition1x8(2);
    GXEnd();

    J3DShape::resetVcdVatCache();
#endif
}

mDoExt_linePacket::mDoExt_linePacket(cXyz& i_start, cXyz& i_end, const GXColor& i_color, u8 i_clipZ, u8 i_width) {
    mStart = i_start;
    mEnd = i_end;
    mColor = i_color;
    mClipZ = i_clipZ;
    mWidth = i_width;
}

void mDoExt_linePacket::draw() {
#if defined(DUSK_PICA_GAME_DRAW)
    j2dnative::Look look;
    nativeDebug::look(look, mColor, mClipZ, GX_CULL_NONE, false);
    const cXyz points[2] = {mStart, mEnd};
    nativeDebug::lines<4>(look, j3dSys.getViewMtx(), points, 2, mWidth);
#else
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    j3dSys.reinitGX();

    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXLoadPosMtxImm(j3dSys.getViewMtx(), 0);
    GXSetCurrentMtx(0);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT_NULL, GX_DF_CLAMP, GX_AF_NONE);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevColor(GX_TEVREG0, mColor);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_ENABLE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_ENABLE, GX_TEVPREV);
    GXSetZCompLoc(GX_ENABLE);

    if (mClipZ) {
        GXSetZMode(GX_ENABLE, GX_LEQUAL, GX_ENABLE);
    } else {
        GXSetZMode(GX_DISABLE, GX_LEQUAL, GX_DISABLE);
    }

    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
    GXSetFog(GX_FOG_NONE, 0.0f, 0.0f, 0.0f, 0.0f, g_clearColor);
    GXSetFogRangeAdj(GX_DISABLE, 0, NULL);
    GXSetCullMode(GX_CULL_NONE);
    GXSetDither(GX_ENABLE);
    GXSetClipMode(GX_CLIP_ENABLE);
    GXSetNumIndStages(0);
    GXSetLineWidth(mWidth, GX_TO_ZERO);

    GXBegin(GX_LINES, GX_VTXFMT0, 2);
    GXPosition3f32(mStart.x, mStart.y, mStart.z);
    GXPosition3f32(mEnd.x, mEnd.y, mEnd.z);
    GXEnd();

    J3DShape::resetVcdVatCache();
#endif
}

mDoExt_ArrowPacket::mDoExt_ArrowPacket(cXyz& i_position, cXyz& param_1, const GXColor& i_color, u8 i_clipZ, u8 i_lineWidth) {
    mStart = i_position;
    mEnd = param_1;
    mColor = i_color;
    mClipZ = i_clipZ;
    mLineWidth = i_lineWidth;
}

void mDoExt_ArrowPacket::draw() {
#if defined(DUSK_PICA_GAME_DRAW)
    Mtx sp28;
    cXyz sp18 = mEnd - mStart;
    MtxTrans(mStart.x, mStart.y, mStart.z, 0);
    cMtx_YrotM(*calc_mtx, sp18.atan2sX_Z());
    cMtx_XrotM(*calc_mtx, cM_atan2s(JMAFastSqrt(SQUARE(sp18.x) + SQUARE(sp18.z)), sp18.y));
    cMtx_concat(j3dSys.getViewMtx(), *calc_mtx, sp28);
    j2dnative::Look look;
    nativeDebug::look(look, mColor, mClipZ, GX_CULL_NONE, false);
    const f32 var_f29 = sp18.abs();
    const cXyz shaft[2] = {cXyz(0.0f, 0.0f, 0.0f), cXyz(0.0f, var_f29, 0.0f)};
    nativeDebug::lines<4>(look, sp28, shaft, 2, mLineWidth);
    const f32 var_f31 = var_f29 * 0.1f;
    const f32 var_f30 = var_f29 * 0.8f;
    j2dnative::Mesh<6> head;
    head.pos(0.0f, var_f29, 0.0f);
    head.pos(0.0f, var_f30, var_f31);
    head.pos(var_f31, var_f30, 0.0f);
    head.pos(0.0f, var_f30, -var_f31);
    head.pos(-var_f31, var_f30, 0.0f);
    head.pos(0.0f, var_f30, var_f31);
    head.drawWorld(look, sp28, j2dnative::Primitive::triangleFan);
#else
    Mtx sp28;
    cXyz sp18;

    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT_NULL, GX_DF_CLAMP, GX_AF_NONE);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevColor(GX_TEVREG0, mColor);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_ENABLE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_ENABLE, GX_TEVPREV);

    if (mClipZ) {
        GXSetZMode(GX_ENABLE, GX_LEQUAL, GX_ENABLE);
    } else {
        GXSetZMode(GX_DISABLE, GX_LEQUAL, GX_DISABLE);
    }

    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
    GXSetCullMode(GX_CULL_NONE);
    GXSetClipMode(GX_CLIP_ENABLE);
    GXSetLineWidth(mLineWidth, GX_TO_ZERO);

    sp18 = mEnd - mStart;
    MtxTrans(mStart.x, mStart.y, mStart.z, 0);
    cMtx_YrotM(*calc_mtx, sp18.atan2sX_Z());
    cMtx_XrotM(*calc_mtx, cM_atan2s(JMAFastSqrt(SQUARE(sp18.x) + SQUARE(sp18.z)), sp18.y));
    cMtx_concat(j3dSys.getViewMtx(), *calc_mtx, sp28);

    GXLoadPosMtxImm(sp28, 0);
    GXSetCurrentMtx(0);

    GXBegin(GX_LINES, GX_VTXFMT0, 2);
    GXPosition3f32(0.0f, 0.0f, 0.0f);
    GXPosition3f32(0.0f, sp18.abs(), 0.0f);
    GXEnd();

    f32 var_f29 = sp18.abs();
    f32 var_f31 = var_f29 * 0.1f;
    f32 var_f30 = var_f29 * 0.8f;

    GXBegin(GX_TRIANGLEFAN, GX_VTXFMT0, 6);
    GXPosition3f32(0.0f, var_f29, 0.0f);
    GXPosition3f32(0.0f, var_f30, var_f31);
    GXPosition3f32(var_f31, var_f30, 0.0f);
    GXPosition3f32(0.0f, var_f30, -var_f31);
    GXPosition3f32(-var_f31, var_f30, 0.0f);
    GXPosition3f32(0.0f, var_f30, var_f31);
    GXEnd();
#endif
}

mDoExt_pointPacket::mDoExt_pointPacket(cXyz& i_position, const GXColor& i_color, u8 i_clipZ, u8 i_lineWidth) {
    mPosition = i_position;
    mColor = i_color;
    mClipZ = i_clipZ;
    mLineWidth = i_lineWidth;
}

void mDoExt_pointPacket::draw() {
#if defined(DUSK_PICA_GAME_DRAW)
    j2dnative::Look look;
    nativeDebug::look(look, mColor, mClipZ, GX_CULL_NONE, false);
    nativeDebug::point(look, j3dSys.getViewMtx(), mPosition, mLineWidth);
#else
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    j3dSys.reinitGX();

    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT_NULL, GX_DF_CLAMP, GX_AF_NONE);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevColor(GX_TEVREG0, mColor);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_ENABLE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_ENABLE, GX_TEVPREV);

    if (mClipZ) {
        GXSetZMode(GX_ENABLE, GX_LEQUAL, GX_ENABLE);
    } else {
        GXSetZMode(GX_DISABLE, GX_LEQUAL, GX_DISABLE);
    }

    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
    GXSetCullMode(GX_CULL_NONE);
    GXSetClipMode(GX_CLIP_ENABLE);
    GXSetPointSize(mLineWidth, GX_TO_ZERO);

    GXLoadPosMtxImm(j3dSys.getViewMtx(), 0);
    GXSetCurrentMtx(0);

    GXBegin(GX_POINTS, GX_VTXFMT0, 1);
    GXPosition3f32(mPosition.x, mPosition.y, mPosition.z);
    GXEnd();

    j3dSys.reinitGX();
    J3DShape::resetVcdVatCache();
#endif
}

mDoExt_circlePacket::mDoExt_circlePacket(cXyz& i_position, f32 i_radius, const GXColor& i_color, u8 i_clipZ, u8 i_lineWidth) {
    mPosition = i_position;
    mRadius = i_radius;
    mColor = i_color;
    mClipZ = i_clipZ;
    mLineWidth = i_lineWidth;
}

void mDoExt_circlePacket::draw() {
#if defined(DUSK_PICA_GAME_DRAW)
    j2dnative::Look look;
    nativeDebug::look(look, mColor, mClipZ, GX_CULL_NONE, false);
    const int numEdges = 36;
    cXyz points[numEdges * 2];
    for (int i = 0; i < numEdges; i++) {
        cXyz& sp38 = points[i * 2];
        cXyz& sp44 = points[i * 2 + 1];
        sp38.y = sp44.y = mPosition.y;
        sp38.x = cM_fcos((i * 6.2831855f) / numEdges) * mRadius + mPosition.x;
        sp38.z = cM_fsin((i * 6.2831855f) / numEdges) * mRadius + mPosition.z;
        sp44.x = cM_fcos(((i + 1) * 6.2831855f) / numEdges) * mRadius + mPosition.x;
        sp44.z = cM_fsin(((i + 1) * 6.2831855f) / numEdges) * mRadius + mPosition.z;
    }
    nativeDebug::lines<numEdges * 4>(look, j3dSys.getViewMtx(), points, numEdges * 2, mLineWidth);
#else
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT_NULL, GX_DF_CLAMP, GX_AF_NONE);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevColor(GX_TEVREG0, mColor);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_ENABLE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_ENABLE, GX_TEVPREV);

    if (mClipZ) {
        GXSetZMode(GX_ENABLE, GX_LEQUAL, GX_ENABLE);
    } else {
        GXSetZMode(GX_DISABLE, GX_LEQUAL, GX_DISABLE);
    }

    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
    GXSetCullMode(GX_CULL_NONE);
    GXSetClipMode(GX_CLIP_ENABLE);
    GXSetLineWidth(mLineWidth, GX_TO_ZERO);
    GXLoadPosMtxImm(j3dSys.getViewMtx(), 0);
    GXSetCurrentMtx(0);

    cXyz sp38;
    cXyz sp44;
    int numEdges = 36;
    sp38.y = sp44.y = mPosition.y;
    
    GXBegin(GX_LINES, GX_VTXFMT0, numEdges * 2);
    for (int i = 0; i < numEdges; i++) {
        sp38.x = cM_fcos((i * 6.2831855f) / numEdges) * mRadius;
        sp38.z = cM_fsin((i * 6.2831855f) / numEdges) * mRadius;

        sp44.x = cM_fcos(((i + 1) * 6.2831855f) / numEdges) * mRadius;
        sp44.z = cM_fsin(((i + 1) * 6.2831855f) / numEdges) * mRadius;

        sp38.x += mPosition.x;
        sp38.z += mPosition.z;
        sp44.x += mPosition.x;
        sp44.z += mPosition.z;
        GXPosition3f32(sp38.x, sp38.y, sp38.z);
        GXPosition3f32(sp44.x, sp44.y, sp44.z);
    }
    GXEnd();
#endif
}

mDoExt_spherePacket::mDoExt_spherePacket(cXyz& i_position, f32 i_size, const GXColor& i_color, u8 i_clipZ) {
    mPosition = i_position;
    mSize = i_size;
    mColor = i_color;
    mClipZ = i_clipZ;
}

void mDoExt_spherePacket::draw() {
#if defined(DUSK_PICA_GAME_DRAW)
    j2dnative::Look look;
    nativeDebug::look(look, mColor, mClipZ, GX_CULL_BACK, true);
    mDoMtx_stack_c::copy(j3dSys.getViewMtx());
    mDoMtx_stack_c::transM(mPosition.x, mPosition.y, mPosition.z);
    mDoMtx_stack_c::scaleM(mSize, mSize, mSize);
    Mtx pos, nrm;
    cMtx_copy(mDoMtx_stack_c::get(), pos);
    mDoMtx_stack_c::inverseTranspose();
    cMtx_copy(mDoMtx_stack_c::get(), nrm);
    nativeDebug::sphere(look, pos, nrm, 8, 8);
#else
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0, GX_ENABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT0, GX_DF_CLAMP, GX_AF_NONE);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevColor(GX_TEVREG0, mColor);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_RASC, GX_CC_C0, GX_CC_ZERO);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_ENABLE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_ENABLE, GX_TEVPREV);

    if (mClipZ) {
        GXSetZMode(GX_ENABLE, GX_LEQUAL, GX_ENABLE);
    } else {
        GXSetZMode(GX_DISABLE, GX_LEQUAL, GX_DISABLE);
    }

    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
    GXSetCullMode(GX_CULL_BACK);
    GXSetClipMode(GX_CLIP_ENABLE);

    mDoMtx_stack_c::copy(j3dSys.getViewMtx());
    mDoMtx_stack_c::transM(mPosition.x, mPosition.y, mPosition.z);
    mDoMtx_stack_c::scaleM(mSize, mSize, mSize);

    GXLoadPosMtxImm(mDoMtx_stack_c::get(), 0);
    mDoMtx_stack_c::inverseTranspose();

    GXLoadNrmMtxImm(mDoMtx_stack_c::get(), 0);
    GXSetCurrentMtx(0);

    GXDrawSphere(8, 8);
#endif
}

mDoExt_cylinderPacket::mDoExt_cylinderPacket(cXyz& i_position, f32 i_radius, f32 i_height, const GXColor& i_color, u8 i_clipZ) {
    mPosition = i_position;
    mRadius = i_radius;
    mHeight = i_height;
    mColor = i_color;
    mClipZ = i_clipZ;
}

void mDoExt_cylinderPacket::draw() {
#if defined(DUSK_PICA_GAME_DRAW)
    j2dnative::Look look;
    nativeDebug::look(look, mColor, mClipZ, GX_CULL_BACK, true);
    f32 var_f31 = mHeight * 0.5f;
    mDoMtx_stack_c::copy(j3dSys.getViewMtx());
    mDoMtx_stack_c::transM(mPosition.x, mPosition.y + var_f31, mPosition.z);
    mDoMtx_stack_c::scaleM(mRadius, var_f31, mRadius);
    mDoMtx_stack_c::XrotM(0x4000);
    Mtx pos, nrm;
    cMtx_copy(mDoMtx_stack_c::get(), pos);
    mDoMtx_stack_c::inverseTranspose();
    cMtx_copy(mDoMtx_stack_c::get(), nrm);
    nativeDebug::cylinder(look, pos, nrm, 8);
#else
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0, GX_ENABLE, GX_SRC_REG, GX_SRC_REG, 1, GX_DF_CLAMP, GX_AF_NONE);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevColor(GX_TEVREG0, mColor);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_RASC, GX_CC_C0, GX_CC_ZERO);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

    if (mClipZ) {
        GXSetZMode(GX_ENABLE, GX_LEQUAL, GX_ENABLE);
    } else {
        GXSetZMode(GX_DISABLE, GX_LEQUAL, GX_DISABLE);
    }

    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
    GXSetCullMode(GX_CULL_BACK);
    GXSetClipMode(GX_CLIP_ENABLE);

    f32 var_f31 = mHeight * 0.5f;

    mDoMtx_stack_c::copy(j3dSys.getViewMtx());
    mDoMtx_stack_c::transM(mPosition.x, mPosition.y + var_f31, mPosition.z);
    mDoMtx_stack_c::scaleM(mRadius, var_f31, mRadius);
    mDoMtx_stack_c::XrotM(0x4000);

    GXLoadPosMtxImm(mDoMtx_stack_c::get(), 0);
    mDoMtx_stack_c::inverseTranspose();

    GXLoadNrmMtxImm(mDoMtx_stack_c::get(), 0);
    GXSetCurrentMtx(0);
    GXDrawCylinder(8);
#endif
}

mDoExt_cylinderMPacket::mDoExt_cylinderMPacket(Mtx i_mtx, const GXColor& i_color, u8 i_clipZ) {
    cMtx_copy(i_mtx, mMatrix);
    mColor = i_color;
    mClipZ = i_clipZ;
}

void mDoExt_cylinderMPacket::draw() {
#if defined(DUSK_PICA_GAME_DRAW)
    j2dnative::Look look;
    nativeDebug::look(look, mColor, mClipZ, GX_CULL_BACK, true);
    // The original concatenates into mMatrix itself (GC) or a copy (PC):
    // drawn once a frame either way; the copy keeps the packet unchanged.
    Mtx pos, nrm;
    cMtx_concat(j3dSys.getViewMtx(), mMatrix, pos);
    cMtx_inverseTranspose(pos, nrm);
    nativeDebug::cylinder(look, pos, nrm, 8);
#else
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0, GX_ENABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT0, GX_DF_CLAMP, GX_AF_NONE);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevColor(GX_TEVREG0, mColor);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_RASC, GX_CC_C0, GX_CC_ZERO);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_ENABLE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_ENABLE, GX_TEVPREV);

    if (mClipZ) {
        GXSetZMode(GX_ENABLE, GX_LEQUAL, GX_ENABLE);
    } else {
        GXSetZMode(GX_DISABLE, GX_LEQUAL, GX_DISABLE);
    }

    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
    GXSetCullMode(GX_CULL_BACK);
    GXSetClipMode(GX_CLIP_ENABLE);

#if TARGET_PC
    Mtx modelViewMtx;
    cMtx_concat(j3dSys.getViewMtx(), mMatrix, modelViewMtx);
    GXLoadPosMtxImm(modelViewMtx, 0);

    Mtx normalMtx;
    cMtx_inverseTranspose(modelViewMtx, normalMtx);
    GXLoadNrmMtxImm(normalMtx, 0);
#else
    cMtx_concat(j3dSys.getViewMtx(), mMatrix, mMatrix);

    GXLoadPosMtxImm(mMatrix, 0);
    cMtx_inverseTranspose(mMatrix, mMatrix);

    GXLoadNrmMtxImm(mMatrix, 0);
#endif
    GXSetCurrentMtx(0);

    GXDrawCylinder(8);
#endif
}
#endif

static void mDoExt_initFontCommon(JUTFont** mDoExt_font_p, ResFONT** mDoExt_resfont_p, JKRHeap* param_2,
                                  char const* param_3, JKRArchive* param_4, u8 param_5,
                                  u32 param_6, u32 param_7) {
    JUTFont** mDoExt_font = mDoExt_font_p;
    ResFONT** mDoExt_resfont = mDoExt_resfont_p;
    // these assertion messages are fakematches, not quite sure what's going on here -
    // the assembly indicates the parameters are dereferenced inline into compiler temps,
    // but the messages don't show a dereference
    JUT_ASSERT_MSG(7141, *mDoExt_font == NULL, "mDoExt_font == 0");
    JUT_ASSERT_MSG(7142, *mDoExt_resfont == NULL, "mDoExt_resfont == 0");
    *mDoExt_resfont = (ResFONT*)JKRGetResource('ROOT', param_3, param_4);
    JUT_ASSERT_MSG(7144, *mDoExt_resfont != NULL, "mDoExt_resfont != 0");
    if (param_5 == 0) {
        u32 cacheSize = JUTCacheFont::calcCacheSize(param_7, param_6);
        JUTCacheFont* cacheFont = JKR_NEW_ARGS (param_2, 0) JUTCacheFont(*mDoExt_resfont, cacheSize, param_2);
        if (cacheFont->isValid()) {
            // "Allocated %d bytes for font cache buffer size"
            OS_REPORT("\nキャッシュフォントバッファサイズとして %d バイト確保しました\n", cacheSize);
            // "The size of the JUTCacheFont class is %d bytes."
            OS_REPORT("JUTCacheFontクラスサイズは %d バイトです。\n", sizeof(JUTCacheFont));
            // "The number of cached pages is %d."
            OS_REPORT("キャッシュページ数は %d です。\n\n", cacheFont->getCachePage());
            // "The maximum sheet size is %d."
            OS_REPORT("シートサイズ（最大）は %d です。\n\n", cacheFont->getMaxSheetSize());
            *mDoExt_font = cacheFont;
            cacheFont->setPagingType(JUTCacheFont::PAGE_TYPE_1);
        }
        JKRRemoveResource(*mDoExt_resfont, NULL);
        *mDoExt_resfont = NULL;
    } else {
        *mDoExt_font = JKR_NEW JUTResFont(*mDoExt_resfont, param_2);
        // "Allocated %d bytes for the font buffer size"
        OS_REPORT("\nフォントバッファサイズとして %d バイト確保しました\n",
                  JKRGetMemBlockSize(param_2, *mDoExt_font));
        // "The size of the JUTResFont class is %d bytes."
        OS_REPORT("JUTResFontクラスサイズは %d バイトです。\n", sizeof(JUTResFont));
    }
    if (*mDoExt_font != NULL && !(*mDoExt_font)->isValid()) {
        // "Failed to create cache font class"
        OSReport_FatalError("\nキャッシュフォントクラス作成に失敗しました\n");
        JKR_DELETE(*mDoExt_font);
        *mDoExt_font = NULL;
    }
    JUT_ASSERT_MSG(7183, *mDoExt_font != NULL, "mDoExt_font != 0");
}

static JUTFont* mDoExt_font0;

static int mDoExt_font0_getCount;

static ResFONT* mDoExt_resfont0;

static void mDoExt_initFont0() {
    static char const fontdata[] = "rodan_b_24_22.bfn";
#if TARGET_PC
    if (dusk::version::isRegionJpn()) {
        mDoExt_initFontCommon(&mDoExt_font0, &mDoExt_resfont0, mDoExt_getZeldaHeap(),
                              fontdata, dComIfGp_getFontArchive(), 0, 200, 512);
    } else {
        mDoExt_initFontCommon(&mDoExt_font0, &mDoExt_resfont0, mDoExt_getZeldaHeap(),
                              fontdata, dComIfGp_getFontArchive(), 1, 0, 0);
    }
#elif REGION_JPN
    mDoExt_initFontCommon(&mDoExt_font0, &mDoExt_resfont0, mDoExt_getZeldaHeap(),
                          fontdata, dComIfGp_getFontArchive(), 0, 200, 512);
#else
    mDoExt_initFontCommon(&mDoExt_font0, &mDoExt_resfont0, mDoExt_getZeldaHeap(),
                          fontdata, dComIfGp_getFontArchive(), 1, 0, 0);
#endif
}

JUTFont* mDoExt_getMesgFont() {
    if (mDoExt_font0 == NULL) {
        mDoExt_initFont0();
    }

    mDoExt_font0_getCount++;
    return mDoExt_font0;
}

void mDoExt_removeMesgFont() {
    JUT_ASSERT(7238, mDoExt_font0_getCount > 0);
    if (mDoExt_font0_getCount > 0) {
        mDoExt_font0_getCount--;
        JUT_ASSERT(7241, mDoExt_font0_getCount > 0);
        if (mDoExt_font0_getCount == 0) {
            JKR_DELETE(mDoExt_font0);
            mDoExt_font0 = NULL;
            if (mDoExt_resfont0 != NULL) {
#if TARGET_PC
                if (dusk::version::isRegionJpn()) {
                    JKRFileLoader::removeResource(mDoExt_resfont0, NULL);
                } else {
                    JKRFree(mDoExt_resfont0);
                }
#elif REGION_JPN
                JKRFileLoader::removeResource(mDoExt_resfont0, NULL);
#else
                JKRFree(mDoExt_resfont0);
#endif
                mDoExt_resfont0 = NULL;
            }
        }
    }
}

static JUTFont* mDoExt_font1;

static int mDoExt_font1_getCount;

static ResFONT* mDoExt_resfont1;

static void mDoExt_initFont1() {
    static char const fontdata[] = "reishotai_24_22.bfn";
    mDoExt_initFontCommon(&mDoExt_font1, &mDoExt_resfont1, mDoExt_getZeldaHeap(),
                          fontdata, dComIfGp_getRubyArchive(), 1, 1, 0x8000);
}

JUTFont* mDoExt_getRubyFont() {
    if (mDoExt_font1 == NULL) {
        mDoExt_initFont1();
    }

    mDoExt_font1_getCount++;
    return mDoExt_font1;
}

static JUTFont* mDoExt_font2;

static int mDoExt_font2_getCount;

static ResFONT* mDoExt_resfont2;

static void mDoExt_initFont2() {
    static char const fontdata[] = "reishotai_24_22.bfn";
    mDoExt_initFontCommon(&mDoExt_font2, &mDoExt_resfont2, mDoExt_getZeldaHeap(),
                          fontdata, dComIfGp_getRubyArchive(), 1, 1, 0x8000);
}

JUTFont* mDoExt_getSubFont() {
    if (mDoExt_font2 == NULL) {
        mDoExt_initFont2();
    }

    mDoExt_font2_getCount++;
    return mDoExt_font2;
}

void dummy9() {
    JUT_ASSERT(0, mDoExt_font1_getCount > 0);
}

void mDoExt_removeSubFont() {
    JUT_ASSERT(7354, mDoExt_font2_getCount > 0);
    if (mDoExt_font2_getCount > 0) {
        mDoExt_font2_getCount--;
        JUT_ASSERT(7357, mDoExt_font2_getCount > 0);
        if (mDoExt_font2_getCount == 0) {
            JKR_DELETE(mDoExt_font2);
            mDoExt_font2 = NULL;
            if (mDoExt_resfont2 != NULL) {
                JKRFree(mDoExt_resfont2);
                mDoExt_resfont2 = NULL;
            }
        }
    }
}

J3DModel* mDoExt_J3DModel__create(J3DModelData* i_modelData, u32 i_modelFlag, u32 i_differedDlistFlag) {
    if (i_modelData != NULL) {
        J3DModel* model = JKR_NEW J3DModel();

        if (model != NULL) {
#if DEBUG
            model->getBaseTRMtx()[0][0] = MAXFLOAT;
#endif
            bool hasSharedDlistObj =
                i_modelData->getMaterialNodePointer(0)->getSharedDisplayListObj() != NULL;
            // Update the modelFlag if the model data passed in has a shared dlist object
            if (hasSharedDlistObj != false) {
                if (i_modelData->isLocked()) {
                    i_modelFlag = J3DMdlFlag_UseSharedDL;
                } else if (i_modelFlag == J3DMdlFlag_UseSharedDL) {
                    i_modelFlag |= J3DMdlFlag_UseSingleDL;
                } else {
                    i_modelFlag = J3DMdlFlag_DifferedDLBuffer;
                }
            }

            // Set up the model
            s32 entryModelData = model->entryModelData(i_modelData, i_modelFlag, 1);
            if (entryModelData == kJ3DError_Success) {
                if (i_modelFlag == J3DMdlFlag_DifferedDLBuffer &&
                    model->newDifferedDisplayList(i_differedDlistFlag) != kJ3DError_Success)
                {
                    return NULL;
                }

                model->lock();
                return model;
            }
        }
    }

    return NULL;
}

DUSK_GAME_DATA DummyCheckHeap* dch;

DummyCheckHeap::DummyCheckHeap() {
    mAlloc = NULL;
    mSize = 0;
    mHeap = NULL;
}

DummyCheckHeap::~DummyCheckHeap() {
    if (mHeap != NULL) {
        mHeap->destroy();
    }
}

int DummyCheckHeap::isVirgin() {
    if (mAlloc != NULL && mSize > 0) {
        for (int i = 0; i < mSize; i++) {
            if (((u8*)mAlloc)[i] != 0xdd) {
                u8* off = (u8*)mAlloc + i;
                // "DummyCheckHeap: Heap corruption detected"
                OS_REPORT_ERROR("DummyCheckHeap 領域破壊発見 %08x+%08x=%08x\n", mAlloc, i, off);
                return false;
            }
        }
    }
    return true;
}

JKRHeap* DummyCheckHeap::getHeap() {
    if (mHeap != NULL) {
        JUT_ASSERT(7604, mHeap);
        JUT_ASSERT(7605, mAlloc);
        JKRHeap* heap = mHeap;
        JUT_ASSERT(7607, mSize > 0);
        isVirgin();
        JKRFreeToHeap(mHeap, mAlloc);
        mHeap = NULL;
        mAlloc = NULL;
        return heap;
    } else {
        return NULL;
    }
}

void DummyCheckHeap::setHeap(JKRHeap* heap) {
    JUT_ASSERT(7620, heap != NULL);
    JUT_ASSERT(7621, mHeap == NULL);
    JUT_ASSERT(7622, mAlloc == NULL);
    mHeap = heap;
    mSize = JKRGetFreeSize(mHeap);
    JUT_ASSERT(7625, mSize > 0);
    mAlloc = JKRAllocFromHeap(mHeap, mSize, 0);
    JUT_ASSERT(7627, mAlloc);
    memset(mAlloc, 0xdd, mSize);
}

int DummyCheckHeap_init() {
    JUT_ASSERT(7634, dch == NULL);
    dch = JKR_NEW_ARGS((JKRHeap*)mDoExt_getZeldaHeap(), 0) DummyCheckHeap();
    if (dch == NULL) {
        return false;
    }

    return true;
}

int DummyCheckHeap_create() {
    if (dch != NULL) {
        if (dch->mHeap == NULL) {
            JKRHeap* rootHeap = JKRGetRootHeap2();
            JKRHeap* heap = JKRCreateExpHeap(0x60000, rootHeap, false);
            if (heap == NULL) {
                // "DummyCheckHeap allocation failure"
                OS_REPORT_ERROR("DummyCheckHeap_create 領域確保失敗\n");
                return 0;
            }
            dch->setHeap(heap);
        }
        return 1;
    }
    return 0;
}

void DummyCheckHeap_destroy() {
    if (dch != NULL && dch->mHeap != NULL) {
        JKRHeap* heap = dch->getHeap();
        if (heap != NULL) {
            heap->destroy();
        }
    }
}

int DummyCheckHeap_isVirgin() {
    int retval;
    if (dch != NULL) {
        retval = dch->isVirgin();
    } else {
        retval = 1;
    }
    return retval;
}

void DummyCheckHeap_check() {
    if (dch != NULL) {
       DummyCheckHeap_isVirgin();
    }
}

DUSK_GAME_DATA u32 aram_cache_size;

u32 mDoExt_getAraCacheSize() {
    return aram_cache_size;
}

void mDoExt_setAraCacheSize(u32 size) {
    aram_cache_size = size;
}

OSThread* mDoExt_GetCurrentRunningThread() {
    OSThread* thread = OSGetCurrentThread();
    if (thread != NULL && thread->state != 2) {
        thread = NULL;
    }

    return thread;
}

// TODO: hack to get these inlines to appear for debug
static void dummy() {
    { J3DZMode temp; temp = temp; J3DZMode temp2(temp); }
    { J3DBlend temp; temp = temp; J3DBlend temp2(temp); }
    { J3DAlphaComp temp; temp = temp; J3DAlphaComp temp2(temp); }
    { J3DIndTexCoordScale temp; temp = temp; J3DIndTexCoordScale temp2(temp); }
    { J3DIndTexMtx temp; temp = temp; J3DIndTexMtx temp2(temp); }
    { J3DIndTevStage temp; temp = temp; J3DIndTevStage temp2(temp); }
    { J3DTevStage temp; temp = temp; J3DTevStage temp2(temp); }
    { J3DTevSwapModeTable temp; temp = temp; J3DTevSwapModeTable temp2(temp); }
    { J3DTevOrder temp; temp = temp; J3DTevOrder temp2(temp); }
    { J3DGXColorS10 temp; temp = temp; J3DGXColorS10 temp2(temp); }
    { J3DTexCoord temp; temp = temp; J3DTexCoord temp2(temp); }
    { J3DColorChan temp; temp = temp; J3DColorChan temp2(temp); }
    { J3DGXColor temp; temp = temp; J3DGXColor temp2(temp); }
    { J3DIndTexOrderInfo temp; temp = temp; J3DIndTexOrderInfo temp2(temp); }
    { J3DFog temp; temp = temp; J3DFog temp2(temp); }
    { J3DTexMtx temp; temp = temp; J3DTexMtx temp2(temp); }
}

#if TARGET_PC
void mDoExt_btkAnm::entryFrame(f32 frame) {
    mpAnm->setFrame(frame);
    DUSK_DESKTOP_ONLY(dusk::interp::material::bind(mpAnm, getFrameCtrl()));
}

void mDoExt_brkAnm::entryFrame(f32 frame) {
    mpAnm->setFrame(frame);
    DUSK_DESKTOP_ONLY(dusk::interp::material::bind(mpAnm, getFrameCtrl()));
}
#endif
