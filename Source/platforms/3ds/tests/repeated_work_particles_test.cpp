// The scale, alpha, colour and texture steps of the particles on a tick that draws nothing
// (JPAResource::calc_p and nativeOwedSteps, called from d_s_play.cpp and d_particle.cpp). The
// game's own JParticle library runs twice on the same random resources and emitters: as the 3DS
// calls it, with those steps left out of undrawn ticks, and with every step on every tick, as the
// original. After every tick all that the game's logic can read must be the same bit for bit, and
// at every picture all that a draw can read too. The worlds have pictures of one to three ticks,
// ticks of a paused game, the 3D groups alone paused, groups a picture leaves out, emitters
// stopped, hidden and deleted (by their own callbacks too), particles that a callback makes, moves
// and deletes, and children that take scale, alpha and colours from their parent as it is. The
// original's side also calculates each particle through the original's calls, and not an emitter's
// particles in one loop (JPAResource::nativeCalcParticles).
//   repeated_work_particles_test RUNS [FOLDER]   FOLDER: the .jpc files of a disc instead of random ones
#include "repeated_work_jparticle.hpp"
#include "../native/model_profile.hpp"
#include <filesystem>
#include <fstream>
#include <iterator>

// ---- the game's two callers ----
struct dScnPly_c {
    JPAEmitterManager* mEmitterMng;
    bool world;  // false: the tick calculates the last group alone (dPa_control_c::calc3D with status 2)
};
enum { kGroups = 3 };
static void dScnPly_DrawLogicAfter(dScnPly_c* scene) {
    for (u8 group = scene->world ? 0 : kGroups - 1; group < kGroups; group++) scene->mEmitterMng->calc(group);
}
static void undrawnTick(dScnPly_c* proc) {
#include "cut_tick.inc"
}
static void beforeDraw(JPAEmitterManager* mEmitterMng, u8 param_1) {
#include "cut_draw.inc"
}

namespace {
struct {
    unsigned long long particles, steps, left, owedParticles, owedPaused, owedStopped, owedDeleted, unborn, children;
} totals;

// ---- the callbacks, without a state of their own: both sides must decide alike ----
unsigned roll(const JPABaseEmitter* emitter, unsigned salt) {
    Random r(emitter->mpUserWork * 977 + emitter->mTick * 31 + salt * 100003ull);
    r.next();
    return unsigned(r.next() >> 24);
}
struct EmitterCalls : JPAEmitterCallBack {
    void execute(JPABaseEmitter* emitter) override {
        const unsigned n = roll(emitter, 1);
        if (n % 5 == 0) emitter->setGlobalTranslation(f32(n % 97), 3.f, f32(n % 31));
        if (n % 7 == 0) emitter->setGlobalAlpha(u8(n >> 8));
        if (n % 13 == 0) emitter->setRate(f32(n % 4));
        if (n % 151 == 0) emitter->becomeDeleteEmitter();
    }
    void executeAfter(JPABaseEmitter* emitter) override {
        const unsigned n = roll(emitter, 2);
        for (unsigned k = 0; n % 6 == 0 && k < 2; k++) {
            if (JPABaseParticle* particle = emitter->createParticle()) particle->setOffsetPosition(f32(n % 53), f32(k), 2.f);
        }
        if (n % 157 == 0) emitter->mpEmtrMgr->forceDeleteEmitter(emitter);
    }
} emitterCalls;
struct ParticleCalls : JPAParticleCallBack {
    void execute(JPABaseEmitter* emitter, JPABaseParticle* particle) override {
        const unsigned n = roll(emitter, 3 + particle->mAnmRandom + 256 * particle->mAge);
        if (n % 3 == 0) particle->mOffsetPosition.y += 1.f;
        if (n % 41 == 0) {
            particle->setInvisibleParticleFlag();
            particle->setDeleteParticleFlag();
        }
        if (n % 47 == 0) emitter->stopDrawParticle();
        if (n % 47 == 1) emitter->playDrawParticle();
    }
} particleCalls;

struct World {
    const unsigned long long seed;
    Random r;
    const std::vector<u8>& file;
    dScnPly_c now, every;  // as the 3DS calls the library, and every step on every tick with the original's loop
    unsigned tick = 0, created = 0;

