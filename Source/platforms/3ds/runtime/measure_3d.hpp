#pragma once
// Measures what the ways of drawing the stereoscopic 3D give, without buttons.
// Portable; host test: Tools/3ds/test_measure_3d.py.
//
// `measure-3d.txt` in /3ds/zeldatp starts it. The run visits the places of that
// file (or the list below) and stands still in each, then turns the camera. The
// three ways take turns in the same place and in one start of the program: thirty
// pictures a second, the second picture after the logic, and the second picture
// during the logic. The order is mirrored, so a drift in time cancels out. One
// row of CSV is written for every stretch and the game then closes itself.
//
// A line of the file: STAGE ROOM POINT [LAYER], as in boot-stage.txt; or
// `seconds N` for the length of a stretch, or `ways 30 forced phases` for the
// ways that take turns.
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <string_view>
#include <atomic>
#include "boot_stage.hpp"

namespace dusk::native::measure3d {
// `forced` draws the second image although it does not fit: what it costs in
// truth. `phases` is `thirty` with the GPU's time told by part of the picture.
// The next five are `phases` with a part of the GPU's work left out, so what is
// left tells the price of that part (platformSetGpuAblation): no pixels, every
// pixel behind another, no textures, one triangle a draw, one vertex a draw.
// `arrival` is `phases` with VRAM given to the images drawn first (imagesByNeed).
// `halfmesh` and `nomesh` give half or all of the meshes' place in VRAM to images. `programs` counts vertices by program (program_census.hpp).
// `general` is `phases` without the straight vertex programs (native/fast_world.hpp).
// `before` is `30` whose end waits for its lists, with eight draws in the first
// list (platformSetGpuCloseBehind); `tail` has the eight draws only.
// `draws` sends one draw a list and writes the dearest ones in NNN-draws.csv.
enum class Way : std::uint8_t {thirty, close, ahead, forced, phases, nofill, hidden, notexture, novertex, onevertex, onepixel, arrival, halfmesh, nomesh, programs, general, draws, before, tail};
inline constexpr const char* names[]{"30", "60-close", "60-ahead", "forced", "phases",
    "nofill", "hidden", "notexture", "novertex", "onevertex", "onepixel", "arrival", "halfmesh", "nomesh", "programs", "general", "draws", "before", "tail"};
inline bool timed(Way way) { return way >= Way::phases && way <= Way::draws; }
inline bool single(Way way) { return way == Way::thirty || way > Way::draws; }
inline unsigned leftOut(Way way) {
    switch (way) {
    case Way::nofill: return 1;
    case Way::hidden: return 32768;
    case Way::notexture: return 64;
    case Way::novertex: return 2;
    case Way::onevertex: return 4;
    case Way::onepixel: return 16;
    default: return 0;
    }
}
inline unsigned meshPlace(Way way) { return way == Way::nomesh ? 0 : way == Way::halfmesh ? 512u << 10 : 1024u << 10; }
inline const char* name(Way way) { return names[unsigned(way)]; }
// `pictures`: what the top screen shows as each stretch ends is kept too.
inline std::atomic<bool> pictures{};
inline bool owners{};
// The stretch being measured, from 1, for the function profiler (profile.hpp); 0 between them.
inline std::atomic<unsigned> stretch{};
inline constexpr unsigned phaseCount = 16; // the tags of gpu_sync.hpp and of the shadow passes

inline constexpr const char* usualPlaces =
    "F_SP103 0 22\nF_SP108 0 3\nF_SP109 0 0\nF_SP121 0 4\n"
    "F_SP116 0 0\nF_SP115 0 0\nF_SP127 0 2\nD_MN05 0 0\n";

struct Plan {
    static constexpr unsigned capacity = 32;
    BootStage places[capacity]{};
    unsigned count{}, seconds{8}, rejected{};
    static constexpr unsigned wayLimit = 12;
    Way ways[wayLimit]{Way::thirty, Way::close, Way::ahead};
    unsigned wayCount{3};
    unsigned round() const { return 2 * wayCount; }       // there and back
    bool still{};             // `camera still`: it never turns
    unsigned stretches() const { return still ? round() : 2 * round(); } // still, then turning
    Way way(unsigned stretch) const {
        const unsigned at = stretch % round();
        return ways[at < wayCount ? at : round() - 1 - at];
    }
    void readWays(std::string_view text) {
        unsigned read = 0;
        Way found[wayLimit]{};
        while (!text.empty()) {
            const auto end = text.find(' ');
            const auto word = text.substr(0, end);
            text.remove_prefix(end == text.npos ? text.size() : end + 1);
            if (word.empty()) continue;
            unsigned which = 0;
            while (which < std::size(names) && word != names[which]) ++which;
            if (which == std::size(names) || read == std::size(found)) { ++rejected; return; }
            found[read++] = Way(which);
        }
        if (!read) { ++rejected; return; }
        std::copy(found, found + read, ways);
        wayCount = read;
    }

