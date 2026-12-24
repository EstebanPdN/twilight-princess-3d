#pragma once
#include "companion_model.hpp"

// The MAP and COLLECTION pages, each in its own module:
//   companion_map.cpp / companion_collect.cpp: drawing (painter thread, Mac preview)
//   companion_map_game.cpp / companion_collect_game.cpp: game reads and touches (game thread)
// Their state lives in Snapshot::map and Snapshot::collect (companion_map_model.hpp,
// companion_collect_model.hpp). Coordinates are canvas units (597.333 x 448).
namespace dusk::companion {

// ---- MAP
void drawMapPage(const Snapshot& s);               // inside the content window clip
void drawMapOverlay(const Snapshot& s);            // above everything (floor picker), may be empty
Context mapContext(const Snapshot& s, bool& clickable);
const char* mapContextLabel(const Snapshot& s);    // nullptr: draw the default label
void readMap(Snapshot& s);                         // every live frame
bool mapModalTouch(Snapshot& s, float x, float y); // before every other touch; true = swallowed
bool mapTouchDown(Snapshot& s, float x, float y);  // page area; true = consumed
void mapTouchMove(Snapshot& s, float x, float y);
void mapTouchUp(Snapshot& s, float x, float y);
void mapContextTap(Snapshot& s);
void mapPageChanged(Snapshot& s);                  // the page tab changed (close pickers)
// Ooccoo quick use borrows slot I or II for about a second (companion_map_game.cpp):
// while it does, the HUD should show the binding the player had and equips/taps
// on that slot should be refused. -1 when nothing is borrowed.
int mapBorrowedSlot();                             // 0 = I, 1 = II
int mapBorrowedSelectIndex();                      // the player's own select index for that slot
// The map's picture (companion_map.cpp): palette indices, made by the painter from a
// list of the map's paths that the game thread writes (companion_map_list.hpp).
// World coordinates are cm (x right, z down the screen).
constexpr int MAP_RASTER = 386; // visible extent, two samples per LCD pixel
constexpr int MAP_BORDER = 64; // extra samples on each side, not part of the zoom
constexpr int MAP_STORAGE = MAP_RASTER + 2 * MAP_BORDER;
static_assert(MAP_BORDER%2==0); // keep the trim plane on the same pixel phase
inline bool mapNeedsRecentering(float dx,float dz,float cmPerPx){
    const float threshold=cmPerPx*(MAP_BORDER/2);
    return dx>=threshold||dx<=-threshold||dz>=threshold||dz<=-threshold;
}
class MapList;
struct MapView;
MapList* mapListTake();                            // game thread: to write or give again; null while the painter draws it
std::uint32_t mapListGive(const MapView& view);    // to the painter: the serial that asks for the picture (MapSnapshot::raster)
void mapListDrop();                                // stage change: the pictures so far are not shown again
void mapRasterUpdate(const MapSnapshot& m);        // painter: draws the list its snapshot asks for, before the page
#if defined(DUSK_TEST_MAP_TILES)
const std::uint8_t* mapRasterPixels();             // the picture shown, MAP_STORAGE x MAP_STORAGE
#endif
// The game's 4-level map patterns (Always.arc 76..82, I4), registered once.
void mapSetPattern(int pattern, const lower::Image& image);

// ---- COLLECTION
void drawCollectionPage(const Snapshot& s);
Context collectContext(const Snapshot& s, bool& clickable);
const char* collectContextLabel(const Snapshot& s);
void readCollection(Snapshot& s);
bool collectModalTouch(Snapshot& s, float x, float y);
bool collectTouchDown(Snapshot& s, float x, float y);
void collectTouchMove(Snapshot& s, float x, float y);
void collectTouchUp(Snapshot& s, float x, float y);
void collectContextTap(Snapshot& s);
void collectPageChanged(Snapshot& s);
// Game thread: the companion gave the lower screen up (quit to title, file
// select, game over). Closes sections and readers and drops cached text, which
// may belong to another save file next time (companion.cpp:1167-1200).
void collectLeaveGameplay(Snapshot& s);
// Shared by both sides (companion_collect.cpp, no game code): word-wraps a
// getStringFull body into s.collect.body for the reader (playerName: the name
// getStringFull wrote into it, or null), and tilts the upright skills scroll
// art the way the pause menu shows it (COLLECT_TILT_PAD square).
void collectWrapBody(const char* text, CollectSnapshot& c, const char* playerName = nullptr);
lower::Image collectTiltScroll(const lower::Image& scroll);

// Game-thread services the modules may use (companion_game.cpp).
void companionSound(unsigned id);
void companionMessage(const char* text, int frames, bool warn);
// Decodes an item's icon now (wantIcon) so a snapshot may name it (COLLECTION).
void companionWantIcon(int item);
// Icon keys for archive art that is not an item: decoded once by the game side,
// drawn with icon(). Modules pick keys >= ICON_EXTRA_BASE and register them.
constexpr int ICON_EXTRA_BASE = 0x101, ICON_EXTRA_COUNT = 96;
// Game thread: hand over a decoded image (ownership moves) for an extra key.
// Set it once, before any snapshot names the key; it lives for the whole run.
void setExtraIcon(int key, lower::Image image);

}  // namespace dusk::companion
