#include "companion_bridge.hpp"
#include "item_shortcuts.hpp"
#include "pad_mapping.hpp"

// Game-thread state shared between the game hooks and the lower-screen
// companion. The companion (companion_*.cpp) fills the requests; the game hooks
// consume them. Kept free of game headers so every build links it.
namespace dusk::companion {
namespace detail {
bool lowerHud = false;
std::uint32_t padHold = 0;
std::uint8_t slotHold = 0, slotHoldPrev = 0, slotTrig = 0;
bool zPress = false, transformReq = false, warpReq = false;
bool warpToggleReq = false, warpToggleLive = false;
bool leftGameplay = true;
void (*frameHook)() = nullptr;
void (*soundHook)() = nullptr;
}  // namespace detail
using namespace detail;

bool hudOnLowerScreen() { return lowerHud; }
std::uint32_t padHoldMask() { return padHold; }
bool consumeZPress() {
    const bool z = zPress;
    zPress = false;
    return z;
}
std::uint8_t slotTriggerBits() { return slotTrig; }
static ItemShortcuts shortcuts;
static bool shortcutGameplay{};
static unsigned shortcutMask{};
void setShortcutContext(bool gameplay, unsigned available) {
    shortcutGameplay = gameplay;
    shortcutMask = available;
}
static int wheelPress{};
int wheelButton() { return wheelPress; }
void mapItemShortcuts(std::uint32_t& held) {
    using namespace dusk::native;
    // Capture separate edges before the GameCube mapping folds both into Z.
    static unsigned previousZ{};
    const unsigned pressed = held & ~previousZ;
    previousZ = held & (nativeZL | nativeZR);
    wheelPress = (pressed & nativeZL) ? 2 : (pressed & nativeZR) ? 3 : 0;
    const unsigned face = unsigned(bool(held & nativeX)) | (unsigned(bool(held & nativeY)) << 1);
    const auto result = shortcuts.update(held & nativeZL, face, shortcutGameplay, shortcutMask);
    if (result.suppressed & 1) held &= ~nativeX;
    if (result.suppressed & 2) held &= ~nativeY;
    if (result.hideZL) held &= ~nativeZL;
    if (result.tap) held |= nativeZL;
}
std::uint8_t slotHoldBits() { return slotHold ? slotHold : shortcutGameplay ? shortcuts.active : 0; }
static bool playerControl = false;
void notePlayerControl() { playerControl = true; }
bool playerHasControl() { return playerControl; }
void beginFrame() {
    playerControl = false;
    warpToggleLive = warpToggleReq;
    warpToggleReq = false;
    if (frameHook) {
        frameHook();
    }
    const auto held = slotHoldBits();
    slotTrig = held & ~slotHoldPrev;
    slotHoldPrev = held;
}
bool consumeTransformRequest() {
    const bool r = transformReq;
    transformReq = false;
    return r;
}
bool consumeWarpRequest() {
    const bool r = warpReq;
    warpReq = false;
    return r;
}
bool warpTogglePressed() { return warpToggleLive; }
void flushQueuedSounds() {
    if (soundHook) {
        soundHook();
    }
}
void onSceneChangeReq(int, bool isPlayScene) { leftGameplay = !isPlayScene; }

}  // namespace dusk::companion
