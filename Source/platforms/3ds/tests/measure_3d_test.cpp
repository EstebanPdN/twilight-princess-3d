#include "../runtime/measure_3d.hpp"
#include <cassert>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>
using namespace dusk::native::measure3d;
using Step = Run::Step;

int main() {
    Plan usual;
    usual.read(usualPlaces);
    assert(usual.count == 8 && !usual.rejected && usual.seconds == 8);
    assert(!std::strcmp(usual.places[3].name, "F_SP121") && usual.places[3].point == 4 && usual.places[3].layer == -1);

    Plan plan;
    plan.read("# places\r\nseconds 5\nF_SP103 0 22 2 # with a layer\nnonsense\nseconds 900\nF_SP108 0 3\nF_SP109 0 0");
    assert(plan.count == 3 && plan.seconds == 5 && plan.rejected == 2);
    assert(plan.places[0].layer == 2 && plan.places[1].layer == -1);
    Plan empty; empty.read(""); assert(!empty.count);

    Plan chosen;
    chosen.read("ways 30 forced phases\nways 30 90\nF_SP103 0 22");
    assert(chosen.wayCount == 3 && chosen.rejected == 1 && chosen.stretches() == 12);
    assert(chosen.way(1) == Way::forced && chosen.way(3) == Way::phases && chosen.way(5) == Way::thirty && chosen.way(7) == Way::forced);

    Plan probe;
    probe.read("camera still\nways phases nofill hidden notexture novertex onevertex draws\nF_SP113 0 0");
    assert(probe.wayCount == 7 && probe.still && !probe.rejected && probe.stretches() == 14 && probe.way(13) == Way::phases);
    assert(timed(Way::phases) && timed(Way::draws) && !timed(Way::forced) && !timed(Way::tail));
    assert(single(Way::thirty) && single(Way::before) && !single(Way::close) && !single(Way::phases));
    assert(leftOut(Way::nofill) == 1 && leftOut(Way::hidden) == 32768 && leftOut(Way::onepixel) == 16 && !leftOut(Way::draws) && !leftOut(Way::phases));
    {
        Run still(probe);
        Picture q;
        unsigned rows = 0, step = 0;
        for (; step < 20000 && still.then() != Step::finished; ++step) {
            q.now += 1. / 30; q.inPlace = q.steady = q.eyes = true; q.ticks = 1; ++q.shown[1];
            assert(!still.stick());
            if (still.observe(q) == Step::row) { ++rows; assert(std::strstr(still.row(), ",still,") && still.counted() > probe.seconds * 30 + 80); }
        }
        assert(rows == 14 && step < 20000);
    }

    // The second place never loads and the third is left in the middle.
    Run run(plan);
    Picture p;
    std::vector<std::string> rows;
    unsigned travels = 0, changes = 0;
    int turned = 0;
    double loaded = 10;
    bool finished = false;
    for (unsigned n = 0; n < 100000 && !finished; ++n) {
        const auto way = run.way();
        const double step = 1. / 30;
        p.now += step;
        p.steady = p.eyes = true;
        p.inPlace = p.now > loaded && travels != 1 && !(travels == 2 && rows.size() == 14);
        // As on the console: one picture of the stage, then the curtain.
        if (p.now > loaded + step && p.now < loaded + 3) p.inPlace = false;
        // A short absence in the middle of a stretch is not a departure.
        if (rows.size() == 5 && std::fmod(p.now, 7.) < .5) p.inPlace = false;
        p.paired = way != Way::thirty; p.ahead = way == Way::ahead;
        p.ticks = 1; p.gpuMs = 12; p.readyMs = 15; p.loopMs = 33;
        if (p.paired) p.shown[0] += 2; else ++p.shown[1];
        if (run.observe(p) == Step::row) rows.emplace_back(run.row());
        const auto next = run.then();
        if (next == Step::travel) { ++travels; loaded = p.now + 5; }
        finished = next == Step::finished;
        changes += run.changed();
        turned += run.stick() != 0;
        assert(!run.stick() || !std::strcmp(run.place().name, "F_SP103") || travels == 2);
    }
    assert(finished && travels == 2);
    assert(rows.size() == 15);
    assert(rows[12] == "2,F_SP108,0,3,not-loaded\n" && rows[14] == "3,F_SP109,0,0,left\n");
    const auto columns = [](const std::string& s) { unsigned n = 1; for (char c : s) n += c == ','; return n; };
    const char* ways[]{",30,", ",60-close,", ",60-ahead,", ",60-ahead,", ",60-close,", ",30,"};
    for (unsigned i = 0; i < 12; ++i) {
        assert(columns(rows[i]) == columns(Run::header()));
        assert(rows[i].find(ways[i % 6]) != std::string::npos);
        assert((rows[i].find("turn") != std::string::npos) == (i >= 6));
        double fps{}, speed{};
        const char* at = rows[i].c_str();
        for (unsigned c = 0; c < 12; ++c) at = std::strchr(at, ',') + 1;
        assert(std::sscanf(at, "%lf,%lf", &fps, &speed) == 2);
        assert(speed > .99 && speed < 1.01);
        const double want = i % 6 == 0 || i % 6 == 5 ? 30 : 60;
        assert(fps > want - .5 && fps < want + .5);
    }
    assert(changes >= 13 && turned > 0);
    std::puts("measure 3d: pass");
}
