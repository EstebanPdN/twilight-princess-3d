#pragma once

#if defined(DUSK_TARGET_3DS)
#include "d/d_com_inf_game.h"
#include "../../platforms/3ds/runtime/title_screen.hpp"
#include <cstring>

namespace dusk::options {
inline bool inGameplay() {
    // The title sequence has a player and HUD too. Other layers are playable duels.
    return dComIfGp_getPlayer(0) && !dComIfGp_isEnableNextStage() && !native::titleScreenActive() &&
           !(dComIfGp_getStartStageLayer() == 10 && std::strcmp(dComIfGp_getStartStageName(), "F_SP102") == 0);
}
}  // namespace dusk::options
#endif
