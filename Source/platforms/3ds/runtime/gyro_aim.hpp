#pragma once
// Gyroscope aiming: in Link's first-person aim modes (bow, slingshot,
// clawshot, Gale Boomerang, Dominion Rod, Hawkeye, the C-up look, on foot, on
// horseback and in the canoe) the console's own rotation turns the aim one to
// one, on top of the circle pad, as in the 3DS Zelda remakes. All of those
// modes go through daAlink_c::setBodyAngleToCamera, which takes the motion
// from gyroAimTake once per logic tick.
//
// Sensor frame (Azahar's HID model, the one real 3DS games aim correctly
// with): the sensors sit in the lower half; x points left, y out of the lower
// screen, z away from the player (toward the hinge). Rates are positive
// counter-clockwise: +x tilts the view down, +y turns it left. The
// accelerometer reports the direction of gravity in the same frame (lying
// flat: y about -512).
//
// Yaw is taken around the real vertical (gravity), so turning the body turns
// the aim the same way however the console is tilted ("player space"); pitch
// is the tilt around the hinge axis.
#include <cmath>
#include <cstdint>

namespace dusk::native::gyro {

struct Rate {
    float x{}, y{}, z{};  // degrees per second
};

struct Tuning {
    // The sensor's zero rate (what it reads while it does not turn) is several
    // degrees per second on a real console and moves with its temperature. It
    // is learned in windows: a window whose rates hardly vary while gravity
    // holds still is a console at rest, whatever the rates are, so its mean is
    // the zero rate.
    float restWindow = 0.75f;         // seconds
    float restDeviation = 0.9f;       // degrees per second, on every axis
    float restGravityChange = 0.012f; // 0.7 degrees, from the first unit vector of the window
    float maxBiasDps = 30.0f;
    // A slow even turn looks like rest too: a zero rate this far from the one
    // in use must hold for some windows in a row, more once one was learned.
    float trustedDps = 1.5f;
    unsigned firstConfirm = 2, restConfirm = 4;
    // In the hands nothing is that still, but when a longer window ends at the
    // tilt it began with, the turns that change the tilt added up to nothing:
    // their mean is the zero rate of the two axes across gravity (the aim's
    // pitch). The turn around gravity stays unknown there.
    float tiltWindow = 2.0f;
    float tiltReturn = 0.005f;        // 0.3 degrees
    float tiltReach = 0.17f;          // 10 degrees on the way
    float tiltFollow = 0.3f;
    // Below this speed the motion is scaled down smoothly (no hard deadzone):
    // hand tremor and sensor noise do not move the aim while held still.
    float tightenDps = 0.6f;
    float gravitySeconds = 0.25f;     // low-pass time constant of gravity
    float maxStepRadians = 0.785398f; // at most 45 degrees per take
};

class Tracker {
public:
    explicit Tracker(const Tuning& tuning = {}) : tune(tuning) {}

    void setAim(unsigned yaw, unsigned pitch, unsigned invert, unsigned smoothing, unsigned deadband) {
        yawGain = yaw * (invert & 1 ? -0.01f : 0.01f);
        pitchGain = pitch * (invert & 2 ? -0.01f : 0.01f);
        alpha = 1.f - smoothing * 0.0095f;
        // Dusklight specifies hundredths of a radian per second; HID uses deg/s.
        threshold = deadband * (0.01f / 0.0174532925f);
    }

    // Once per picture, before addBatch: motion that no aim tick took since
    // the previous picture is dropped, so rotating the console outside the
    // aim modes (or while the camera still moves into first person) never
    // makes the aim jump later.
    void beginPicture() {
        if (!taken) drop();
        taken = false;
    }

