#pragma once

// The numbers that games take for random ones and that would run on from one test to the next. The console sets them
// where a test starts (game_startup.cpp) and the Mac's reference app at the same place.
#include "JSystem/JParticle/JPAEmitter.h"
#include "JSystem/JParticle/JPAEmitterManager.h"
#include "SSystem/SComponent/c_math.h"
#include "d/d_particle.h"

extern int fpcBs_NextId;

namespace dusk::native::story {

// JParticle's numbers come from a seed of its own, which every new emitter moves on: after another step a scene threw
// its particles elsewhere than on the Mac, which plays each step in a new game. Before the first scene there is no
// manager yet, and it begins with this same 0.
inline void seedRandom() {
    cM_initRnd(17, 53, 113);
    cM_initRnd2(19, 59, 127);
    if (auto* emitters = dPa_control_c::getEmitterManager()) emitters->pWd->mRndm.set_seed(0);
}

// Some actors take their process number for a random one: the hair of the shadow beasts (d_a_e_s1.cpp:1759), the
// first wait of an enemy (d_a_e_fs.cpp:158). A scene played in a new game begins with number 4, so each test begins
// with 4 plus a multiple of 30323 * 32: equal for cM_rnd2 and for the low bits the actors look at. Another multiple
// each time, because a process of the test before may still live with its number.
inline constexpr int processNumbers = 30323 * 32;
inline void startProcessNumbers() {
    static int tests;
    fpcBs_NextId = 4 + processNumbers * (1 + tests++ % 5);
}

}
