#include "JSystem/JSystem.h" // IWYU pragma: keep

#include "JSystem/JParticle/JPAExTexShape.h"
#include "JSystem/JParticle/JPAResourceManager.h"
#include "JSystem/JParticle/JPAEmitter.h"
#include <gx.h>
#if defined(DUSK_PICA_GAME_DRAW)
#include "JSystem/JParticle/JPANative.h"
#endif

void JPALoadExTex(JPAEmitterWorkData* work) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif

    JPAExTexShape* ets = work->mpRes->getEts();
#if defined(DUSK_PICA_GAME_DRAW)
    // The mask reads the particle's own coordinates (the batch passes them);
    // the indirect map is not drawn (see JPAResource.cpp, native_batch_begin).
    if (ets->isUseSecTex()) {
        work->mpResMgr->load(work->mpRes->getTexIdx(ets->getSecTexIdx()), GX_TEXMAP3);
    }
#else

    GXTexCoordID secTexCoordID = GX_TEXCOORD1;
    if (ets->isUseIndirect()) {
        GXSetTexCoordGen(secTexCoordID, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
        work->mpResMgr->load(work->mpRes->getTexIdx(ets->getIndTexIdx()), GX_TEXMAP2);
        secTexCoordID = GX_TEXCOORD2;
    }

    if (ets->isUseSecTex()) {
        GXSetTexCoordGen(secTexCoordID, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
        work->mpResMgr->load(work->mpRes->getTexIdx(ets->getSecTexIdx()), GX_TEXMAP3);
    }
#endif
}

JPAExTexShape::JPAExTexShape(u8 const* data) {
    mpData = (const JPAExTexShapeData*)data;
}
