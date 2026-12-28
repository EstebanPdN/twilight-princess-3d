#pragma once
// How many pictures a second, and how much distant detail, a picture with two
// eyes gets. Portable; host test: Tools/3ds/test_stereo_rate.py.
//
// A tick lasts two refreshes. With one eye the game may draw a second picture in
// it, halfway between two steps of the logic (frame_replay.hpp). The replay takes
// both eyes as they are, but it costs the GPU the whole pair again, so it is worth
// it only where there is time: a picture that misses its tick falls below 30.
// Therefore the cost is measured before the second picture is asked for, and it
// is given up as soon as it does not fit.
//
// In the places where one pair alone does not fit in a tick, small things may
// take their shorter triangle lists a little earlier (native/level_choice.hpp).
#include <algorithm>

namespace dusk::native {
struct StereoRate {
    struct Picture {
        // From the start of the picture until its first image is ready, without
        // the wait for the display, and what the GPU works for one image.
        float readyMs{}, gpuMs{};
        bool allowed{}; // the player wants 60 where possible
        bool steady{};  // ordinary play: no curtain, film, pause or stall
        bool late{};    // the picture before it took longer than its tick
        bool lost{};    // the second image was begun and could not be repeated
    };
    // Milliseconds of the 33.4 that two refreshes last.
    static constexpr float enterMs = 28.5f, leaveMs = 32.f;
    static constexpr unsigned enterPictures = 45, leavePictures = 4;
    static constexpr unsigned lateWindow = 30, lateLimit = 2;
    static constexpr unsigned firstRest = 60, longestRest = 960, trusted = 300;
    // The GPU times of the first pictures after a change mix both rates.
    static constexpr unsigned settlePictures = 3;

    static constexpr float heavyMs = 31.f, lightMs = 25.f;
    static constexpr float detailStep = 0.25f, coarsest = 2.f;
    static constexpr unsigned heavyPictures = 6, lightPictures = 90;
    static constexpr unsigned detailSettle = 12; // a model takes one list a picture
    static constexpr float worthMs = 1.f;
    static constexpr unsigned futileRest = 600;

    bool pairs{};       // draw two pictures a tick
    float detail{1.f};  // the size a pixel counts as when a list is chosen

    // The slider is down, or another scene begins.
    void reset() { *this = {}; }

    void observe(const Picture& p) {
        if (!p.steady) {
            // Keep what was learned; count nothing across the gap.
            fits = tight = lates = sinceLate = heavy = light = 0;
            settle = settlePictures;
            return;
        }
        chooseRate(p);
        chooseDetail(p);
    }

private:
    unsigned fits{}, tight{}, lates{}, sinceLate{}, rest{}, nextRest{firstRest}, held{}, settle{};
    unsigned heavy{}, light{}, detailWait{}, detailRest{};
    float before{};

    void giveUp() {
        pairs = false;
        fits = tight = lates = sinceLate = held = 0;
        rest = nextRest;
        nextRest = std::min(2 * nextRest, longestRest);
        settle = settlePictures;
    }
    void chooseRate(const Picture& p) {
        if (!p.allowed) {
            if (pairs) settle = settlePictures;
            pairs = false;
            fits = tight = lates = sinceLate = held = 0;
            return;
        }
        if (rest) --rest;
        if (pairs && p.lost) { giveUp(); return; }
        if (settle) { --settle; return; }
        const float cost = p.readyMs + p.gpuMs;
        if (!pairs) {
            fits = cost <= enterMs && !p.late ? fits + 1 : 0;
            if (fits < enterPictures || rest) return;
            pairs = true;
            fits = tight = lates = sinceLate = held = 0;
            settle = settlePictures;
            return;
        }
        if (++held >= trusted) nextRest = firstRest;
        if (lates && ++sinceLate > lateWindow) lates = sinceLate = 0;
        if (p.late) { ++lates; sinceLate = 0; }
        tight = cost > leaveMs ? tight + 1 : 0;
        if (tight >= leavePictures || lates >= lateLimit) giveUp();
    }
    void chooseDetail(const Picture& p) {
        if (detailRest) { --detailRest; return; }
        if (detailWait) { --detailWait; return; }
        // Two pictures a tick are drawn only where one is far from heavy.
        heavy = !pairs && p.gpuMs > heavyMs ? heavy + 1 : 0;
        light = p.gpuMs < lightMs ? light + 1 : 0;
        if (heavy >= heavyPictures) {
            heavy = 0;
            if (detail < coarsest) {
                if (detail == 1.f) before = p.gpuMs;
                detail += detailStep;
                detailWait = detailSettle;
            } else if (before - p.gpuMs < worthMs) {
                // It is not the triangles that cost: give the detail back.
                detail = 1.f;
                detailRest = futileRest;
            }
        } else if (light >= lightPictures && detail > 1.f) {
            light = 0;
            detail -= detailStep;
            detailWait = detailSettle;
        }
    }
};
}
