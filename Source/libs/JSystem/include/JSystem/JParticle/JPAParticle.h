#ifndef JPAPARTICLE_H
#define JPAPARTICLE_H

#include <gx.h>
#include "JSystem/JGeometry.h"

class JKRHeap;
class JPABaseEmitter;
class JPABaseParticle;
class JPAEmitterCallBack;
class JPAEmitterManager;
class JPAParticleCallBack;
class JPAResourceManager;
struct JPAEmitterWorkData;

/**
 * @ingroup jsystem-jparticle
 * 
 */
class JPABaseParticle {
public:
    ~JPABaseParticle() {}
    void init_p(JPAEmitterWorkData*);
    void init_c(JPAEmitterWorkData*, JPABaseParticle*);
    bool calc_p(JPAEmitterWorkData*);
    bool calc_c(JPAEmitterWorkData*);
    bool canCreateChild(JPAEmitterWorkData*);
    f32 getWidth(JPABaseEmitter const*) const;
    f32 getHeight(JPABaseEmitter const*) const;
    int getAge() const { return mAge; }
    void setOffsetPosition(const JGeometry::TVec3<f32>& pos) { mOffsetPosition.set(pos); }
    void setOffsetPosition(f32 x, f32 y, f32 z) { mOffsetPosition.set(x, y, z); }
    void getOffsetPosition(JGeometry::TVec3<f32>& pos) { pos.set(mOffsetPosition); }
    void getOffsetPosition(JGeometry::TVec3<f32>* pos) const { pos->set(mOffsetPosition); }
    u16 getRotateAngle() const { return mRotateAngle; }
    void getGlobalPosition(JGeometry::TVec3<f32>* pos) const { pos->set(mPosition); }
    f32 getParticleScaleX() const { return mParticleScaleX; }
    f32 getParticleScaleY() const { return mParticleScaleY; }
    void setStatus(u32 flag) { mStatus |= flag; }
    u32 checkStatus(u32 flag) const { return mStatus & flag; }
    void initStatus(u32 status) { mStatus = status; }
    void setInvisibleParticleFlag() { setStatus(8); }
    void setDeleteParticleFlag() { setStatus(2); }
    void getVelVec(JGeometry::TVec3<f32>* vec) const { vec->set(mVelocity); }
    void getLocalPosition(JGeometry::TVec3<f32>* vec) const { vec->set(mLocalPosition); }
    void getBaseAxis(JGeometry::TVec3<f32>& vec) const { vec.set(mBaseAxis); }
    void getBaseAxis(JGeometry::TVec3<f32>* vec) const { vec->set(mBaseAxis); }

public:
#if defined(DUSK_TARGET_3DS)
    // In the order they are read, a cache line of 32 bytes each: every node of
    // the pool starts one, with its two links (JPAEmitterManager). A particle
    // off screen is told by its first line, and its base axis takes its step
    // in the second; the third holds the rest of most draw functions.
    JGeometry::TVec3<f32> mPosition;
    f32 mParticleScaleX;
    f32 mParticleScaleY;
    u32 mStatus;

    JGeometry::TVec3<f32> mVelocity;
    JGeometry::TVec3<f32> mBaseAxis;
    f32 mScaleOut;
    f32 mTime;

    GXColor mPrmClr;
    GXColor mEnvClr;
    u16 mRotateAngle;
    s16 mRotateSpeed;
    s16 mAge;
    s16 mLifeTime;
    u8 mTexAnmIdx;
    u8 mAnmRandom;
    u8 mPrmColorAlphaAnm;
    u8 mTwin; // jpanative::Twin (JPANative.h): the drawing's, no part of the simulation
    f32 mAlphaWaveRandom;
    f32 mMoment;
    f32 mDrag;

    JGeometry::TVec3<f32> mLocalPosition;
    JGeometry::TVec3<f32> mOffsetPosition;
    JGeometry::TVec3<f32> mVelType1;
    JGeometry::TVec3<f32> mVelType0;
    JGeometry::TVec3<f32> mVelType2;
    u32 field_0x78;
#else
    /* 0x00 */ JGeometry::TVec3<f32> mPosition;
    /* 0x0C */ JGeometry::TVec3<f32> mLocalPosition;
    /* 0x18 */ JGeometry::TVec3<f32> mOffsetPosition;
    /* 0x24 */ JGeometry::TVec3<f32> mVelocity;
    /* 0x30 */ JGeometry::TVec3<f32> mVelType1;
    /* 0x3C */ JGeometry::TVec3<f32> mVelType0;
    /* 0x48 */ JGeometry::TVec3<f32> mVelType2;
    /* 0x54 */ JGeometry::TVec3<f32> mBaseAxis;
    /* 0x60 */ f32 mParticleScaleX;
    /* 0x64 */ f32 mParticleScaleY;
    /* 0x68 */ f32 mScaleOut;
    /* 0x6C */ f32 mAlphaWaveRandom;
    /* 0x70 */ f32 mMoment;
    /* 0x74 */ f32 mDrag;
    /* 0x78 */ u32 field_0x78;
    /* 0x7C */ u32 mStatus;
    /* 0x80 */ s16 mAge;
    /* 0x82 */ s16 mLifeTime;
    /* 0x84 */ f32 mTime;
    /* 0x88 */ u16 mRotateAngle;
    /* 0x8A */ s16 mRotateSpeed;
    /* 0x8C */ GXColor mPrmClr;
    /* 0x90 */ GXColor mEnvClr;
    /* 0x94 */ u8 mTexAnmIdx;
    /* 0x95 */ u8 mAnmRandom;
    /* 0x96 */ u8 mPrmColorAlphaAnm;
#endif
};

/**
 * @ingroup jsystem-jparticle
 * 
 */
class JPAParticleCallBack {
public:
    virtual ~JPAParticleCallBack() = 0;
    virtual void execute(JPABaseEmitter*, JPABaseParticle*) {}
    virtual void draw(JPABaseEmitter*, JPABaseParticle*) {}
#if defined(DUSK_TARGET_3DS)
    // Native particle batch: false when draw() does nothing, so the emitter's
    // particles can share one draw. Unknown callbacks keep one draw each.
    virtual bool drawsParticle() const { return true; }
    // True when draw() only holds what it draws (jpanative::holdLeaf): the leaves of the emitters before
    // it need not go out first.
    virtual bool holdsDraws() const { return false; }
#endif
};

// not sure where this belongs
static inline u32 COLOR_MULTI(u32 a, u32 b) {
    return ((a * (b + 1)) * 0x10000) >> 24;
}

#endif /* JPAPARTICLE_H */
