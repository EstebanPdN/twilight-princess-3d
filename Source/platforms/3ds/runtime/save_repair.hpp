#pragma once

namespace dusk::save_repair {

// The Master Sword scene sets both flags in the original. The betas for the
// 3DS dropped the second one, so a save made after the scene could never
// change form again. A save from before the scene has neither and stays as it is.
template <class Events>
bool restoreTransformFlag(Events& events, unsigned short masterSwordScene, unsigned short canTransform) {
    if (!events.isEventBit(masterSwordScene) || events.isEventBit(canTransform)) return false;
    events.onEventBit(canTransform);
    return true;
}

}  // namespace dusk::save_repair