    World(unsigned long long seed, const std::vector<u8>& file) : seed(seed), r(seed), file(file) {
        r.next();
        for (dScnPly_c* side : {&now, &every}) {
            JKRHeap* any = reinterpret_cast<JKRHeap*>(&heap);
            side->mEmitterMng = new (zeroed(sizeof(JPAEmitterManager))) JPAEmitterManager(140, 12, any, kGroups, 1);
            side->mEmitterMng->entryResourceManager(new (zeroed(sizeof(JPAResourceManager))) JPAResourceManager(file.data(), any), 0);
            side->world = true;
        }
    }

    // The same call for the same emitter of both sides.
    template <class Call>
    void someEmitter(Call call) {
        const unsigned group = r.below(kGroups);
        const unsigned count = every.mEmitterMng->pEmtrUseList[group].getNumLinks();
        if (count == 0) return;
        const unsigned at = r.below(count);
        for (dScnPly_c* side : {&now, &every}) {
            JSULink<JPABaseEmitter>* link = side->mEmitterMng->pEmtrUseList[group].getFirst();
            for (unsigned i = 0; i < at; i++) link = link->getNext();
            call(link->getObject());
        }
    }
    void create() {
        const JPAResourceManager* resources = every.mEmitterMng->pResMgrAry[0];
        const u16 id = resources->pResAry[r.below(resources->resRegNum)]->getUsrIdx();
        const u8 group = u8(r.below(kGroups));
        JPAEmitterCallBack* calls = r.below(3) ? nullptr : &emitterCalls;
        JPAParticleCallBack* particles = r.below(3) ? nullptr : &particleCalls;
        const JGeometry::TVec3<f32> at(f32(r.below(100)), f32(r.below(100)), f32(r.below(100)));
        const JGeometry::TVec3<f32> size(0.5f + r.below(3), 0.5f + r.below(3), 1.f);
        const JGeometry::TVec3<s16> turn(s16(r.next()), s16(r.next()), s16(r.next()));
        created++;
        for (dScnPly_c* side : {&now, &every}) {
            if (JPABaseEmitter* emitter = side->mEmitterMng->createSimpleEmitterID(at, id, group, 0, calls, particles)) {
                emitter->setUserWork(created);
                emitter->setGlobalScale(size);
                emitter->setGlobalRotation(turn);
            }
        }
    }
    // What actors do to emitters between two calculations.
    void logic() {
        if (r.below(3) == 0) create();
        const u8 a = u8(r.next()), b = u8(r.next());
        const unsigned owed = now.mEmitterMng->mNativeOwed;
        switch (r.below(24)) {
        case 0: case 1: someEmitter([](JPABaseEmitter* e) { e->stopCalcEmitter(); }); break;
        case 2: case 3: case 4: someEmitter([](JPABaseEmitter* e) { e->playCalcEmitter(); }); break;
        case 5: someEmitter([](JPABaseEmitter* e) { e->stopCreateParticle(); }); break;
        case 6: someEmitter([](JPABaseEmitter* e) { e->playCreateParticle(); }); break;
        case 7: someEmitter([](JPABaseEmitter* e) { e->stopDrawParticle(); }); break;
        case 8: case 9: someEmitter([](JPABaseEmitter* e) { e->playDrawParticle(); }); break;
        case 10: someEmitter([](JPABaseEmitter* e) { e->becomeInvalidEmitter(); }); break;
        case 11: someEmitter([&](JPABaseEmitter* e) { e->setGlobalPrmColor(a, b, a ^ b); }); break;
        case 12: someEmitter([&](JPABaseEmitter* e) { e->setGlobalAlpha(a); }); break;
        case 13: someEmitter([&](JPABaseEmitter* e) { e->setGlobalParticleScale(a / 64.f, b / 64.f); }); break;
        case 14: someEmitter([](JPABaseEmitter* e) { e->mpEmtrMgr->forceDeleteEmitter(e); }); break;
        case 15: someEmitter([](JPABaseEmitter* e) { e->deleteAllParticle(); }); break;
        case 16:
            if (a < 16) for (dScnPly_c* side : {&now, &every}) side->mEmitterMng->forceDeleteGroupEmitter(b % kGroups);
            break;
        case 17:
            someEmitter([&](JPABaseEmitter* e) {
                JPANode<JPABaseParticle>* node = e->mAlivePtclBase.getFirst();
                for (unsigned i = 0; node && i < b % 8u; i++) node = node->getNext();
                if (node) node->getObject()->setDeleteParticleFlag();
            });
            break;
        }
        totals.owedDeleted += owed - now.mEmitterMng->mNativeOwed;
    }

