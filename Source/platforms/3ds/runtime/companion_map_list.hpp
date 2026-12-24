#pragma once
#include <atomic>
#include <cstdint>

// What the lower screen's map is drawn from, and whose turn it is with it. The
// game thread copies the paths of the map into a list, and the painter draws the
// picture from the list (companion_map.cpp), on core 3: it reads nothing of the
// game. Drawn by the game thread it took 12 to 16 ms for a field, a late picture
// each time. No game headers: the host tests and the Mac preview write their own.
namespace dusk::companion {

constexpr std::uint8_t MAP_DECORATION_COLOR = 0xB4;  // palette index of its wide pass, 4 more the narrow one
constexpr std::uint8_t MAP_BAND_COLOR = 0xBC;        // of the outline's widest band, 4 more each next one
constexpr int MAP_BANDS = 4;
constexpr int MAP_DOOR_PATTERN = 0;  // both kinds of map draw their doors with it

enum class MapPathKind : std::uint8_t {
    strip,       // a triangle strip
    line,
    decoration,  // a line drawn twice, with round ends: MapList::decoration
    outline,     // not drawn: only the bands start from it
    door,        // (x, z) and (half its side in cm, angle)
};
struct MapPath {
    float width;  // of a line, in MapView::unitCm
    std::uint8_t points, index;
    MapPathKind kind;
    bool outlined;  // the bands start from it too
    const float* xz() const { return reinterpret_cast<const float*>(this + 1); }
    const MapPath* next() const { return reinterpret_cast<const MapPath*>(xz() + 2 * points); }
};
static_assert(sizeof(MapPath) == 8, "a path's head takes one cell of the list");

// The paths in the order they are drawn, each followed by its points: (x, z), cm.
class MapList {
public:
    // Eight bytes each, a path's head or a point. The largest map of the disc,
    // Hyrule Field, takes 5,512 with every path of every room, and doors at most 384.
    static constexpr int CELLS = 8192;

    std::uint8_t back = 0;             // palette index of the ground
    int bands = 0;                     // of the soft outline under the paths, widest first
    float band[MAP_BANDS] = {};        // half their widths, in MapView::unitCm
    float decoration[2] = {};          // widths of its two passes
    int paths = 0, points = 0;
    int missed = 0;                    // paths left out because the list was full
    bool decorated = false;            // a decoration is among them

    void clear(std::uint8_t ground) {
        back = ground;
        bands = paths = points = missed = cells = 0;
        decoration[0] = decoration[1] = 0;
        decorated = false;
    }
    // A path for the caller to fill: room for `count` points, null when it does not fit.
    float* add(MapPathKind kind, int count, std::uint8_t index, float width = 0, bool outlined = false) {
        if (count < 1 || count > 255 || cells + 1 + count > CELLS) {
            ++missed;
            return nullptr;
        }
        last = cells;
        cells += 1 + count;
        ++paths;
        points += count;
        decorated = decorated || kind == MapPathKind::decoration;
        auto* path = reinterpret_cast<MapPath*>(memory + 8 * last);
        *path = {width, std::uint8_t(count), index, kind, outlined};
        return const_cast<float*>(path->xz());
    }
    // Takes the path just added back: one of its points does not exist.
    void undo() {
        --paths;
        points -= cells - last - 1;
        cells = last;
    }
    const MapPath* begin() const { return reinterpret_cast<const MapPath*>(memory); }
    const MapPath* end() const { return reinterpret_cast<const MapPath*>(memory + 8 * cells); }

private:
    int cells = 0, last = 0;
    alignas(8) unsigned char memory[8 * CELLS];
};

// How to draw the list this time: the same list gives the picture of any view.
struct MapView {
    float cx = 0, cz = 0;   // world cm at the picture's centre
    float cmPerPx = 1;
    float unitCm = 1;       // what the list's widths count: a texel of the game's map, or a pixel
    std::uint16_t tag = 0;  // mapRasterTag()
#if defined(DUSK_GAME_DIAGNOSTICS) || defined(DUSK_TEST_MAP_TILES)
    std::uint32_t same = 0;  // the picture with this serial must be equal to it (map-refresh.txt)
    char note[160] = "";     // the game thread's half of the log line
#endif
};

// The list, its view and the spare picture have one owner at a time, and one word
// names it: 0 the game thread, DRAWING the painter, any other value a finished list
// of that serial, which nobody writes until one of the two takes it. The painter
// takes it to draw it, and only when its snapshot names it; the game thread takes
// it back to write another. Nobody waits: a refusal is asked again a picture later,
// and the map shown stays until then.
class MapTurn {
public:
    static constexpr std::uint32_t DRAWING = 0xffffffffu;
    // Game thread. False while the painter draws.
    bool takeBack() {
        std::uint32_t now = word.load(std::memory_order_acquire);
        // A finished list: compared, for the painter may be taking it right now.
        return now == 0 || (now != DRAWING && word.compare_exchange_strong(now, 0, std::memory_order_acquire));
    }
    void give(std::uint32_t serial) { word.store(serial, std::memory_order_release); }
    // Painter.
    bool take(std::uint32_t serial) {
        return serial != 0 && word.compare_exchange_strong(serial, DRAWING, std::memory_order_acquire, std::memory_order_relaxed);
    }
    void done() { word.store(0, std::memory_order_release); }

private:
    std::atomic<std::uint32_t> word{0};
};

#if defined(DUSK_GAME_DIAGNOSTICS) || defined(DUSK_TEST_MAP_TILES)
struct MapTrial {
    // Game thread only.
    bool onGameThread = false;            // A/B "mapjob": it draws the picture, the painter shows it
    unsigned byPainter = 0, byGame = 0;   // pictures asked for, by who draws them
    // The painter's.
    std::atomic<unsigned> again{}, different{};  // MapView::same: compared, not equal
};
inline MapTrial mapTrial;
#endif

}  // namespace dusk::companion