    void read(std::string_view text) {
        while (!text.empty()) {
            const auto end = text.find('\n');
            auto line = text.substr(0, end);
            text.remove_prefix(end == text.npos ? text.size() : end + 1);
            line = line.substr(0, line.find('#'));
            const auto last = line.find_last_not_of(" \t\r");
            if (last == line.npos) continue;
            line = line.substr(0, last + 1);
            if (line.starts_with("seconds ")) {
                unsigned value{};
                std::from_chars(line.data() + 8, line.data() + line.size(), value);
                if (value >= 4 && value <= 120) seconds = value; else ++rejected;
                continue;
            }
            if (line == "camera still") { still = true; continue; }
            if (line.starts_with("ways ")) { readWays(line.substr(5)); continue; }
            if (line == "pictures") { pictures.store(true, std::memory_order_relaxed); continue; }
            if (line == "owners") { owners = true; continue; } // What late pictures spend their time on, in the log. Slower.
            char whole[64];
            BootStage place;
            const auto fits = [&](const char* format) {
                const int n = std::snprintf(whole, sizeof whole, format, int(line.size()), line.data());
                return n > 0 && n < int(sizeof whole) && parseBootStage({whole, std::size_t(n)}, place);
            };
            if (count < capacity && (fits("%.*s") || fits("%.*s -1"))) places[count++] = place;
            else ++rejected;
        }
    }
};

// What one picture of the game tells.
struct Picture {
    double now{};              // seconds
    bool inPlace{};            // the asked stage is loaded and Link stands in it
    bool steady{}, eyes{};     // ordinary play; the 3D slider is up
    bool paired{}, ahead{};    // a second image was drawn; it began during the logic
    unsigned ticks{};
    std::uint32_t shown[4]{};  // pictures on show for 1, 2, 3 and 4+ refreshes, since the start
    float gpuMs{};             // of one image
    std::uint64_t phases[phaseCount]{}; // GPU microseconds by part, since the start
    float readyMs{};           // the game's own work and the first image
    float loopMs{};
};

class Run {
public:
    enum class Step : std::uint8_t {none, travel, row, finished};
    static constexpr double loadLimit = 120, settleSeconds = 4, settleLimit = 60, discard = 3, awayLimit = 2;

    explicit Run(const Plan& plan) : plan(plan) {}
    const BootStage& place() const { return plan.places[index]; }
    Way way() const { return phase == Phase::measure ? plan.way(stretch) : Way::thirty; }
    // The C-Stick: the second half of a place turns the camera.
    int stick() const { return phase == Phase::measure && turning() ? 100 : 0; }
    // The way changes with this picture: what was learned of the last is void.
    bool changed() { const bool was = fresh; fresh = false; return was; }
    const char* row() const { return line; }
    static const char* header() {
        return "place,stage,room,point,camera,stretch,way,eyes,seconds,pictures,ticks,shown,fps,speed,"
               "pairs,ahead,late,unsteady,gpu_ms,ready_ms,loop_max_ms,on1,on2,on3,on4,"
               "frame,sky,world,shadow,actor,xlu,particle,effect,2d,g9,g10,g11,g12,g13,g14,g15\n";
    }

