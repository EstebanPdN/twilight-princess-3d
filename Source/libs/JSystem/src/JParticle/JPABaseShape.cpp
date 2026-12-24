#include "helpers/platform_features.h"
#include "JSystem/JSystem.h" // IWYU pragma: keep

#include "JSystem/JParticle/JPABaseShape.h"
#include "JSystem/JKernel/JKRHeap.h"
#include "JSystem/JParticle/JPAParticle.h"
#include "JSystem/JParticle/JPAEmitter.h"
#include "JSystem/JParticle/JPAResourceManager.h"
#include "JSystem/JMath/JMATrigonometric.h"
#include "helpers/native_gx_free.h"
#include <mtx.h>
#include <gx.h>
#if defined(DUSK_PICA_GAME_DRAW)
#include "JSystem/JParticle/JPANative.h"
#endif
#if defined(DUSK_PICA_GAME_DRAW)
#include "../../../../platforms/3ds/native/model_profile.hpp"
#endif
#ifndef DUSK_PAINT_SPAN
#define DUSK_PAINT_SPAN(var, part)
#endif
#ifndef DUSK_PAINT_COUNT
#define DUSK_PAINT_COUNT(...) ((void)0)
#endif

#if TARGET_PC
#include "dusk/interp/particle.h"

#if !defined(DUSK_TARGET_3DS)
#include <tracy/Tracy.hpp>
#else
#include <cmath>
#include <cstring>
#include "../../../../platforms/3ds/runtime/gx_stream.hpp"
#endif
#endif

#if TARGET_PC
#define JPA_DRAW_CTX_PARAM , ParticleDrawCtx* ctx

namespace {
GXColor emitter_prm_color(JPAEmitterWorkData* work) {
    JPABaseEmitter* emtr = work->mpEmtr;
    GXColor prm = emtr->mPrmClr;
    prm.r = COLOR_MULTI(prm.r, emtr->mGlobalPrmClr.r);
    prm.g = COLOR_MULTI(prm.g, emtr->mGlobalPrmClr.g);
    prm.b = COLOR_MULTI(prm.b, emtr->mGlobalPrmClr.b);
    prm.a = COLOR_MULTI(prm.a, emtr->mGlobalPrmClr.a);
    return prm;
}

GXColor emitter_env_color(JPAEmitterWorkData* work) {
    JPABaseEmitter* emtr = work->mpEmtr;
    GXColor env = emtr->mEnvClr;
    env.r = COLOR_MULTI(env.r, emtr->mGlobalEnvClr.r);
    env.g = COLOR_MULTI(env.g, emtr->mGlobalEnvClr.g);
    env.b = COLOR_MULTI(env.b, emtr->mGlobalEnvClr.b);
    return env;
}
}  // namespace
#else
#define JPA_DRAW_CTX_PARAM
#endif

// Native: the size is recorded; JPADrawPoint/JPADrawLine draw quads of it.
void JPASetPointSize(JPAEmitterWorkData* work) {
    DUSK_GX_PORT(GXSetPointSize((u8)(25.0f * work->mGlobalPtclScl.x), GX_TO_ONE),
                 jpanative::setPointSize((u8)(25.0f * work->mGlobalPtclScl.x)));
}

void JPASetLineWidth(JPAEmitterWorkData* work) {
    DUSK_GX_PORT(GXSetLineWidth((u8)(25.0f * work->mGlobalPtclScl.x), GX_TO_ONE),
                 jpanative::setLineWidth((u8)(25.0f * work->mGlobalPtclScl.x)));
}

void JPASetPointSize(JPAEmitterWorkData* work, JPABaseParticle* ptcl JPA_DRAW_CTX_PARAM) {
    DUSK_GX_PORT(GXSetPointSize((u8)(ptcl->mParticleScaleX * (25.0f * work->mGlobalPtclScl.x)), GX_TO_ONE),
                 jpanative::setPointSize((u8)(ptcl->mParticleScaleX * (25.0f * work->mGlobalPtclScl.x))));
}

void JPASetLineWidth(JPAEmitterWorkData* work, JPABaseParticle* ptcl JPA_DRAW_CTX_PARAM) {
    DUSK_GX_PORT(GXSetLineWidth((u8)(ptcl->mParticleScaleX * (25.0f * work->mGlobalPtclScl.x)), GX_TO_ONE),
                 jpanative::setLineWidth((u8)(ptcl->mParticleScaleX * (25.0f * work->mGlobalPtclScl.x))));
}

void JPARegistPrm(JPAEmitterWorkData* work) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    JPABaseEmitter* emtr = work->mpEmtr;
    GXColor prm = emtr->mPrmClr;
    prm.r = COLOR_MULTI(prm.r, emtr->mGlobalPrmClr.r);
    prm.g = COLOR_MULTI(prm.g, emtr->mGlobalPrmClr.g);
    prm.b = COLOR_MULTI(prm.b, emtr->mGlobalPrmClr.b);
    prm.a = COLOR_MULTI(prm.a, emtr->mGlobalPrmClr.a);
#if defined(DUSK_PICA_GAME_DRAW)
    jpanative::setPrm(prm);
    return;
#else
    GXSetTevColor(GX_TEVREG0, prm);
#endif
}

void JPARegistEnv(JPAEmitterWorkData* work) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    JPABaseEmitter* emtr = work->mpEmtr;
    GXColor env = emtr->mEnvClr;
    env.r = COLOR_MULTI(env.r, emtr->mGlobalEnvClr.r);
    env.g = COLOR_MULTI(env.g, emtr->mGlobalEnvClr.g);
    env.b = COLOR_MULTI(env.b, emtr->mGlobalEnvClr.b);
#if defined(DUSK_PICA_GAME_DRAW)
    jpanative::setEnv(env);
    return;
#else
    GXSetTevColor(GX_TEVREG1, env);
#endif
}

void JPARegistPrmEnv(JPAEmitterWorkData* work) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    JPABaseEmitter* emtr = work->mpEmtr;
    GXColor prm = emtr->mPrmClr;
    GXColor env = emtr->mEnvClr;
    prm.r = COLOR_MULTI(prm.r, emtr->mGlobalPrmClr.r);
    prm.g = COLOR_MULTI(prm.g, emtr->mGlobalPrmClr.g);
    prm.b = COLOR_MULTI(prm.b, emtr->mGlobalPrmClr.b);
    prm.a = COLOR_MULTI(prm.a, emtr->mGlobalPrmClr.a);
    env.r = COLOR_MULTI(env.r, emtr->mGlobalEnvClr.r);
    env.g = COLOR_MULTI(env.g, emtr->mGlobalEnvClr.g);
    env.b = COLOR_MULTI(env.b, emtr->mGlobalEnvClr.b);
#if defined(DUSK_PICA_GAME_DRAW)
    jpanative::setPrm(prm);
    jpanative::setEnv(env);
    return;
#else
    GXSetTevColor(GX_TEVREG0, prm);
    GXSetTevColor(GX_TEVREG1, env);
#endif
}

void JPARegistAlpha(JPAEmitterWorkData* work, JPABaseParticle* ptcl JPA_DRAW_CTX_PARAM) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    JPABaseEmitter* emtr = work->mpEmtr;
    GXColor prm = emtr->mPrmClr;
    prm.r = COLOR_MULTI(prm.r, emtr->mGlobalPrmClr.r);
    prm.g = COLOR_MULTI(prm.g, emtr->mGlobalPrmClr.g);
    prm.b = COLOR_MULTI(prm.b, emtr->mGlobalPrmClr.b);
    prm.a = COLOR_MULTI(prm.a, emtr->mGlobalPrmClr.a);
    prm.a = COLOR_MULTI(prm.a, ptcl->mPrmColorAlphaAnm);
#if TARGET_PC
    if (ctx->batch) {
        ctx->clr0 = prm;
        if (ctx->useClr1) {
            ctx->clr1 = emitter_env_color(work);
        }
        return;
    }
#endif
#if defined(DUSK_PICA_GAME_DRAW)
    jpanative::setPrm(prm);
#else
    GXSetTevColor(GX_TEVREG0, prm);
#endif
}

void JPARegistPrmAlpha(JPAEmitterWorkData* work, JPABaseParticle* ptcl JPA_DRAW_CTX_PARAM) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    JPABaseEmitter* emtr = work->mpEmtr;
    GXColor prm = ptcl->mPrmClr;
    prm.r = COLOR_MULTI(prm.r, emtr->mGlobalPrmClr.r);
    prm.g = COLOR_MULTI(prm.g, emtr->mGlobalPrmClr.g);
    prm.b = COLOR_MULTI(prm.b, emtr->mGlobalPrmClr.b);
    prm.a = COLOR_MULTI(prm.a, emtr->mGlobalPrmClr.a);
    prm.a = COLOR_MULTI(prm.a, ptcl->mPrmColorAlphaAnm);
#if TARGET_PC
    if (ctx->batch) {
        ctx->clr0 = prm;
        if (ctx->useClr1) {
            ctx->clr1 = emitter_env_color(work);
        }
        return;
    }
#endif
#if defined(DUSK_PICA_GAME_DRAW)
    jpanative::setPrm(prm);
#else
    GXSetTevColor(GX_TEVREG0, prm);
#endif
}

void JPARegistPrmAlphaEnv(JPAEmitterWorkData* work, JPABaseParticle* ptcl JPA_DRAW_CTX_PARAM) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    JPABaseEmitter* emtr = work->mpEmtr;
    GXColor prm = ptcl->mPrmClr;
    GXColor env = ptcl->mEnvClr;
    prm.r = COLOR_MULTI(prm.r, emtr->mGlobalPrmClr.r);
    prm.g = COLOR_MULTI(prm.g, emtr->mGlobalPrmClr.g);
    prm.b = COLOR_MULTI(prm.b, emtr->mGlobalPrmClr.b);
    prm.a = COLOR_MULTI(prm.a, emtr->mGlobalPrmClr.a);
    prm.a = COLOR_MULTI(prm.a, ptcl->mPrmColorAlphaAnm);
    env.r = COLOR_MULTI(env.r, emtr->mGlobalEnvClr.r);
    env.g = COLOR_MULTI(env.g, emtr->mGlobalEnvClr.g);
    env.b = COLOR_MULTI(env.b, emtr->mGlobalEnvClr.b);
#if TARGET_PC
    if (ctx->batch) {
        ctx->clr0 = prm;
        ctx->clr1 = env;
        return;
    }
#endif
#if defined(DUSK_PICA_GAME_DRAW)
    jpanative::setPrm(prm);
    jpanative::setEnv(env);
#else
    GXSetTevColor(GX_TEVREG0, prm);
    GXSetTevColor(GX_TEVREG1, env);
#endif
}

void JPARegistAlphaEnv(JPAEmitterWorkData* work, JPABaseParticle* ptcl JPA_DRAW_CTX_PARAM) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    JPABaseEmitter* emtr = work->mpEmtr;
    GXColor prm = emtr->mPrmClr;
    GXColor env = ptcl->mEnvClr;
    prm.r = COLOR_MULTI(prm.r, emtr->mGlobalPrmClr.r);
    prm.g = COLOR_MULTI(prm.g, emtr->mGlobalPrmClr.g);
    prm.b = COLOR_MULTI(prm.b, emtr->mGlobalPrmClr.b);
    prm.a = COLOR_MULTI(prm.a, emtr->mGlobalPrmClr.a);
    prm.a = COLOR_MULTI(prm.a, ptcl->mPrmColorAlphaAnm);
    env.r = COLOR_MULTI(env.r, emtr->mGlobalEnvClr.r);
    env.g = COLOR_MULTI(env.g, emtr->mGlobalEnvClr.g);
    env.b = COLOR_MULTI(env.b, emtr->mGlobalEnvClr.b);
#if TARGET_PC
    if (ctx->batch) {
        ctx->clr0 = prm;
        ctx->clr1 = env;
        return;
    }
#endif
#if defined(DUSK_PICA_GAME_DRAW)
    jpanative::setPrm(prm);
    jpanative::setEnv(env);
#else
    GXSetTevColor(GX_TEVREG0, prm);
    GXSetTevColor(GX_TEVREG1, env);
#endif
}

void JPARegistEnv(JPAEmitterWorkData* work, JPABaseParticle* ptcl JPA_DRAW_CTX_PARAM) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    JPABaseEmitter* emtr = work->mpEmtr;
    GXColor env = ptcl->mEnvClr;
    env.r = COLOR_MULTI(env.r, emtr->mGlobalEnvClr.r);
    env.g = COLOR_MULTI(env.g, emtr->mGlobalEnvClr.g);
    env.b = COLOR_MULTI(env.b, emtr->mGlobalEnvClr.b);
#if TARGET_PC
    if (ctx->batch) {
        ctx->clr0 = emitter_prm_color(work);
        ctx->clr1 = env;
        return;
    }
#endif
#if defined(DUSK_PICA_GAME_DRAW)
    jpanative::setEnv(env);
#else
    GXSetTevColor(GX_TEVREG1, env);
#endif
}

void JPACalcClrIdxNormal(JPAEmitterWorkData* work) {
    JPABaseShape* bsp = work->mpRes->getBsp();
    s16 keyFrame;
    if (work->mpEmtr->mTick < bsp->getClrAnmMaxFrm()) {
        keyFrame = work->mpEmtr->mTick;
    } else {
        keyFrame = bsp->getClrAnmMaxFrm();
    }
    work->mClrKeyFrame = keyFrame;
}

void JPACalcClrIdxNormal(JPAEmitterWorkData* work, JPABaseParticle* param_1) {
    JPABaseShape* shape = work->mpRes->getBsp();
    work->mClrKeyFrame = param_1->mAge < shape->getClrAnmMaxFrm() ? param_1->mAge : shape->getClrAnmMaxFrm();
}

void JPACalcClrIdxRepeat(JPAEmitterWorkData* work) {
    JPABaseShape* shape = work->mpRes->getBsp();
    work->mClrKeyFrame = work->mpEmtr->mTick % (shape->getClrAnmMaxFrm() + 1);
}

void JPACalcClrIdxRepeat(JPAEmitterWorkData* work, JPABaseParticle* param_1) {
    JPABaseShape* shape = work->mpRes->getBsp();
    s32 r28 = shape->getClrAnmMaxFrm() + 1;
    work->mClrKeyFrame = (param_1->mAge + shape->getClrLoopOfst(param_1->mAnmRandom)) % r28;
}