    // `count` samples written by HID since the previous batch, spanning
    // `seconds`; `accel` is the newest accelerometer entry (3 values, any
    // scale) or null.
    void addBatch(const Rate* rates, unsigned count, float seconds, const float* accel) {
        if (accel) updateGravity(accel, seconds);
        if (!count || !(seconds > 0.0f)) return;
        const float dt = seconds / static_cast<float>(count);
        Rate mean{};
        for (unsigned i = 0; i < count; ++i) {
            mean.x += rates[i].x;
            mean.y += rates[i].y;
            mean.z += rates[i].z;
        }
        mean.x /= static_cast<float>(count);
        mean.y /= static_cast<float>(count);
        mean.z /= static_cast<float>(count);
        if (hasGravity) learn(mean, seconds);
        constexpr float radiansPerDegree = 0.0174532925f;
        for (unsigned i = 0; i < count; ++i) {
            const float wx = rates[i].x - biasRate.x, wy = rates[i].y - biasRate.y, wz = rates[i].z - biasRate.z;
            float yawLeft = wy, pitchDown = wx;
            if (hasGravity) {
                // The real vertical is opposite to gravity.
                yawLeft = -(wx * gravityUnit[0] + wy * gravityUnit[1] + wz * gravityUnit[2]);
            }
            // Filter player-space rates, never the samples used for bias learning.
            if (alpha < 1.f) {
                smoothYaw += alpha * (yawLeft - smoothYaw);
                smoothPitch += alpha * (pitchDown - smoothPitch);
                yawLeft = smoothYaw;
                pitchDown = smoothPitch;
            }
            if (std::fabs(yawLeft) < threshold) yawLeft = 0.f;
            if (std::fabs(pitchDown) < threshold) pitchDown = 0.f;
            const float speed = std::sqrt(yawLeft * yawLeft + pitchDown * pitchDown);
            if (speed < tune.tightenDps) {
                const float keep = speed / tune.tightenDps;
                yawLeft *= keep;
                pitchDown *= keep;
            }
            pendingYaw += yawLeft * dt * radiansPerDegree;
            pendingPitch += pitchDown * dt * radiansPerDegree;
        }
    }

    // The zero rate that the console itself stores: better than none until the
    // first rest.
    void startBias(const Rate& stored) {
        biasRate = {clampBias(stored.x), clampBias(stored.y), clampBias(stored.z)};
    }

    // Samples were lost (loading, HOME, sleep): the windows start again.
    void gap() {
        drop();
        rest = tilt = Window{};
        restRun = 0;
    }

    // Drop what is pending (test input owns the pad, the dump screen is up).
    void drop() { pendingYaw = pendingPitch = smoothYaw = smoothPitch = 0.0f; }

    // The rotation since the previous take, in radians: yaw positive turns
    // left, pitch positive tilts the aim down (the game's mBodyAngle.x sign).
    bool take(float& yawLeft, float& pitchDown) {
        taken = true;
        yawLeft = clampStep(pendingYaw) * yawGain;
        pitchDown = clampStep(pendingPitch) * pitchGain;
        pendingYaw = pendingPitch = 0.0f;
        return yawLeft != 0.0f || pitchDown != 0.0f;
    }

