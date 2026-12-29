#pragma once

// The lower-screen companion on the game thread (companion_game.cpp).
namespace dusk::companion {

// Once at file selection and after a successful save to a different slot.
void loadItemBindings(bool fresh);
void saveItemBindings();

// The item wheel commits X/Y after their animation; I/II have no HUD panes.
bool equipFromWheel(int button, int slot);
void swapWheelBindings(int button, int slot, int mix);

// Starts the low-priority painter thread once (after the game heaps exist).
void startCompanion();
// Once per game frame: reads touches and game state, hands a snapshot to the
// painter. Returns true while the companion owns the lower screen.
bool companionFrame(bool sceneChanging, bool cameraBlocked);
bool companionOwnsLowerScreen();
// Game thread: holds the companion off (the in-run A/B switch "companion").
void setCompanionHeldOff(bool off);
// Game thread, during a full dump or while the game waits for the SD card
// (beta_screen.cpp): the painter keeps away
// from the lower framebuffer until the release, which presents it in full.
void holdLowerScreen();
void releaseLowerScreen();

}  // namespace dusk::companion