void JPACalcClrIdxReverse(JPAEmitterWorkData* work) {
    JPABaseShape* shape = work->mpRes->getBsp();
    int maxFrm = shape->getClrAnmMaxFrm();
    u32 div = (work->mpEmtr->mTick / maxFrm) & 1;
    u32 rem = work->mpEmtr->mTick % maxFrm;
    work->mClrKeyFrame = rem + (div) * (maxFrm - rem * 2);
}

void JPACalcClrIdxReverse(JPAEmitterWorkData* work, JPABaseParticle* param_1) {
    JPABaseShape* shape = work->mpRes->getBsp();
    s32 r29 = param_1->mAge + shape->getClrLoopOfst(param_1->mAnmRandom);
    s32 maxFrm = shape->getClrAnmMaxFrm();
    s32 div = (r29 / maxFrm) & 1;
    s32 rem = r29 % maxFrm;
    work->mClrKeyFrame = rem + (div) * (maxFrm - rem * 2);
}

void JPACalcClrIdxMerge(JPAEmitterWorkData* work) {
    work->mClrKeyFrame = 0;
}

void JPACalcClrIdxMerge(JPAEmitterWorkData* work, JPABaseParticle* param_1) {
    JPABaseShape* shape = work->mpRes->getBsp();
    s32 maxFrm = shape->getClrAnmMaxFrm() + 1;
    work->mClrKeyFrame = (s32(param_1->mTime * maxFrm) + shape->getClrLoopOfst(param_1->mAnmRandom)) % maxFrm;
}

void JPACalcClrIdxRandom(JPAEmitterWorkData* work) {
    work->mClrKeyFrame = 0;
}

void JPACalcClrIdxRandom(JPAEmitterWorkData* work, JPABaseParticle* param_1) {
    JPABaseShape* shape = work->mpRes->getBsp();
    work->mClrKeyFrame = shape->getClrLoopOfst(param_1->mAnmRandom) % (shape->getClrAnmMaxFrm() + 1);
}

void JPACalcPrm(JPAEmitterWorkData* work) {
    work->mpRes->getBsp()->getPrmClr(work->mClrKeyFrame, &work->mpEmtr->mPrmClr);
}

void JPACalcPrm(JPAEmitterWorkData* work, JPABaseParticle* ptcl) {
    work->mpRes->getBsp()->getPrmClr(work->mClrKeyFrame, &ptcl->mPrmClr);
}

void JPACalcEnv(JPAEmitterWorkData* work) {
    work->mpRes->getBsp()->getEnvClr(work->mClrKeyFrame, &work->mpEmtr->mEnvClr);
}

void JPACalcEnv(JPAEmitterWorkData* work, JPABaseParticle* ptcl) {
    work->mpRes->getBsp()->getEnvClr(work->mClrKeyFrame, &ptcl->mEnvClr);
}

void JPACalcColorCopy(JPAEmitterWorkData* work, JPABaseParticle* ptcl) {
    JPABaseEmitter* emtr = work->mpEmtr;
    ptcl->mPrmClr = emtr->mPrmClr;
    ptcl->mEnvClr = emtr->mEnvClr;
}

void JPAGenTexCrdMtxIdt(JPAEmitterWorkData* param_0) {
#if defined(DUSK_PICA_GAME_DRAW)
    jpanative::setEmitterTexMatrix(nullptr);
    return;
#else
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
#endif
}

void JPAGenTexCrdMtxAnm(JPAEmitterWorkData* param_0) {
#if defined(DUSK_PICA_GAME_DRAW)
    jpanative::setEmitterTexMatrix(nullptr);
    return;
#else
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_TEXMTX0);
#endif
}

void JPAGenTexCrdMtxPrj(JPAEmitterWorkData* param_0) {
#if defined(DUSK_PICA_GAME_DRAW)
    jpanative::setEmitterTexMatrix(nullptr);
    return;
#else
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX3x4, GX_TG_POS, GX_TEXMTX0);
#endif
}

void JPAGenCalcTexCrdMtxAnm(JPAEmitterWorkData* work) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    JPABaseShape* shape = work->mpRes->getBsp();
    f32 dVar16 = DUSK_DESKTOP_ORIGINAL(dusk::interp::particle::emitter_age(work->mpEmtr), work->mpEmtr->mTick);
    f32 dVar15 = 0.5f * (1.0f + shape->getTilingS());
    f32 dVar14 = 0.5f * (1.0f + shape->getTilingT());
    f32 dVar11 = (dVar16 * shape->getIncTransX()) + shape->getInitTransX();
    f32 dVar10 = (dVar16 * shape->getIncTransY()) + shape->getInitTransY();
    f32 dVar13 = (dVar16 * shape->getIncScaleX()) + shape->getInitScaleX();
    f32 dVar12 = (dVar16 * shape->getIncScaleY()) + shape->getInitScaleY();
    s32 local_c0 = (dVar16 * shape->getIncRot()) + shape->getInitRot();
    f32 dVar8 = JMASSin(local_c0);
    f32 dVar9 = JMASCos(local_c0);
    Mtx local_108;
    local_108[0][0] = dVar13 * dVar9;
    local_108[0][1] = -dVar13 * dVar8;
    local_108[0][2] = 0.0f;
    local_108[0][3] =
        (dVar15 + (dVar13 * ((dVar8 * (dVar14 + dVar10)) - (dVar9 * (dVar15 + dVar11)))));
    local_108[1][0] = dVar12 * dVar8;
    local_108[1][1] = dVar12 * dVar9;
    local_108[1][2] = 0.0f;
    local_108[1][3] =
        (dVar14 + (-dVar12 * ((dVar8 * (dVar15 + dVar11)) + (dVar9 * (dVar14 + dVar10)))));
    local_108[2][0] = 0.0f;
    local_108[2][1] = 0.0f;
    local_108[2][2] = 1.0f;
    local_108[2][3] = 0.0f;
#if defined(DUSK_PICA_GAME_DRAW)
    jpanative::setEmitterTexMatrix(local_108);
    return;
#else
    GXLoadTexMtxImm(local_108, 0x1e, GX_MTX2x4);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_TEXMTX0);
#endif
}

void JPALoadCalcTexCrdMtxAnm(JPAEmitterWorkData* work, JPABaseParticle* param_1 JPA_DRAW_CTX_PARAM) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    JPABaseShape* shape = work->mpRes->getBsp();
    f32 dVar16 = DUSK_DESKTOP_ORIGINAL(ctx->age, param_1->mAge);
    f32 dVar15 = 0.5f * (1.0f + shape->getTilingS());
    f32 dVar14 = 0.5f * (1.0f + shape->getTilingT());
    f32 dVar11 = (dVar16 * shape->getIncTransX()) + shape->getInitTransX();
    f32 dVar10 = (dVar16 * shape->getIncTransY()) + shape->getInitTransY();
    f32 dVar13 = (dVar16 * shape->getIncScaleX()) + shape->getInitScaleX();
    f32 dVar12 = (dVar16 * shape->getIncScaleY()) + shape->getInitScaleY();
    s32 local_c0 = (dVar16 * shape->getIncRot()) + shape->getInitRot();
    f32 dVar8 = JMASSin(local_c0);
    f32 dVar9 = JMASCos(local_c0);
    Mtx local_108;
    local_108[0][0] = dVar13 * dVar9;
    local_108[0][1] = -dVar13 * dVar8;
    local_108[0][2] = 0.0f;
    local_108[0][3] =
        (dVar15 + (dVar13 * ((dVar8 * (dVar14 + dVar10)) - (dVar9 * (dVar15 + dVar11)))));
    local_108[1][0] = dVar12 * dVar8;
    local_108[1][1] = dVar12 * dVar9;
    local_108[1][2] = 0.0f;
    local_108[1][3] =
        (dVar14 + (-dVar12 * ((dVar8 * (dVar15 + dVar11)) + (dVar9 * (dVar14 + dVar10)))));
    local_108[2][0] = 0.0f;
    local_108[2][1] = 0.0f;
    local_108[2][2] = 1.0f;
    local_108[2][3] = 0.0f;
#if TARGET_PC
    if (ctx->batch) {
        MTXCopy(local_108, ctx->texMtx);
        return;
    }
#endif
    DUSK_GX_ONLY(GXLoadTexMtxImm(local_108, 0x1e, GX_MTX2x4));
}

void JPALoadTex(JPAEmitterWorkData* work) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    work->mpResMgr->load(work->mpRes->getTexIdx(work->mpRes->getBsp()->getTexIdx()), GX_TEXMAP0);
}

void JPALoadTexAnm(JPAEmitterWorkData* work) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    work->mpResMgr->load(work->mpRes->getTexIdx(work->mpEmtr->mTexAnmIdx), GX_TEXMAP0);
}

void JPALoadTexAnm(JPAEmitterWorkData* work, JPABaseParticle* ptcl JPA_DRAW_CTX_PARAM) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#else
    if (ctx->batch) {
        // The batch loop loads the texture when it changes.
        ctx->texIdx = ptcl->mTexAnmIdx;
        return;
    }
#endif
    work->mpResMgr->load(work->mpRes->getTexIdx(ptcl->mTexAnmIdx), GX_TEXMAP0);
}

void JPACalcTexIdxNormal(JPAEmitterWorkData* work) {
    JPABaseShape* shape = work->mpRes->getBsp();
    work->mpEmtr->mTexAnmIdx = shape->getTexIdx(shape->getTexAnmKeyNum() - 1 < work->mpEmtr->mTick ? shape->getTexAnmKeyNum() - 1 : work->mpEmtr->mTick);
}

void JPACalcTexIdxNormal(JPAEmitterWorkData* work, JPABaseParticle* param_1) {
    JPABaseShape* shape = work->mpRes->getBsp();
    param_1->mTexAnmIdx = shape->getTexIdx(shape->getTexAnmKeyNum() - 1 < param_1->mAge ? shape->getTexAnmKeyNum() - 1 : param_1->mAge);
}

void JPACalcTexIdxRepeat(JPAEmitterWorkData* work) {
    JPABaseShape* shape = work->mpRes->getBsp();
    work->mpEmtr->mTexAnmIdx = shape->getTexIdx(work->mpEmtr->mTick % shape->getTexAnmKeyNum());
}

void JPACalcTexIdxRepeat(JPAEmitterWorkData* work, JPABaseParticle* param_1) {
    JPABaseShape* shape = work->mpRes->getBsp();
    param_1->mTexAnmIdx = shape->getTexIdx(
        ((int)shape->getTexLoopOfst(param_1->mAnmRandom) + param_1->mAge)
            % shape->getTexAnmKeyNum());
}

void JPACalcTexIdxReverse(JPAEmitterWorkData* work) {
    JPABaseShape* shape = work->mpRes->getBsp();
    int tick = work->mpEmtr->mTick;
    int keyNum = (int)shape->getTexAnmKeyNum() - 1;
    int div = tick / keyNum & 1;
    int rem = tick % keyNum;
    work->mpEmtr->mTexAnmIdx = shape->getTexIdx(rem + div * (keyNum - rem * 2));
}

void JPACalcTexIdxReverse(JPAEmitterWorkData* work, JPABaseParticle* param_1) {
    JPABaseShape* shape = work->mpRes->getBsp();
    s32 tick = shape->getTexLoopOfst(param_1->mAnmRandom) + param_1->mAge;
    int keyNum = (int)shape->getTexAnmKeyNum() - 1;
    int div = tick / keyNum & 1;
    int rem = tick % keyNum;
    param_1->mTexAnmIdx = shape->getTexIdx(rem + div * (keyNum - rem * 2));
}

void JPACalcTexIdxMerge(JPAEmitterWorkData* work) {
    work->mpEmtr->mTexAnmIdx = work->mpRes->getBsp()->getTexIdx();
}

void JPACalcTexIdxMerge(JPAEmitterWorkData* work, JPABaseParticle* param_1) {
    JPABaseShape* shape = work->mpRes->getBsp();
    s32 maxFrm = shape->getTexAnmKeyNum();
    param_1->mTexAnmIdx = shape->getTexIdx((s32(maxFrm * param_1->mTime) + shape->getTexLoopOfst(param_1->mAnmRandom)) % maxFrm);
}

void JPACalcTexIdxRandom(JPAEmitterWorkData* work) {
    work->mpEmtr->mTexAnmIdx = work->mpRes->getBsp()->getTexIdx();
}

void JPACalcTexIdxRandom(JPAEmitterWorkData* work, JPABaseParticle* param_1) {
    JPABaseShape* shape = work->mpRes->getBsp();
    param_1->mTexAnmIdx = shape->getTexIdx(((int)shape->getTexLoopOfst(param_1->mAnmRandom))
        % shape->getTexAnmKeyNum());
}

void JPALoadPosMtxCam(JPAEmitterWorkData* work) {
#if defined(DUSK_PICA_GAME_DRAW)
    return;
#else
    GXLoadPosMtxImm(work->mPosCamMtx, GX_PNMTX0);
#endif
}

static void noLoadPrj(JPAEmitterWorkData const* work, const Mtx srt) {
    /* empty function */
}

// Native: never called (the batch and the stripes project on the CPU,
// JPANativePrjTexMtx).
void loadPrj(JPAEmitterWorkData const* work, const Mtx srt) {
    Mtx mtx;
    MTXConcat(work->mPrjMtx, srt, mtx);
    DUSK_GX_ONLY(GXLoadTexMtxImm(mtx, GX_TEXMTX0, GX_MTX3x4));
}

