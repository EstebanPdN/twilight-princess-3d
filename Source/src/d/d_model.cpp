#include "d/dolzel.h" // IWYU pragma: keep

#include "d/d_model.h"
#include "JSystem/J3DGraphBase/J3DDrawBuffer.h"
#include "JSystem/J3DGraphBase/J3DMaterial.h"
#include "d/d_com_inf_game.h"
#include "d/d_kankyo.h"

#if TARGET_PC
#include "dusk/interp/frame_interpolation.h"
#endif

#if defined(DUSK_PICA_GAME_DRAW) && defined(DUSK_GAME_DIAGNOSTICS)
#include "../../platforms/3ds/native/chain_draw.hpp"
#include "../../platforms/3ds/native/game_draw_api.hpp"
#include "../../platforms/3ds/runtime/stereo.hpp"
#include <cstring>
#endif
#if defined(DUSK_PICA_GAME_DRAW)
// The GX draw below as native loose shapes (J3DModel.h): the material's own
// combiners and textures, the tevstr ambient over a white material colour,
// the scene lights dKy_setLight_again loads and the tevstr fog.
void dMdl_c::draw() {
    J3DShape* shape = mpModelData->getMaterialNodePointer(mMaterialId)->getShape();
    dKy_setLight_nowroom_actor(mpTevstr);
    dKy_setLight_again();

    static dKy_nativeLight lights[8];
    J3DNativeLooseShape& loose = J3DNativeLoose();
    loose.data = mpModelData;
    loose.material = NULL;
    // GXSetChanAmbColor of the u8 channels.
    loose.ambient[0] = u8(mpTevstr->AmbCol.r) / 255.0f;
    loose.ambient[1] = u8(mpTevstr->AmbCol.g) / 255.0f;
    loose.ambient[2] = u8(mpTevstr->AmbCol.b) / 255.0f;
    loose.lights = lights;
    loose.lightCount = dKy_nativeGlobalLights(lights, 8, 0xff);
    dKy_nativeTevstrFog(mpTevstr, loose.fog);

#if defined(DUSK_GAME_DIAGNOSTICS)
    // The loose lock-chain pass has one material, light set and fog. A
    // group preserves drawing order and carries four model-view matrices.
    // If the mesh is still loading, the original one-at-a-time path owns it.
    namespace chain = dusk::pica::chain;
    if (chain::enabled && !dusk::native::stereo::frameActive() &&
        chain::resident(mpModelData->getNativeSource())) {
        dusk::pica::DrawUniforms test;
        if (dusk::pica::game::applyCamera(test)) {
            chain::Transform views[chain::copies];
            unsigned count = 0;
            for (dMdl_obj_c* obj = mpModelObj; obj != NULL; obj = obj->mpObj) {
                MTXConcat(j3dSys.getViewMtx(), obj->getMtx(), views[count]);
                // This enclosing cube is checked against every bank vertex
                // when building the grouped mesh. Retain all grazing links.
                std::memcpy(test.palette.position.data(), views[count], sizeof(views[count]));
                if (dusk::pica::visibility::Frustum(test).outside({{-16,-16,-16},{16,16,16}}))
                    continue;
                if (++count == chain::copies) {
                    std::memcpy(loose.viewModel, views[0], sizeof(views[0]));
                    chain::group = views;
                    J3DNativeLooseDraw(shape->getIndex());
                    chain::group = nullptr;
                    count = 0;
                }
            }
            for (unsigned i=0;i<count;++i) {
                std::memcpy(loose.viewModel, views[i], sizeof(views[i]));
                J3DNativeLooseDraw(shape->getIndex());
            }
            J3DNativeLooseFinish();
            field_0x1a = false;
            return;
        }
    }
#endif
    for (dMdl_obj_c* obj = mpModelObj; obj != NULL; obj = obj->mpObj) {
        MTXConcat(j3dSys.getViewMtx(), obj->getMtx(), loose.viewModel);
        J3DNativeLooseDraw(shape->getIndex());
    }
    J3DNativeLooseFinish();

    field_0x1a = false;
}
#else
void dMdl_c::draw() {
    j3dSys.setVtxPos(mpModelData->getVtxPosArray(), mpModelData->getVtxNum());
    j3dSys.setVtxNrm(mpModelData->getVtxNrmArray(), mpModelData->getNrmNum());
    j3dSys.setVtxCol(mpModelData->getVtxColorArray(0), mpModelData->getColNum());
    J3DShape::resetVcdVatCache();

#if TARGET_PC
    j3dSys.setTexture(mpModelData->getTexture());
#endif
    J3DShape* shape = mpModelData->getMaterialNodePointer(mMaterialId)->getShape();
    mpModelData->getMaterialNodePointer(mMaterialId)->loadSharedDL();
    shape->loadPreDrawSetting();

    GXColor amb_color = {(u8)mpTevstr->AmbCol.r, (u8)mpTevstr->AmbCol.g, (u8)mpTevstr->AmbCol.b,
                         (u8)mpTevstr->AmbCol.a};
    GXSetChanAmbColor(GX_COLOR0A0, amb_color);
    GXSetChanMatColor(GX_COLOR0A0, g_whiteColor);
    dKy_setLight_nowroom_actor(mpTevstr);
    dKy_setLight_again();
    dKy_GxFog_tevstr_set(mpTevstr);

    Mtx m;
    for (dMdl_obj_c* obj = mpModelObj; obj != NULL; obj = obj->mpObj) {
        MTXConcat(j3dSys.getViewMtx(), obj->getMtx(), m);
        GXLoadPosMtxImm(m, GX_PNMTX0);
        GXLoadNrmMtxImm(m, GX_PNMTX0);
        shape->simpleDrawCache();
    }

    field_0x1a = false;
}
#endif