    Step observe(const Picture& p) {
        if (started < 0) started = p.now;
        switch (phase) {
        case Phase::load:
            if (p.inPlace) { phase = Phase::settle; started = p.now; calm = -1; }
            else if (p.now - started > loadLimit) return leave("not-loaded");
            return Step::none;
        case Phase::settle:
            // The curtain falls again after the first picture of a stage: a
            // place counts once it has stood still, not once it was seen.
            if (!p.inPlace || !p.steady) calm = -1;
            else if (calm < 0) calm = p.now;
            if (calm >= 0 && p.now - calm >= settleSeconds) { begin(0, p); return Step::none; }
            if (p.now - started > settleLimit) return leave(p.inPlace ? "not-steady" : "left");
            return Step::none;
        case Phase::measure: break;
        case Phase::over: return Step::finished;
        }
        if (p.inPlace) seen = p.now;
        else if (p.now - seen > awayLimit) return leave("left");
        const double since = p.now - started;
        ++all;
        if (since < discard) {
            mark(p);
            from = p.now;
            return Step::none;
        }
        ++pictures; ticks += p.ticks; eyes += p.eyes; pairs += p.paired; aheads += p.paired && p.ahead;
        late += p.ticks > 1; unsteady += !p.steady || !p.inPlace;
        gpu += double(p.gpuMs); ready += double(p.readyMs); longest = std::max(longest, p.loopMs);
        if (since < plan.seconds + discard) return Step::none;
        write(p); total = all;
        if (stretch + 1 < plan.stretches()) begin(stretch + 1, p);
        else { next(); }
        return Step::row;
    }
    // After a row or a place that was left: whether to go somewhere.
    Step then() {
        if (phase == Phase::over) return Step::finished;
        if (!moving) return Step::none;
        moving = false;
        return Step::travel;
    }

    unsigned counted() const { return total; } // pictures of the last row, with the ones left out at its start

private:
    bool turning() const { return stretch >= plan.round(); }
    enum class Phase : std::uint8_t {load, settle, measure, over};
    const Plan& plan;
    Phase phase{Phase::load};
    unsigned index{}, stretch{};
    double started{-1}, calm{-1}, from{}, seen{};
    bool fresh{}, moving{};
    std::uint32_t first[4]{};
    std::uint64_t phasesBefore[phaseCount]{};
    unsigned all{}, total{};
    unsigned pictures{}, ticks{}, eyes{}, pairs{}, aheads{}, late{}, unsteady{};
    double gpu{}, ready{};
    float longest{};
    char line[512]{};

    void mark(const Picture& p) {
        std::copy(p.shown, p.shown + 4, first);
        std::copy(p.phases, p.phases + phaseCount, phasesBefore);
    }
    void begin(unsigned which, const Picture& p) {
        phase = Phase::measure; stretch = which; started = from = seen = p.now; fresh = true;
        mark(p);
        pictures = ticks = eyes = pairs = aheads = late = unsteady = 0;
        gpu = ready = 0; longest = 0; all = 0;
    }
    void next() {
        stretch = 0; started = -1; fresh = true;
        if (++index >= plan.count) { index = plan.count - 1; phase = Phase::over; }
        else { phase = Phase::load; moving = true; }
    }
    Step leave(const char* why) {
        const auto& at = place();
        std::snprintf(line, sizeof line, "%u,%s,%d,%d,%s\n", index + 1, at.name, at.room, at.point, why);
        next();
        return Step::row;
    }
    void write(const Picture& p) {
        const auto& at = place();
        const double seconds = p.now - from, n = std::max(1u, pictures);
        std::uint32_t on[4], shown = 0;
        for (unsigned i = 0; i < 4; ++i) shown += on[i] = p.shown[i] - first[i];
        int used = std::snprintf(line, sizeof line,
            "%u,%s,%d,%d,%s,%u,%s,%u,%.2f,%u,%u,%lu,%.2f,%.3f,%u,%u,%u,%u,%.2f,%.2f,%.1f,%lu,%lu,%lu,%lu",
            index + 1, at.name, at.room, at.point, turning() ? "turn" : "still", stretch + 1,
            name(way()), eyes * 2 > pictures ? 2u : 1u, seconds, pictures, ticks, (unsigned long)shown,
            shown / seconds, ticks / seconds / (60000.0 / 1001 / 2), pairs, aheads, late, unsteady,
            gpu / n, ready / n, double(longest),
            (unsigned long)on[0], (unsigned long)on[1], (unsigned long)on[2], (unsigned long)on[3]);
        // By picture of the game: both images when two are drawn.
        for (unsigned i = 0; i < phaseCount; ++i)
            used += std::snprintf(line + used, sizeof line - used, ",%.2f", double(p.phases[i] - phasesBefore[i]) / 1000 / n);
        std::snprintf(line + used, sizeof line - used, "\n");
    }
};

// What the game reads of the pad while a run goes on (pad_native.cpp): the
// C-Stick alone. A button pressed meanwhile changes nothing. Game thread only.
struct Pad { bool owned{}; int stick{}; };
inline Pad pad{};
}