static void loadPrjAnm(JPAEmitterWorkData const* work, const Mtx srt) {
    JPABaseShape* shape = work->mpRes->getBsp();
    f32 dVar16 = DUSK_DESKTOP_ORIGINAL(dusk::interp::particle::emitter_age(work->mpEmtr), work->mpEmtr->getAge());
    f32 dVar15 = 0.5f * (1.0f + shape->getTilingS());
    f32 dVar14 = 0.5f * (1.0f + shape->getTilingT());
    f32 dVar11 = (dVar16 * shape->getIncTransX()) + shape->getInitTransX();
    f32 dVar10 = (dVar16 * shape->getIncTransY()) + shape->getInitTransY();
    f32 dVar13 = (dVar16 * shape->getIncScaleX()) + shape->getInitScaleX();
    f32 dVar12 = (dVar16 * shape->getIncScaleY()) + shape->getInitScaleY();
    s32 local_c0 = (dVar16 * shape->getIncRot()) + shape->getInitRot();
    f32 dVar8 = JMASSin(local_c0);
    f32 dVar9 = JMASCos(local_c0);
    Mtx local_108;
    local_108[0][0] = dVar13 * dVar9;
    local_108[0][1] = -dVar13 * dVar8;
    local_108[0][2] =
        (dVar15 + (dVar13 * ((dVar8 * (dVar14 + dVar10)) - (dVar9 * (dVar15 + dVar11)))));
    local_108[0][3] = 0.0f;
    local_108[1][0] = dVar12 * dVar8;
    local_108[1][1] = dVar12 * dVar9;
    local_108[1][2] =
        (dVar14 + (-dVar12 * ((dVar8 * (dVar15 + dVar11)) + (dVar9 * (dVar14 + dVar10)))));
    local_108[1][3] = 0.0f;
    local_108[2][0] = 0.0f;
    local_108[2][1] = 0.0f;
    local_108[2][2] = 1.0f;
    local_108[2][3] = 0.0f;
    MTXConcat(local_108, work->mPrjMtx, local_108);
    MTXConcat(local_108, srt, local_108);
    DUSK_GX_ONLY(GXLoadTexMtxImm(local_108, 0x1e, GX_MTX3x4));
}

#if defined(DUSK_TARGET_3DS)
// Native particle batch: the projection of loadPrj/loadPrjAnm without the
// particle's own matrix (view space -> s, t, q). The batch applies it to the
// transformed corners.
void JPANativePrjTexMtx(JPAEmitterWorkData const* work, Mtx out) {
    if (work->mPrjType != 2) {
        MTXCopy(work->mPrjMtx, out);
        return;
    }
    // The animation part of loadPrjAnm.
    JPABaseShape* shape = work->mpRes->getBsp();
    f32 age = work->mpEmtr->getAge();
    f32 halfS = 0.5f * (1.0f + shape->getTilingS());
    f32 halfT = 0.5f * (1.0f + shape->getTilingT());
    f32 transX = (age * shape->getIncTransX()) + shape->getInitTransX();
    f32 transY = (age * shape->getIncTransY()) + shape->getInitTransY();
    f32 scaleX = (age * shape->getIncScaleX()) + shape->getInitScaleX();
    f32 scaleY = (age * shape->getIncScaleY()) + shape->getInitScaleY();
    s32 rot = (age * shape->getIncRot()) + shape->getInitRot();
    f32 sinRot = JMASSin(rot);
    f32 cosRot = JMASCos(rot);
    Mtx anm;
    anm[0][0] = scaleX * cosRot;
    anm[0][1] = -scaleX * sinRot;
    anm[0][2] = halfS + (scaleX * ((sinRot * (halfT + transY)) - (cosRot * (halfS + transX))));
    anm[0][3] = 0.0f;
    anm[1][0] = scaleY * sinRot;
    anm[1][1] = scaleY * cosRot;
    anm[1][2] = halfT + (-scaleY * ((sinRot * (halfS + transX)) + (cosRot * (halfT + transY))));
    anm[1][3] = 0.0f;
    anm[2][0] = 0.0f;
    anm[2][1] = 0.0f;
    anm[2][2] = 1.0f;
    anm[2][3] = 0.0f;
    MTXConcat(anm, work->mPrjMtx, out);
}
#endif

