// The pictures a second and the detail of a picture with two eyes (runtime/stereo_rate.hpp).
#include "../runtime/stereo_rate.hpp"
#include <cstdio>
#include <cstdlib>
using dusk::native::StereoRate;
namespace {
unsigned checks{};
void check(bool okay, const char* what) {
    ++checks;
    if (okay) return;
    std::printf("FAILED: %s\n", what);
    std::exit(1);
}
StereoRate::Picture picture(float ready, float gpu) {
    return {.readyMs = ready, .gpuMs = gpu, .allowed = true, .steady = true};
}
void run(StereoRate& r, unsigned count, const StereoRate::Picture& p) {
    for (unsigned n = 0; n < count; ++n) r.observe(p);
}
}
int main() {
    const auto cheap = picture(13, 12), full = picture(18, 15), heavy = picture(36, 35);
    { // A light place gets its second picture, but not at once.
        StereoRate r;
        run(r, StereoRate::enterPictures - 1, cheap);
        check(!r.pairs, "no second picture before the cost is known");
        run(r, 1, cheap);
        check(r.pairs, "a light place draws two pictures a tick");
        run(r, 2000, cheap);
        check(r.pairs && r.detail == 1.f, "and keeps them with its whole detail");
    }
    { // One heavy picture starts the count again.
        StereoRate r;
        for (unsigned n = 0; n < 2000; ++n) r.observe(n % 40 ? cheap : full);
        check(!r.pairs, "an unsteady place stays at one picture");
    }
    { // The cost between the two limits changes nothing either way.
        const auto between = picture(16, 14.5f);
        StereoRate r;
        run(r, 2000, between);
        check(!r.pairs, "the band does not enter");
        run(r, 100, cheap);
        run(r, 2000, between);
        check(r.pairs, "the band does not leave");
        run(r, StereoRate::leavePictures, full);
        check(!r.pairs, "over the limit it leaves");
    }
    { // Late pictures end it whatever the times say; each failure rests longer.
        StereoRate r;
        auto late = cheap;
        late.late = true;
        unsigned last = 0;
        for (unsigned round = 0; round < 6; ++round) {
            unsigned wait = 0;
            while (!r.pairs) { r.observe(cheap); check(++wait < 3000, "it is tried again"); }
            check(wait >= last && (round < 1 || wait > last || last >= StereoRate::longestRest), "each rest is longer");
            last = wait;
            run(r, StereoRate::settlePictures, cheap);
            r.observe(late);
            check(r.pairs, "one late picture is forgiven");
            r.observe(late);
            check(!r.pairs, "two are not");
        }
        // Long success forgets the failures.
        while (!r.pairs) r.observe(cheap);
        run(r, StereoRate::trusted + 10, cheap);
        r.observe(late); r.observe(late);
        unsigned wait = 0;
        while (!r.pairs) { r.observe(cheap); ++wait; }
        check(wait <= StereoRate::firstRest + 1, "trust comes back");
    }
    { // Late pictures far apart are chance.
        StereoRate r;
        run(r, 100, cheap);
        auto late = cheap;
        late.late = true;
        for (unsigned n = 0; n < 20; ++n) { r.observe(late); run(r, StereoRate::lateWindow + 1, cheap); }
        check(r.pairs, "a late picture now and then keeps the rate");
    }
    { // A replay that was lost ends it at once: its picture shows the halfway pose.
        StereoRate r;
        run(r, 100, cheap);
        auto lost = cheap;
        lost.lost = true;
        r.observe(lost);
        check(!r.pairs, "a lost replay ends it");
    }
    { // The option of 30, and the slider.
        StereoRate r;
        auto thirty = cheap;
        thirty.allowed = false;
        run(r, 1000, thirty);
        check(!r.pairs, "30 stays 30");
        run(r, 200, cheap);
        check(r.pairs, "60 where it fits");
        r.observe(thirty);
        check(!r.pairs, "the option holds at once");
        run(r, 200, cheap);
        r.reset();
        check(!r.pairs && r.detail == 1.f, "the slider starts anew");
    }
    { // Menus, curtains and films decide nothing.
        StereoRate r;
        auto paused = cheap;
        paused.steady = false;
        run(r, 1000, paused);
        check(!r.pairs, "no decision without play");
        auto stall = heavy;
        stall.steady = false;
        run(r, 1000, stall);
        check(r.detail == 1.f, "nor for the detail");
    }
    { // A heavy place whose cost lies in its triangles: just enough detail goes.
        StereoRate r;
        const auto cost = [&] { return 35.f - 8.f * (r.detail - 1.f); };
        for (unsigned n = 0; n < 5000; ++n) r.observe(picture(cost() + 1, cost()));
        check(r.detail > 1.f && r.detail < StereoRate::coarsest && cost() <= StereoRate::heavyMs, "detail goes until it fits");
        check(!r.pairs, "a heavy place has one picture");
        const float kept = r.detail;
        for (unsigned n = 0; n < 5000; ++n) {
            r.observe(picture(cost() + 1, cost()));
            check(r.detail == kept, "and it does not swing");
        }
        run(r, 1000, picture(20, 18));
        check(r.detail == 1.f, "all of it comes back in a lighter place");
    }
    { // A heavy place whose cost is its fill keeps its detail.
        StereoRate r;
        unsigned coarse = 0;
        for (unsigned n = 0; n < 6000; ++n) { r.observe(heavy); coarse += r.detail > 1.f; }
        check(coarse < 1200, "detail that buys nothing is given back");
    }
    { // The loop as a whole: no steady cost makes it flap.
        for (float gpu = 4; gpu < 40; gpu += .5f) {
            StereoRate r;
            unsigned changes = 0;
            for (unsigned n = 0; n < 9000; ++n) { // five minutes
                const bool was = r.pairs;
                auto p = picture(gpu + 3, gpu);
                p.late = was && p.readyMs + p.gpuMs > 33.4f;
                r.observe(p);
                changes += was != r.pairs;
            }
            check(changes <= 1, "a steady place settles");
        }
        // The estimate is wrong and two pictures never fit: few tries.
        StereoRate r;
        unsigned lates = 0;
        for (unsigned n = 0; n < 9000; ++n) {
            auto p = cheap;
            p.late = r.pairs;
            r.observe(p);
            lates += p.late;
        }
        check(lates < 100, "a wrong estimate costs about one picture in a hundred");
    }
    std::printf("stereo rate: %u checks\n", checks);
}