    template <class Each>
    void pairs(unsigned group, Each each) {
        JSUList<JPABaseEmitter>&a = now.mEmitterMng->pEmtrUseList[group], &b = every.mEmitterMng->pEmtrUseList[group];
        expect(a.getNumLinks() == b.getNumLinks(), "number of emitters", seed, tick, group);
        JSULink<JPABaseEmitter>* other = b.getFirst();
        for (JSULink<JPABaseEmitter>* link = a.getFirst(); link != a.getEnd() && other != b.getEnd(); link = link->getNext()) {
            each(link->getObject(), other->getObject());
            other = other->getNext();
        }
    }
    void sameParticles(JPABaseEmitter* emitter, const JPAList<JPABaseParticle>& a, const JPAList<JPABaseParticle>& b, bool parents, bool picture) {
        expect(a.getNum() == b.getNum(), "number of particles", seed, tick, parents);
        const JPABaseShape* shape = emitter->pRes->getBsp();
        const JPANode<JPABaseParticle>* other = b.getFirst();
        for (const JPANode<JPABaseParticle>* node = a.getFirst(); node && other; node = node->getNext(), other = other->getNext()) {
            JPABaseParticle x = node->mData;
            const JPABaseParticle& y = other->mData;
            if (!picture) {  // left out of an undrawn tick: a draw reads them, and init_c of a child
                x.mParticleScaleX = y.mParticleScaleX;
                x.mParticleScaleY = y.mParticleScaleY;
                x.mPrmClr = y.mPrmClr;
                x.mEnvClr = y.mEnvClr;
                x.mPrmColorAlphaAnm = y.mPrmColorAlphaAnm;
            }
            // Set at birth for a child only, and drawn only with a texture of its own per particle.
            if (!picture || (parents && (x.mAge < 0 || !shape->isTexAnm() || shape->isGlblTexAnm()))) x.mTexAnmIdx = y.mTexAnmIdx;
            static_assert(sizeof(x) == 152); // its members' bytes: no padding to compare
            expect(std::memcmp(&x, &y, sizeof(x)) == 0, picture ? "particle at a picture" : "particle after a tick", seed, tick, x.mAge);
        }
    }
    void same(unsigned group, bool picture) {
        pairs(group, [&](JPABaseEmitter* a, JPABaseEmitter* b) {
            const char* from = reinterpret_cast<const char*>(&a->mLocalScl);
            expect(std::memcmp(from, &b->mLocalScl, reinterpret_cast<const char*>(&a->mRateStep + 1) - from) == 0, "emitter values", seed, tick);
            from = reinterpret_cast<const char*>(&a->mGlobalRot);
            expect(std::memcmp(from, &b->mGlobalRot, reinterpret_cast<const char*>(&a->mGlobalEnvClr + 1) - from) == 0, "emitter place", seed, tick);
            from = reinterpret_cast<const char*>(&a->mEmitCount);
            expect(std::memcmp(from, &b->mEmitCount, reinterpret_cast<const char*>(&a->mResMgrID + 1) - from) == 0, "emitter state", seed, tick);
            expect(a->mpUserWork == b->mpUserWork && a->mRndm.mSeed == b->mRndm.mSeed, "emitter's random numbers", seed, tick);
            expect((a->mStatus & ~JPAEmtrStts_NativeStepsOwed) == b->mStatus, "emitter status", seed, tick, b->mStatus);
            sameParticles(a, a->mAlivePtclBase, b->mAlivePtclBase, true, picture);
            sameParticles(a, a->mAlivePtclChld, b->mAlivePtclChld, false, picture);
        });
    }
    void sameWorld() {
        unsigned owed = 0;
        for (unsigned group = 0; group < kGroups; group++) {
            same(group, false);
            pairs(group, [&](JPABaseEmitter* a, JPABaseEmitter*) { owed += a->checkStatus(JPAEmtrStts_NativeStepsOwed) != 0; });
        }
        expect(owed == now.mEmitterMng->mNativeOwed, "count of emitters with steps owed", seed, tick, now.mEmitterMng->mNativeOwed);
        expect(now.mEmitterMng->pWd->mRndm.mSeed == every.mEmitterMng->pWd->mRndm.mSeed, "random numbers", seed, tick);
        expect(now.mEmitterMng->mPtclPool.getNum() == every.mEmitterMng->mPtclPool.getNum(), "free particles", seed, tick);
    }

