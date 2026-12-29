#include "../runtime/practice.hpp"
#include <cassert>

using namespace dusk::native;
using namespace dusk::native::practice;

int main() {
    constexpr unsigned reset = nativeSelect | nativeZL | nativeZR | nativeB;
    constexpr auto second = dolphinTickFrequency;
    assert(input(reset, reset, true, true, 0) == Action::none);
    assert(input(reset, 0, true, true, 3 * second) == Action::none && allowAutosave());
    for (unsigned i = 55; i <= 60; ++i) prefs::current.gameplay[i] = 1;
    // Original gameplay and the dump chord must not trigger practice tools.
    assert(input(nativeL | nativeR | nativeY, nativeY, true, true, 0) == Action::none && !moveActive);
    assert(input(nativeR | nativeDown, nativeDown, true, true, 0) == Action::none);
    assert(input(nativeL | nativeR | nativeSelect, nativeSelect, true, true, 0) == Action::none);
    assert(!consumed && rate == 30);
    input(nativeSelect | nativeY, nativeY, true, true, 0);
    input(nativeY, 0, true, true, 0);
    assert(moveActive && consumed == nativeY && !allowAutosave());
    input(nativeZL, nativeZL, true, true, 0);
    assert(moveBoost && consumed == nativeZL);
    input(0, 0, false, true, 0);
    assert(!moveActive && !consumed);
    input(nativeSelect | nativeX, nativeX, true, true, 0);
    assert(flyActive && lockEvents() && !allowAutosave());
    input(nativeSelect | nativeX, 0, true, true, 0);
    assert(flyActive);
    input(nativeSelect | nativeX, nativeX, true, true, 0);
    assert(!lockEvents());
    assert(input(nativeSelect | nativeUp, nativeUp, true, true, 0) == Action::mark);
    markRoom = 4;
    assert(input(nativeSelect | nativeDown, nativeDown, true, true, 0) == Action::recall);
    leaveScene();
    assert(markRoom < 0);
    input(nativeSelect | nativeR, nativeR, true, true, 0);
    assert(rate == 120);
    input(nativeSelect | nativeL, nativeL, true, true, 0);
    assert(rate == 7.5f);
    input(0, 0, true, true, 0);
    assert(rate == 30);

    // Neither card activity nor a menu may leave a delayed reset armed.
    for (bool idle : {false, true}) {
        assert(input(reset, nativeB, true, true, 0) == Action::none && !allowAutosave());
        assert(input(reset, 0, !idle, idle, second) == Action::none);
        assert(input(reset, 0, true, true, 3 * second) == Action::none && allowAutosave());
    }
    assert(input(reset, nativeB, true, true, 0) == Action::none);
    assert(input(reset, 0, true, true, 2 * second - 1) == Action::none);
    assert(input(reset, 0, true, true, 2 * second) == Action::reset);
    assert(input(reset, 0, true, true, 3 * second) == Action::none);

    prefs::speedrunActive = true;
    input(nativeSelect | nativeY, nativeY, true, true, 0);
    input(nativeSelect | nativeX, nativeX, true, true, 0);
    input(nativeSelect | nativeR, nativeR, true, true, 0);
    assert(!allowAutosave() && !flyActive && !moveActive && rate == 30);
    assert(input(nativeSelect | nativeDown, nativeDown, true, true, 0) == Action::none);
    assert(input(nativeSelect | nativeZL | nativeY, nativeY, true, true, 0) == Action::stopTimer);
    assert(input(nativeSelect | nativeZL | nativeDown, nativeDown, true, true, 0) == Action::clearTimer);
    timer.start(40, 20);
    timer.load(true, 26);
    assert(timer.igt(78) == 6 && timer.rta(100) == 60);
    timer.load(false, 80);
    timer.load(true, 82);
    timer.stop(120, 92);
    assert(timer.igt(100) == 8 && timer.rta(140) == 80);
    timer.start(180, 110);
    assert(timer.igt(120) == 10 && timer.rta(200) == 20);
}
