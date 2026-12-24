#include "minimap_visibility.hpp"
#include <cassert>
#include <initializer_list>

int main() {
    assert(dusk::native::MinimapVisibility{}.enabled);
    for (bool enabled: {false, true}) {
        for (bool previous: {false, true}) {
            for (unsigned alpha=0; alpha<=255; ++alpha) {
                dusk::native::MinimapVisibility v{enabled};
                bool painted=previous;
                bool ordinary=previous;
                assert(dusk::native::MinimapVisibility::visible(alpha,ordinary)==bool(alpha));
                assert(ordinary==(previous&&alpha));
                bool skip=enabled && alpha==0;
                assert(v.needsImage(alpha,painted)==!skip);
                assert(painted==(previous&&!skip));
                assert(v.transparent==(alpha==0) && v.skipped==skip && v.submitted==!skip);
            }
        }
    }
    dusk::native::MinimapVisibility v{true};
    bool painted=true;
    for (unsigned i=0; i<128; ++i) assert(!v.needsImage(0,painted));
    assert(!painted && v.needsImage(1,painted) && !painted);
    assert(v.reveals==1 && v.displayed==0 && v.refreshed==0);
    painted=true; // Deferred Copy2D.
    v.atDisplay(painted);
    v.atDisplay(painted);
    assert(v.reveals==1 && v.displayed==1 && v.refreshed==1);
    assert(v.needsImage(255,painted) && painted && v.skipped==128 && v.submitted==2);
    assert(!v.needsImage(0,painted));
    bool other=true;
    v.atDisplay(other);
    assert(v.reveals==1);
    assert(!v.needsImage(0,painted) && v.needsImage(5,painted));
    v.atDisplay(painted);
    assert(v.reveals==2 && v.displayed==2 && v.refreshed==1);
    assert(!v.needsImage(0,painted) && v.needsImage(2,painted));
    assert(v.needsImage(3,painted));
    v.atDisplay(painted);
    assert(v.reveals==3 && v.displayed==2);
}
