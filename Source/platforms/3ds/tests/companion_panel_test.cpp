#include "../runtime/companion_view.hpp"
#include "../runtime/touch_camera.hpp"
#include <cassert>
#include <cmath>
#include <initializer_list>

using namespace dusk::companion;
using namespace dusk::companion::layout;
int main() {
    static_assert(XY_X[0] == XY_X[1]);
    for (int i = 0; i < 2; ++i) {
        const auto pixel = [](float x) { return std::lround(x * 240 / CANVAS_H); };
        assert(pixel(XY_X[i] + BTN) - pixel(XY_X[i]) == 41);
        assert(pixel(XY_Y[i] + BTN) - pixel(XY_Y[i]) == 41);
        assert(XY_X[i] > WX1 && XY_X[i] + BTN < W);
    }
    Snapshot s;
    for (unsigned side : {1u, 2u}) {
        s.ui.touchLayout = side;
        const float pad = padCenter(s.ui), target = targetCenter(s.ui);
        assert(pad - PAD_RADIUS > WX0 && pad + PAD_RADIUS < WX1);
        assert(target - TARGET_RADIUS > WX0 && target + TARGET_RADIUS < WX1);
        assert(std::abs(pad - target) > PAD_RADIUS + TARGET_RADIUS);
        assert((pad > target) == (side == 1));
        assert(std::abs(WX0 + s.ui.tabCount() * (tabWidth(s.ui) + 3) - 3 - WX1) < .01f);
    }
    using dusk::native::TouchTarget;
    TouchTarget target;
    target.update(TouchTarget::hybrid, true, false, 100);
    assert(target.held);
    target.update(TouchTarget::hybrid, false, true, 160);
    assert(target.held);
    target.update(TouchTarget::hybrid, false, false, 200);
    assert(!target.held);
    target.update(TouchTarget::hybrid, true, false, 300);
    target.update(TouchTarget::hybrid, false, false, 340);
    assert(!target.held);
    target.update(TouchTarget::hybrid, true, false, 500);
    target.update(TouchTarget::hybrid, false, false, 560);
    assert(target.held);
    target.update(TouchTarget::hybrid, true, false, 700);
    target.update(TouchTarget::hybrid, false, false, 760);
    assert(!target.held);
    target.update(TouchTarget::hold, true, false, 800);
    assert(target.held);
    target.update(TouchTarget::hold, false, true, 820);
    assert(!target.held);
    target.update(TouchTarget::toggle, true, false, 900);
    target.update(TouchTarget::toggle, true, false, 1000);
    target.update(TouchTarget::toggle, false, false, 1100);
    assert(target.held);
    target.update(TouchTarget::toggle, true, false, 1200);
    assert(!target.held);

    dusk::native::TouchCamera camera;
    camera.move(50, -50, 0, 0, 200, 50);
    assert(camera.stickX == -156 && camera.stickY == 50);
    float yaw = .1f, pitch = 0;
    camera.addAim(yaw, pitch);
    camera.move(50, -50, 10, -10, 50, 200);
    assert(!camera.stickX && !camera.stickY);
    camera.addAim(yaw, pitch);
    assert(std::abs(yaw - .07033f) < .0001f && std::abs(pitch + .07679f) < .0001f);
    camera.addAim(yaw, pitch);
    assert(std::abs(yaw - .07033f) < .0001f && std::abs(pitch + .07679f) < .0001f);
    camera.move(50, -50, 0, 0, 100, 100);
    camera.move(50, -50, 0, 0, 100, 100);
    assert(camera.stickX == -100 && camera.stickY == 100);
    assert(!hasContextPage(s));
    for (auto* available : {&s.vessel, &s.keyVisible, &s.dungeonItems}) {
        *available = true;
        assert(hasContextPage(s));
        *available = false;
    }
    for (bool context : {true, false}) {
        auto page = LeftPage::place;
        for (int i = 0; i < (context ? 3 : 2); ++i) {
            const auto next = leftPageAfterTouch(page, context, 0, 0);
            assert(next != page && (context || next != LeftPage::context));
            assert(leftPageAfterTouch(page, context, 3, 4) == next);
            assert(leftPageAfterTouch(page, context, 0, -30) == next);
            assert(leftPageAfterTouch(next, context, 0, 30) == page);
            assert(leftPageAfterTouch(page, context, 45, -30) == page);
            page = next;
        }
        assert(page == LeftPage::place);
    }
}