// const (3DS port): constant data, inside the range the second-core
// worker's queue takes particle runs from (CommandProcessor::setImmutableMemory);
// as writable statics every particle quad was drawn on the game thread after
// a sync that handed it the whole queued picture.
static const u8 jpa_dl[32] = {
    0x80, 0x00, 0x04, 0x00, 0x00, 0x01, 0x01, 0x02, 0x02, 0x03, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static const u8 jpa_dl_x[32] = {
    0x80, 0x00, 0x08, 0x00, 0x00, 0x01, 0x01, 0x02, 0x02, 0x03, 0x03, 0x48, 0x00, 0x49, 0x01, 0x4A,
    0x02, 0x4B, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

typedef void (*projectionFunc)(JPAEmitterWorkData const*, const Mtx);

static projectionFunc p_prj[3] = {
    noLoadPrj,
    loadPrj,
    loadPrjAnm,
};

#if TARGET_PC
#if defined(DUSK_TARGET_3DS)
// Native batch extras, set by the batch loop around its particles
// (JPAResource.cpp, native_draw_particle_batch).
// rawUv: TEX1 carries the particle's own coordinates for the secondary (mask)
//   stage. TEX0 carries the projected or matrix-transformed ones computed
//   here; the original reads both stages from the one TEX0 index, through
//   two texture matrices, so without TEX1 the mask would follow the
//   projection or the scroll of the main texture.
// sway: a frame-copy refraction particle. The PICA has no indirect stage;
//   the quad is drawn as four triangles around its centre, whose frame-copy
//   coordinates sway while the border stays put (the heat haze grid of
//   gx_pica.cpp, one cell per particle).
static struct {
    bool rawUv;
    bool sway;
    f32 swayS, swayT; // largest shift, as a fraction of the frame copy
} sNativeBatchExtra;

void JPANativeBatchExtra(bool rawUv, bool sway, f32 swayS, f32 swayT) {
    sNativeBatchExtra.rawUv = rawUv;
    sNativeBatchExtra.sway = sway;
    sNativeBatchExtra.swayS = swayS;
    sNativeBatchExtra.swayT = swayT;
}

// TEX0 of one batch vertex: projected from its view-space position,
// transformed by the particle's texture matrix, or its own coordinates.
static void native_batch_uv(const ParticleDrawCtx* ctx, const Vec& p, f32 rawS, f32 rawT,
                            f32& texS, f32& texT) {
    texS = rawS;
    texT = rawT;
    if (ctx->prj) {
        // Projected texture: divided per corner here. That is exact for a
        // quad that faces the eye; the native draw divides any other again
        // per pixel (FlatDraw::screenUv).
        const f32 q = ctx->texMtx[2][0] * p.x + ctx->texMtx[2][1] * p.y +
                      ctx->texMtx[2][2] * p.z + ctx->texMtx[2][3];
        if (q > 1.0e-6f || q < -1.0e-6f) {
            texS = (ctx->texMtx[0][0] * p.x + ctx->texMtx[0][1] * p.y +
                    ctx->texMtx[0][2] * p.z + ctx->texMtx[0][3]) / q;
            texT = (ctx->texMtx[1][0] * p.x + ctx->texMtx[1][1] * p.y +
                    ctx->texMtx[1][2] * p.z + ctx->texMtx[1][3]) / q;
        } else {
            texS = texT = 0.0f;
        }
    } else if (ctx->useTexMtx) {
        texS = ctx->texMtx[0][0] * rawS + ctx->texMtx[0][1] * rawT + ctx->texMtx[0][3];
        texT = ctx->texMtx[1][0] * rawS + ctx->texMtx[1][1] * rawT + ctx->texMtx[1][3];
    }
#if defined(DUSK_PICA_GAME_DRAW)
    else {
        // The emitter's own matrix (JPAGenCalcTexCrdMtxAnm), applied on the GPU by GX.
        const f32 (*m)[4] = jpanative::emitterTexMatrix();
        if (m != nullptr) {
            texS = m[0][0] * rawS + m[0][1] * rawT + m[0][3];
            texT = m[1][0] * rawS + m[1][1] * rawT + m[1][3];
        }
    }
#endif
}

// The vertices of one particle go to the GX stream in one block, the bytes
// the vertex calls write (XYZ F32, RGBA8 with a vertex colour, ST F32 and
// with rawUv a second ST F32): a call chain per value cost about 16
// microseconds a particle, 8 to 16 calls for its four corners.
static u8 sNativeBatchBytes[32 * 24];
static unsigned sNativeBatchUsed;

// The second painter (platforms/3ds/runtime/gx_front_wrap.cpp): raw
// command bytes, written for its front thread or into the stream at once.
extern "C" void duskNativeStreamWrite(const void* data, unsigned size);
static void native_batch_flush() {
#if defined(DUSK_PICA_GAME_DRAW)
    jpanative::particleDone();
    return;
#else
    if (sNativeBatchUsed == 0) {
        return;
    }
    duskNativeStreamWrite(sNativeBatchBytes, sNativeBatchUsed);
    sNativeBatchUsed = 0;
#endif
}

static inline void native_batch_put(f32 value) {
    u32 bits;
    std::memcpy(&bits, &value, 4);
    bits = __builtin_bswap32(bits);
    std::memcpy(sNativeBatchBytes + sNativeBatchUsed, &bits, 4);
    sNativeBatchUsed += 4;
}

static void native_batch_vertex(const ParticleDrawCtx* ctx, const Vec& p, f32 texS, f32 texT,
                                f32 rawS, f32 rawT) {
#if defined(DUSK_PICA_GAME_DRAW)
    jpanative::vertex(p, ctx->clr0, ctx->useClr0, texS, texT, rawS, rawT, ctx->prj ? ctx->texMtx : nullptr);
    return;
#else
    if (sNativeBatchUsed + 32 > sizeof(sNativeBatchBytes)) {
        native_batch_flush();
    }
    native_batch_put(p.x);
    native_batch_put(p.y);
    native_batch_put(p.z);
    if (ctx->useClr0) {
        u8* out = sNativeBatchBytes + sNativeBatchUsed;
        out[0] = ctx->clr0.r;
        out[1] = ctx->clr0.g;
        out[2] = ctx->clr0.b;
        out[3] = ctx->clr0.a;
        sNativeBatchUsed += 4;
    }
    // The environment colour stays in TEV register 1.
    native_batch_put(texS);
    native_batch_put(texT);
    if (sNativeBatchExtra.rawUv) {
        native_batch_put(rawS);
        native_batch_put(rawT);
    }
#endif
}

static f32 native_clamp(f32 value, f32 low, f32 high) {
    return value < low ? low : value > high ? high : value;
}

#if defined(DUSK_PICA_GAME_DRAW)
// The quads of every batch but the swaying and the projected ones
// (ParticleDrawCtx::direct; emit_batch_quad below draws those): the corners
// go straight where the open primitive keeps them. A template quad lies in
// one plane of the particle's space (BatchInfo::edge), so a corner is
// centre + a * u + b * v: the sums MTXMultVec makes of it, without the terms
// that are zero. The centre takes + 0 first, as those terms gave it.

// Whether every corner is beyond one side of the view. mPrjMtx maps view
// space to (s*q, t*q, q) with the screen at 0..1, for perspective and
// orthographic groups alike. A corner on screen settles it.
static bool native_quad_outside(const f32 (*m)[4], const jpanative::Point* corners, unsigned count) {
    unsigned outside = 0x1f;
    for (unsigned i = 0; i < count && outside != 0; i++) {
        const Vec& p = corners[i].position;
        const f32 q = m[2][0] * p.x + m[2][1] * p.y + m[2][2] * p.z + m[2][3];
        const f32 sq = m[0][0] * p.x + m[0][1] * p.y + m[0][2] * p.z + m[0][3];
        const f32 tq = m[1][0] * p.x + m[1][1] * p.y + m[1][2] * p.z + m[1][3];
        outside &= (q <= 0.0f ? 1u : 0u) | (sq < 0.0f ? 2u : 0u) | (sq > q ? 4u : 0u) |
                   (tq < 0.0f ? 8u : 0u) | (tq > q ? 16u : 0u);
    }
    return outside != 0;
}

static void native_quad_coords(const ParticleDrawCtx* ctx, const JPAResource::BatchInfo& info, unsigned count,
                               jpanative::Coord* out) {
    for (unsigned i = 0; i < count; i++) {
        const f32 rawS = info.vtxUv[i][0], rawT = info.vtxUv[i][1];
        f32 texS, texT;
        native_batch_uv(ctx, Vec{}, rawS, rawT, texS, texT);
        out[i] = {texS, texT, rawS, rawT};
    }
}

#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
// "particleverify": the quad again as emit_batch_quad builds it, from the
// particle's matrix alone, against the one in place. By value: a centre of
// -0 may give a corner of +0 there.
static void native_quad_check(JPAEmitterWorkData* work, const ParticleDrawCtx* ctx, const JPAResource::BatchInfo& info,
                              const Mtx m) {
    const jpanative::Point* const placed = jpanative::room();
    jpanative::Point corners[8];
    Vec centre;
    const JPABaseParticle* ptcl = work->mpCurNode->getObject();
    MTXMultVec(work->mPosCamMtx, &ptcl->mPosition, &centre);
    bool same = ctx->placed != ptcl ||
                (centre.x == ctx->centre.x && centre.y == ctx->centre.y && centre.z == ctx->centre.z);
    const GXColor color = ctx->useClr0 ? ctx->clr0 : jpanative::prm();
    for (unsigned i = 0; i < info.vtxCount; i++) {
        const Vec local = {info.vtxPos[i][0], info.vtxPos[i][1], info.vtxPos[i][2]};
        Vec& p = corners[i].position;
        MTXMultVec(m, &local, &p);
        const Vec& q = placed[i].position;
        same = same && p.x == q.x && p.y == q.y && p.z == q.z && std::memcmp(&placed[i].color, &color, 4) == 0;
    }
    same = same && !(ctx->inside && native_quad_outside(work->mPrjMtx, corners, info.vtxCount));
    jpanative::quadCheck.checked++;
    jpanative::quadCheck.different += same ? 0 : 1;
}
#endif

// The quad whose corners are at jpanative::room(), drawn unless it is off
// screen.
static void native_quad_take(JPAEmitterWorkData* work, ParticleDrawCtx* ctx, const JPAResource::BatchInfo& info) {
    const unsigned count = info.vtxCount;
    if (!ctx->inside && native_quad_outside(work->mPrjMtx, jpanative::room(), count)) {
        ctx->culled++;
        return;
    }
    if (!ctx->open) {
        // Without a matrix per particle all quads have the same coordinates
        // (the second quad of a cross repeats the first one's).
        jpanative::Coord quad[4];
        if (!ctx->useTexMtx) {
            native_quad_coords(ctx, info, 4, quad);
        }
        jpanative::open(false, ctx->useTexMtx ? nullptr : quad);
        ctx->open = true;
    }
    if (ctx->useTexMtx) {
        native_quad_coords(ctx, info, count, jpanative::coordRoom());
    }
    jpanative::particle(count);
}

// A quad that faces the screen: turned and scaled in the screen's plane, so
// its depth is the centre's.
static void native_facing_quad(JPAEmitterWorkData* work, ParticleDrawCtx* ctx, const Vec& centre, f32 ax, f32 bx,
                               f32 ay, f32 by) {
    DUSK_PAINT_SPAN(fxSpan, jpaQuad);
    const JPAResource::BatchInfo& info = ctx->child ? work->mpRes->mChildBatchInfo : work->mpRes->mBatchInfo;
    const GXColor color = ctx->useClr0 ? ctx->clr0 : jpanative::prm();
    const f32 (*edge)[2] = info.edge;
    const f32 x = centre.x + 0.0f, y = centre.y + 0.0f, z = centre.z + 0.0f;
    const f32 u0 = edge[0][0], v0 = edge[0][1], u1 = edge[1][0], v1 = edge[1][1];
    const f32 u2 = edge[2][0], v2 = edge[2][1], u3 = edge[3][0], v3 = edge[3][1];
    const f32 x0 = x + (ax * u0 + bx * v0), x1 = x + (ax * u1 + bx * v1);
    const f32 x2 = x + (ax * u2 + bx * v2), x3 = x + (ax * u3 + bx * v3);
    const f32 y0 = y + (ay * u0 + by * v0), y1 = y + (ay * u1 + by * v1);
    const f32 y2 = y + (ay * u2 + by * v2), y3 = y + (ay * u3 + by * v3);
    jpanative::Point* const out = jpanative::room();
    out[0] = {{x0, y0, z}, color};
    out[1] = {{x1, y1, z}, color};
    out[2] = {{x2, y2, z}, color};
    out[3] = {{x3, y3, z}, color};
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
    if (jpanative::quads == jpanative::Quads::checked) {
        const Mtx m = {{ax, bx, 0.0f, centre.x}, {ay, by, 0.0f, centre.y}, {0.0f, 0.0f, 1.0f, centre.z}};
        native_quad_check(work, ctx, info, m);
    }
#endif
    native_quad_take(work, ctx, info);
}

// Any other quad, or the two of a cross, by the particle's matrix.
static void native_quad(JPAEmitterWorkData* work, ParticleDrawCtx* ctx, const Mtx m) {
    DUSK_PAINT_SPAN(fxSpan, jpaQuad);
    const JPAResource::BatchInfo& info = ctx->child ? work->mpRes->mChildBatchInfo : work->mpRes->mBatchInfo;
    const GXColor color = ctx->useClr0 ? ctx->clr0 : jpanative::prm();
    const f32 x = m[0][3] + 0.0f, y = m[1][3] + 0.0f, z = m[2][3] + 0.0f;
    jpanative::Point* const out = jpanative::room();
    for (unsigned first = 0; first < info.vtxCount; first += 4) {
        const u8 a = info.axis[first / 4][0], b = info.axis[first / 4][1];
        const f32 ax = m[0][a], ay = m[1][a], az = m[2][a], bx = m[0][b], by = m[1][b], bz = m[2][b];
        const f32 (*edge)[2] = info.edge + first;
        const f32 u0 = edge[0][0], v0 = edge[0][1], u1 = edge[1][0], v1 = edge[1][1];
        const f32 u2 = edge[2][0], v2 = edge[2][1], u3 = edge[3][0], v3 = edge[3][1];
        const Vec p0 = {x + (ax * u0 + bx * v0), y + (ay * u0 + by * v0), z + (az * u0 + bz * v0)};
        const Vec p1 = {x + (ax * u1 + bx * v1), y + (ay * u1 + by * v1), z + (az * u1 + bz * v1)};
        const Vec p2 = {x + (ax * u2 + bx * v2), y + (ay * u2 + by * v2), z + (az * u2 + bz * v2)};
        const Vec p3 = {x + (ax * u3 + bx * v3), y + (ay * u3 + by * v3), z + (az * u3 + bz * v3)};
        out[first] = {p0, color};
        out[first + 1] = {p1, color};
        out[first + 2] = {p2, color};
        out[first + 3] = {p3, color};
    }
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
    if (jpanative::quads == jpanative::Quads::checked) {
        native_quad_check(work, ctx, info, m);
    }
#endif
    native_quad_take(work, ctx, info);
}
#endif

static void emit_batch_quad(JPAEmitterWorkData* work, ParticleDrawCtx* ctx,
                            const Mtx posMtx) {
    DUSK_PAINT_SPAN(fxSpan, jpaQuad);
    const JPAResource::BatchInfo& info =
        ctx->child ? work->mpRes->mChildBatchInfo : work->mpRes->mBatchInfo;

    // Native batch: a quad with every corner outside one side of the view is
    // not sent at all. mPrjMtx maps view space to (s*q, t*q, q) with the
    // screen at 0..1, for perspective and orthographic groups alike.
    Vec corners[8];
    unsigned outside = 0x1f;
    for (int i = 0; i < info.vtxCount; i++) {
        Vec localPos = {info.vtxPos[i][0], info.vtxPos[i][1], info.vtxPos[i][2]};
        MTXMultVec(posMtx, &localPos, &corners[i]);
        const Vec& p = corners[i];
        const f32 (*m)[4] = work->mPrjMtx;
        const f32 q = m[2][0] * p.x + m[2][1] * p.y + m[2][2] * p.z + m[2][3];
        const f32 sq = m[0][0] * p.x + m[0][1] * p.y + m[0][2] * p.z + m[0][3];
        const f32 tq = m[1][0] * p.x + m[1][1] * p.y + m[1][2] * p.z + m[1][3];
        outside &= (q <= 0.0f ? 1u : 0u) | (sq < 0.0f ? 2u : 0u) | (sq > q ? 4u : 0u) |
                   (tq < 0.0f ? 8u : 0u) | (tq > q ? 16u : 0u);
    }
    if (outside != 0) {
        ctx->culled++;
        return;
    }
    if (!ctx->open) {
#if defined(DUSK_PICA_GAME_DRAW)
        jpanative::open(sNativeBatchExtra.sway);
#else
        GXBegin(sNativeBatchExtra.sway ? GX_TRIANGLES : GX_QUADS, GX_VTXFMT1, GX_AUTO);
#endif
        ctx->open = true;
    }

    if (!sNativeBatchExtra.sway) {
        for (int i = 0; i < info.vtxCount; i++) {
            f32 texS, texT;
            native_batch_uv(ctx, corners[i], info.vtxUv[i][0], info.vtxUv[i][1], texS, texT);
            native_batch_vertex(ctx, corners[i], texS, texT, info.vtxUv[i][0], info.vtxUv[i][1]);
        }
        native_batch_flush();
        return;
    }

    // Refraction: the sway follows the particle's age at the heat haze's
    // speed (0.19 radian a tick) from a random start, so neighbouring
    // particles do not move together.
    const JPABaseParticle* ptcl = work->mpCurNode->getObject();
    const f32 phase = 0.19f * f32(ptcl->mAge) + 0.0246f * f32(ptcl->mAnmRandom);
    const f32 waveS = std::sin(phase);
    const f32 waveT = std::cos(1.31f * phase + 0.7f);
    for (int first = 0; first < info.vtxCount; first += 4) {
        f32 texS[4], texT[4];
        Vec centre = {0.0f, 0.0f, 0.0f};
        f32 rawS = 0.0f, rawT = 0.0f;
        bool inFront = true;
        for (int k = 0; k < 4; k++) {
            const int i = first + k;
            const Vec& p = corners[i];
            native_batch_uv(ctx, p, info.vtxUv[i][0], info.vtxUv[i][1], texS[k], texT[k]);
            inFront = inFront && ctx->texMtx[2][0] * p.x + ctx->texMtx[2][1] * p.y +
                                 ctx->texMtx[2][2] * p.z + ctx->texMtx[2][3] > 1.0e-6f;
            centre.x += 0.25f * p.x;
            centre.y += 0.25f * p.y;
            centre.z += 0.25f * p.z;
            rawS += 0.25f * info.vtxUv[i][0];
            rawT += 0.25f * info.vtxUv[i][1];
        }
        f32 centreS, centreT;
        native_batch_uv(ctx, centre, rawS, rawT, centreS, centreT);
        // The shift stays within 0.35 of the distance from the centre to the
        // nearest edge of the quad on the copy, so the four triangles never
        // fold over (thin streaks included); it never leaves the frame copy
        // (its padding beyond the picture is not part of the frame); and a
        // quad reaching behind the eye keeps its plain projection.
        if (inFront && centreS >= 0.0f && centreS <= 1.0f && centreT >= 0.0f && centreT <= 1.0f) {
            f32 nearest = 1.0e30f;
            for (int k = 0; k < 4; k++) {
                const int j = (k + 1) & 3;
                const f32 edgeS = texS[j] - texS[k], edgeT = texT[j] - texT[k];
                const f32 length = std::sqrt(edgeS * edgeS + edgeT * edgeT);
                if (length > 1.0e-9f) {
                    const f32 distance =
                        std::fabs(edgeS * (centreT - texT[k]) - edgeT * (centreS - texS[k])) / length;
                    nearest = distance < nearest ? distance : nearest;
                }
            }
            f32 shiftS = sNativeBatchExtra.swayS * waveS;
            f32 shiftT = sNativeBatchExtra.swayT * waveT;
            const f32 limit = nearest < 1.0e29f ? 0.35f * nearest : 0.0f;
            const f32 shift = std::sqrt(shiftS * shiftS + shiftT * shiftT);
            if (shift > limit) {
                const f32 scale = limit / shift;
                shiftS *= scale;
                shiftT *= scale;
            }
            centreS = native_clamp(centreS + shiftS, 0.0f, 1.0f);
            centreT = native_clamp(centreT + shiftT, 0.0f, 1.0f);
        }
        for (int k = 0; k < 4; k++) {
            const int a = first + k, b = first + ((k + 1) & 3);
            native_batch_vertex(ctx, centre, centreS, centreT, rawS, rawT);
            native_batch_vertex(ctx, corners[a], texS[k], texT[k], info.vtxUv[a][0], info.vtxUv[a][1]);
            native_batch_vertex(ctx, corners[b], texS[(k + 1) & 3], texT[(k + 1) & 3], info.vtxUv[b][0], info.vtxUv[b][1]);
        }
    }
    native_batch_flush();
}
#else
static void emit_batch_quad(JPAEmitterWorkData* work, ParticleDrawCtx* ctx,
                            const Mtx posMtx) {
    const JPAResource::BatchInfo& info =
        ctx->child ? work->mpRes->mChildBatchInfo : work->mpRes->mBatchInfo;

    for (int i = 0; i < info.vtxCount; i++) {
        Vec localPos = {info.vtxPos[i][0], info.vtxPos[i][1], info.vtxPos[i][2]};
        Vec drawPos;
        MTXMultVec(posMtx, &localPos, &drawPos);

        f32 texS = info.vtxUv[i][0];
        f32 texT = info.vtxUv[i][1];
        if (ctx->useTexMtx) {
            f32 srcS = texS;
            f32 srcT = texT;
            texS = ctx->texMtx[0][0] * srcS + ctx->texMtx[0][1] * srcT + ctx->texMtx[0][3];
            texT = ctx->texMtx[1][0] * srcS + ctx->texMtx[1][1] * srcT + ctx->texMtx[1][3];
        }

        GXPosition3f32(drawPos.x, drawPos.y, drawPos.z);
        if (ctx->useClr0) {
            GXColor4u8(ctx->clr0.r, ctx->clr0.g, ctx->clr0.b, ctx->clr0.a);
        }
        if (ctx->useClr1) {
            GXColor4u8(ctx->clr1.r, ctx->clr1.g, ctx->clr1.b, ctx->clr1.a);
        }
        GXTexCoord2f32(texS, texT);
    }
}
#endif

static void submit_particle_quad(
    JPAEmitterWorkData* work, ParticleDrawCtx* ctx, const Mtx posMtx, const u8* dl, u32 dlSize) {
    if (ctx->batch) {
#if defined(DUSK_PICA_GAME_DRAW)
        if (ctx->direct) {
            native_quad(work, ctx, posMtx);
            return;
        }
#endif
        emit_batch_quad(work, ctx, posMtx);
        return;
    }

#if !defined(DUSK_PICA_GAME_DRAW)
    GXLoadPosMtxImm(posMtx, GX_PNMTX0);
    p_prj[work->mPrjType](work, posMtx);
    GXCallDisplayList(dl, dlSize);
#else
    // Native: every particle goes through the batch (JPAResource.cpp).
    (void)dl;
    (void)dlSize;
#endif
}
#endif

#if defined(DUSK_PICA_GAME_DRAW)
// Points and lines (base types 0 and 1), native: GX draws them in pixels of
// the 608x448 frame (sizes in sixths of a pixel, GXSetPointSize/LineWidth)
// with texture offsets 0..1 across them (GX_TO_ONE). Here they are quads of
// the same size on screen: a pixel offset becomes a view-space offset at the
// vertex's depth through the projection the batch already uses (mPrjMtx:
// view space to s*q, t*q, q with the screen at 0..1).
static constexpr f32 kNativeFrameWidth = 608.0f, kNativeFrameHeight = 448.0f;

static bool native_screen_offset(const JPAEmitterWorkData* work, const Vec& p, f32 pixelsX, f32 pixelsY,
                                 Vec& out) {
    const f32 (*m)[4] = work->mPrjMtx;
    const f32 q = m[2][0] * p.x + m[2][1] * p.y + m[2][2] * p.z + m[2][3];
    if (!(q > 1.0e-6f) || m[0][0] == 0.0f || m[1][1] == 0.0f) {
        return false;
    }
    out.x = pixelsX / kNativeFrameWidth * q / m[0][0];
    out.y = pixelsY / kNativeFrameHeight * q / m[1][1];
    out.z = 0.0f;
    return true;
}

static void native_screen_quad(JPAEmitterWorkData* work, ParticleDrawCtx* ctx, const Vec* corners,
                               const f32 (*offsets)[2]) {
    if (!ctx->open) {
        jpanative::open(false);
        ctx->open = true;
    }
    for (int i = 0; i < 4; i++) {
        f32 texS, texT;
        native_batch_uv(ctx, corners[i], 0.0f, 0.0f, texS, texT);
        native_batch_vertex(ctx, corners[i], texS + offsets[i][0], texT + offsets[i][1], offsets[i][0],
                            offsets[i][1]);
    }
    native_batch_flush();
}

static void native_draw_point(JPAEmitterWorkData* work, JPABaseParticle* ptcl, ParticleDrawCtx* ctx) {
    Vec centre, half;
    MTXMultVec(work->mPosCamMtx, &ptcl->mPosition, &centre);
    const f32 size = jpanative::pointSize() / 6.0f;
    if (size <= 0.0f || !native_screen_offset(work, centre, 0.5f * size, 0.5f * size, half)) {
        return;
    }
    // Offsets in screen order (s, t growing): the texture's first row at the top.
    const Vec corners[4] = {
        {centre.x - half.x, centre.y - half.y, centre.z},
        {centre.x + half.x, centre.y - half.y, centre.z},
        {centre.x + half.x, centre.y + half.y, centre.z},
        {centre.x - half.x, centre.y + half.y, centre.z},
    };
    static const f32 offsets[4][2] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    native_screen_quad(work, ctx, corners, offsets);
}

// GX widens a line along its minor screen axis: vertically for a mostly
// horizontal line, horizontally otherwise.
static void native_draw_line(JPAEmitterWorkData* work, const Vec& from, const Vec& to, ParticleDrawCtx* ctx) {
    Vec a, b;
    MTXMultVec(work->mPosCamMtx, &from, &a);
    MTXMultVec(work->mPosCamMtx, &to, &b);
    const f32 (*m)[4] = work->mPrjMtx;
    const f32 qa = m[2][0] * a.x + m[2][1] * a.y + m[2][2] * a.z + m[2][3];
    const f32 qb = m[2][0] * b.x + m[2][1] * b.y + m[2][2] * b.z + m[2][3];
    if (!(qa > 1.0e-6f) || !(qb > 1.0e-6f)) {
        return;
    }
    const f32 dx = ((m[0][0] * b.x + m[0][1] * b.y + m[0][2] * b.z + m[0][3]) / qb -
                    (m[0][0] * a.x + m[0][1] * a.y + m[0][2] * a.z + m[0][3]) / qa) * kNativeFrameWidth;
    const f32 dy = ((m[1][0] * b.x + m[1][1] * b.y + m[1][2] * b.z + m[1][3]) / qb -
                    (m[1][0] * a.x + m[1][1] * a.y + m[1][2] * a.z + m[1][3]) / qa) * kNativeFrameHeight;
    const f32 half = 0.5f * (jpanative::lineWidth() / 6.0f);
    if (half <= 0.0f) {
        return;
    }
    const bool xMajor = std::fabs(dx) >= std::fabs(dy);
    Vec offA, offB;
    if (!native_screen_offset(work, a, xMajor ? 0.0f : half, xMajor ? half : 0.0f, offA) ||
        !native_screen_offset(work, b, xMajor ? 0.0f : half, xMajor ? half : 0.0f, offB)) {
        return;
    }
    const Vec corners[4] = {
        {a.x - offA.x, a.y - offA.y, a.z},
        {a.x + offA.x, a.y + offA.y, a.z},
        {b.x + offB.x, b.y + offB.y, b.z},
        {b.x - offB.x, b.y - offB.y, b.z},
    };
    static const f32 offsets[4][2] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    native_screen_quad(work, ctx, corners, offsets);
}

// Stripes (types 5 and 6), native: the triangle strip as triangles through
// the capture, in view space; the colour is register 0 (no per-particle
// colour reaches a stripe), the texture coordinates are projected per
// vertex or go through the emitter's matrix, as the GX texgen does.
struct NativeStripe {
    bool faint; // too faint to show (JPANative.h faintAlpha): only the axes step
    bool projected;
    Mtx prj;
    bool havePrevious;
    struct Side {
        Vec view;
        jpanative::Coord coord;
    } previous[2];
};

// One end of a pair: s is 0 on the left side and 1 on the right.
static NativeStripe::Side native_stripe_side(const JPAEmitterWorkData* work, const NativeStripe& stripe,
                                             const Vec& position, f32 s, f32 t) {
    NativeStripe::Side side;
    Vec& view = side.view;
    MTXMultVec(work->mPosCamMtx, &position, &view);
    f32 texS = s, texT = t;
    if (stripe.projected) {
        const f32 (*m)[4] = stripe.prj;
        const f32 q = m[2][0] * view.x + m[2][1] * view.y + m[2][2] * view.z + m[2][3];
        if (q > 1.0e-6f || q < -1.0e-6f) {
            texS = (m[0][0] * view.x + m[0][1] * view.y + m[0][2] * view.z + m[0][3]) / q;
            texT = (m[1][0] * view.x + m[1][1] * view.y + m[1][2] * view.z + m[1][3]) / q;
        } else {
            texS = texT = 0.0f;
        }
    } else {
        const f32 (*m)[4] = jpanative::emitterTexMatrix();
        if (m != nullptr) {
            texS = m[0][0] * s + m[0][1] * t + m[0][3];
            texT = m[1][0] * s + m[1][1] * t + m[1][3];
        }
    }
    side.coord = {texS, texT, s, t};
    return side;
}

static void native_stripe_begin(JPAEmitterWorkData* work, NativeStripe& stripe) {
    stripe.faint = jpanative::prm().a <= jpanative::faintAlpha();
    stripe.projected = work->mPrjType != 0;
    if (stripe.projected) {
        JPANativePrjTexMtx(work, stripe.prj);
    }
    stripe.havePrevious = false;
    jpanative::open(true);
}

// One pair of the strip (world space): two triangles with the previous pair.
static void native_stripe_pair(JPAEmitterWorkData* work, NativeStripe& stripe, const Vec& left, const Vec& right,
                               f32 coord) {
    if (stripe.faint) {
        return;
    }
    const NativeStripe::Side l = native_stripe_side(work, stripe, left, 0.0f, coord);
    const NativeStripe::Side r = native_stripe_side(work, stripe, right, 1.0f, coord);
    if (stripe.havePrevious) {
        const NativeStripe::Side* const corners[6] = {&stripe.previous[0], &stripe.previous[1], &l,
                                                      &l,                  &stripe.previous[1], &r};
        if (stripe.projected) {
            for (const auto* c : corners) {
                jpanative::vertex(c->view, GXColor{}, false, c->coord.s, c->coord.t, c->coord.rawS, c->coord.rawT, stripe.prj);
            }
            jpanative::particleDone();
        } else {
            const GXColor color = jpanative::prm();
            jpanative::Point* const points = jpanative::room();
            jpanative::Coord* const coords = jpanative::coordRoom();
            for (unsigned i = 0; i < 6; i++) {
                points[i] = {corners[i]->view, color};
                coords[i] = corners[i]->coord;
            }
            jpanative::particle(6);
        }
    }
    stripe.previous[0] = l;
    stripe.previous[1] = r;
    stripe.havePrevious = true;
}
#endif

#if defined(DUSK_TARGET_3DS)
// The particle's centre in view space: the native batch's cull test has it.
static inline void native_centre(const JPAEmitterWorkData* work, const JPABaseParticle* ptcl,
                                 const ParticleDrawCtx* ctx, Vec* out) {
    if (ctx->placed == ptcl) {
        *out = ctx->centre;
    } else {
        MTXMultVec(work->mPosCamMtx, &ptcl->mPosition, out);
    }
}
#endif

void JPADrawBillboard(JPAEmitterWorkData* work, JPABaseParticle* ptcl JPA_DRAW_CTX_PARAM) {
    if (ptcl->checkStatus(JPAPtclStts_Invisible)) {
        return;
    }

#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    JGeometry::TVec3<f32> pos;
    {
#if defined(DUSK_TARGET_3DS)
        native_centre(work, ptcl, ctx, &pos);
#else
        MTXMultVec(work->mPosCamMtx, &ptcl->mPosition, &pos);
#endif
    }
#if defined(DUSK_PICA_GAME_DRAW)
    if (ctx->direct) {
        native_facing_quad(work, ctx, pos, work->mGlobalPtclScl.x * ptcl->mParticleScaleX, 0.0f, 0.0f,
                           work->mGlobalPtclScl.y * ptcl->mParticleScaleY);
        return;
    }
#endif
    Mtx posMtx;
    posMtx[0][0] = work->mGlobalPtclScl.x * ptcl->mParticleScaleX;
    posMtx[0][3] = pos.x;
    posMtx[1][1] = work->mGlobalPtclScl.y * ptcl->mParticleScaleY;
    posMtx[1][3] = pos.y;
    posMtx[2][2] = 1.0f;
    posMtx[2][3] = pos.z;
    posMtx[0][1] = posMtx[0][2] = posMtx[1][0] = posMtx[1][2] = posMtx[2][0] = posMtx[2][1] = 0.0f;
#if TARGET_PC
    submit_particle_quad(work, ctx, posMtx, jpa_dl, sizeof(jpa_dl));
#else
    GXLoadPosMtxImm(posMtx, GX_PNMTX0);
    p_prj[work->mPrjType](work, posMtx);
    GXCallDisplayList(jpa_dl, sizeof(jpa_dl));
#endif
}

void JPADrawRotBillboard(JPAEmitterWorkData* work, JPABaseParticle* ptcl JPA_DRAW_CTX_PARAM) {
    if (ptcl->checkStatus(JPAPtclStts_Invisible)) {
        return;
    }

#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    if (work->mpRes->getUsrIdx() == 0x89d7) {
        int a = 0;
    }

    JGeometry::TVec3<f32> pos;
    f32 sinRot, cosRot;
    {
#if defined(DUSK_TARGET_3DS)
        native_centre(work, ptcl, ctx, &pos);
#else
        MTXMultVec(work->mPosCamMtx, &ptcl->mPosition, &pos);
#endif
        sinRot = JMASSin(ptcl->mRotateAngle);
        cosRot = JMASCos(ptcl->mRotateAngle);
    }
    f32 particleX = work->mGlobalPtclScl.x * ptcl->mParticleScaleX;
    f32 particleY = work->mGlobalPtclScl.y * ptcl->mParticleScaleY;
#if defined(DUSK_PICA_GAME_DRAW)
    if (ctx->direct) {
        native_facing_quad(work, ctx, pos, cosRot * particleX, -sinRot * particleY, sinRot * particleX,
                           cosRot * particleY);
        return;
    }
#endif
    Mtx posMtx;
    posMtx[0][0] = cosRot * particleX;
    posMtx[0][1] = -sinRot * particleY;
    posMtx[0][3] = pos.x;
    posMtx[1][0] = sinRot * particleX;
    posMtx[1][1] = cosRot * particleY;
    posMtx[1][3] = pos.y;
    posMtx[2][2] = 1.0f;
    posMtx[2][3] = pos.z;
    posMtx[0][2] = posMtx[1][2] = posMtx[2][0] = posMtx[2][1] = 0.0f;
#if TARGET_PC
    submit_particle_quad(work, ctx, posMtx, jpa_dl, sizeof(jpa_dl));
#else
    GXLoadPosMtxImm(posMtx, GX_PNMTX0);
    p_prj[work->mPrjType](work, posMtx);
    GXCallDisplayList(jpa_dl, sizeof(jpa_dl));
#endif
}

void JPADrawYBillboard(JPAEmitterWorkData* work, JPABaseParticle* param_1 JPA_DRAW_CTX_PARAM) {
    if (param_1->checkStatus(JPAPtclStts_Invisible)) {
        return;
    }

#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    JGeometry::TVec3<f32> local_48;
#if defined(DUSK_TARGET_3DS)
    native_centre(work, param_1, ctx, &local_48);
#else
    MTXMultVec(work->mPosCamMtx, &param_1->mPosition, &local_48);
#endif
    Mtx local_38;
    f32 particleX = work->mGlobalPtclScl.x * param_1->mParticleScaleX;
    f32 particleY = work->mGlobalPtclScl.y * param_1->mParticleScaleY;
    local_38[0][0] = particleX;
    local_38[0][3] = local_48.x;
    local_38[1][1] = work->mYBBCamMtx[1][1] * particleY;
    local_38[1][2] = work->mYBBCamMtx[1][2];
    local_38[1][3] = local_48.y;
    local_38[2][1] = work->mYBBCamMtx[2][1] * particleY;
    local_38[2][2] = work->mYBBCamMtx[2][2];
    local_38[2][3] = local_48.z;
    local_38[0][1] = local_38[0][2] = local_38[1][0] = local_38[2][0] = 0.0f;
#if TARGET_PC
    submit_particle_quad(work, ctx, local_38, jpa_dl, sizeof(jpa_dl));
#else
    GXLoadPosMtxImm(local_38, GX_PNMTX0);
    p_prj[work->mPrjType](work, local_38);
    GXCallDisplayList(jpa_dl, sizeof(jpa_dl));
#endif
}

void JPADrawRotYBillboard(JPAEmitterWorkData* work, JPABaseParticle* param_1 JPA_DRAW_CTX_PARAM) {
    if (param_1->checkStatus(JPAPtclStts_Invisible)) {
        return;
    }

#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    JGeometry::TVec3<f32> local_48;
#if defined(DUSK_TARGET_3DS)
    native_centre(work, param_1, ctx, &local_48);
#else
    MTXMultVec(work->mPosCamMtx, &param_1->mPosition, &local_48);
#endif
    f32 sinRot = JMASSin(param_1->mRotateAngle);
    f32 cosRot = JMASCos(param_1->mRotateAngle);
    Mtx local_38;
    f32 particleX = work->mGlobalPtclScl.x * param_1->mParticleScaleX;
    f32 particleY = work->mGlobalPtclScl.y * param_1->mParticleScaleY;
    f32 local_98 = (float)(sinRot * particleX);
    f32 local_94 = (float)(cosRot * particleY);
    f32 local_90 = work->mYBBCamMtx[1][1];
    f32 fVar1 = work->mYBBCamMtx[2][1];
    local_38[0][0] = (float)(cosRot * particleX);
    local_38[0][1] = (float)(-sinRot * particleY);
    local_38[0][2] = 0.0f;
    local_38[0][3] = local_48.x;
    local_38[1][0] = local_98 * local_90;
    local_38[1][1] = local_94 * local_90;
    local_38[1][2] = -fVar1;
    local_38[1][3] = local_48.y;
    local_38[2][0] = local_98 * fVar1;
    local_38[2][1] = local_94 * fVar1;
    local_38[2][2] = local_90;
    local_38[2][3] = local_48.z;
#if TARGET_PC
    submit_particle_quad(work, ctx, local_38, jpa_dl, sizeof(jpa_dl));
#else
    GXLoadPosMtxImm(local_38, GX_PNMTX0);
    p_prj[work->mPrjType](work, local_38);
    GXCallDisplayList(jpa_dl, sizeof(jpa_dl));
#endif
}

void dirTypeVel(JPAEmitterWorkData const* work, JPABaseParticle const* param_1,
                    JGeometry::TVec3<f32>* param_2) {
    param_1->getVelVec(param_2);
}

void dirTypePos(JPAEmitterWorkData const* work, JPABaseParticle const* param_1,
                    JGeometry::TVec3<f32>* param_2) {
    param_1->getLocalPosition(param_2);
}

void dirTypePosInv(JPAEmitterWorkData const* work, JPABaseParticle const* param_1,
                    JGeometry::TVec3<f32>* param_2) {
    param_1->getLocalPosition(param_2);
    param_2->negate();
}

void dirTypeEmtrDir(JPAEmitterWorkData const* work, JPABaseParticle const* param_1,
                    JGeometry::TVec3<f32>* param_2) {
    param_2->set(DUSK_DESKTOP_ORIGINAL(dusk::interp::particle::emitter_direction(work->mpEmtr, work->mGlobalEmtrDir), work->mGlobalEmtrDir));
}

void dirTypePrevPtcl(JPAEmitterWorkData const* work, JPABaseParticle const* param_1,
                    JGeometry::TVec3<f32>* param_2) {
    JGeometry::TVec3<f32> aTStack_24;
    param_1->getGlobalPosition(&aTStack_24);

    if (work->mpCurNode->getPrev() != work->mpAlivePtcl->getEnd()) {
#if TARGET_PC && !defined(DUSK_TARGET_3DS)
        param_2->set(dusk::interp::particle::position(work->mpCurNode->getPrev()->getObject()));
#else
        work->mpCurNode->getPrev()->getObject()->getGlobalPosition(param_2);
#endif
    } else {
        work->mpEmtr->calcEmitterGlobalPosition(param_2);
        DUSK_DESKTOP_ONLY(param_2->set(dusk::interp::particle::emitter_position(work->mpEmtr, *param_2)));
    }
    param_2->sub(aTStack_24);
}

static void rotTypeY(f32 param_0, f32 param_1, Mtx& param_2) {
    param_2[0][0] = param_1;
    param_2[0][1] = 0.0f;
    param_2[0][2] = -param_0;
    param_2[0][3] = 0.0f;
    param_2[1][0] = 0.0f;
    param_2[1][1] = 1.0f;
    param_2[1][2] = 0.0f;
    param_2[1][3] = 0.0f;
    param_2[2][0] = param_0;
    param_2[2][1] = 0.0f;
    param_2[2][2] = param_1;
    param_2[2][3] = 0.0f;
}

static void rotTypeX(f32 param_0, f32 param_1, Mtx& param_2) {
    param_2[0][0] = 1.0f;
    param_2[0][1] = 0.0f;
    param_2[0][2] = 0.0f;
    param_2[0][3] = 0.0f;
    param_2[1][0] = 0.0f;
    param_2[1][1] = param_1;
    param_2[1][2] = -param_0;
    param_2[1][3] = 0.0f;
    param_2[2][0] = 0.0f;
    param_2[2][1] = param_0;
    param_2[2][2] = param_1;
    param_2[2][3] = 0.0f;
}

static void rotTypeZ(f32 param_0, f32 param_1, Mtx& param_2) {
    param_2[0][0] = param_1;
    param_2[0][1] = -param_0;
    param_2[0][2] = 0.0f;
    param_2[0][3] = 0.0f;
    param_2[1][0] = param_0;
    param_2[1][1] = param_1;
    param_2[1][2] = 0.0f;
    param_2[1][3] = 0.0f;
    param_2[2][0] = 0.0f;
    param_2[2][1] = 0.0f;
    param_2[2][2] = 1.0f;
    param_2[2][3] = 0.0f;
}

static void rotTypeXYZ(f32 param_0, f32 param_1, Mtx& param_2) {
    f32 f31 = 0.33333298563957214f * (1.0f - param_1);
    f32 f30 = 0.57735f * param_0;
    f32 f29 = f31 + f30;
    f30 = f31 - f30;
    f31 += param_1;
    param_2[0][0] = f31;
    param_2[0][1] = f30;
    param_2[0][2] = f29;
    param_2[0][3] = 0.0f;
    param_2[1][0] = f29;
    param_2[1][1] = f31;
    param_2[1][2] = f30;
    param_2[1][3] = 0.0f;
    param_2[2][0] = f30;
    param_2[2][1] = f29;
    param_2[2][2] = f31;
    param_2[2][3] = 0.0f;
}

static void basePlaneTypeXY(MtxP param_0, f32 param_1, f32 param_2) {
    param_0[0][0] *= param_1;
    param_0[1][0] *= param_1;
    param_0[2][0] *= param_1;
    param_0[0][1] *= param_2;
    param_0[1][1] *= param_2;
    param_0[2][1] *= param_2;
}

static void basePlaneTypeXZ(MtxP param_0, f32 param_1, f32 param_2) {
    param_0[0][0] *= param_1;
    param_0[1][0] *= param_1;
    param_0[2][0] *= param_1;
    param_0[0][2] *= param_2;
    param_0[1][2] *= param_2;
    param_0[2][2] *= param_2;
}

static void basePlaneTypeX(MtxP param_0, f32 param_1, f32 param_2) {
    param_0[0][0] *= param_1;
    param_0[1][0] *= param_1;
    param_0[2][0] *= param_1;
    param_0[0][1] *= param_2;
    param_0[1][1] *= param_2;
    param_0[2][1] *= param_2;
    param_0[0][2] *= param_1;
    param_0[1][2] *= param_1;
    param_0[2][2] *= param_1;
}

typedef void (*dirTypeFunc)(JPAEmitterWorkData const*, JPABaseParticle const*,
                            JGeometry::TVec3<f32>*);
static dirTypeFunc p_direction[5] = {
    dirTypeVel, dirTypePos, dirTypePosInv,
    dirTypeEmtrDir, dirTypePrevPtcl,
};

typedef void (*rotTypeFunc)(f32, f32, Mtx&);
#pragma push
#pragma force_active on
static rotTypeFunc p_rot[5] = {
    rotTypeY,   rotTypeX, rotTypeZ,
    rotTypeXYZ, rotTypeY,
};
#pragma pop


typedef void (*planeFunc)(MtxP, f32, f32);

static planeFunc p_plane[3] = {
    basePlaneTypeXY,
    basePlaneTypeXZ,
    basePlaneTypeX,
};

static const u8* const p_dl[2] = {
    jpa_dl,
    jpa_dl_x,
};

void JPADrawDirection(JPAEmitterWorkData* work, JPABaseParticle* ptcl JPA_DRAW_CTX_PARAM) {
    if (ptcl->checkStatus(JPAPtclStts_Invisible)) {
        return;
    }

#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif

    Mtx posMtx;
    {
        JGeometry::TVec3<f32> axisY;
        JGeometry::TVec3<f32> axisZ;
        p_direction[work->mDirType](work, ptcl, &axisY);

        if (axisY.isZero()) {
            return;
        }

        axisY.normalize();
        axisZ.cross(ptcl->mBaseAxis, axisY);

        if (axisZ.isZero()) {
            return;
        }

        axisZ.normalize();
        ptcl->mBaseAxis.cross(axisY, axisZ);
        ptcl->mBaseAxis.normalize();
        f32 scaleX = work->mGlobalPtclScl.x * ptcl->mParticleScaleX;
        f32 scaleY = work->mGlobalPtclScl.y * ptcl->mParticleScaleY;
        posMtx[0][0] = ptcl->mBaseAxis.x;
        posMtx[0][1] = axisY.x;
        posMtx[0][2] = axisZ.x;
        posMtx[0][3] = ptcl->mPosition.x;
        posMtx[1][0] = ptcl->mBaseAxis.y;
        posMtx[1][1] = axisY.y;
        posMtx[1][2] = axisZ.y;
        posMtx[1][3] = ptcl->mPosition.y;
        posMtx[2][0] = ptcl->mBaseAxis.z;
        posMtx[2][1] = axisY.z;
        posMtx[2][2] = axisZ.z;
        posMtx[2][3] = ptcl->mPosition.z;
        p_plane[work->mPlaneType](posMtx, scaleX, scaleY);
    }

    MTXConcat(work->mPosCamMtx, posMtx, posMtx);
#if TARGET_PC
    submit_particle_quad(work, ctx, posMtx, p_dl[work->mDLType], sizeof(jpa_dl));
#else
    GXLoadPosMtxImm(posMtx, GX_PNMTX0);
    p_prj[work->mPrjType](work, posMtx);
    GXCallDisplayList(p_dl[work->mDLType], sizeof(jpa_dl));
#endif
}

void JPADrawRotDirection(JPAEmitterWorkData* work, JPABaseParticle* ptcl JPA_DRAW_CTX_PARAM) {
    if (ptcl->checkStatus(JPAPtclStts_Invisible)) {
        return;
    }

#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif

    Mtx mtx1;
    Mtx mtx2;
    {
        f32 sinRot = JMASSin(ptcl->mRotateAngle);
        f32 cosRot = JMASCos(ptcl->mRotateAngle);
        JGeometry::TVec3<f32> axisY;
        JGeometry::TVec3<f32> axisZ;
        p_direction[work->mDirType](work, ptcl, &axisY);

        if (axisY.isZero()) {
            return;
        }

        axisY.normalize();
        axisZ.cross(ptcl->mBaseAxis, axisY);

        if (axisZ.isZero()) {
            return;
        }

        axisZ.normalize();
        ptcl->mBaseAxis.cross(axisY, axisZ);
        ptcl->mBaseAxis.normalize();
        f32 scaleX = work->mGlobalPtclScl.x * ptcl->mParticleScaleX;
        f32 scaleY = work->mGlobalPtclScl.y * ptcl->mParticleScaleY;
        p_rot[work->mRotType](sinRot, cosRot, mtx1);
        p_plane[work->mPlaneType](mtx1, scaleX, scaleY);
        mtx2[0][0] = ptcl->mBaseAxis.x;
        mtx2[0][1] = axisY.x;
        mtx2[0][2] = axisZ.x;
        mtx2[0][3] = ptcl->mPosition.x;
        mtx2[1][0] = ptcl->mBaseAxis.y;
        mtx2[1][1] = axisY.y;
        mtx2[1][2] = axisZ.y;
        mtx2[1][3] = ptcl->mPosition.y;
        mtx2[2][0] = ptcl->mBaseAxis.z;
        mtx2[2][1] = axisY.z;
        mtx2[2][2] = axisZ.z;
        mtx2[2][3] = ptcl->mPosition.z;
        MTXConcat(mtx2, mtx1, mtx1);
    }
    MTXConcat(work->mPosCamMtx, mtx1, mtx2);
#if TARGET_PC
    submit_particle_quad(work, ctx, mtx2, p_dl[work->mDLType], sizeof(jpa_dl));
#else
    GXLoadPosMtxImm(mtx2, GX_PNMTX0);
    p_prj[work->mPrjType](work, mtx2);
    GXCallDisplayList(p_dl[work->mDLType], sizeof(jpa_dl));
#endif
}

void JPADrawDBillboard(JPAEmitterWorkData* param_0, JPABaseParticle* param_1 JPA_DRAW_CTX_PARAM) {
    if (param_1->checkStatus(JPAPtclStts_Invisible)) {
        return;
    }

#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif

    JGeometry::TVec3<f32> local_70;
    p_direction[param_0->mDirType](param_0, param_1, &local_70);
    JGeometry::TVec3<f32> aTStack_7c(param_0->mPosCamMtx[2][0], param_0->mPosCamMtx[2][1], param_0->mPosCamMtx[2][2]);
    local_70.cross(local_70, aTStack_7c);

    if (local_70.isZero()) {
        return;
    }

    local_70.normalize();
    MTXMultVecSR(param_0->mPosCamMtx, &local_70, &local_70);
    JGeometry::TVec3<f32> local_88;
#if defined(DUSK_TARGET_3DS)
    native_centre(param_0, param_1, ctx, &local_88);
#else
    MTXMultVec(param_0->mPosCamMtx, &param_1->mPosition, &local_88);
#endif
    f32 particleX = param_0->mGlobalPtclScl.x * param_1->mParticleScaleX;
    f32 particleY = param_0->mGlobalPtclScl.y * param_1->mParticleScaleY;
#if defined(DUSK_PICA_GAME_DRAW)
    if (ctx->direct) {
        native_facing_quad(param_0, ctx, local_88, local_70.x * particleX, -local_70.y * particleY,
                           local_70.y * particleX, local_70.x * particleY);
        return;
    }
#endif
    Mtx local_60;
    local_60[0][0] = local_70.x * particleX;
    local_60[0][1] = -local_70.y * particleY;
    local_60[0][3] = local_88.x;
    local_60[1][0] = local_70.y * particleX;
    local_60[1][1] = local_70.x * particleY;
    local_60[1][3] = local_88.y;
    local_60[2][2] = 1.0f;
    local_60[2][3] = local_88.z;
    local_60[0][2] = local_60[1][2] = local_60[2][0] = local_60[2][1] = 0.0f;
#if defined(DUSK_TARGET_3DS)
    submit_particle_quad(param_0, ctx, local_60, jpa_dl, sizeof(jpa_dl));
#else
    GXLoadPosMtxImm(local_60, 0);
    p_prj[param_0->mPrjType](param_0, local_60);
    GXCallDisplayList(jpa_dl, sizeof(jpa_dl));
#endif
}

#if defined(DUSK_TARGET_3DS)
// Native particle culling (JPAResource.cpp): the direction draw functions
// also carry each particle's base axis from one picture to the next (a
// parallel-transported frame around its direction). A particle the native
// path leaves out because it is off screen still takes that step, exactly as
// JPADrawDirection/JPADrawRotDirection take it, so its roll is the original's
// when it comes back into view.
bool JPANativeDrawKeepsBaseAxis(JPAResource::DrawParticleFunc func) {
    return func == JPADrawDirection || func == JPADrawRotDirection;
}

void JPANativeKeepBaseAxis(JPAEmitterWorkData* work, JPABaseParticle* ptcl) {
    if (ptcl->checkStatus(JPAPtclStts_Invisible)) {
        return;
    }
    JGeometry::TVec3<f32> axisY;
    JGeometry::TVec3<f32> axisZ;
    p_direction[work->mDirType](work, ptcl, &axisY);
    if (axisY.isZero()) {
        return;
    }
    axisY.normalize();
    axisZ.cross(ptcl->mBaseAxis, axisY);
    if (axisZ.isZero()) {
        return;
    }
    axisZ.normalize();
    ptcl->mBaseAxis.cross(axisY, axisZ);
    ptcl->mBaseAxis.normalize();
}
#endif

void JPADrawRotation(JPAEmitterWorkData* param_0, JPABaseParticle* param_1 JPA_DRAW_CTX_PARAM) {
    if (param_1->checkStatus(JPAPtclStts_Invisible)) {
        return;
    }

#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif

    f32 sinRot = JMASSin(param_1->mRotateAngle);
    f32 cosRot = JMASCos(param_1->mRotateAngle);
    f32 particleX = param_0->mGlobalPtclScl.x * param_1->mParticleScaleX;
    f32 particleY = param_0->mGlobalPtclScl.y * param_1->mParticleScaleY;
    Mtx auStack_88;
    p_rot[param_0->mRotType](sinRot, cosRot, auStack_88);
    p_plane[param_0->mPlaneType](auStack_88, particleX, particleY);
    auStack_88[0][3] = param_1->mPosition.x;
    auStack_88[1][3] = param_1->mPosition.y;
    auStack_88[2][3] = param_1->mPosition.z;
    MTXConcat(param_0->mPosCamMtx, auStack_88, auStack_88);
#if TARGET_PC
    submit_particle_quad(param_0, ctx, auStack_88, p_dl[param_0->mDLType], sizeof(jpa_dl));
#else
    GXLoadPosMtxImm(auStack_88, 0);
    p_prj[param_0->mPrjType](param_0, auStack_88);
    GXCallDisplayList(p_dl[param_0->mDLType], sizeof(jpa_dl));
#endif
}

void JPADrawPoint(JPAEmitterWorkData* work, JPABaseParticle* ptcl JPA_DRAW_CTX_PARAM) {
    if (ptcl->checkStatus(JPAPtclStts_Invisible)) {
        return;
    }

#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif

#if defined(DUSK_PICA_GAME_DRAW)
    native_draw_point(work, ptcl, ctx);
#else
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXBegin(GX_POINTS, GX_VTXFMT1, 1);
    GXPosition3f32(ptcl->mPosition.x, ptcl->mPosition.y, ptcl->mPosition.z);
    GXTexCoord2f32(0.0f, 0.0f);
    GXEnd();
    GXSetVtxDesc(GX_VA_POS, GX_INDEX8);
    GXSetVtxDesc(GX_VA_TEX0, GX_INDEX8);
#endif
}

void JPADrawLine(JPAEmitterWorkData* param_0, JPABaseParticle* param_1 JPA_DRAW_CTX_PARAM) {
    if (param_1->checkStatus(JPAPtclStts_Invisible)) {
        return;
    }

#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif

    JGeometry::TVec3<f32> local_1c(param_1->mPosition);
    JGeometry::TVec3<f32> local_28;
    param_1->getVelVec(&local_28);

    if (local_28.isZero()) {
        return;
    }

    local_28.setLength(param_0->mGlobalPtclScl.y * (25.0f * param_1->mParticleScaleY));
    local_28.sub(local_1c, local_28);
#if defined(DUSK_PICA_GAME_DRAW)
    native_draw_line(param_0, local_1c, local_28, ctx);
#else
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXBegin(GX_LINES, GX_VTXFMT1, 2);
    GXPosition3f32(local_1c.x, local_1c.y, local_1c.z);
    GXTexCoord2f32(0.0f, 0.0f);
    GXPosition3f32(local_28.x, local_28.y, local_28.z);
    GXTexCoord2f32(0.0f, 1.0f);
    GXEnd();
    GXSetVtxDesc(GX_VA_POS, GX_INDEX8);
    GXSetVtxDesc(GX_VA_TEX0, GX_INDEX8);
#endif
}

JPANode<JPABaseParticle>* getNext(JPANode<JPABaseParticle>* param_0) {
    return param_0->getNext();
}

JPANode<JPABaseParticle>* getPrev(JPANode<JPABaseParticle>* param_0) {
    return param_0->getPrev();
}

typedef JPANode<JPABaseParticle>* (*getNodeFunc)(JPANode<JPABaseParticle>*);

void JPADrawStripe(JPAEmitterWorkData* param_0) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif

    JPABaseShape* shape = param_0->mpRes->getBsp();
    u32 ptcl_num = param_0->mpAlivePtcl->getNum();
    if (ptcl_num < 2) {
        return;
    }

    f32 coord = 0.0f;
    f32 step = 1.0f / (ptcl_num - 1.0f);
    f32 dVar14 = (1.0f + param_0->mPivot.x) * (25.0f * param_0->mGlobalPtclScl.x);
    f32 dVar13 = (1.0f - param_0->mPivot.x) * (25.0f * param_0->mGlobalPtclScl.x);
    Mtx local_c8;
    f32 dVar11;
    f32 dVar12;
    JGeometry::TVec3<f32> local_ec;
    JGeometry::TVec3<f32> local_e0[2];
    JGeometry::TVec3<f32> local_f8;
    JGeometry::TVec3<f32> local_104;
    JPANode<JPABaseParticle>* startNode = NULL;
    getNodeFunc node_func = NULL;
    if (shape->isDrawFwdAhead()) {
        startNode = param_0->mpAlivePtcl->getLast();
        node_func = getPrev;
        coord = 1.0f;
        step = -step;
    } else {
        startNode = param_0->mpAlivePtcl->getFirst();
        node_func = getNext;
    }

#if defined(DUSK_PICA_GAME_DRAW)
    NativeStripe stripe;
    native_stripe_begin(param_0, stripe);
#else
    GXLoadPosMtxImm(param_0->mPosCamMtx, 0);
    p_prj[param_0->mPrjType](param_0, param_0->mPosCamMtx);
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT1, ptcl_num << 1);
#endif
    for (JPANode<JPABaseParticle>* node = startNode; node != param_0->mpAlivePtcl->getEnd();
                                                     node = node_func(node), coord += step) {
        param_0->mpCurNode = node;
        JPABaseParticle* particle = node->getObject();
#if TARGET_PC && !defined(DUSK_TARGET_3DS)
        JPABaseParticle scratch;
        float age;
        particle = dusk::interp::particle::present(particle, scratch, age);
#endif
        local_ec.set(particle->mPosition);
        dVar11 = JMASSin(particle->mRotateAngle);
        dVar12 = JMASCos(particle->mRotateAngle);
        local_e0[0].set(-particle->mParticleScaleX * dVar14, 0.0f, 0.0f);
        local_e0[0].set(local_e0[0].x * dVar12, 0.0f, local_e0[0].x * dVar11);
        local_e0[1].set(particle->mParticleScaleX * dVar13, 0.0f, 0.0f);
        local_e0[1].set(local_e0[1].x * dVar12, 0.0f, local_e0[1].x * dVar11);
        p_direction[param_0->mDirType](param_0, particle, &local_f8);
        if (local_f8.isZero()) {
            local_f8.set(0.0f, 1.0f, 0.0f);
        } else {
            local_f8.normalize();
        }
        local_104.cross(particle->mBaseAxis, local_f8);
        if (local_104.isZero()) {
            local_104.set(1.0f, 0.0f, 0.0f);
        } else {
            local_104.normalize();
        }
        particle->mBaseAxis.cross(local_f8, local_104);
        particle->mBaseAxis.normalize();

        local_c8[0][0] = local_104.x;
        local_c8[0][1] = local_f8.x;
        local_c8[0][2] = particle->mBaseAxis.x;
        local_c8[0][3] = 0.0f;
        local_c8[1][0] = local_104.y;
        local_c8[1][1] = local_f8.y;
        local_c8[1][2] = particle->mBaseAxis.y;
        local_c8[1][3] = 0.0f;
        local_c8[2][0] = local_104.z;
        local_c8[2][1] = local_f8.z;
        local_c8[2][2] = particle->mBaseAxis.z;
        local_c8[2][3] = 0.0f;
        MTXMultVecArraySR(local_c8, (Vec*)local_e0, (Vec*)local_e0, 2);
#if defined(DUSK_PICA_GAME_DRAW)
        {
            const Vec left = {local_e0[0].x + local_ec.x, local_e0[0].y + local_ec.y, local_e0[0].z + local_ec.z};
            const Vec right = {local_e0[1].x + local_ec.x, local_e0[1].y + local_ec.y, local_e0[1].z + local_ec.z};
            native_stripe_pair(param_0, stripe, left, right, coord);
        }
#else
        GXPosition3f32(local_e0[0].x + local_ec.x, local_e0[0].y + local_ec.y,
                       local_e0[0].z + local_ec.z);
        GXTexCoord2f32(0.0f, coord);
        GXPosition3f32(local_e0[1].x + local_ec.x, local_e0[1].y + local_ec.y,
                       local_e0[1].z + local_ec.z);
        GXTexCoord2f32(1.0f, coord);
#endif
    }
