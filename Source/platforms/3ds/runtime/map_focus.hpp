#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace dusk::companion {
// One state per active map. Times are monotonic milliseconds, independent
// of the game's 30 Hz ticks, the top screen's frame rate and map redraws.
class MapFocus {
    enum class State { follow, exploring, returning };
    State state = State::follow;
    std::uint64_t start{};
    float fromX{}, fromZ{}, duration{};
public:
    static constexpr unsigned delay = 5000;
    void reset() { state = State::follow; }
    bool displaced() const { return state != State::follow; }
    void manual(std::uint64_t now) {
        state = State::exploring;
        start = now;
    }
    void zoom(std::uint64_t now, float x, float z) {
        if (state == State::exploring) {
            manual(now); // Inspect the same spot at the new scale.
        } else if (state == State::follow) {
            begin(now,x,z,400.f);
        }
    }
    void update(std::uint64_t now, bool held, float targetX, float targetZ, float span, float& x, float& z) {
        if (held) return;
        if (state == State::exploring) {
            if (now-start < delay) return;
            const float distance = std::hypot(targetX-x,targetZ-z);
            const float screens = span > 0 ? distance/span : 0.f;
            begin(start+delay,x,z,std::min(1000.f,520.f+screens*180.f));
        }
        if (state == State::returning) {
            const float t = float(now-start)/duration;
            if (t < 1.f) {
                // Quintic smoothstep has zero velocity and acceleration at
                // both ends. Keep tracking the live target during the glide.
                const float f = t*t*t*(10.f+t*(6.f*t-15.f));
                x = fromX + (targetX-fromX)*f;
                z = fromZ + (targetZ-fromZ)*f;
                return;
            }
            reset();
        }
        x=targetX;
        z=targetZ;
    }
private:
    void begin(std::uint64_t now,float x,float z,float ms) {
        state=State::returning;
        start=now;
        fromX=x;
        fromZ=z;
        duration=ms;
    }
};
}