void dMdl_c::create(J3DModelData* i_modelData, u16 i_materialId, dKy_tevstr_c* i_tevstr) {
    mpModelData = i_modelData;
    mMaterialId = i_materialId;
    mpTevstr = i_tevstr;
    field_0x1a = false;
}

void dMdl_c::entryObj(dMdl_obj_c* i_obj) {
#ifdef TARGET_PC
    // if field_0x1a is false, this dMdl_c is not in the drawlist
    // if true, we need to make sure with interp enabled
    if (dusk::interp::is_enabled() && field_0x1a) {
        auto pkt = dComIfGd_getListPacket()->mpBuffer[0];
        while (pkt && pkt != this) {
            pkt = pkt->getNextPacket();
        }
        if (!pkt) {
            field_0x1a = false;
        }
    }
#endif

    if (!field_0x1a) {
        dComIfGd_getListPacket()->entryImm(this, 0);
        field_0x1a = true;
        mpModelObj = NULL;
    }

    i_obj->mpObj = mpModelObj;
    mpModelObj = i_obj;
}

dMdl_c* dMdl_mng_c::search(J3DModelData* i_modelData, u16 i_materialId, dKy_tevstr_c* i_tevstr) {
    dMdl_c* model = field_0x0;
    for (int i = field_0x80; i > 0; i--) {
        if (model->getModelData() == i_modelData && model->getMaterialId() == i_materialId &&
            model->getTevstr() == i_tevstr) {
            return model;
        }
        model++;
    }
    return NULL;
}

dMdl_c* dMdl_mng_c::entry(J3DModelData* i_modelData, u16 i_materialId, dKy_tevstr_c* i_tevstr) {
    dMdl_c* model = search(i_modelData, i_materialId, i_tevstr);

    if (model == NULL) {
        if (field_0x80 >= 4) {
            return NULL;
        } else {
            model = &field_0x0[field_0x80];
            model->create(i_modelData, i_materialId, i_tevstr);
            field_0x80++;
        }
    }

    return model;
}

DUSK_GAME_DATA dMdl_mng_c* dMdl_mng_c::m_myObj;

void dMdl_mng_c::create() {
    m_myObj = JKR_NEW dMdl_mng_c();
}

dMdl_c::~dMdl_c() {}

void dMdl_mng_c::remove() {
    if (m_myObj != NULL) {
        JKR_DELETE(m_myObj);
        m_myObj = NULL;
    }
}

void dMdl_mng_c::reset() {
    if (m_myObj == NULL) {
        return;
    }

    m_myObj->field_0x80 = 0;
}

dMdl_c* dMdl_mng_c::entry(J3DModelData* i_modelData, u16 i_materialId, int i_roomNo) {
    if (m_myObj == NULL) {
        return NULL;
    }
    dKy_tevstr_c* tevstr = dComIfGp_roomControl_getTevStr(i_roomNo);
    return m_myObj->entry(i_modelData, i_materialId, tevstr);
}
