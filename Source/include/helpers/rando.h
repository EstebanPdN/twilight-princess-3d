#pragma once

#if defined(DUSK_RANDO)
namespace dusk::rando {
#if defined(DUSK_RANDO_ON_DEVICE) || defined(DUSK_RANDO_INTEGRATED)
bool loadSelection();
bool reloadSelection();
bool selectRun(const char* id);
bool restoreMode();
void useVanilla();
void selectCard(const char* id);
#endif
bool selected();
bool active();
const char* seedName();
void newFile();
void loadFile();
void leaveFile();
bool initMessages();
void tick();
unsigned char resolve(const char* name, unsigned char vanilla, bool* wasResolved = nullptr);
unsigned char display(const char* name, unsigned char resolved);
void received(const char* name);
}

namespace randomizer::hooks {
// Return true when the official callback handled the call in place of the game.
bool pre(const char* key, void** args, void* result);
void post(const char* key, void** args, void* result);
}
#endif