#if defined(DUSK_PICA_GAME_DRAW)
    jpanative::close();
#else
    GXEnd();
    GXSetVtxDesc(GX_VA_POS, GX_INDEX8);
    GXSetVtxDesc(GX_VA_TEX0, GX_INDEX8);
#endif
}

void JPADrawStripeX(JPAEmitterWorkData* param_0) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif

    JPABaseShape* shape = param_0->mpRes->getBsp();
    u32 ptcl_num = param_0->mpAlivePtcl->getNum();
    if (ptcl_num < 2) {
        return;
    }

    f32 start_coord = 0.0f;
    f32 coord = 0.0f;
    f32 step = 1.0f / (ptcl_num - 1.0f);
    f32 local_154 = (1.0f + param_0->mPivot.x) * (25.0f * param_0->mGlobalPtclScl.x);
    f32 local_158 = (1.0f - param_0->mPivot.x) * (25.0f * param_0->mGlobalPtclScl.x);
    f32 local_15c = (1.0f + param_0->mPivot.y) * (25.0f * param_0->mGlobalPtclScl.y);
    f32 local_160 = (1.0f - param_0->mPivot.y) * (25.0f * param_0->mGlobalPtclScl.y);
    Mtx local_90;
    f32 dVar11;
    f32 dVar12;
    JGeometry::TVec3<f32> local_b4;
    JGeometry::TVec3<f32> local_a8[2];
    JGeometry::TVec3<f32> local_c0;
    JGeometry::TVec3<f32> local_cc;
    JPANode<JPABaseParticle>* startNode = NULL;
    getNodeFunc node_func = NULL;
    if (shape->isDrawFwdAhead()) {
        startNode = param_0->mpAlivePtcl->getLast();
        node_func = getPrev;
        start_coord = coord = 1.0f;
        step = -step;
    } else {
        startNode = param_0->mpAlivePtcl->getFirst();
        node_func = getNext;
    }

