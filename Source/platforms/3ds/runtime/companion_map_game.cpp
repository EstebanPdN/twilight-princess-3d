#include "companion_map_list.hpp"
#include "map_focus.hpp"
#include "companion_pages.hpp"
#include "companion_switch_watch.hpp"
#include <3ds.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>

#include "JSystem/JKernel/JKRArchive.h"
#include "JSystem/JKernel/JKRExpHeap.h"
#include "JSystem/JKernel/JKRMemArchive.h"
#include "SSystem/SComponent/c_counter.h"
#include "d/actor/d_a_alink.h"
#include "d/actor/d_a_player.h"
#include "d/d_com_inf_game.h"
#include "d/d_item_data.h"
#include "d/d_map.h"
#include "d/d_map_path_dmap.h"
#include "d/d_menu_fmap.h"
#include "d/d_menu_window.h"
#include "d/d_meter2_info.h"
#include "d/d_meter_map.h"
#include "d/d_save.h"
#include "d/d_stage.h"
#include "d/d_tresure.h"
#include "m_Do/m_Do_audio.h"
#include "m_Do/m_Do_dvd_thread.h"
#include "m_Do/m_Do_ext.h"

// MAP page, game side: reads the field map (dMap_c / dMpath_c) and the dungeon
// floor map the way the game draws them, copies the paths into the list that the
// painter draws the map from (companion_map_list.hpp), gathers markers, cursors,
// floors and the warp/Ooccoo state into Snapshot::map, and turns the page's
// touches into actions. Game thread only (companionFrame, between frames).
// Port of companion_dmap.cpp (dmapUpdate), companion_pages.cpp (floors, warp
// tab) and companion_touch.cpp (map gestures, Ooccoo quick-use) of the
// dual-screen companion, plus d_map.cpp / d_map_path_dmap.cpp for the field
// map's own rules (the 3DS draws it from a CPU raster, not a copy texture).
extern "C" unsigned duskNativeLogicTick __attribute__((weak));
u32 dMapRoomPositionBytes(const dDrawPath_c::room_class* room);  // d_map_path.cpp