    Rate bias() const { return biasRate; }
    bool gravityKnown() const { return hasGravity; }
    const float* gravity() const { return gravityUnit; }
    unsigned biasUpdates() const { return learnedBatches; }
    unsigned tiltCorrections() const { return tiltUpdates; }

private:
    struct Window {
        float seconds{}, sum[3]{}, squares[3]{}, gravity[3]{}, reach{};
    };
    void add(Window& w, const Rate& rate, float seconds) const {
        const float v[3] = {rate.x, rate.y, rate.z};
        if (!(w.seconds > 0.0f))
            for (int i = 0; i < 3; ++i) w.gravity[i] = gravityUnit[i];
        for (int i = 0; i < 3; ++i) {
            w.sum[i] += v[i] * seconds;
            w.squares[i] += v[i] * v[i] * seconds;
        }
        w.seconds += seconds;
        const float away = apart(w);
        if (away > w.reach) w.reach = away;
    }
    float apart(const Window& w) const {
        float d = 0.0f;
        for (int i = 0; i < 3; ++i) d += (gravityUnit[i] - w.gravity[i]) * (gravityUnit[i] - w.gravity[i]);
        return std::sqrt(d);
    }
    void learn(const Rate& rate, float seconds) {
        add(rest, rate, seconds);
        add(tilt, rate, seconds);
        if (rest.seconds >= tune.restWindow) {
            const float mean[3] = {rest.sum[0] / rest.seconds, rest.sum[1] / rest.seconds, rest.sum[2] / rest.seconds};
            bool still = rest.reach < tune.restGravityChange;
            for (int i = 0; i < 3; ++i) {
                const float variance = rest.squares[i] / rest.seconds - mean[i] * mean[i];
                still = still && variance < tune.restDeviation * tune.restDeviation && std::fabs(mean[i]) <= tune.maxBiasDps;
            }
            const float dx = mean[0] - biasRate.x, dy = mean[1] - biasRate.y, dz = mean[2] - biasRate.z;
            const bool near = std::sqrt(dx * dx + dy * dy + dz * dz) < tune.trustedDps;
            restRun = still ? restRun + 1 : 0;
            if (still && (near || restRun >= (learnedBatches ? tune.restConfirm : tune.firstConfirm))) {
                const float follow = near && learnedBatches ? 0.3f : 1.0f;
                biasRate = {biasRate.x + follow * dx, biasRate.y + follow * dy, biasRate.z + follow * dz};
                ++learnedBatches;
                tilt = Window{};
            }
            rest = Window{};
        }
        if (tilt.seconds >= tune.tiltWindow) {
            if (apart(tilt) < tune.tiltReturn && tilt.reach < tune.tiltReach) {
                float d[3] = {tilt.sum[0] / tilt.seconds - biasRate.x, tilt.sum[1] / tilt.seconds - biasRate.y,
                              tilt.sum[2] / tilt.seconds - biasRate.z};
                const float around = d[0] * gravityUnit[0] + d[1] * gravityUnit[1] + d[2] * gravityUnit[2];
                for (int i = 0; i < 3; ++i) d[i] = tune.tiltFollow * (d[i] - around * gravityUnit[i]);
                biasRate = {clampBias(biasRate.x + d[0]), clampBias(biasRate.y + d[1]), clampBias(biasRate.z + d[2])};
                ++tiltUpdates;
            }
            tilt = Window{};
        }
    }
    void updateGravity(const float* accel, float seconds) {
        const float length = std::sqrt(accel[0] * accel[0] + accel[1] * accel[1] + accel[2] * accel[2]);
        if (!(length > 0.0f)) return;
        float unit[3] = {accel[0] / length, accel[1] / length, accel[2] / length};
        if (!hasGravity) {
            for (int i = 0; i < 3; ++i) gravityUnit[i] = unit[i];
            hasGravity = true;
            return;
        }
        const float follow = seconds <= 0.0f ? 0.0f : seconds >= tune.gravitySeconds ? 1.0f : seconds / tune.gravitySeconds;
        float next[3];
        for (int i = 0; i < 3; ++i) next[i] = gravityUnit[i] + follow * (unit[i] - gravityUnit[i]);
        const float nextLength = std::sqrt(next[0] * next[0] + next[1] * next[1] + next[2] * next[2]);
        if (!(nextLength > 0.0f)) return;
        for (int i = 0; i < 3; ++i) gravityUnit[i] = next[i] / nextLength;
    }
    float clampBias(float v) const {
        return v > tune.maxBiasDps ? tune.maxBiasDps : v < -tune.maxBiasDps ? -tune.maxBiasDps : v;
    }
    float clampStep(float v) const {
        return v > tune.maxStepRadians ? tune.maxStepRadians : v < -tune.maxStepRadians ? -tune.maxStepRadians : v;
    }

    Tuning tune;
    Rate biasRate{};
    float gravityUnit[3]{0.0f, -1.0f, 0.0f};
    bool hasGravity{};
    Window rest{}, tilt{};
    unsigned restRun{};
    float pendingYaw{}, pendingPitch{};
    float yawGain = 1.f, pitchGain = 1.f, alpha = 1.f, threshold{};
    float smoothYaw{}, smoothPitch{};
    bool taken{};
    unsigned learnedBatches{}, tiltUpdates{};
};

}  // namespace dusk::native::gyro

namespace dusk::native {
// gyro_aim_ctru.cpp. Game thread only.
bool gyroLatest(gyro::Rate& sample);  // most recent HID reading, degrees per second
void gyroAimStart(bool enabled);       // once at boot, separate from the user aim toggle
void gyroAimScan(bool gameOwnsPad);    // once per picture, after the HID scan
bool gyroAimTake(float& yawLeft, float& pitchDown);  // aim helper, once per tick
}  // namespace dusk::native