#if defined(DUSK_PICA_GAME_DRAW)
    NativeStripe stripe;
    native_stripe_begin(param_0, stripe);
#else
    GXLoadPosMtxImm(param_0->mPosCamMtx, 0);
    p_prj[param_0->mPrjType](param_0, param_0->mPosCamMtx);
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT1, ptcl_num << 1);
#endif
    for (JPANode<JPABaseParticle>* node = startNode; node != param_0->mpAlivePtcl->getEnd();
                                                     node = node_func(node), coord += step) {
        param_0->mpCurNode = node;
        JPABaseParticle* particle = node->getObject();
#if TARGET_PC && !defined(DUSK_TARGET_3DS)
        JPABaseParticle scratch;
        float age;
        particle = dusk::interp::particle::present(particle, scratch, age);
#endif
        local_b4.set(particle->mPosition);
        dVar11 = JMASSin(particle->mRotateAngle);
        dVar12 = JMASCos(particle->mRotateAngle);
        local_a8[0].set(-particle->mParticleScaleX * local_154, 0.0f, 0.0f);
        local_a8[0].set(local_a8[0].x * dVar12, 0.0f, local_a8[0].x * dVar11);
        local_a8[1].set(particle->mParticleScaleX * local_158, 0.0f, 0.0f);
        local_a8[1].set(local_a8[1].x * dVar12, 0.0f, local_a8[1].x * dVar11);
        p_direction[param_0->mDirType](param_0, particle, &local_c0);
        if (local_c0.isZero()) {
            local_c0.set(0.0f, 1.0f, 0.0f);
        } else {
            local_c0.normalize();
        }
        local_cc.cross(particle->mBaseAxis, local_c0);
        if (local_cc.isZero()) {
            local_cc.set(1.0f, 0.0f, 0.0f);
        } else {
            local_cc.normalize();
        }
        particle->mBaseAxis.cross(local_c0, local_cc);
        particle->mBaseAxis.normalize();

        local_90[0][0] = local_cc.x;
        local_90[0][1] = local_c0.x;
        local_90[0][2] = particle->mBaseAxis.x;
        local_90[0][3] = 0.0f;
        local_90[1][0] = local_cc.y;
        local_90[1][1] = local_c0.y;
        local_90[1][2] = particle->mBaseAxis.y;
        local_90[1][3] = 0.0f;
        local_90[2][0] = local_cc.z;
        local_90[2][1] = local_c0.z;
        local_90[2][2] = particle->mBaseAxis.z;
        local_90[2][3] = 0.0f;
        MTXMultVecArraySR(local_90, (Vec*)local_a8, (Vec*)local_a8, 2);
#if defined(DUSK_PICA_GAME_DRAW)
        {
            const Vec left = {local_a8[0].x + local_b4.x, local_a8[0].y + local_b4.y, local_a8[0].z + local_b4.z};
            const Vec right = {local_a8[1].x + local_b4.x, local_a8[1].y + local_b4.y, local_a8[1].z + local_b4.z};
            native_stripe_pair(param_0, stripe, left, right, coord);
        }
#else
        GXPosition3f32(local_a8[0].x + local_b4.x, local_a8[0].y + local_b4.y,
                       local_a8[0].z + local_b4.z);
        GXTexCoord2f32(0.0f, coord);
        GXPosition3f32(local_a8[1].x + local_b4.x, local_a8[1].y + local_b4.y,
                       local_a8[1].z + local_b4.z);
        GXTexCoord2f32(1.0f, coord);
#endif
    }
