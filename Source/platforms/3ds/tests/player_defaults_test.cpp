// A test build must draw what the player's build draws. Compiled as the
// console's play build and as its diagnostic build: where
// the two have a value of their own, it is the same one. The first four were
// once off in the test builds, whose pictures then lacked the fog and the
// lights of movable scenery.
#include "../native/actor_fog.hpp"
#include "../native/channel_default.hpp"
#include "../native/image_pack.hpp"
#include "../native/instance_hints.hpp"
#include "../native/solid_shapes.hpp"
#include "../native/source_material.hpp"
#include "../native/image_cache.hpp"
#include "../native/shape_bounds.hpp"
#include "../runtime/memory_budget.hpp"
#if defined(DUSK_GAME_DIAGNOSTICS)
#include "../native/model_profile.hpp"
#endif
#include <cstdio>

int main() {
    using namespace dusk::pica;
    unsigned wrong = 0;
    const auto is = [&](const char* what, auto value, auto player) {
        if (value == player) return;
        ++wrong;
        std::printf("not the player's: %s\n", what);
    };
    is("fog of movable scenery", actorFog.requested && actorFog.enabled, true);
    is("lights of movable scenery", actorFog.watchLights && actorFog.restoreLights, true);
    is("black for a colour the vertices do not have", vertexDefault.requested && vertexDefault.enabled, true);
    is("new looks wait for the queue", newLooksWait, false);
    is("new images wait for the queue", images::newImagesWait, false);
    is("solid bodies drawn once", SolidShapes{}.enabled, true);
    is("models found by index", instance_hints::trial.mode, 1u);
    is("split of the memory", dusk::native::budget::startupSplit, dusk::native::budget::Split::normal);
#if defined(DUSK_GAME_DIAGNOSTICS)
    is("one pass for all material packets", profile::continuousPass, true);
    is("large images packed directly", imagepack::tileTrial.enabled, true);
    is("shapes out of view left out", unseen::trial.mode, 1u);
    is("small programs for rigid shapes", profile::compactRigid.load() && profile::fastWorld.load() && profile::pointProgram.load(), true);
    is("lights four at once", profile::lightQuad.load(), true);
    is("boxes of 24 indices", profile::fineBounds.load(), true);
    is("trials that are not the player's", profile::eyePlane.load() || profile::fixedFalloff.load() || profile::casterProgram.load() ||
       profile::spatial.load() || profile::vertexClip.load() || profile::skipLighting.load() || profile::pairedLights.load() ||
       profile::distanceProgram.load() || profile::keepProgram.load() || profile::rowBits || profile::weatherFormer ||
       profile::particlesFormer || profile::buildSpatial, false);
#endif
    std::printf(wrong ? "%u settings differ\n" : "the player's settings\n", wrong);
    return wrong ? 1 : 0;
}