namespace dusk::companion {
namespace detail {
extern std::uint32_t padHold;
extern std::uint8_t slotHold;
extern bool warpReq, warpToggleReq;
}  // namespace detail
using namespace maplayout;

namespace {
constexpr float TAU = 6.28318531f;
// 30 Hz animation rates of the dual-screen companion.
constexpr float RATE_FAST = 0.51f, DECAY_FAST = 0.49f, DECAY_SOFT = 0.64f, GLIDE = 0.2256f;
constexpr float DONE = 0.97f, ZERO = 0.03f;
constexpr int NO_MAP_GRACE = 45;  // pictures with the HUD up before "Loading map..." becomes "No map for this area"
constexpr int MESSAGE_FRAMES = 75;
constexpr int FOLLOW = MAP_NO_FLOOR;  // floor selection: Link's floor
constexpr float FIELD_ZOOM_MIN = 0.34f, FIELD_ZOOM_MAX = 3.0f, DUNGEON_ZOOM_MAX = 4.0f;
constexpr float DMAP_TEX = 448, DMAP_FIT = 0.92f;  // the dungeon render window (DMAP_TEX_SIZE, DMAP_FIT)
constexpr float PAN_SLOP = 4;
// Leave 10% on either side. Very small maps can take up as little as 65%
// to keep the outlines and cursor from overwhelming the terrain.
constexpr float FIT_FILL = 0.80f, SMALL_FILL = 0.65f;
// Past this zoom the field's lines, markers and Link's cursor stop growing.
constexpr float FIELD_MARK_ZOOM = 3.0f;
constexpr int SAVED_VIEWS = 32;  // views the player moved, kept per map until Reset
// Pictures between two lists of a map with more switches than SwitchWatch holds
// (none of the disc's). Every other map is drawn again only when it changes.
constexpr int LIST_REFRESH = 45;
// Pictures between two drawings while the view glides back (Reset): the painter
// shows the map it has at the new size, and at 30 a second it would do nothing else.
constexpr int GLIDE_REFRESH = 12;
// Ooccoo quick-use (companion_touch.cpp:564-690): her item lives in SLOT_18.
constexpr int TAP_HOLD = 24, RESTORE_MARGIN = TAP_HOLD + 12, RESTORE_CAP = TAP_HOLD + 180;

// Colour indices (dMap_c::getColor) and line widths (getLineWidthSub, 1/6 texel).
constexpr std::uint8_t COLOR_OFF[9] = {0x08, 0x0C, 0x10, 0x04, 0x14, 0x18, 0x1C, 0x20, 0x24};
constexpr std::uint8_t COLOR_ON[9] = {0x28, 0x2C, 0x30, 0x04, 0x34, 0x38, 0x3C, 0x40, 0x44};
constexpr std::uint8_t COLOR_STAY[9] = {0x48, 0x4C, 0x50, 0x04, 0x54, 0x58, 0x5C, 0x60, 0x64};
constexpr std::uint8_t WIDTH_OFF[5] = {0, 0, 6, 0, 0}, WIDTH_ON[5] = {6, 6, 6, 0, 0};
constexpr std::uint8_t WIDTH_STAY[5] = {6, 6, 12, 0, 0};
// renderingDmap_c::getLineWidthZoomBig: visited and stay rooms alike.
constexpr std::uint8_t DWIDTH_OFF[5] = {0, 0, 6, 0, 0}, DWIDTH_ON[5] = {6, 6, 12, 0, 0};
// By the table a room is drawn with: never visited, visited, Link's.
enum RoomTable { TABLE_OFF, TABLE_ON, TABLE_STAY };
constexpr const std::uint8_t* COLORS[] = {COLOR_OFF, COLOR_ON, COLOR_STAY};
constexpr const std::uint8_t* WIDTHS[] = {WIDTH_OFF, WIDTH_ON, WIDTH_STAY};
constexpr const std::uint8_t* DWIDTHS[] = {DWIDTH_OFF, DWIDTH_ON, DWIDTH_ON};
constexpr std::uint8_t BACK_INDEX = 4;  // getBackColor: palette group 1, clear
constexpr std::uint8_t DOOR_STAY = 100, DOOR_OTHER = 108;

// Field markers (renderingPlusDoorAndCursor_c::drawTreasure / AfterPlayer).
struct FieldIcon {
    std::uint8_t group, pattern, color;
};
constexpr FieldIcon ICONS_BEFORE[] = {{1, 2, 148}, {8, 5, 156}, {0, 1, 124}, {5, 3, 144}};
constexpr FieldIcon ICONS_AFTER[] = {{16, 4, 164}, {2, 4, 132}, {10, 4, 140}, {9, 4, 140},
                                     {14, 4, 140}, {13, 4, 140}, {15, 4, 140}, {11, 4, 140},
                                     {12, 4, 140}, {4, 4, 132},  {3, 4, 136}};
// renderingAmap_c::getIconSize times 100: marker side in map texels per type group.
constexpr std::uint8_t ICON_TEXELS[17] = {12, 12, 8, 12, 8, 16, 12, 0, 12, 8, 8, 8, 8, 8, 8, 8, 8};
// Dungeon markers in the pause map's order (companion_dmap.cpp gatherIcons).
struct DungeonIcon {
    std::uint8_t group, kind;
    bool firstOnly;
};
constexpr DungeonIcon DUNGEON_ICONS[] = {
    {1, MAP_ENTRANCE, false},     {8, MAP_LV8_WARP, false},   {3, MAP_BOSS, true},
    {0, MAP_CHEST, false},        {5, MAP_DESTINATION, false}, {12, MAP_LIGHT_BALL, false},
    {11, MAP_CANNON_BALL, false}, {2, MAP_KEY, false},        {9, MAP_MONKEY, false},
    {15, MAP_COPY_STATUE, false}, {16, MAP_OOCCOO, false}};
// The menu's floor names by floor + 5 (0: none, "B2"/"3F" is drawn instead).
constexpr std::uint16_t FLOOR_MSG[MAP_FLOORS] = {0,     0,     0x3DB, 0x3DA, 0x36B, 0x36C, 0x36D,
                                                 0x36E, 0x36F, 0x3DC, 0x3DD, 0x3D9, 0x3D8};
// res-d.arc dat/data.dat, first entry of each group: used only if that archive cannot be read.
constexpr int DMAP_GROUPS = 30;
constexpr std::uint16_t DMAP_PALETTE[DMAP_GROUPS] = {
    0x8000, 0x0000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0xA208, 0x8000, 0x8000,
    0x8100, 0xA208, 0x8000, 0x98C6, 0x8110, 0xA208, 0xA00C, 0x9800, 0x8200, 0xC3F0,
    0x8000, 0xA108, 0x821F, 0xC3F0, 0xB012, 0xB000, 0xA108, 0xE318, 0x98C6, 0xC210};

// Archive art, decoded once: the field's 4-level patterns (Always.arc, as
// dMpath_n::dTexObjAggregate_c::create) and the dungeon map's icons.
constexpr int PATTERN_RES[MAP_PATTERNS] = {79, 80, 77, 78, 76, 81, 82};
struct Art {
    std::uint8_t kind;
    bool main2d;
    const char* name;
};
constexpr Art ART[] = {
    {MAP_ENTRANCE, false, "im_map_icon_enter_ci8_02.bti"},
    {MAP_LV8_WARP, false, "im_map_icon_warp_32_ci8_00.bti"},
    {MAP_BOSS, false, "tt_map_icon_boss_ci8_32_00.bti"},
    {MAP_CHEST, false, "tt_map_icon_box_ci8_32_00.bti"},
    {MAP_DESTINATION, false, "im_nijumaru_40x40_ind_01.bti"},
    {MAP_LIGHT_BALL, false, "im_zelda_map_icon_hikari_ball_03.bti"},
    {MAP_CANNON_BALL, false, "im_map_icon_iron_ball_ci8_32_00.bti"},
    {MAP_KEY, false, "tt_map_icon_key_ci8_32_00.bti"},
    {MAP_MONKEY, false, "tt_map_icon_monkey_ci8_32_00.bti"},
    {MAP_COPY_STATUE, false, "im_zelda_map_icon_copy_stone_statue_snup_try_00_04.bti"},
    {MAP_OOCCOO, false, "ni_obacyan.bti"},
    {MAP_RESTART, false, "tt_map_icon_enter_ci8_32_00.bti"},
    {MAP_LINK, false, "tt_map_icon_link_ci8_32_00.bti"},
    {MAP_BOSS_MARK, false, "im_dungeon_map_icon_boss_40x41_ind_01.bti"},
    {MAP_PORTAL, true, "im_map_icon_portal_4ia_40_05.bti"},
};
constexpr int ART_ICONS = int(sizeof(ART) / sizeof(ART[0]));
static_assert(ART[MAP_LV8_WARP].kind == MAP_LV8_WARP, "the portal fallback reads ART[MAP_LV8_WARP]");
constexpr int ART_COUNT = MAP_PATTERNS + ART_ICONS;
constexpr u32 ART_BUFFER = 8 * 1024;  // these BTIs are all under 7 KB

// The game state a map is drawn by, read every picture (its cheap reads: a
// counter of visited-room changes, not the rooms themselves).
struct MapState {
    std::int32_t floor, stay, single, f80, f84, f88;
    std::uint32_t visitedGen, rooms[4], doors;
    // What only doors ask for (doorState): the rooms with their floors and offsets
    // in memory, Link's room for their colour and his floor for theirs.
    std::uint32_t placed[2];
    std::int32_t floorNow;
    std::uint8_t mode, f8e, f8f, rendAll, disp, hasMap;
    std::int8_t roomNow, floorRoom;
};
static_assert(sizeof(MapState) == 68, "MapState must stay free of padding");
// What that state comes to: the rooms drawn, each room's table and the doors
// shown. This is all the drawing asks, so equal looks are equal pictures. States
// change more often than looks: 28 pictures after every entry the game marks the
// room Link is in as visited, which has Link's colours before and after, and the
// field's map was drawn again for it, 12 to 16 ms of the game thread.
struct MapLook {
    std::uint32_t drawn[4];  // layer * 2 + room / 32
    std::uint32_t onColor[2], onWidth[2];  // of them, those drawn as visited
    std::int32_t stayColor, stayWidth;  // the one drawn as Link's, -1 none
    std::uint32_t doors;
    std::int32_t floor;
    std::uint8_t mode, disp, pad[2];
};
static_assert(sizeof(MapLook) == 52, "MapLook must stay free of padding");
// One map the view belongs to: the stage, the floor shown and, for single-room
// field maps, the room. Each has its own centred view and its own saved one.
struct ViewKey {
    char stage[8];
    std::int8_t floor, room;
    std::uint8_t dungeon, pad;
};
static_assert(sizeof(ViewKey) == 12, "ViewKey must stay free of padding");
// The view shown: world cm at the centre of the square and per canvas unit.
// The overview fits the visible content. A closer view follows the marker
// unless the player is exploring. Manual floor selection is independent.
struct View {
    ViewKey key = {};
    MapFocus focus;
    float overview = 0, overviewX = 0, overviewZ = 0;
    bool enlarged() const { return user && cmPerUnit < overview * .9999f; }
    bool valid = false, user = false, glide = false;
    float cx = 0, cz = 0, cmPerUnit = 0;
    float lo = 0, hi = 0;  // cmPerUnit limits of this map (zoomed in .. out)
};
struct SavedView {
    ViewKey key = {};
    float cx = 0, cz = 0, cmPerUnit = 0;
    std::uint32_t used = 0;  // 0 free, else the picture it was last set
};
struct Bounds {
    float x0 = 1e30f, z0 = 1e30f, x1 = -1e30f, z1 = -1e30f;
    bool any() const { return x1 >= x0 && z1 >= z0; }
    void add(float x, float z) {
        x0 = std::min(x0, x);
        x1 = std::max(x1, x);
        z0 = std::min(z0, z);
        z1 = std::max(z1, z);
    }
};
struct DungeonView {
    int floorSel = FOLLOW;
    int shown = MAP_NO_FLOOR;  // floor of the last picture (the veil)
    float fade = 0;
};
struct Pan {
    bool active = false, armed = false;
    float startX = 0, startY = 0, lastX = 0, lastY = 0;
};
struct Ooccoo {
    int frames = -1;  // logic ticks since the press, -1 idle
    int slot = -1;    // 0 = I, 1 = II
    bool borrowed = false, released = false;
    std::uint8_t savedSel = 0xFF, savedMix = 0xFF;
};
struct State {
    View view;
    SavedView saved[SAVED_VIEWS];
    DungeonView dungeon;
    Pan pan;
    Ooccoo oc;
    bool pickOpen = false;
    float pickT = 0;
    char stage[12] = "";
    bool wasDungeon = false;
    int absent = 0;
    // Dungeon palette, read once from the menu's archive.
    mDoDvdThd_mountArchive_c* mount = nullptr;
    std::uint32_t dmapPalette[DMAP_GROUPS] = {};
    bool paletteReady = false;
    std::uint8_t mountTries = 0;
    char names[MAP_FLOORS][16] = {};
    std::uint8_t nameTries[MAP_FLOORS] = {};
    std::uint32_t artDone = 0;
    std::uint8_t artTries[ART_COUNT] = {};
    // What the map looks like, and the state it was worked out from
    MapState state = {};
    MapLook look = {};
    bool lookValid = false;
    // The list of its paths: the look it holds, the switches it was written by,
    // and the box around what shows of it in the colours `visible`
    const MapList* list = nullptr;
    MapLook listed = {};
    bool listValid = false;
    SwitchWatch switches;
    int sinceList = 0;
    std::uint32_t visible[2] = {};
    Bounds bounds;
    // The picture asked for last, and why the next one is needed (a new list)
    MapView asked;
    std::uint32_t serial = 0;  // 0: none in this stage
    int sinceAsked = 0;
    const char* why = nullptr;
#if defined(DUSK_GAME_DIAGNOSTICS)
    std::uint64_t listTicks = 0;
#endif
    std::uint32_t pulse[2] = {};
    float cmPerUnit = 1;  // the view a pan step moves
    unsigned lastTick = 0, pictures = 0;
    bool tickSeen = false;
};
State gM;
std::uint64_t mapTime() { return svcGetSystemTick() / (SYSCLOCK_ARM11 / 1000); }

float quantize(float v, float step) { return step > 0 ? std::round(v / step) * step : v; }
std::int16_t quantizeAngle(int a) { return std::int16_t((a + 128) & ~255); }
bool inBox(float x, float y, float x0, float y0, float x1, float y1, float grace = 0) {
    return x >= x0 - grace && x < x1 + grace && y >= y0 - grace && y < y1 + grace;
}
bool validRoom(int r) { return r >= 0 && r < 64; }
bool visited(int r) { return validRoom(r) && dMapInfo_n::isVisitedRoom(r); }
bool menuOpenNow() { return dComIfGp_isPauseFlag() || dMeter2Info_getWindowStatus() != 0; }
// renderingAmap_c::getDispType, refusing up-button values the game asserts on.
int dispType(stage_stag_info_class* info) {
    if (!info) {
        return -1;
    }
    switch (dStage_stagInfo_GetUpButton(info)) {
    case 0:
    case 5: return 0;
    case 1:
    case 7: return 1;
    case 2: return 2;
    case 3: return 3;
    case 4: return 4;
    case 6: return 5;
    default: return -1;
    }
}

// ------------------------------------------------------------ Ooccoo
int ooccooItem() {
    const int item = dComIfGs_getItem(SLOT_18, false);
    return item == dItemNo_DUNGEON_EXIT_e || item == dItemNo_DUNGEON_BACK_e ? item : -1;
}
bool ooccooAvailable(const Snapshot& s) {
    return gM.oc.frames < 0 && detail::padHold == 0 && detail::slotHold == 0 && ooccooItem() >= 0 && !s.wolf &&
           s.live && !menuOpenNow() && dMeter2Info_getItemExplainWindowStatus() == 0 && !dComIfGp_event_runCheck();
}
void ooccooRelease() {
    Ooccoo& o = gM.oc;
    if (!o.released && o.slot >= 0 && detail::slotHold == std::uint8_t(1u << o.slot)) {
        detail::slotHold = 0;  // only while the hold is still ours: a tap may have taken it over
    }
    o.released = true;
}
void ooccooRestore() {
    Ooccoo& o = gM.oc;
    ooccooRelease();
    if (o.borrowed && o.slot >= 0) {
        dComIfGs_setMixItemIndex(2 + o.slot, dItemNo_NONE_e);
        dComIfGs_setSelectItemIndex(2 + o.slot, o.savedSel < INV_SLOTS ? o.savedSel : u8(dItemNo_NONE_e));
        dComIfGs_setMixItemIndex(2 + o.slot, o.savedMix);
    }
    o = Ooccoo{};
}
// One tap uses her: the press goes through slot I or II (her own two-choice
// message is the confirm step). A slot already holding her is pressed as is;
// otherwise an empty slot (II first) or II is borrowed and put back once her
// event runs (procDungeonWarpReadyInit reads the button binding first).
bool ooccooRequest(const Snapshot& s) {
    if (!ooccooAvailable(s)) {
        return false;
    }
    Ooccoo& o = gM.oc;
    o = Ooccoo{};
    for (int w = 0; w < 2 && o.slot < 0; ++w) {
        if (dComIfGs_getSelectItemIndex(2 + w) == SLOT_18) {
            o.slot = w;
        }
    }
    if (o.slot < 0) {
        const bool emptyI = dComIfGs_getSelectItemIndex(2) >= INV_SLOTS;
        const bool emptyII = dComIfGs_getSelectItemIndex(3) >= INV_SLOTS;
        o.slot = emptyII ? 1 : emptyI ? 0 : 1;
        o.borrowed = true;
        o.savedSel = dComIfGs_getSelectItemIndex(2 + o.slot);
        o.savedMix = dComIfGs_getMixItemIndex(2 + o.slot);
        dComIfGs_setMixItemIndex(2 + o.slot, dItemNo_NONE_e);
        dComIfGs_setSelectItemIndex(2 + o.slot, SLOT_18);
    }
    o.frames = 0;
    detail::padHold = 0;
    detail::slotHold = std::uint8_t(1u << o.slot);
    return true;
}
void ooccooTick(int ticks, bool stageChanged) {
    Ooccoo& o = gM.oc;
    if (o.frames < 0) {
        return;
    }
    if (stageChanged) {
        ooccooRestore();
        return;
    }
    o.frames += ticks;
    const bool event = dComIfGp_event_runCheck();
    if (!o.released &&
        (o.frames >= TAP_HOLD || menuOpenNow() || dMeter2Info_getItemExplainWindowStatus() != 0 || event)) {
        ooccooRelease();
    }
    if (o.frames >= RESTORE_MARGIN && (event || o.frames >= RESTORE_CAP)) {
        ooccooRestore();
    }
}

// ------------------------------------------------------------ warp tab
bool warpUnlocked() { return dComIfGs_isEventBit(dSv_event_flag_c::M_021); }
// Portal warping from where Link stands (the field map's own warp button).
bool warpAllowed(stage_stag_info_class* info) {
    if (!warpUnlocked() || dComIfGp_event_runCheck() || !info) {
        return false;
    }
    const u32 type = dStage_stagInfo_GetSTType(info);
    if ((type != ST_FIELD && type != ST_CASTLE_TOWN) || !dComIfGp_getLinkPlayer()) {
        return false;
    }
    daAlink_c* link = daAlink_getAlinkActorClass();
    return link && daPy_py_c::getMidnaActor() && link->checkAcceptWarp();
}
bool warpMapMode() {
    dMw_c* window = dMeter2Info_getMenuWindowClass();
    dMenu_Fmap_c* fmap = window ? window->getMenuFmap() : nullptr;
    return fmap && fmap->isWarpMapMode();
}

// ------------------------------------------------------------ art and palette
bool artWanted(int n, bool dungeon, bool warp) {
    if (n < MAP_PATTERNS) {
        return !dungeon || n == MAP_DOOR_PATTERN;
    }
    return ART[n - MAP_PATTERNS].kind == MAP_PORTAL ? warp && !dungeon : dungeon;
}
// One texture per picture, copied out of its archive (the menus evict them).
void loadArt(bool dungeon, bool warp) {
    for (int n = 0; n < ART_COUNT; ++n) {
        if ((gM.artDone >> n & 1) || gM.artTries[n] >= 3 || !artWanted(n, dungeon, warp)) {
            continue;
        }
        if (n < MAP_PATTERNS) {
            const void* res = dComIfG_getObjectRes("Always", PATTERN_RES[n]);
            if (!res) {
                return;
            }
            ++gM.artTries[n];
            lower::Image image = lower::decodeTimg(res);
            if (image.valid()) {
                mapSetPattern(n, image);
                gM.artDone |= 1u << n;
            }
            lower::freeScratchImage(image);
            return;
        }
        const Art& art = ART[n - MAP_PATTERNS];
        // The Warp tab's portal glyph falls back to the dungeon map's warp icon.
        const bool fallback = art.kind == MAP_PORTAL && gM.artTries[n] >= 2;
        JKRArchive* arc = art.main2d && !fallback ? dComIfGp_getMain2DArchive() : dComIfGp_getDmapResArchive();
        if (!arc) {
            continue;  // not mounted here: later
        }
        ++gM.artTries[n];
        void* buffer = memalign(32, ART_BUFFER);
        if (!buffer) {
            return;
        }
        lower::Image image;
        if (arc->readResource(buffer, ART_BUFFER, 'TIMG', fallback ? ART[MAP_LV8_WARP].name : art.name) != 0) {
            image = lower::decodeTimg(buffer);
        }
        std::free(buffer);
        if (image.valid()) {
            setExtraIcon(ICON_EXTRA_BASE + MAP_ICON_KEY0 + art.kind, image);
            gM.artDone |= 1u << n;
        }
        return;
    }
}
bool drainMount() {
    if (!gM.mount || !gM.mount->sync()) {
        return gM.paletteReady;
    }
    if (JKRMemArchive* arc = gM.mount->getArchive()) {
        const void* dat = arc->getResource("dat/data.dat");
        if (dat && arc->getResSize(dat) >= u32(DMAP_GROUPS * 8)) {
            const auto* p = static_cast<const std::uint8_t*>(dat);
            for (int g = 0; g < DMAP_GROUPS; ++g) {
                gM.dmapPalette[g] = mapRgb5a3(std::uint16_t(p[g * 8] << 8 | p[g * 8 + 1]));
            }
            gM.paletteReady = true;
        }
        JKRUnmountArchive(arc);
    }
    gM.mount->destroy();
    gM.mount = nullptr;
    return gM.paletteReady;
}
// The dungeon map's palette: its own archive, mounted once and let go at once.
bool ensurePalette() {
    if (gM.paletteReady) {
        return true;
    }
    if (!gM.mount) {
        if (gM.mountTries >= 3) {
            for (int g = 0; g < DMAP_GROUPS; ++g) {
                gM.dmapPalette[g] = mapRgb5a3(DMAP_PALETTE[g]);
            }
            gM.paletteReady = true;
            return true;
        }
        ++gM.mountTries;
        gM.mount = mDoDvdThd_mountArchive_c::create("/res/FieldMap/res-d.arc", 2, mDoExt_getJ2dHeap());
        if (!gM.mount) {
            return false;
        }
    }
    return drainMount();
}
// The field's decoration pulse (renderingAmap_c::draw), as setAmapPaletteColor stores it.
std::uint32_t pulseColor(const std::uint8_t a[4], const std::uint8_t b[4], int period) {
    float t = 0;
    if (period > 0) {
        t = float(g_Counter.mCounter0 % unsigned(period)) / float(period);
    }
    const float s = 0.5f + 0.5f * std::sin(TAU * t - TAU * 0.5f);
    int c[4];
    for (int i = 0; i < 4; ++i) {
        c[i] = int(std::uint8_t(float(a[i]) + s * (float(b[i]) - float(a[i]))));
    }
    const int v = c[3] >= 0xE0 ? 0x8000 | (c[0] & 0xF8) << 7 | (c[1] & 0xF8) << 2 | (c[2] & 0xF8) >> 3
                               : (c[0] & 0xF0) << 4 | (c[1] & 0xF0) | (c[2] & 0xF0) >> 4 | (c[3] & 0xE0) << 7;
    return mapRgb5a3(std::uint16_t(v));
}

// ------------------------------------------------------------ names
void fetchNames(int top, int bottom) {
    if (gM.pictures % 15 != 0) {
        return;  // a lookup every half second at most
    }
    for (int f = bottom; f <= top; ++f) {
        const int i = f + 5;
        if (i < 0 || i >= MAP_FLOORS || gM.names[i][0] || !FLOOR_MSG[i] || gM.nameTries[i] >= 8) {
            continue;
        }
        ++gM.nameTries[i];
        char raw[64] = "";
        dMeter2Info_getString(FLOOR_MSG[i], TEXT_SPAN(raw, sizeof(raw)), nullptr);
        int n = 0;
        for (int k = 0; raw[k] && k < int(sizeof(raw)) && n < 15; ++k) {
            const std::uint8_t c = std::uint8_t(raw[k]);
            if (c == 0x1A) {  // message control tag: its second byte is its length
                const int len = k + 1 < int(sizeof(raw)) ? std::uint8_t(raw[k + 1]) : 0;
                k += std::max(len, 2) - 1;
                continue;
            }
            if (c >= 0x20 && c < 0x7F && !(n == 0 && c == ' ')) {
                gM.names[i][n++] = char(c);
            }
        }
        while (n > 0 && gM.names[i][n - 1] == ' ') {
            --n;
        }
        gM.names[i][n] = 0;
        return;
    }
}

// ------------------------------------------------------------ the list of paths
// One primitive's points, from the room's (x, z) vertex array.
void addPath(MapList& list, const BE(f32)* v, int vcount, const BE(u16)* idx, int n, MapPathKind kind, std::uint8_t index,
             float width = 0, bool outlined = false) {
    float* xz = idx ? list.add(kind, n, index, width, outlined) : nullptr;
    for (int i = 0; xz && i < n; ++i) {
        const int k = std::uint16_t(idx[i]);
        if (k >= vcount) {
            list.undo();
            return;
        }
        xz[2 * i] = float(v[2 * k]);
        xz[2 * i + 1] = float(v[2 * k + 1]);
    }
}
bool switchOn(int bit, int room) { return dComIfGs_isSwitch(bit, room) != 0; }
// renderingDAmap_c::isSwitch
bool groupShown(const dDrawPath_c::group_class* g, int room) {
    if (g->mSwbit == 0xFF) {
        return true;
    }
    const bool on = switchOn(g->mSwbit, room);
    gM.switches.note(g->mSwbit, room, on);
    return g->field_0x1 == 0 ? !on : on;
}

// ------------------------------------------------------------ the rooms' look
bool hasRoom(const std::uint32_t* bits, int r) { return (bits[r >> 5] >> (r & 31) & 1) != 0; }
RoomTable tableOf(int stay, const std::uint32_t* on, int r) {
    return r == stay ? TABLE_STAY : hasRoom(on, r) ? TABLE_ON : TABLE_OFF;
}
const std::uint8_t* roomColors(const MapLook& k, int r) { return COLORS[tableOf(k.stayColor, k.onColor, r)]; }
const std::uint8_t* roomWidths(const MapLook& k, int r) {
    return (k.mode == 1 ? WIDTHS : DWIDTHS)[tableOf(k.stayWidth, k.onWidth, r)];
}
// dMap_c::getColor's table: its own rule while one single-room map slides into the next.
RoomTable colorTable(const MapState& s, int r) {
    if (s.f8e == 2 && s.f8f >= 1 && s.f8f <= 5) {
        if (s.stay == s.f88) {
            return r == s.f88 ? TABLE_STAY : r == s.f84 ? TABLE_ON : TABLE_OFF;
        }
        return r == s.f88 ? TABLE_ON : r == s.f84 ? TABLE_STAY : TABLE_OFF;
    }
    return r == s.stay ? TABLE_STAY : visited(r) ? TABLE_ON : TABLE_OFF;
}
void readRooms(const MapState& s, const dMap_c* map, MapLook& k) {
    k.stayColor = k.stayWidth = -1;
    for (int layer = 0; layer < 2; ++layer) {
        for (int r = 0; r < 64; ++r) {
            if (!hasRoom(s.rooms + layer * 2, r)) {
                continue;
            }
            const bool shown = s.mode == 2 ? s.hasMap || r == s.stay || visited(r)
                               : s.rendAll ? map->isDrawRoom(r, s.stay)
                                           : r == s.single;
            if (!shown) {
                continue;
            }
            const std::uint32_t bit = 1u << (r & 31);
            k.drawn[layer * 2 + (r >> 5)] |= bit;
            const RoomTable color = colorTable(s, r);
            const RoomTable width = r == s.stay ? TABLE_STAY : visited(r) ? TABLE_ON : TABLE_OFF;
            if (color == TABLE_STAY) {
                k.stayColor = r;
            } else if (color == TABLE_ON) {
                k.onColor[r >> 5] |= bit;
            }
            if (width == TABLE_STAY) {
                k.stayWidth = r;
            } else if (width == TABLE_ON) {
                k.onWidth[r >> 5] |= bit;
            }
        }
    }
}
template <class Fn>
void forEachRoom(const MapLook& k, Fn&& fn) {
    for (int layer = 0; layer < 2; ++layer) {
        for (int r = 0; r < 64; ++r) {
            if (hasRoom(k.drawn + layer * 2, r)) {
                fn(dMpath_c::getRoomPointer(layer, r), r);
            }
        }
    }
}

// One room of the field map (renderingAmap_c::rendering): its floor's groups,
// polygons under lines. The bands start from the kind-2 lines, of any type.
void listFieldRoom(MapList& list, const MapLook& look, const dDrawPath_c::room_class* room, int r) {
    const int vcount = int(dMapRoomPositionBytes(room) / 8);
    const BE(f32)* v = room->mpFloatData;
    if (vcount <= 0 || !v) {
        return;
    }
    const std::uint8_t* colors = roomColors(look, r);
    const std::uint8_t* widths = roomWidths(look, r);
    const bool decorated = list.decoration[0] > 0 || list.decoration[1] > 0;
    const dDrawPath_c::floor_class* fl = room->mpFloor;
    for (int i = 0; fl && i < room->mFloorNum; ++i, ++fl) {
        if (fl->mFloorNo != look.floor) {
            continue;
        }
        const dDrawPath_c::group_class* g = fl->mpGroup;
        for (int j = 0; g && j < fl->mGroupNum; ++j, ++g) {
            if (!groupShown(g, r)) {
                continue;
            }
            const dDrawPath_c::poly_class* p = g->mpPoly;
            for (int k = 0; p && k < g->mPolyNum; ++k, ++p) {
                const int type = p->field_0x0;
                if ((type & 0x80) || (type & 0x3F) > 8 || p->mDataNum < 3) {
                    continue;
                }
                addPath(list, v, vcount, p->mpData, p->mDataNum, MapPathKind::strip, colors[type & 0x3F]);
            }
            const dDrawPath_c::line_class* l = g->mpLine;
            for (int k = 0; l && k < g->mLineNum; ++k, ++l) {
                const int type = l->field_0x0, kind = l->field_0x1;
                if ((type & 0x80) || l->mDataNum < 2) {
                    continue;
                }
                const bool outlined = kind == 2 && list.bands > 0;
                const int w = kind < 5 ? widths[kind] : 0;
                if (kind == 4) {  // two round passes (renderingDecoration)
                    if (decorated) {
                        addPath(list, v, vcount, l->mpData, l->mDataNum, MapPathKind::decoration, MAP_DECORATION_COLOR);
                    }
                } else if (w > 0 && (type & 0x3F) <= 8) {
                    addPath(list, v, vcount, l->mpData, l->mDataNum, MapPathKind::line, colors[type & 0x3F], float(w) / 6.0f, outlined);
                } else if (outlined) {
                    addPath(list, v, vcount, l->mpData, l->mDataNum, MapPathKind::outline, 0, 0, true);
                }
            }
        }
    }
}
// One room of the dungeon floor map (renderingDmap_c): every type drawn.
void listDungeonRoom(MapList& list, const MapLook& look, const dDrawPath_c::room_class* room, int r) {
    const int vcount = int(dMapRoomPositionBytes(room) / 8);
    const BE(f32)* v = room->mpFloatData;
    if (vcount <= 0 || !v) {
        return;
    }
    const std::uint8_t* colors = roomColors(look, r);
    const std::uint8_t* widths = roomWidths(look, r);
    const dDrawPath_c::floor_class* fl = room->mpFloor;
    for (int i = 0; fl && i < room->mFloorNum; ++i, ++fl) {
        if (fl->mFloorNo != look.floor) {
            continue;
        }
        const dDrawPath_c::group_class* g = fl->mpGroup;
        for (int j = 0; g && j < fl->mGroupNum; ++j, ++g) {
            if (!groupShown(g, r)) {
                continue;
            }
            const dDrawPath_c::poly_class* p = g->mpPoly;
            for (int k = 0; p && k < g->mPolyNum; ++k, ++p) {
                const int type = p->field_0x0 & 0x3F;
                if (type > 8 || p->mDataNum < 3) {
                    continue;
                }
                addPath(list, v, vcount, p->mpData, p->mDataNum, MapPathKind::strip, colors[type]);
            }
            const dDrawPath_c::line_class* l = g->mpLine;
            for (int k = 0; l && k < g->mLineNum; ++k, ++l) {
                const int type = l->field_0x0 & 0x3F, kind = l->field_0x1;
                const int w = kind < 5 ? widths[kind] : 0;
                if (w <= 0 || type > 8 || l->mDataNum < 2) {
                    continue;
                }
                // One screen pixel (two raster pixels) per GX line pixel (w / 6), never under one.
                const float px = std::max(2.0f, float(w) / 3.0f);
                addPath(list, v, vcount, l->mpData, l->mDataNum, MapPathKind::line, colors[type], px);
            }
        }
    }
}
// renderingPlusDoor_c::checkDispDoorS
bool doorShown(int p0, int p1, float y, int floor, int stay, bool rendAll, bool hasMap) {
    if (rendAll) {
        if (!hasMap && !(visited(p0) || p0 == stay) && !(visited(p1) || p1 == stay)) {
            return false;
        }
    } else if (p0 != stay && p1 != stay) {
        return false;
    }
    return floor == dMapInfo_c::calcFloorNo(y, true, p0) || floor == dMapInfo_c::calcFloorNo(y, true, p1);
}
// drawDoor1/drawDoor2: a 600 cm square of pattern 0 per door, turned with it.
// fn(x, z, angle, first palette index) for each door the map shows.
template <class Fn>
void forEachDoor(const MapState& s, Fn&& fn) {
    if (s.mode == 1 && s.disp != 1 && s.disp != 2) {
        return;
    }
    if (!(gM.artDone >> MAP_DOOR_PATTERN & 1u)) {
        return;  // none shows before its pattern is here
    }
    const bool rendAll = s.mode == 2 || s.rendAll, hasMap = s.mode == 2 && s.hasMap;
    for (int pass = 0; pass < 2; ++pass) {
        const dStage_KeepDoorInfo* info = pass == 0 ? dStage_GetKeepDoorInfo() : dStage_GetRoomKeepDoorInfo();
        if (!info) {
            continue;
        }
        const int count = std::clamp(info->mNum, 0, 0x40);
        for (int i = 0; i < count; ++i) {
            const stage_tgsc_data_class& door = info->mDrTgData[i];
            const u32 prm = door.base.parameters;
            const int p0 = (prm >> 13) & 0x3F, p1 = (prm >> 19) & 0x3F;
            const float y = door.base.position.y;
            if (!doorShown(p0, p1, y, s.floor, s.stay, rendAll, hasMap)) {
                continue;
            }
            BE(Vec) pos;
            pos.x = float(door.base.position.x);
            pos.y = y;
            pos.z = float(door.base.position.z);
            if (pass == 0) {
                dMapInfo_n::correctionOriginPos(s8(p0), &pos);
            }
            const float angle = float(s16(door.base.angle.y)) * TAU / 65536.0f;
            fn(float(pos.x), float(pos.z), angle, p0 == s.roomNow || p1 == s.roomNow ? DOOR_STAY : DOOR_OTHER);
        }
    }
}
void listDoors(MapList& list, const MapState& s) {
    forEachDoor(s, [&list](float x, float z, float angle, std::uint8_t index) {
        if (float* at = list.add(MapPathKind::door, 2, index)) {
            at[0] = x;
            at[1] = z;
            at[2] = 300.0f;
            at[3] = angle;
        }
    });
}
std::uint32_t doorsHash();
// The state forEachDoor reads besides the floor and the rooms.
void doorState(MapState& s) {
    s.doors = doorsHash() ^ (gM.artDone >> MAP_DOOR_PATTERN & 1u);
    s.roomNow = std::int8_t(dComIfGp_roomControl_getStayNo());
    s.floorRoom = std::int8_t(dMapInfo_c::mNowStayRoomNo);
    s.floorNow = dMapInfo_c::getNowStayFloorNoDecisionFlg() ? dMapInfo_c::getNowStayFloorNo() : MAP_NO_FLOOR;
    for (int r = 0; r < 64; ++r) {
        if (dStage_roomControl_c::getFileList2(r)) {
            s.placed[r >> 5] |= 1u << (r & 31);
        }
    }
}
std::uint32_t doorsHash() {
    std::uint32_t h = 2166136261u;
    for (int pass = 0; pass < 2; ++pass) {
        const dStage_KeepDoorInfo* info = pass == 0 ? dStage_GetKeepDoorInfo() : dStage_GetRoomKeepDoorInfo();
        if (!info) {
            continue;
        }
        const int count = std::clamp(info->mNum, 0, 0x40);
        h = (h ^ std::uint32_t(count)) * 16777619u;
        for (int i = 0; i < count; ++i) {
            h = (h ^ std::uint32_t(info->mDrTgData[i].base.parameters)) * 16777619u;
        }
    }
    return h;
}
void roomBits(std::uint32_t out[4]) {
    for (int layer = 0; layer < 2; ++layer) {
        for (int r = 0; r < 64; ++r) {
            if (dMpath_c::getRoomPointer(layer, r)) {
                out[layer * 2 + (r >> 5)] |= 1u << (r & 31);
            }
        }
    }
}
// The look `s` comes to, worked out again only when the state moved.
const MapLook& lookOf(const MapState& s, const dMap_c* map) {
    if (gM.lookValid && std::memcmp(&s, &gM.state, sizeof(s)) == 0) {
        return gM.look;
    }
    MapLook k = {};
    k.mode = s.mode;
    k.disp = s.disp;
    k.floor = s.floor;
    readRooms(s, map, k);
    forEachDoor(s, [&k](float x, float z, float angle, std::uint8_t index) {
        std::uint32_t words[3];
        const float place[3] = {x, z, angle};
        std::memcpy(words, place, sizeof(words));
        for (const std::uint32_t w : words) {
            k.doors = (k.doors ^ w) * 16777619u;
            k.doors ^= k.doors >> 15;  // a word's high bits reach the low ones
        }
        k.doors = (k.doors ^ index) * 16777619u;
    });
    gM.state = s;
    gM.look = k;
    gM.lookValid = true;
    return gM.look;
}
#if defined(DUSK_GAME_DIAGNOSTICS)
// With map-refresh.txt (N pictures) a map that did not change is listed and drawn
// again every N pictures as well, and the painter compares the two pictures: a
// difference is something the look does not hold.
int trialEvery() {
    static int every = -1;
    if (every < 0) {
        every = 0;
        if (std::FILE* f = std::fopen("sdmc:/3ds/zeldatp/map-refresh.txt", "rb")) {
            int n = 0;
            if (std::fscanf(f, "%d", &n) == 1 && n >= 2 && n <= 3000) {
                every = n;
            }
            std::fclose(f);
        }
    }
    return every;
}
#endif
// Why the list does not hold what the map shows any more, null while it does.
const char* listStale(const MapLook& look) {
    if (!gM.listValid || look.mode != gM.listed.mode || look.floor != gM.listed.floor) {
        return "new";
    }
    if (std::memcmp(&look, &gM.listed, sizeof(look)) != 0) {
        return "content";
    }
    if (gM.switches.moved(switchOn)) {
        return "switch";
    }
    if (gM.switches.full() && gM.sinceList >= LIST_REFRESH) {
        return "aged";
    }
#if defined(DUSK_GAME_DIAGNOSTICS)
    if (trialEvery() && gM.sinceList >= trialEvery()) {
        return "again";
    }
#endif
    return nullptr;
}
// The box around what shows: the strips and lines in a colour that can be seen.
// Clear and black colours do not count: field maps such as Snowpeak (F_SP114) lay
// translucent black polygons far around the coloured area.
Bounds contentBox(const MapList& list, const std::uint32_t (&visible)[2]) {
    Bounds b;
    for (const MapPath* p = list.begin(); p != list.end(); p = p->next()) {
        const int group = p->index >> 2;
        if ((p->kind != MapPathKind::strip && p->kind != MapPathKind::line) || !(visible[group >> 5] >> (group & 31) & 1)) {
            continue;
        }
        const float* xz = p->xz();
        for (int i = 0; i < p->points; ++i) {
            b.add(xz[2 * i], xz[2 * i + 1]);
        }
    }
    return b;
}
// Writes the list again when the map does not look as it says, and measures the box
// around it. False while the painter still draws from it: the map on the screen and
// its view stay as they are, and the next picture asks again.
template <class Write>
bool listMap(const MapLook& look, const std::uint32_t (&visible)[2], Write&& write) {
    ++gM.sinceList;
    const char* why = listStale(look);
#if defined(DUSK_GAME_DIAGNOSTICS)
    const u64 start = why ? svcGetSystemTick() : 0;
#endif
    if (why) {
        MapList* list = mapListTake();
        if (!list) {
            return false;
        }
        list->clear(BACK_INDEX);
        gM.switches.begin();
        write(*list);
        gM.switches.end();
        gM.list = list;
        gM.listed = look;
        gM.listValid = true;
        gM.sinceList = 0;
        gM.why = why;
    }
    if (why || std::memcmp(visible, gM.visible, sizeof(visible)) != 0) {
        std::memcpy(gM.visible, visible, sizeof(visible));
        gM.bounds = contentBox(*gM.list, visible);
    }
#if defined(DUSK_GAME_DIAGNOSTICS)
    if (why) {
        gM.listTicks = svcGetSystemTick() - start;
    }
#endif
    return true;
}
#if defined(DUSK_GAME_DIAGNOSTICS)
// The game thread's half of the line that the painter prints with the picture.
void noteList(MapView& v) {
    const MapList& list = *gM.list;
    char made[40] = "list kept", left[24] = "";
    if (gM.why) {
        std::snprintf(made, sizeof(made), "list %.2f ms on core %d", double(gM.listTicks) * 1000.0 / SYSCLOCK_ARM11,
                      int(svcGetProcessorID()));
    }
    if (list.missed) {
        std::snprintf(left, sizeof(left), " (%d left out)", list.missed);
    }
    std::snprintf(v.note, sizeof(v.note), "raster %s after %d pictures, %s, mode %d floor %d, %d switches%s, %d paths%s, %d points",
                  gM.why ? gM.why : "view", gM.sinceAsked, made, int(gM.listed.mode), int(gM.listed.floor), gM.switches.size(),
                  gM.switches.full() ? " (full)" : "", list.paths, left, list.points);
    const MapView& was = gM.asked;
    const bool sameView = v.cx == was.cx && v.cz == was.cz && v.cmPerPx == was.cmPerPx && v.unitCm == was.unitCm;
    v.same = gM.why && std::strcmp(gM.why, "again") == 0 && sameView ? gM.serial : 0;
}
#endif
// Asks the painter for the picture of the list in this view, when either is new.
void askPicture(MapView view) {
    ++gM.sinceAsked;
    // Start replacing the picture halfway through the 32-pixel gutter.
    const bool shifted = mapNeedsRecentering(view.cx - gM.asked.cx, view.cz - gM.asked.cz, view.cmPerPx);
    const bool scaled = std::fabs(view.cmPerPx - gM.asked.cmPerPx) > view.cmPerPx * 1e-4f ||
                        std::fabs(view.unitCm - gM.asked.unitCm) > view.unitCm * 1e-4f;
    const bool moved = shifted || (scaled && (!gM.view.glide || gM.sinceAsked >= GLIDE_REFRESH));
    if ((!gM.why && !moved) || !(view.cmPerPx > 0) || !std::isfinite(view.cx) || !std::isfinite(view.cz) || !mapListTake()) {
        return;
    }
#if defined(DUSK_GAME_DIAGNOSTICS)
    noteList(view);
#endif
    gM.serial = mapListGive(view);
    gM.asked = view;
    gM.sinceAsked = 0;
    gM.why = nullptr;
}
void dropMap() {
    mapListDrop();
    gM.serial = 0;
    gM.listValid = false;
}

// ------------------------------------------------------------ field map
bool fieldReady(const dMap_c* map) {
    return map && dMpath_c::isExistMapPathData() && dMpath_c::mLayerList && validRoom(map->mStayRoomNo) &&
           map->field_0x8d && map->field_0x58 > 0 && map->mTexSizeX > 0 && map->m_res;
}
void listField(MapList& list, const MapLook& look, const MapState& s, const dMap_prm_res_s* res) {
    // The soft dark outline under the paths (isDrawOutSideTrim): up to four
    // passes along the kind-2 outlines, wide and faint to narrow and dark.
    const int disp = look.disp;
    if (disp == 0 || disp == 2 || disp == 3 || disp == 4 || disp == 5) {
        const int base[MAP_BANDS] = {s16(res->field_0x1b0), s16(res->field_0x1b2), s16(res->field_0x1b4),
                                     s16(res->field_0x1b6)};
        list.bands = std::clamp<int>(s16(res->field_0x1ae), 0, MAP_BANDS);
        for (int b = 0; b < list.bands; ++b) {
            list.band[b] = float(base[b] > 0 ? std::min(255, base[b] + 6) : 0) / 12.0f;
        }
    }
    list.decoration[0] = float(res->field_0x1a8) / 6.0f;
    list.decoration[1] = float(res->field_0x1a9) / 6.0f;
    forEachRoom(look, [&](const dDrawPath_c::room_class* room, int r) { listFieldRoom(list, look, room, r); });
    listDoors(list, s);
}
void addFieldIcons(const dMap_c* map, const MapState& f, MapSnapshot& n, const FieldIcon* list, int count) {
    for (int i = 0; i < count; ++i) {
        const FieldIcon& spec = list[i];
        const int num = dTres_c::getTypeGroupNumber(spec.group);
        const float half = float(ICON_TEXELS[spec.group]) * n.texelUnits * 0.5f;
        dTres_c::typeGroupData_c* data = dTres_c::getFirstData(spec.group);
        for (int j = 0; j < num && data && n.iconCount < MAP_ICONS; ++j, data = dTres_c::getNextData(data)) {
            const BE(Vec)* pos = data->getPos();
            const float x = pos->x, z = pos->z;
            if (std::fabs(x - n.viewX) / n.cmPerUnit > SQ * 0.5f + half ||
                std::fabs(z - n.viewZ) / n.cmPerUnit > SQ * 0.5f + half) {
                continue;
            }
            if (!map->isDrawIconSingle(data->getConstDataPointer(), f.stay, f.floor, f.rendAll, true, pos)) {
                continue;
            }
            MapIcon& ic = n.icons[n.iconCount++];
            ic.x = x;
            ic.z = z;
            ic.kind = std::uint8_t(MAP_PATTERN + spec.pattern);
            ic.size = ICON_TEXELS[spec.group];
            ic.color = spec.group == 0 && data->getRoomNo() != f.stay ? 128 : spec.color;
        }
    }
}
// ------------------------------------------------------------ centred view
ViewKey viewKey(bool dungeon, int floor, int room) {
    ViewKey k = {};
    std::memcpy(k.stage, gM.stage, sizeof(k.stage) - 1);
    k.floor = std::int8_t(floor);
    k.room = std::int8_t(room);
    k.dungeon = dungeon;
    return k;
}
SavedView* findSaved(const ViewKey& k) {
    for (SavedView& v : gM.saved) {
        if (v.used && std::memcmp(&v.key, &k, sizeof(k)) == 0) {
            return &v;
        }
    }
    return nullptr;
}
// Limit the viewport, not just its centre. Keep a narrow axis near the
// middle even while the player explores a long corridor on the other axis.
void constrainView(View& v, const Bounds& b) {
    if (!b.any()) {
        return;
    }
    if (v.enlarged()) {
        // A follow centre can be right at an edge. Clamping to half a
        // window from that edge would move the arrow away from centre.
        v.cx = std::clamp(v.cx,b.x0,b.x1);
        v.cz = std::clamp(v.cz,b.z0,b.z1);
        return;
    }
    const float window = SQ * v.cmPerUnit;
    const auto limit = [window](float pos, float a, float end) {
        const float mid = (a + end) * 0.5f;
        const float span = end - a;
        // Allow a little travel when it fits, and room to see the outline at either end when enlarged.
        const float travel = span <= window ? std::min(0.05f * window, (window - span) * 0.5f)
                                            : (span - window) * 0.5f + std::min(0.05f * window, (span - window) * 0.5f);
        return std::clamp(pos, mid - travel, mid + travel);
    };
    v.cx = limit(v.cx, b.x0, b.x1);
    v.cz = limit(v.cz, b.z0, b.z1);
}
// The player moved the view: keep it for this map (the oldest entry makes room).
void saveView(bool pan) {
    View& v = gM.view;
    v.user = true;
    if (pan) {
        constrainView(v, gM.bounds);
        v.focus.manual(mapTime());
    } else {
        v.focus.zoom(mapTime(),v.cx,v.cz);
    }
    v.glide = false;
    SavedView* s = findSaved(v.key);
    if (!s) {
        s = &gM.saved[0];
        for (SavedView& e : gM.saved) {
            if (!e.used) {
                s = &e;
                break;
            }
            if (e.used < s->used) {
                s = &e;
            }
        }
        s->key = v.key;
    }
    s->cx = v.cx;
    s->cz = v.cz;
    s->cmPerUnit = v.cmPerUnit;
    s->used = std::max(1u, gM.pictures);
}
// Reset: forget this map's saved view and glide back to the centred one.
void forgetView() {
    if (SavedView* s = findSaved(gM.view.key)) {
        *s = SavedView{};
    }
    gM.view.focus.reset();
    gM.view.user = false;
    gM.view.glide = gM.view.valid;
}
// The view for map `k`: its saved one if the player left it moved, else centred
// on the content `b` (the map's own centre fx, fz when nothing shows yet).
// base is the map's cm per unit at zoom 1, lo..hi its zoom limits; the limits
// widen to take in the centred view, so Reset always reaches it.
void updateView(const ViewKey& k, const Bounds& b, float fx, float fz, float base, float lo, float hi) {
    View& v = gM.view;
    float ax = fx, az = fz, ac = base;
    if (b.any()) {
        ax = (b.x0 + b.x1) * 0.5f;
        az = (b.z0 + b.z1) * 0.5f;
        const float extent = std::max(b.x1 - b.x0, b.z1 - b.z0) / SQ;
        if (extent > 0) {
            // Prefer the normal zoom limit (lo), but never shrink a small map to a dot.
            ac = std::clamp(lo, extent / FIT_FILL, extent / SMALL_FILL);
        }
    }
    lo = std::min(lo, ac / 2.5f);  // + still zooms in from a centred view past the usual limit
    hi = std::max(hi, ac);
    if (!v.valid || std::memcmp(&v.key, &k, sizeof(k)) != 0) {
        const float priorZoom = v.valid && v.enlarged() && k.dungeon==v.key.dungeon &&
            (!k.dungeon || gM.dungeon.floorSel==FOLLOW) ? v.overview/v.cmPerUnit : 1.f;
        gM.pan = Pan{};
        v.focus.reset();
        v.key = k;
        v.valid = true;
        v.glide = false;
        v.user = false;
        if (const SavedView* s = findSaved(k)) {
            v.user = true;
            v.cx = s->cx;
            v.cz = s->cz;
            v.cmPerUnit = s->cmPerUnit;
        } else if (priorZoom>1.f) {
            v.user = true;
            v.cx=ax;
            v.cz=az;
            v.cmPerUnit=ac/priorZoom;
        }
    }
    v.overview=ac;
    v.overviewX=ax;
    v.overviewZ=az;
    if (!v.user) {
        if (v.glide) {
            v.cx += (ax - v.cx) * GLIDE;
            v.cz += (az - v.cz) * GLIDE;
            v.cmPerUnit += (ac - v.cmPerUnit) * GLIDE;
            v.glide = std::fabs(ax - v.cx) > ac * 0.5f || std::fabs(az - v.cz) > ac * 0.5f || std::fabs(ac - v.cmPerUnit) > ac * 0.01f;
        }
        if (!v.glide) {
            v.cx = ax;
            v.cz = az;
            v.cmPerUnit = ac;
        }
    }
    v.lo = lo;
    v.hi = hi;
    v.cmPerUnit = std::clamp(v.cmPerUnit, lo, hi);
    if (!v.user && !v.glide) constrainView(v,b);
}

// Use the same map-space position (including room transforms) for the
// marker, map raster and icons. Do not follow a hollow cursor on a floor
// the player chose to inspect.
void positionView(MapSnapshot& n, bool havePlayer, bool sameFloor) {
    View& v = gM.view;
    if (havePlayer) {
        const Vec p = dMapInfo_n::getMapPlayerPos();
        if (std::isfinite(p.x) && std::isfinite(p.z)) {
            n.link = true;
            n.linkX = quantize(p.x, v.cmPerUnit * .5f);
            n.linkZ = quantize(p.z, v.cmPerUnit * .5f);
            n.linkAngle = quantizeAngle(dMapInfo_n::getMapPlayerAngleY());
        }
    }
    if (!v.user || !sameFloor || (v.enlarged() && !n.link)) return;
    const float x = v.enlarged() ? n.linkX : v.overviewX;
    const float z = v.enlarged() ? n.linkZ : v.overviewZ;
    v.focus.update(mapTime(),gM.pan.active,x,z,SQ*v.cmPerUnit,v.cx,v.cz);
}

void readField(MapSnapshot& n, dMap_c* map, stage_stag_info_class* info, int disp, bool hudUp) {
    n.dungeon = false;
    if (disp < 0 || !info || !fieldReady(map)) {
        if (hudUp) {
            gM.absent = std::min(gM.absent + 1, NO_MAP_GRACE);  // a load does not count
        }
        n.mode = gM.absent < NO_MAP_GRACE ? MapMode::loading : MapMode::none;
        gM.listValid = false;
        return;
    }
    gM.absent = 0;
    n.mode = MapMode::field;
    const float texSize = map->mTexSizeX, cmPerTexel = map->field_0x58;
    MapState f = {};
    f.mode = 1;
    f.disp = std::uint8_t(disp);
    f.stay = map->mStayRoomNo;
    f.f80 = map->field_0x80;
    f.f84 = map->field_0x84;
    f.f88 = map->field_0x88;
    f.f8e = map->field_0x8e;
    f.f8f = map->field_0x8f;
    f.single = f.f8e == 2 && f.f8f <= 6 ? f.f80 : f.stay;  // dMap_c::getRoomNoSingle, uncached
    f.floor = dMapInfo_c::getNowStayFloorNoDecisionFlg() ? dMapInfo_c::getNowStayFloorNo() : 0;
    f.rendAll = map->isRendAllRoom();
    f.hasMap = map->hasMap();
    f.visitedGen = dSv_visitedRoomGeneration();
    roomBits(f.rooms);
    if (disp == 1 || disp == 2) {
        doorState(f);
    }
    const dMap_prm_res_s* res = map->m_res;
    for (int g = 0; g < 51; ++g) {
        n.palette[g] = mapRgb5a3(std::uint16_t(res->palette_data[g].field_0x0.color));
    }
    std::uint32_t visible[2];
    mapVisibility(visible, n.palette);
    const MapLook& look = lookOf(f, map);
    const float base = texSize * cmPerTexel / SQ;
    const bool listed = listMap(look, visible, [&](MapList& list) { listField(list, look, f, res); });
    if (listed) {
        // Centred on the drawn content, or the view the player left here.
        updateView(viewKey(false, f.floor, f.rendAll ? -1 : f.single), gM.bounds, map->mCenterX, map->mCenterZ, base,
                   base / FIELD_ZOOM_MAX, base / FIELD_ZOOM_MIN);
    } else if (!gM.view.valid) {
        n.mode = MapMode::loading;
        return;
    }
    positionView(n,daPy_getPlayerActorClass()!=nullptr,true);
    const View& v = gM.view;
    const float cmPerUnit = v.cmPerUnit, zoom = base / cmPerUnit;
    const float cx = v.cx, cz = v.cz;
    // Zoomed in, lines and markers keep their world size up to FIELD_MARK_ZOOM, then their screen size.
    const float markZoom = std::clamp(zoom, 1.0f, FIELD_MARK_ZOOM);
    gM.cmPerUnit = cmPerUnit;
    n.zoom = zoom;
    n.cmPerUnit = cmPerUnit;
    n.texelUnits = SQ * markZoom / texSize;
    n.viewX = quantize(cx, cmPerUnit * 0.5f);
    n.viewZ = quantize(cz, cmPerUnit * 0.5f);
    // Palette (read above from the live minimap resource): the decoration pulse every fourth picture.
    if (gM.list && gM.list->decorated) {
        if (gM.pictures % 4 == 0 || !gM.pulse[0]) {
            const std::uint8_t a0[4] = {res->field_0x198, res->field_0x199, res->field_0x19a, res->field_0x19b};
            const std::uint8_t b0[4] = {res->field_0x19c, res->field_0x19d, res->field_0x19e, res->field_0x19f};
            const std::uint8_t a1[4] = {res->field_0x1a0, res->field_0x1a1, res->field_0x1a2, res->field_0x1a3};
            const std::uint8_t b1[4] = {res->field_0x1a4, res->field_0x1a5, res->field_0x1a6, res->field_0x1a7};
            gM.pulse[0] = pulseColor(a0, b0, s16(res->field_0x1aa));
            gM.pulse[1] = pulseColor(a1, b1, s16(res->field_0x1ac));
        }
        n.palette[0x2D] = gM.pulse[0];
        n.palette[0x2E] = gM.pulse[1];
    }
    // Cursors (afterDrawPath): restart under the markers, Link between them.
    const int restartRoom = dComIfGs_getRestartRoomNo();
    if (validRoom(restartRoom)) {
        const Vec p = dMapInfo_n::getMapRestartPos();
        if (dMapInfo_c::calcFloorNo(p.y, true, restartRoom) == f.floor) {
            n.restart = true;
            n.restartX = p.x;
            n.restartZ = p.z;
            n.restartAngle = quantizeAngle(dMapInfo_n::getMapRestartAngleY());
            n.restartColor = f.stay == restartRoom ? 0x7C : 0x80;
        }
    }
    addFieldIcons(map, f, n, ICONS_BEFORE, int(sizeof(ICONS_BEFORE) / sizeof(ICONS_BEFORE[0])));
    n.iconsBeforeLink = n.iconCount;
    addFieldIcons(map, f, n, ICONS_AFTER, int(sizeof(ICONS_AFTER) / sizeof(ICONS_AFTER[0])));
    if (listed) {
        // The list's widths count texels of the game's map, at this zoom.
        askPicture({cx, cz, cmPerUnit * SQ / float(MAP_RASTER), cmPerTexel * markZoom / zoom, mapRasterTag(false, 0)});
    }
    n.viewMoved = v.user;
    n.canZoomIn = cmPerUnit > v.lo * 1.001f;
    n.canZoomOut = cmPerUnit < v.hi * 0.999f;
}

// ------------------------------------------------------------ dungeon map
bool dungeonIconShown(const dTres_c::data_s* d, int floor, int stay, bool hasMap, bool compass) {
    const int room = d->mRoomNo;
    const bool here = dMapInfo_c::calcFloorNo(d->mPos.y, true, room) == floor;
    const bool roomShown = hasMap || room == stay || visited(room);
    const bool cp = compass && here;
    const bool closed = d->mNo == 0xFF || !dComIfGs_isTbox(d->mNo);
    const bool switched = d->mSwBit == 0xFF || dComIfGs_isSwitch(d->mSwBit, room);
    // renderingDmap_c::isDrawIconSingle2
    switch (dTres_c::getTypeToTypeGroupNo(d->mType)) {
    case 0: return cp && d->mNo != 0xFF && !dComIfGs_isTbox(d->mNo);
    case 2: return cp && !dComIfGs_isTbox(d->mNo);
    case 1:
    case 8: return here && roomShown;
    case 5: return closed && switched && here;
    case 3: return cp && switched && !dComIfGs_isStageBossEnemy();
    case 9:
    case 12: return cp && closed;
    case 11: return cp;
    case 15: return cp && (d->mNo == 0xFF || dComIfGs_isTbox(d->mNo));
    case 16: return !dComIfGs_isStageBossEnemy() && cp && closed;
    default: return false;
    }
}
void readDungeon(const Snapshot& s, MapSnapshot& n) {
    n.dungeon = true;
    s8 top = 0, bottom = 0;
    dMpath_c::getTopBottomFloorNo(&top, &bottom);
    if (top < bottom) {
        top = bottom;
    }
    const bool known = dMapInfo_c::getNowStayFloorNoDecisionFlg() != 0;
    const int linkFloor = known ? dMapInfo_c::getNowStayFloorNo() : MAP_NO_FLOOR;
    DungeonView& d = gM.dungeon;
    const int floor = std::clamp(d.floorSel != FOLLOW ? d.floorSel : known ? linkFloor : int(bottom), int(bottom), int(top));
    n.topFloor = top;
    n.bottomFloor = bottom;
    n.floor = std::int8_t(floor);
    n.linkFloor = std::int8_t(linkFloor);
    int bossFloor = 0;
    n.bossFloor = dTres_c::getBossIconFloorNo(&bossFloor) ? std::int8_t(bossFloor) : std::int8_t(MAP_NO_FLOOR);
    fetchNames(top, bottom);
    std::memcpy(n.floorName, gM.names, sizeof(n.floorName));
    const int stay = dComIfGp_roomControl_getStayNo();
    const bool hasMap = dMapInfo_n::chkGetMap();
    // Floors with something to show: all with the map, else the visited ones.
    if (hasMap) {
        n.floorAvail = 0x1FFF;
    } else {
        for (int layer = 0; layer < 2; ++layer) {
            for (int r = 0; r < 64; ++r) {
                const dDrawPath_c::room_class* room = dMpath_c::getRoomPointer(layer, r);
                if (!room || (r != stay && !visited(r))) {
                    continue;
                }
                const dDrawPath_c::floor_class* fl = room->mpFloor;
                for (int i = 0; fl && i < room->mFloorNum; ++i, ++fl) {
                    const int bit = fl->mFloorNo + 5;
                    if (bit >= 0 && bit < MAP_FLOORS) {
                        n.floorAvail = std::uint16_t(n.floorAvail | 1u << bit);
                    }
                }
            }
        }
    }
    // Floor change: a quick fade through dark instead of a hard swap.
    if (floor != d.shown) {
        if (d.shown != MAP_NO_FLOOR) {
            d.fade = 1;
        }
        d.shown = floor;
    }
    if (d.fade > 0) {
        d.fade *= DECAY_SOFT;
        if (d.fade < ZERO) {
            d.fade = 0;
        }
    }
    n.fade = d.fade;
    if (s.winStatus == 5) {
        n.mode = MapMode::onMain;  // the game's own dungeon map is up
        return;
    }
    const float sizeX = dMpath_c::getSizeX(), sizeZ = dMpath_c::getSizeZ(), size = std::max(sizeX, sizeZ);
    if (!ensurePalette() || !(size > 0)) {
        n.mode = MapMode::loadingFloor;
        return;
    }
    n.mode = MapMode::dungeon;
    // Centred on this floor's drawn rooms, or the view the player left on it.
    MapState st = {};
    st.mode = 2;
    st.floor = floor;
    st.stay = st.single = stay;
    st.hasMap = hasMap;
    st.visitedGen = dSv_visitedRoomGeneration();
    roomBits(st.rooms);
    doorState(st);
    std::uint32_t visible[2];
    mapVisibility(visible, gM.dmapPalette);
    const MapLook& look = lookOf(st, nullptr);
    const float base = size / (DMAP_FIT * SQ);  // zoom 1: the whole dungeon in the window
    const bool listed = listMap(look, visible, [&](MapList& list) {
        forEachRoom(look, [&](const dDrawPath_c::room_class* room, int r) { listDungeonRoom(list, look, room, r); });
        listDoors(list, st);
    });
    if (listed) {
        updateView(viewKey(true, floor, -1), gM.bounds, dMpath_c::getCenterX(), dMpath_c::getCenterZ(), base,
                   base / DUNGEON_ZOOM_MAX, base);
    } else if (!gM.view.valid) {
        n.mode = MapMode::loadingFloor;
        return;
    }
    positionView(n,known && validRoom(stay) && daPy_getPlayerActorClass(),linkFloor==floor);
    n.linkHere = n.link && linkFloor==floor;
    const View& v = gM.view;
    const float cmPerUnit = v.cmPerUnit, zoom = base / cmPerUnit;
    const float cx = v.cx, cz = v.cz;
    gM.cmPerUnit = cmPerUnit;
    n.zoom = zoom;
    n.cmPerUnit = cmPerUnit;
    n.viewX = quantize(cx, cmPerUnit * 0.5f);
    n.viewZ = quantize(cz, cmPerUnit * 0.5f);
    for (int g = 0; g < DMAP_GROUPS; ++g) {
        n.palette[g] = gM.dmapPalette[g];
    }
    // Link on every floor: solid on his own, hollow on the others.
    const bool compass = dMapInfo_n::chkGetCompass();
    for (const DungeonIcon& spec : DUNGEON_ICONS) {
        const int num = dTres_c::getTypeGroupNumber(spec.group);
        dTres_c::typeGroupData_c* data = dTres_c::getFirstData(spec.group);
        for (int j = 0; j < num && data && n.iconCount < MAP_ICONS - 1; ++j, data = dTres_c::getNextData(data)) {
            if (!dungeonIconShown(data->getConstDataPointer(), floor, stay, hasMap, compass)) {
                continue;
            }
            const BE(Vec)* pos = data->getPos();
            MapIcon& ic = n.icons[n.iconCount++];
            ic.x = pos->x;
            ic.z = pos->z;
            ic.kind = spec.kind;
            if (spec.firstOnly) {
                break;
            }
        }
    }
    const int restartRoom = dComIfGs_getRestartRoomNo();
    if (validRoom(restartRoom)) {
        const Vec p = dMapInfo_n::getMapRestartPos();
        if (dMapInfo_c::calcNowStayFloorNo(p.y, true) == floor) {
            MapIcon& ic = n.icons[n.iconCount++];
            ic.x = p.x;
            ic.z = p.z;
            ic.rot = dMapInfo_n::getMapRestartAngleY();
            ic.kind = MAP_RESTART;
        }
    }
    if (listed) {
        const float cmPerPx = cmPerUnit * SQ / float(MAP_RASTER);
        askPicture({cx, cz, cmPerPx, cmPerPx, mapRasterTag(true, floor)});
    }
    n.viewMoved = v.user || d.floorSel != FOLLOW;
    n.canZoomIn = cmPerUnit > v.lo * 1.001f;
    n.canZoomOut = cmPerUnit < v.hi * 0.999f;
}

// ------------------------------------------------------------ frame
bool stageChanged() {
    const char* stage = dComIfGp_getStartStageName();
    if (!stage || std::strncmp(stage, gM.stage, sizeof(gM.stage) - 1) == 0) {
        return false;
    }
    std::strncpy(gM.stage, stage, sizeof(gM.stage) - 1);
    gM.stage[sizeof(gM.stage) - 1] = 0;
    gM.lookValid = false;
    gM.view.valid = false;
    gM.dungeon = DungeonView{};
    gM.pickOpen = false;
    gM.pickT = 0;
    gM.pan = Pan{};
    gM.absent = 0;
    std::memset(gM.names, 0, sizeof(gM.names));
    std::memset(gM.nameTries, 0, sizeof(gM.nameTries));
    dropMap();
    return true;
}
float sqX(const MapSnapshot& m) { return m.dungeon ? SQ_X_DUNGEON : SQ_X_FIELD; }
void zoomStep(bool in) {
    View& v = gM.view;
    const float c = std::clamp(in ? v.cmPerUnit / 1.25f : v.cmPerUnit / 0.75f, v.lo, v.hi);  // a pinch step of 250 milli
    if (!v.valid || std::fabs(c - v.cmPerUnit) < v.cmPerUnit * 1e-4f) {
        companionSound(Z2SE_SYS_ERROR);
        return;
    }
    v.cmPerUnit = c;
    saveView(false);
    companionSound(Z2SE_SY_CURSOR_ITEM);
}
}  // namespace

void readMap(Snapshot& s) {
    ++gM.pictures;
    const unsigned tick = &duskNativeLogicTick ? duskNativeLogicTick : gM.pictures;
    const int ticks = gM.tickSeen ? std::clamp(int(tick - gM.lastTick), 0, 30) : 0;
    gM.tickSeen = true;
    gM.lastTick = tick;
    const bool changed = stageChanged();
    ooccooTick(ticks, changed);
    if (gM.mount) {
        drainMount();  // never leave a mount in flight
    }
    const bool visible = s.ui.page == Page::map || (s.ui.prevPage == Page::map && s.ui.pageT < DONE);
    if (!visible) {
        return;
    }
    stage_stag_info_class* info = dComIfGp_getStageStagInfo();
    dMeterMap_c* meter = dMeter2Info_getMeterMapClass();
    dMap_c* map = meter ? meter->getDMap() : nullptr;
    const int disp = dispType(info);
    const bool dungeon = map && disp == 1 && dMpath_c::isExistMapPathData() && dMpath_c::mLayerList;
    if (dungeon != gM.wasDungeon) {
        gM.pickOpen = false;
        gM.pan = Pan{};
        dropMap();
    }
    gM.wasDungeon = dungeon;
    MapSnapshot n;
    n.warpUnlocked = warpUnlocked();
    n.warpClickable = n.warpUnlocked && (s.winStatus == 4 || (warpAllowed(info) && !s.menuOpen));
    n.portalsShown = s.winStatus == 4 && warpMapMode();
    const int oc = ooccooItem();
    n.ooccoo = ooccooAvailable(s);
    n.ooccooJr = oc == dItemNo_DUNGEON_BACK_e;
    if (n.ooccoo) {
        companionWantIcon(oc);
    }
    loadArt(dungeon, n.warpUnlocked);
    if (dungeon) {
        readDungeon(s, n);
    } else {
        readField(n, map, info, disp, meter && info);
    }
    // Floor picker: open only over a drawn floor map with floors to pick.
    if (!n.dungeon || n.mode != MapMode::dungeon || floorCount(n.topFloor, n.bottomFloor) <= 1) {
        gM.pickOpen = false;
    }
    if (gM.pickOpen) {
        gM.pickT += (1 - gM.pickT) * RATE_FAST;
        if (gM.pickT > DONE) {
            gM.pickT = 1;
        }
    } else if (gM.pickT > 0) {
        gM.pickT *= DECAY_FAST;
        if (gM.pickT < ZERO) {
            gM.pickT = 0;
        }
    }
    n.pickOpen = gM.pickOpen;
    n.pickT = gM.pickT;
    n.raster = gM.serial;
    s.map = n;
}

bool mapModalTouch(Snapshot& s, float x, float y) {
    if (!gM.pickOpen) {
        return gM.pickT > 0;  // closing: let it finish
    }
    const MapSnapshot& m = s.map;
    const int count = floorCount(m.topFloor, m.bottomFloor);
    int sel = 0;
    for (int i = 0; i < count; ++i) {
        if (m.topFloor - i == m.floor) {
            sel = i;
        }
    }
    const float top = listTop(count, sel);
    gM.pickOpen = false;
    for (int i = count - 1; i >= 0; --i) {
        const int floor = m.topFloor - i;
        const float ry = rowY(top, i, gM.pickT);
        const int bit = floor + 5;
        const bool has = bit >= 0 && bit < MAP_FLOORS && (m.floorAvail >> bit & 1) != 0;
        if (!inBox(x, y, ROW_X0, ry, ROW_X1, ry + ROW_H) || (!has && floor != m.floor)) {
            continue;
        }
        gM.dungeon.floorSel = floor;
        companionSound(Z2SE_SY_CURSOR_OK);
        return true;
    }
    companionSound(Z2SE_SY_CURSOR_CANCEL);
    return true;
}

bool mapTouchDown(Snapshot& s, float x, float y) {
    const MapSnapshot& m = s.map;
    if (s.ui.pageT < 1) {
        return false;
    }
    if (m.ooccoo && buttonHit(x, y, OOCCOO_X0, OOCCOO_X1)) {
        if (!ooccooRequest(s)) {
            companionSound(Z2SE_SYS_ERROR);
        }
        return true;
    }
    if (m.mode != MapMode::field && m.mode != MapMode::dungeon) {
        return false;
    }
    if (buttonHit(x, y, ZOOM_OUT_X0, ZOOM_OUT_X1)) {
        zoomStep(false);
        return true;
    }
    if (buttonHit(x, y, ZOOM_IN_X0, ZOOM_IN_X1)) {
        zoomStep(true);
        return true;
    }
    if (buttonHit(x, y, RESET_X0, RESET_X1)) {
        if (m.dungeon) {
            gM.dungeon.floorSel = FOLLOW;  // back to Link's floor too
        }
        forgetView();
        companionSound(Z2SE_SY_CURSOR_OK);
        return true;
    }
    if (inBox(x, y, sqX(m), SQ_Y, sqX(m) + SQ, SQ_Y + SQ)) {
        gM.pan = Pan{true, false, x, y, x, y};
        return true;
    }
    return false;
}

// Drags pan the map with the finger once past a small slop.
void mapTouchMove(Snapshot&, float x, float y) {
    Pan& p = gM.pan;
    if (!p.active) {
        return;
    }
    if (!p.armed) {
        const float dx = x - p.startX, dy = y - p.startY;
        if (dx * dx + dy * dy <= PAN_SLOP * PAN_SLOP) {
            return;
        }
        p.armed = true;
    }
    const float dx = (x - p.lastX) * gM.cmPerUnit, dz = (y - p.lastY) * gM.cmPerUnit;
    p.lastX = x;
    p.lastY = y;
    if (!gM.view.valid) {
        return;
    }
    gM.view.cx -= dx;
    gM.view.cz -= dz;
    saveView(true);
}

void mapTouchUp(Snapshot&, float, float) {
    if (gM.pan.active && (gM.pan.armed || gM.view.focus.displaced()))
        gM.view.focus.manual(mapTime());
    gM.pan = Pan{};
}

void mapContextTap(Snapshot& s) {
    const MapSnapshot& m = s.map;
    if (m.dungeon) {
        if (m.mode == MapMode::dungeon && floorCount(m.topFloor, m.bottomFloor) > 1) {
            gM.pickOpen = !gM.pickOpen;
            companionSound(Z2SE_SY_CURSOR_OK);
        } else {
            companionSound(Z2SE_SYS_ERROR);
        }
        return;
    }
    if (!warpUnlocked()) {
        companionSound(Z2SE_SYS_ERROR);
        return;
    }
    if (dMeter2Info_getWindowStatus() == 4) {
        detail::warpToggleReq = true;  // the field map is open: its portal view
        companionSound(Z2SE_SY_CURSOR_OK);
    } else if (!menuOpenNow() && warpAllowed(dComIfGp_getStageStagInfo())) {
        detail::warpReq = true;
        companionSound(Z2SE_WARP_MAP_ON);
    } else {
        companionMessage("Can't warp from here", MESSAGE_FRAMES, true);
        companionSound(Z2SE_SYS_ERROR);
    }
}

void mapPageChanged(Snapshot& s) {
    gM.view.focus.reset();
    gM.pickOpen = false;
    gM.pickT = 0;
    gM.pan = Pan{};
    s.map.pickOpen = false;
    s.map.pickT = 0;
}

int mapBorrowedSlot() { return gM.oc.frames >= 0 && gM.oc.borrowed ? gM.oc.slot : -1; }
int mapBorrowedSelectIndex() { return mapBorrowedSlot() >= 0 ? gM.oc.savedSel : -1; }

}  // namespace dusk::companion