#if defined(DUSK_PICA_GAME_DRAW)
    // The second strip, crossing the first.
    coord = start_coord;
    stripe.havePrevious = false;
#else
    GXEnd();

    coord = start_coord;
    GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT1, ptcl_num << 1);
#endif
    for (JPANode<JPABaseParticle>* node = startNode; node != param_0->mpAlivePtcl->getEnd();
                                                     node = node_func(node), coord += step) {
        param_0->mpCurNode = node;
        JPABaseParticle* particle = node->getObject();
#if TARGET_PC && !defined(DUSK_TARGET_3DS)
        JPABaseParticle scratch;
        float age;
        particle = dusk::interp::particle::present(particle, scratch, age);
#endif
        local_b4.set(particle->mPosition);
        dVar11 = JMASCos(particle->mRotateAngle);
        dVar12 = -JMASSin(particle->mRotateAngle);
        local_a8[0].set(-particle->mParticleScaleY * local_15c, 0.0f, 0.0f);
        local_a8[0].set(local_a8[0].x * dVar12, 0.0f, local_a8[0].x * dVar11);
        local_a8[1].set(particle->mParticleScaleY * local_160, 0.0f, 0.0f);
        local_a8[1].set(local_a8[1].x * dVar12, 0.0f, local_a8[1].x * dVar11);
        p_direction[param_0->mDirType](param_0, particle, &local_c0);
        if (local_c0.isZero()) {
            local_c0.set(0.0f, 1.0f, 0.0f);
        } else {
            local_c0.normalize();
        }
        local_cc.cross(particle->mBaseAxis, local_c0);
        if (local_cc.isZero()) {
            local_cc.set(1.0f, 0.0f, 0.0f);
        } else {
            local_cc.normalize();
        }
        particle->mBaseAxis.cross(local_c0, local_cc);
        particle->mBaseAxis.normalize();

        local_90[0][0] = local_cc.x;
        local_90[0][1] = local_c0.x;
        local_90[0][2] = particle->mBaseAxis.x;
        local_90[0][3] = 0.0f;
        local_90[1][0] = local_cc.y;
        local_90[1][1] = local_c0.y;
        local_90[1][2] = particle->mBaseAxis.y;
        local_90[1][3] = 0.0f;
        local_90[2][0] = local_cc.z;
        local_90[2][1] = local_c0.z;
        local_90[2][2] = particle->mBaseAxis.z;
        local_90[2][3] = 0.0f;
        MTXMultVecArraySR(local_90, (Vec*)local_a8, (Vec*)local_a8, 2);
#if defined(DUSK_PICA_GAME_DRAW)
        {
            const Vec left = {local_a8[0].x + local_b4.x, local_a8[0].y + local_b4.y, local_a8[0].z + local_b4.z};
            const Vec right = {local_a8[1].x + local_b4.x, local_a8[1].y + local_b4.y, local_a8[1].z + local_b4.z};
            native_stripe_pair(param_0, stripe, left, right, coord);
        }
#else
        GXPosition3f32(local_a8[0].x + local_b4.x, local_a8[0].y + local_b4.y,
                       local_a8[0].z + local_b4.z);
        GXTexCoord2f32(0.0f, coord);
        GXPosition3f32(local_a8[1].x + local_b4.x, local_a8[1].y + local_b4.y,
                       local_a8[1].z + local_b4.z);
        GXTexCoord2f32(1.0f, coord);
#endif
    }
