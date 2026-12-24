#pragma once
// JParticle on the host for the programs that run the library itself (repeated_work_particles_test.cpp,
// repeated_work_particledraw_test.cpp): what it stands on, and random resource files.
#include "repeated_work.hpp"
#include "JSystem/JSystem.h"
#include "helpers/endian.h"
#include "JSystem/JKernel/JKRHeap.h"
#include "JSystem/JParticle/JPABaseShape.h"
#include "JSystem/JParticle/JPAChildShape.h"
#include "JSystem/JParticle/JPADynamicsBlock.h"
#include "JSystem/JParticle/JPAEmitter.h"
#include "JSystem/JParticle/JPAEmitterManager.h"
#include "JSystem/JParticle/JPAExTexShape.h"
#include "JSystem/JParticle/JPAExtraShape.h"
#include "JSystem/JParticle/JPAFieldBlock.h"
#include "JSystem/JParticle/JPAParticle.h"
#include "JSystem/JParticle/JPAResource.h"
#include "JSystem/JParticle/JPAResourceManager.h"
#include "JSystem/JParticle/JPATexture.h"

// ---- what the library stands on ----
namespace {
struct Block {
    void* at;
    std::size_t size;
};
std::vector<Block> heap;  // zeroed, given back after each world
void* zeroed(std::size_t size) {
    heap.push_back({std::calloc(1, size), size});
    return heap.back().at;
}
void giveBack() {
    for (const Block& block : heap) std::free(block.at);
    heap.clear();
}
}  // namespace
void* JKRHeap::alloc(u32 size, int, JKRHeap*) { return zeroed(size); }
void* operator new(std::size_t size, JKRHeapToken, JKRHeap*, int) noexcept { return zeroed(size); }
void JUTTexture::storeTIMG(const ResTIMG* image, u8) { mTexInfo = image; }
JUTTexture::~JUTTexture() {}
void OSReport(const char*, ...) {}

namespace {
// ---- random resources ----
struct Maker {
    Random& r;
    std::vector<u8> bytes;
    // What a draw reads and a calculation does not: several images, blends and alpha tests like the
    // disc's. exact: environment colours alike or far apart, so that none is taken for another.
    unsigned images = 1;
    bool looks = false, exact = false;
    f32 real(f32 low, f32 high) { return low + (high - low) * f32(r.below(1000)) / 1000.f; }
    bool one(unsigned n) { return r.below(n) == 0; }
    u32 flags(std::initializer_list<u32> bits) {
        u32 all = 0;
        for (u32 bit : bits) all |= one(2) ? bit : 0;
        return all;
    }
    GXColor color() { return {u8(r.below(256)), u8(r.below(256)), u8(r.below(256)), u8(r.below(256))}; }
    GXColor environment() {
        return exact ? GXColor{u8(20 + 100 * r.below(3)), u8(20 + 100 * r.below(3)), u8(20 + 100 * r.below(3)), 255} : color();
    }
    template <class T>
    static void set(JGeometry::TVec3<BE<T>>& to, T x, T y, T z) {
        to.x = x;
        to.y = y;
        to.z = z;
    }
    template <class T>
    void add(const T& data) {
        const u8* from = reinterpret_cast<const u8*>(&data);
        bytes.insert(bytes.end(), from, from + sizeof(T));
    }
    template <class T>
    T block(const char* magic, u32 more = 0) {
        T data{};
        std::memcpy(data.mMagic, magic, 4);
        data.mSize = u32(sizeof(T)) + more;
        return data;
    }

