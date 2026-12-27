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
// `seconds N` for the length of a stretch.
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <string_view>
#include "boot_stage.hpp"

namespace dusk::native::measure3d {
enum class Way : std::uint8_t {thirty, close, ahead};
inline const char* name(Way way) {
    return way == Way::thirty ? "30" : way == Way::close ? "60-close" : "60-ahead";
}
inline constexpr Way order[]{Way::thirty, Way::close, Way::ahead, Way::ahead, Way::close, Way::thirty};
inline constexpr unsigned stretches = 2 * sizeof(order) / sizeof(order[0]);

inline constexpr const char* usualPlaces =
    "F_SP103 0 22\nF_SP108 0 3\nF_SP109 0 0\nF_SP121 0 4\n"
    "F_SP116 0 0\nF_SP115 0 0\nF_SP127 0 2\nD_MN05 0 0\n";

struct Plan {
    static constexpr unsigned capacity = 32;
    BootStage places[capacity]{};
    unsigned count{}, seconds{8}, rejected{};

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
    float readyMs{};           // the game's own work and the first image
    float loopMs{};
};

class Run {
public:
    enum class Step : std::uint8_t {none, travel, row, finished};
    static constexpr double loadLimit = 120, settleSeconds = 4, settleLimit = 60, discard = 3, awayLimit = 2;

    explicit Run(const Plan& plan) : plan(plan) {}
    const BootStage& place() const { return plan.places[index]; }
    Way way() const { return phase == Phase::measure ? order[stretch % 6] : Way::thirty; }
    // The C-Stick: the second half of a place turns the camera.
    int stick() const { return phase == Phase::measure && stretch >= stretches / 2 ? 100 : 0; }
    // The way changes with this picture: what was learned of the last is void.
    bool changed() { const bool was = fresh; fresh = false; return was; }
    const char* row() const { return line; }
    static const char* header() {
        return "place,stage,room,point,camera,stretch,way,eyes,seconds,pictures,ticks,shown,fps,speed,"
               "pairs,ahead,late,unsteady,gpu_ms,ready_ms,loop_max_ms,on1,on2,on3,on4\n";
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
        if (since < discard) {
            std::copy(p.shown, p.shown + 4, first);
            from = p.now;
            return Step::none;
        }
        ++pictures; ticks += p.ticks; eyes += p.eyes; pairs += p.paired; aheads += p.paired && p.ahead;
        late += p.ticks > 1; unsteady += !p.steady || !p.inPlace;
        gpu += double(p.gpuMs); ready += double(p.readyMs); longest = std::max(longest, p.loopMs);
        if (since < plan.seconds + discard) return Step::none;
        write(p);
        if (stretch + 1 < stretches) begin(stretch + 1, p);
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

private:
    enum class Phase : std::uint8_t {load, settle, measure, over};
    const Plan& plan;
    Phase phase{Phase::load};
    unsigned index{}, stretch{};
    double started{-1}, calm{-1}, from{}, seen{};
    bool fresh{}, moving{};
    std::uint32_t first[4]{};
    unsigned pictures{}, ticks{}, eyes{}, pairs{}, aheads{}, late{}, unsteady{};
    double gpu{}, ready{};
    float longest{};
    char line[320]{};

    void begin(unsigned which, const Picture& p) {
        phase = Phase::measure; stretch = which; started = from = seen = p.now; fresh = true;
        std::copy(p.shown, p.shown + 4, first);
        pictures = ticks = eyes = pairs = aheads = late = unsteady = 0;
        gpu = ready = 0; longest = 0;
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
        std::snprintf(line, sizeof line,
            "%u,%s,%d,%d,%s,%u,%s,%u,%.2f,%u,%u,%lu,%.2f,%.3f,%u,%u,%u,%u,%.2f,%.2f,%.1f,%lu,%lu,%lu,%lu\n",
            index + 1, at.name, at.room, at.point, stretch < stretches / 2 ? "still" : "turn", stretch + 1,
            name(way()), eyes * 2 > pictures ? 2u : 1u, seconds, pictures, ticks, (unsigned long)shown,
            shown / seconds, ticks / seconds / (60000.0 / 1001 / 2), pairs, aheads, late, unsteady,
            gpu / n, ready / n, double(longest),
            (unsigned long)on[0], (unsigned long)on[1], (unsigned long)on[2], (unsigned long)on[3]);
    }
};

// What the game reads of the pad while a run goes on (pad_native.cpp): the
// C-Stick alone. A button pressed meanwhile changes nothing. Game thread only.
struct Pad { bool owned{}; int stick{}; };
inline Pad pad{};
}