#if defined(DUSK_PICA_GAME_DRAW)
    jpanative::close();
#else
    GXEnd();
    GXSetVtxDesc(GX_VA_POS, GX_INDEX8);
    GXSetVtxDesc(GX_VA_TEX0, GX_INDEX8);
#endif
}

void JPADrawEmitterCallBackB(JPAEmitterWorkData* work) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif

    JPABaseEmitter* emtr = work->mpEmtr;
    if (emtr->mpEmtrCallBack == NULL) {
        return;
    }

    emtr->mpEmtrCallBack->draw(emtr);
}

void JPADrawParticleCallBack(JPAEmitterWorkData* work, JPABaseParticle* ptcl JPA_DRAW_CTX_PARAM) {
    JPABaseEmitter* emtr = work->mpEmtr;
    if (emtr->mpPtclCallBack == NULL) {
        return;
    }

#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
#if defined(DUSK_PICA_GAME_DRAW)
    if (emtr->mpPtclCallBack->drawsParticle()) {
        // A callback that draws (d_particle's lit fans) reads this
        // particle's state from the capture, as the original's callback
        // reads the GX registers the particle's draw functions just set,
        // and draws after what the batch holds so far. The batch keeps the
        // per-particle state in `ctx` and binds it only before the quad;
        // here it is bound before the callback: the colours (TEV registers
        // 0 and 1), the animation frame's texture (JPALoadTexAnm) and the
        // particle's texture matrix (JPALoadCalcTexCrdMtxAnm into TEXMTX0,
        // read through the shape's texgen).
        jpanative::flush();
        bool matrixSwapped = false;
        bool hadMatrix = false;
        Mtx saved;
        if (ctx->batch) {
            if (ctx->useClr0) {
                jpanative::setPrm(ctx->clr0);
            }
            if (ctx->useClr1) {
                jpanative::setEnv(ctx->clr1);
            }
            const JPAResource::BatchInfo& info = ctx->child ? work->mpRes->mChildBatchInfo : work->mpRes->mBatchInfo;
            if (!ctx->child && info.hasPtclTex) {
                work->mpResMgr->load(work->mpRes->getTexIdx(ctx->texIdx), GX_TEXMAP0);
            }
            if (ctx->useTexMtx && !ctx->prj) {
                const f32 (*current)[4] = jpanative::emitterTexMatrix();
                hadMatrix = current != nullptr;
                if (hadMatrix) {
                    MTXCopy(current, saved);
                }
                jpanative::setEmitterTexMatrix(ctx->texMtx);
                matrixSwapped = true;
            }
        }
        emtr->mpPtclCallBack->draw(emtr, ptcl);
        if (matrixSwapped) {
            jpanative::setEmitterTexMatrix(hadMatrix ? saved : nullptr);
        }
        return;
    }
#endif
    emtr->mpPtclCallBack->draw(emtr, ptcl);
}

static void makeColorTable(GXColor** o_color_table, JPAClrAnmKeyData const* i_data, u8 param_2,
                           s16 i_size, JKRHeap* i_heap) {
    GXColor* p_clr_tbl = (GXColor*)JKRAllocFromHeap(i_heap, (i_size + 1) * 4, 4);
    JUT_ASSERT(1548, p_clr_tbl);
    f32 r_step, g_step, b_step, a_step;
    r_step = g_step = b_step = a_step = 0.0f;
    f32 r = i_data[0].color.r;
    f32 g = i_data[0].color.g;
    f32 b = i_data[0].color.b;
    f32 a = i_data[0].color.a;
    int j = 0;
    for (s16 i = 0; i < i_size + 1; i++) {
        if (i == i_data[j].index) {
            p_clr_tbl[i] = i_data[j].color;
            r = i_data[j].color.r;
            g = i_data[j].color.g;
            b = i_data[j].color.b;
            a = i_data[j].color.a;
            j++;
            if (j < param_2) {
                f32 base_step = 1.0f / (i_data[j].index - i_data[j - 1].index);
                r_step = base_step * ((f32)i_data[j].color.r - r);
                g_step = base_step * ((f32)i_data[j].color.g - g);
                b_step = base_step * ((f32)i_data[j].color.b - b);
                a_step = base_step * ((f32)i_data[j].color.a - a);
            } else {
                r_step = g_step = b_step = a_step = 0.0f;
            }
        } else {
            r += r_step;
            p_clr_tbl[i].r = r;
            g += g_step;
            p_clr_tbl[i].g = g;
            b += b_step;
            p_clr_tbl[i].b = b;
            a += a_step;
            p_clr_tbl[i].a = a;
        }
    }
    *o_color_table = p_clr_tbl;
}

DUSK_GAME_DATA GXBlendMode JPABaseShape::st_bm[3] = {
    GX_BM_NONE,
    GX_BM_BLEND,
    GX_BM_LOGIC,
};

DUSK_GAME_DATA GXBlendFactor JPABaseShape::st_bf[10] = {
    GX_BL_ZERO,      GX_BL_ONE,           GX_BL_SRCCLR, GX_BL_INVSRCCLR,
    GX_BL_DSTCLR, GX_BL_INVDSTCLR, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA,
    GX_BL_DSTALPHA, GX_BL_INVDSTALPHA,
};

DUSK_GAME_DATA GXLogicOp JPABaseShape::st_lo[16] = {
    GX_LO_CLEAR,   GX_LO_SET,     GX_LO_COPY,   GX_LO_INVCOPY, GX_LO_NOOP, GX_LO_INV,
    GX_LO_AND,     GX_LO_NAND,    GX_LO_OR,     GX_LO_NOR,      GX_LO_XOR,  GX_LO_EQUIV,
    GX_LO_REVAND, GX_LO_INVAND, GX_LO_REVOR, GX_LO_INVOR,
};

DUSK_GAME_DATA GXCompare JPABaseShape::st_c[8] = {
    GX_NEVER, GX_LESS, GX_LEQUAL, GX_EQUAL, GX_NEQUAL, GX_GEQUAL, GX_GREATER, GX_ALWAYS,
};

DUSK_GAME_DATA GXAlphaOp JPABaseShape::st_ao[4] = {
    GX_AOP_AND,
    GX_AOP_OR,
    GX_AOP_XOR,
    GX_AOP_XNOR,
};

DUSK_GAME_DATA GXTevColorArg JPABaseShape::st_ca[6][4] = {
    {
        GX_CC_ZERO,
        GX_CC_TEXC,
        GX_CC_ONE,
        GX_CC_ZERO,
    },
    {
        GX_CC_ZERO,
        GX_CC_C0,
        GX_CC_TEXC,
        GX_CC_ZERO,
    },
    {
        GX_CC_C0,
        GX_CC_ONE,
        GX_CC_TEXC,
        GX_CC_ZERO,
    },
    {
        GX_CC_C1,
        GX_CC_C0,
        GX_CC_TEXC,
        GX_CC_ZERO,
    },
    {
        GX_CC_ZERO,
        GX_CC_TEXC,
        GX_CC_C0,
        GX_CC_C1,
    },
    {
        GX_CC_ZERO,
        GX_CC_ZERO,
        GX_CC_ZERO,
        GX_CC_C0,
    },
};

DUSK_GAME_DATA GXTevAlphaArg JPABaseShape::st_aa[2][4] = {
    {
        GX_CA_ZERO,
        GX_CA_TEXA,
        GX_CA_A0,
        GX_CA_ZERO,
    },
    {
        GX_CA_ZERO,
        GX_CA_ZERO,
        GX_CA_ZERO,
        GX_CA_A0,
    },
};

JPABaseShape::JPABaseShape(u8 const* pData, JKRHeap* pHeap) {
    pBsd = (const JPABaseShapeData*)pData;

    if (isTexCrdAnm()) {
        mpTexCrdMtxAnmTbl = (const void*)(pData + sizeof(JPABaseShapeData));
    } else {
        mpTexCrdMtxAnmTbl = NULL;
    }

    if (isTexAnm()) {
        JUT_ASSERT(1698, pBsd->texAnmKeyNum != 0);
        u32 offs = sizeof(JPABaseShapeData);
        if (isTexCrdAnm()) {
            offs += 0x28;
        }
        mpTexIdxAnimTbl = (const u8*)(pData + offs);
    } else {
        mpTexIdxAnimTbl = NULL;
    }

    if (isPrmAnm()) {
        JUT_ASSERT(1707, pBsd->prmAnmKeyNum != 0);
        JPAClrAnmKeyData* anmKeyData = (JPAClrAnmKeyData*)(pData + pBsd->mClrPrmAnmOffset);
        makeColorTable(&mpPrmClrAnmTbl, anmKeyData,
                       pBsd->prmAnmKeyNum, pBsd->mClrAnmFrmMax, pHeap);
    } else {
        mpPrmClrAnmTbl = NULL;
    }

    if (isEnvAnm()) {
        JUT_ASSERT(1716, pBsd->envAnmKeyNum != 0);
        JPAClrAnmKeyData* anmKeyData = (JPAClrAnmKeyData*)(pData + pBsd->mClrEnvAnmOffset);
        makeColorTable(&mpEnvClrAnmTbl, anmKeyData,
                       pBsd->envAnmKeyNum, pBsd->mClrAnmFrmMax, pHeap);
    } else {
        mpEnvClrAnmTbl = NULL;
    }
}

void JPABaseShape::setGX(JPAEmitterWorkData* work) const {
#if defined(DUSK_PICA_GAME_DRAW)
    jpanative::setShape(*this);
    return;
#else
    JPAExtraShape* extraShape = work->mpRes->getEsp();
    const GXTevColorArg* colorArg = st_ca[(pBsd->mFlags >> 0x0F) & 0x07];
    const GXTevAlphaArg* alphaArg = st_aa[(pBsd->mFlags >> 0x12) & 0x01];
    GXSetBlendMode(st_bm[pBsd->mBlendModeCfg & 0x03], st_bf[(pBsd->mBlendModeCfg >> 2) & 0x0F], st_bf[(pBsd->mBlendModeCfg >> 6) & 0x0F], st_lo[(pBsd->mBlendModeCfg >> 10) & 0x0F]);
    GXSetZMode(pBsd->mZModeCfg & 0x01, st_c[(pBsd->mZModeCfg >> 1) & 0x07], (pBsd->mZModeCfg >> 4) & 0x01);
    GXSetAlphaCompare(st_c[pBsd->mAlphaCompareCfg & 0x07], pBsd->mAlphaRef0, st_ao[(pBsd->mAlphaCompareCfg >> 3) & 0x03], st_c[(pBsd->mAlphaCompareCfg >> 5) & 0x07], pBsd->mAlphaRef1);
    GXSetTevColorIn(GX_TEVSTAGE0, colorArg[0], colorArg[1], colorArg[2], colorArg[3]);
    GXSetTevAlphaIn(GX_TEVSTAGE0, alphaArg[0], alphaArg[1], alphaArg[2], alphaArg[3]);
    GXSetTevDirect(GX_TEVSTAGE0);
    GXSetTevDirect(GX_TEVSTAGE1);
    GXSetZCompLoc((pBsd->mZModeCfg >> 5) & 0x01);
#endif
}