    void dynamics() {
        auto d = block<JPADynamicsBlockData>("BEM1");
        d.mFlags = flags({1, 4, 8, 16}) | r.below(7) << 8;
        set(d.mEmitterScl, real(0.5f, 2), real(0.5f, 2), real(0.5f, 2));
        set(d.mEmitterTrs, real(-9, 9), real(-9, 9), real(-9, 9));
        set(d.mEmitterDir, real(-1, 1), 1.f, real(-1, 1));
        d.mInitialVelOmni = one(3) ? 0.f : real(-3, 3);
        d.mInitialVelAxis = one(3) ? 0.f : real(-3, 3);
        d.mInitialVelRndm = one(3) ? 0.f : real(0, 3);
        d.mInitialVelDir = one(3) ? 0.f : real(0, 5);
        d.mSpread = real(0, 1);
        d.mInitialVelRatio = real(0, 1);
        d.mRate = real(0.2f, 3);
        d.mRateRndm = real(0, 1);
        d.mLifeTimeRndm = real(0, 0.9f);
        d.mVolumeSweep = real(0, 1);
        d.mVolumeMinRad = real(0, 1);
        d.mAirResist = real(0.8f, 1);
        d.mMoment = real(0, 1);
        set(d.mEmitterRot, s16(r.next()), s16(r.next()), s16(r.next()));
        d.mMaxFrame = s16(one(2) ? 0 : one(6) ? -1 : 5 + r.below(40));
        d.mStartFrame = s16(r.below(3));
        d.mLifeTime = s16(1 + r.below(30));
        d.mVolumeSize = u16(1 + r.below(100));
        d.mDivNumber = u16(2 + r.below(3));
        d.mRateStep = u8(r.below(4));
        add(d);
    }
    void colorKeys(unsigned keys, unsigned frames, int alpha = -1) {  // alpha: the environment's
        for (unsigned k = 0; k <= keys; k++) {  // one more, never reached: the table is read past its last key
            JPAClrAnmKeyData key{s16(k == keys ? 0x7fff : k * (frames / keys)), alpha >= 0 ? environment() : color()};
            if (alpha >= 0) key.color.a = u8(alpha);
            add(key);
        }
    }
    void shape() {
        const u32 bits = r.below(11) | r.below(looks ? 5 : 6) << 4 | r.below(5) << 7 | r.below(6) << 15 | flags({0x400, 0x40000}) |
                         (one(4) ? 0x1000 : 0) | (one(5) ? 0x4000 : 0) | (one(6) ? 0x100000 : 0) | (one(5) ? 0x1000000 : 0);
        const unsigned keys = 1 + r.below(3), frames = keys * (exact ? 1 : 1 + r.below(8)), textures = 2 + r.below(4);
        const u32 matrix = bits & 0x1000000 ? 0x28 : 0, table = matrix + 8, colors = (keys + 1) * sizeof(JPAClrAnmKeyData);
        auto b = block<JPABaseShapeData>("BSP1", (table + 2 * colors + 3) & ~3u);
        b.mFlags = bits;
        b.mClrPrmAnmOffset = s16(sizeof(b) + table);
        b.mClrEnvAnmOffset = s16(sizeof(b) + table + colors);
        b.mBaseSizeX = b.mBaseSizeY = real(1, 50);
        b.mTexFlg = u8((one(2) ? 1 : 0) | r.below(5) << 2);
        b.texAnmKeyNum = u8(textures);
        b.mClrFlg = u8(flags({2, 8}) | r.below(5) << 4);
        b.prmAnmKeyNum = b.envAnmKeyNum = u8(keys);
        b.mClrAnmFrmMax = s16(frames);
        b.mClrPrm = color();
        b.mClrEnv = environment();
        b.mAnmRndm = u8(r.next());
        b.mClrAnmRndmMask = u8(r.next());
        b.mTexAnmRndmMask = u8(r.next());
        if (looks) look(b);
        const std::size_t end = bytes.size() + u32(b.mSize);
        add(b);
        for (u32 at = 0; at < matrix; at += 4) add(BE<f32>(real(-1, 1)));
        for (unsigned k = 0; k < 8; k++) bytes.push_back(u8(looks ? r.below(images) : r.next()));
        colorKeys(keys, frames);
        // The alpha of an animated environment colour does not change, as in all 848 such shapes of
        // the disc: a child that takes its parent's colour is born with the alpha left in its node.
        colorKeys(keys, frames, b.mClrEnv.a);
        bytes.resize(end);
    }
    void look(JPABaseShapeData& b) {
        // Six in eight blend by the source's alpha: two of three of these add, the others cover.
        const u32 over = one(3) ? 7 : 1, all = 7;  // indices of JPABaseShape's tables
        b.mBlendModeCfg = u16(one(8) ? r.below(3) | r.below(10) << 2 | r.below(10) << 6 : 1 | 6 << 2 | over << 6);
        b.mAlphaCompareCfg = u8((one(3) ? 6 : all) | all << 5);
        b.mAlphaRef0 = u8(r.below(24));
        b.mZModeCfg = u8(1 | 2 << 1 | (one(8) ? 16 : 0));
        b.mTexIdx = u8(r.below(images));
        b.mFlags = b.mFlags | flags({0x200000, 0x400000, 0x2000000, 0x4000000});
        // Half take the colour formulas that read the environment's, and the image's alpha.
        if (one(2)) b.mFlags = (b.mFlags & ~0x78000u) | (3 + r.below(2)) << 15;
    }
    void mask() {
        auto e = block<JPAExTexShapeData>("ETX1");
        e.mFlags = 0x100;
        e.mSecTexIdx = s8(r.below(images));
        add(e);
    }
    void extra() {
        auto e = block<JPAExtraShapeData>("ESP1");
        e.mFlags = flags({1, 1, 2, 0x10000, 0x10000, 0x20000, 0x1000000}) | r.below(3) << 8 | r.below(3) << 10;
        for (BE<f32>* at = &e.mScaleInTiming; at <= &e.mScaleOutRandom; at++) *at = real(0, 1.5f);
        e.mScaleInTiming = one(4) ? 0.f : real(0, 0.5f);
        e.mScaleOutTiming = one(4) ? 1.f : real(0.5f, 1);
        e.mScaleAnmCycleX = s16(1 + r.below(9));
        e.mScaleAnmCycleY = s16(1 + r.below(9));
        for (BE<f32>* at = &e.mAlphaInTiming; at <= &e.mRotateDirection; at++) *at = real(0, 1);
        e.mAlphaInTiming = one(4) ? 0.f : real(0, 0.5f);
        e.mAlphaOutTiming = one(4) ? 1.f : real(0.5f, 1);
        e.mRotateAngle = real(-30000, 30000);
        e.mRotateSpeed = real(-3000, 3000);
        add(e);
    }
    void child() {
        auto c = block<JPAChildShapeData>("SSP1");
        c.mFlags = 2 | flags({0x10000, 0x20000, 0x40000, 0x200000, 0x400000, 0x800000, 0x1000000});
        c.mPosRndm = one(2) ? 0.f : real(0, 5);
        c.mBaseVel = real(0, 2);
        c.mBaseVelRndm = real(0, 1);
        c.mVelInfRate = real(0, 1);
        c.mGravity = real(0, 0.5f);
        c.mScaleX = c.mScaleY = real(0.5f, 2);
        c.mInheritScale = real(0, 1);
        c.mInheritAlpha = real(0, 1);
        c.mInheritRGB = real(0, 1);
        c.mPrmClr = color();
        c.mEnvClr = environment();
        c.mTiming = real(0, 0.8f);
        c.mLife = s16(1 + r.below(15));
        c.mRate = s16(r.below(3));
        c.mStep = u8(r.below(4));
        c.mRotSpeed = s16(r.next());
        add(c);
    }
    void field() {
        auto f = block<JPAFieldBlockData>("FLD1");
        const u32 simple[] = {0, 1, 5};  // half of them of the kinds one loop calculates, half of these without a fade
        const bool other = one(2);
        f.mFlags = (other ? r.below(9) : simple[r.below(3)]) | r.below(4) << 8 |
                   (other ? flags({2, 4, 8, 16, 32, 64}) : one(2) ? flags({2, 8, 16, 32, 64}) : flags({2})) << 16;
        set(f.mPos, real(-9, 9), real(-9, 9), real(1, 9));
        set(f.mDir, real(-1, 1), 1.f, real(-1, 1));
        f.mMag = real(-1, 1);
        f.mMagRndm = real(0, 1);
        f.mVal1 = real(1, 5);
        f.mEnTime = real(0, 0.2f);
        f.mFadeInTime = real(0.2f, 0.4f);
        f.mFadeOutTime = real(0.6f, 0.8f);
        f.mDisTime = real(0.8f, 1);
        f.mCycle = u8(r.below(4));
        add(f);
    }
    void half(u16 value) { add(BE<u16>(value)); }
    void word(u32 value) { add(BE<u32>(value)); }