    void count() {  // the steps of an undrawn tick, and those left out of it
        for (unsigned group = now.world ? 0 : kGroups - 1; group < kGroups; group++) {
            pairs(group, [&](JPABaseEmitter* a, JPABaseEmitter*) {
                JPAResource* res = a->pRes;
                if (!a->checkStatus(JPAEmtrStts_NativeStepsOwed) || a->checkStatus(JPAEmtrStts_StopCalc)) return;
                JPAEmitterWorkData* work = now.mEmitterMng->pWd;
                work->mpRes = res;
                totals.particles += a->getParticleNumber();
                for (auto* node = a->mAlivePtclBase.getFirst(); node; node = node->getNext()) {
                    totals.steps += res->mpCalcParticleFuncListNum;
                    if (res->pCsp == nullptr || !node->mData.canCreateChild(work)) totals.left += res->mpCalcParticleFuncListNum;
                }
                totals.steps += res->mpCalcParticleChildFuncListNum * a->mAlivePtclChld.getNum();
                totals.left += res->mpCalcParticleChildFuncListNum * a->mAlivePtclChld.getNum();
                for (auto* node = a->mAlivePtclChld.getFirst(); node; node = node->getNext()) {
                    totals.children += node->mData.mAge == 0 && (res->pCsp->isScaleInherited() || res->pCsp->isAlphaInherited() || res->pCsp->isColorInherited());
                }
            });
        }
    }
    void picture() {
        const unsigned ticks = 1 + r.below(3);
        bool calculated = false;
        for (unsigned t = 1; t <= ticks; t++) {
            logic();
            tick++;
            if (r.below(8) != 0) {  // else the game is paused
                now.world = every.world = r.below(8) != 0;
                calculated = t == ticks && now.world;
                if (t == ticks) dScnPly_DrawLogicAfter(&now); else undrawnTick(&now);
                dusk::pica::profile::particlesFormer = true;
                dScnPly_DrawLogicAfter(&every);
                dusk::pica::profile::particlesFormer = false;
                if (t != ticks) count();
            }
            sameWorld();
        }
        for (u8 group = 0; group < kGroups; group++) {
            if (r.below(8) == 0) continue;  // a group this picture does not draw
            pairs(group, [&](JPABaseEmitter* a, JPABaseEmitter*) {
                if (!a->checkStatus(JPAEmtrStts_NativeStepsOwed)) return;
                (calculated ? totals.owedStopped : totals.owedPaused)++;
                totals.owedParticles += a->getParticleNumber();
                for (auto* node = a->mAlivePtclBase.getFirst(); node; node = node->getNext()) totals.unborn += node->mData.mAge < 0;
            });
            beforeDraw(now.mEmitterMng, group);
            same(group, true);
        }
        sameWorld();
    }
};
}  // namespace

int main(int argc, char** argv) {
    const int runs = argc > 1 ? std::atoi(argv[1]) : 200;
    std::vector<std::vector<u8>> disc;
    if (argc > 2) {
        for (const auto& entry : std::filesystem::directory_iterator(argv[2])) {
            if (entry.path().extension() != ".jpc") continue;
            std::ifstream in(entry.path(), std::ios::binary);
            disc.emplace_back(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
    }
    for (int run = 0; run < runs && failures < 10; run++) {
        const unsigned long long seed = run + 1;
        Random r(seed);
        r.next();
        const std::vector<u8> file = disc.empty() ? Maker{r}.file() : disc[run % disc.size()];
        World world(seed, file);
        for (int p = 0; p < 60; p++) world.picture();
        giveBack();
    }
    const unsigned looped = dusk::pica::profile::particleTicks.made;
    expect(looped > 0 && totals.left > 0 && totals.owedPaused > 0 && totals.owedStopped > 0 && totals.owedDeleted > 0 && totals.unborn > 0 && totals.children > 0,
           "a case of the rule never happened", 0, totals.owedStopped, totals.children);
    std::printf("particles: %d worlds; steps of undrawn ticks %llu (%llu particles), left out %llu; made up before a draw for %llu emitters of a paused picture and "
                "%llu stopped ones (%llu particles, %llu not calculated yet); %llu owed to emitters deleted before; %llu children born on an "
                "undrawn tick from their parent's scale, alpha or colour; %u particles calculated in one loop\n", runs, totals.steps, totals.particles, totals.left, totals.owedPaused, totals.owedStopped,
                totals.owedParticles, totals.unborn, totals.owedDeleted, totals.children, looped);
    return finish();
}