    std::vector<u8> file() {
        const unsigned count = 4 + r.below(4);
        const char* name = "JPAC2-10";
        bytes.assign(name, name + 8);
        half(u16(count));
        half(u16(images));
        word(0);  // where the textures lie
        for (unsigned i = 0; i < count; i++) {
            const unsigned fields = one(8) ? 5 : r.below(4);
            const bool extras = !one(5), children = one(looks ? 6 : 2), masked = looks && one(4);
            half(u16(i));
            half(u16(3 + fields + extras + children + masked));
            bytes.insert(bytes.end(), {u8(fields), 0, u8(images), 0});
            dynamics();
            shape();
            if (extras) extra();
            if (children) child();
            if (masked) mask();
            for (unsigned k = 0; k < fields; k++) field();
            bytes.insert(bytes.end(), {'T', 'D', 'B', '1'});
            word(8 + (images + 1) / 2 * 4);
            for (unsigned k = 0; k < (images + 1) / 2 * 2; k++) half(u16(k < images ? k : 0));
        }
        const BE<u32> texture = u32(bytes.size());
        std::memcpy(&bytes[12], &texture, 4);
        const bool grey = looks && one(2);
        for (unsigned k = 0; k < images; k++) {
            word(0);
            word(sizeof(JPATextureData));
            bytes.resize(bytes.size() + sizeof(JPATextureData) - 8);
            bytes[bytes.size() - sizeof(ResTIMG)] = grey ? GX_TF_I8 + k % 3 : GX_TF_RGB5A3;
        }
        return std::move(bytes);
    }
};
}  // namespace
