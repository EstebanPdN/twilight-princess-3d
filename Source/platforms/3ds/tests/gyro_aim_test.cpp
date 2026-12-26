// Host test of the gyroscope aim tracker (runtime/gyro_aim.hpp): one to one
// turning, yaw around the real vertical however the console is tilted, bias
// learned at rest, small motion tightened, untaken motion dropped.
#include "../runtime/gyro_aim.hpp"
#include "../runtime/lock_gyro.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

namespace {
using dusk::native::gyro::Rate;
using dusk::native::gyro::Tracker;

int failures = 0;
void expect(bool ok, const char* what, double got, double want) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s: got %.5f want %.5f\n", what, got, want);
}
void near(double got, double want, double tolerance, const char* what) {
    expect(std::fabs(got - want) <= tolerance, what, got, want);
}
constexpr double degree = 0.017453292519943295;

// One second of pictures at 30 Hz, 100 Hz samples (3 or 4 per picture), a
// constant rate; every picture takes what it got. Returns the summed turn.
void run(Tracker& t, Rate rate, const float gravity[3], double seconds, double& yaw, double& pitch, bool take = true) {
    yaw = pitch = 0;
    const int pictures = int(seconds * 30.0 + 0.5);
    double owed = 0;
    for (int p = 0; p < pictures; ++p) {
        t.beginPicture();
        owed += 100.0 / 30.0;
        const unsigned count = unsigned(owed);
        owed -= count;
        Rate rates[8];
        for (unsigned i = 0; i < count; ++i) rates[i] = rate;
        const float accel[3] = {gravity[0] * 512.0f, gravity[1] * 512.0f, gravity[2] * 512.0f};
        t.addBatch(rates, count, float(count / 100.0), accel);
        if (take) {
            float y = 0, x = 0;
            t.take(y, x);
            yaw += y;
            pitch += x;
        }
    }
}
}  // namespace

static void lockOn() {
    struct Point {float x,y,z;};
    const Point eye{80,30,-20}, up{0,1,0}, target{80,30,-120};
    dusk::native::gyro::LockView motion;
    auto view=[&](bool active,float left,float down,float fov=45.f) {
        Point aim=target;
        if(motion.step(active,left,down,fov))motion.turn(eye,aim,up);
        return aim;
    };
    near(view(false,.1f,.1f).x,80,0,"free camera ignores motion");
    near(view(true,.1f,.1f).y,30,0,"acquisition is neutral");
    const auto a=view(true,.05f,.04f);
    expect(a.x<80 && a.y<30 && a.z<0,"left and down",a.x,80);
    near(std::hypot(a.x-eye.x,a.y-eye.y,a.z-eye.z),100,.00003,"view distance unchanged");
    Point peak{};
    for(int i=0;i<90;++i)peak=view(true,1.f,1.f);
    expect(peak.x>58 && peak.y>15 && peak.x<a.x,"motion bounded",peak.x,58);
    const auto back=view(true,-.06f,-.05f);
    expect(back.x>peak.x && back.y>peak.y,"back from limit immediately",back.x,peak.x);
    float last=back.x;
    for(int i=0;i<24;++i){
        const Point b=view(false,1.f,1.f);
        expect(b.x>=last && b.x<=80,"smooth release",b.x,last);
        last=b.x;
    }
    near(last,80,0,"release recentres exactly");
    view(true,0,0);
    auto right=view(true,-.1f,-.1f);
    expect(right.x>80 && right.y>30,"right and up",right.x,80);
    motion.reset();
    near(view(true,0,0).x,80,0,"no motion after pause or scene change");
    near(view(true,NAN,0).x,80,0,"nonfinite rejected");
    Point vertical{80,80,-20};
    motion.turn(eye,vertical,up);
    near(vertical.y,80,0,"vertical camera untouched");
}
int main() {
    lockOn();
    const float flat[3] = {0.0f, -1.0f, 0.0f};
    double yaw, pitch;
    {
        // Lying flat: 30 deg/s around the vertical for one second turns 30 degrees left.
        Tracker t;
        run(t, {0, 30, 0}, flat, 1.0, yaw, pitch);
        near(yaw / degree, 30.0, 0.6, "flat yaw is one to one");
        near(pitch / degree, 0.0, 0.01, "flat yaw leaves pitch");
        run(t, {0, -45, 0}, flat, 1.0, yaw, pitch);
        near(yaw / degree, -45.0, 0.6, "turning right is negative");
    }
    {
        // Held tilted 50 degrees toward the player: turning the body 30
        // degrees still turns the aim 30 degrees (the sensor's own y axis
        // would see only cos(50) of it).
        const double tilt = 50.0 * degree;
        const float gravity[3] = {0.0f, float(-std::cos(tilt)), float(std::sin(tilt))};
        const Rate worldYaw = {0.0f, float(30.0 * std::cos(tilt)), float(-30.0 * std::sin(tilt))};
        Tracker t;
        run(t, worldYaw, gravity, 1.0, yaw, pitch);
        near(yaw / degree, 30.0, 0.8, "tilted console turns one to one around the real vertical");
    }
    {
        // Tilting the view down (rotation around the hinge axis).
        Tracker t;
        run(t, {20, 0, 0}, flat, 1.0, yaw, pitch);
        near(pitch / degree, 20.0, 0.5, "pitch down is positive");
        near(yaw / degree, 0.0, 0.01, "pitch leaves yaw");
    }
    {
        // Motion nobody takes (not aiming) never reaches a later take.
        Tracker t;
        run(t, {0, 90, 0}, flat, 0.5, yaw, pitch, false);
        t.beginPicture();
        float y = 1, x = 1;
        const bool moved = t.take(y, x);
        expect(!moved && y == 0 && x == 0, "untaken motion is dropped", y, 0);
        // drop() empties what is pending.
        t.beginPicture();
        Rate r[3] = {{0, 60, 0}, {0, 60, 0}, {0, 60, 0}};
        t.addBatch(r, 3, 0.03f, nullptr);
        t.drop();
        expect(!t.take(y, x), "drop empties the pending turn", y, 0);
    }
    {
        // A resting console with a constant offset: the offset is learned and
        // the aim stops drifting.
        const Rate offset = {0.8f, -0.5f, 0.3f};
        Tracker t;
        run(t, offset, flat, 6.0, yaw, pitch);
        const auto b = t.bias();
        near(b.x, offset.x, 0.08, "bias x learned at rest");
        near(b.y, offset.y, 0.08, "bias y learned at rest");
        near(b.z, offset.z, 0.08, "bias z learned at rest");
        run(t, offset, flat, 10.0, yaw, pitch);
        near(yaw / degree, 0.0, 0.05, "no yaw drift after learning");
        near(pitch / degree, 0.0, 0.05, "no pitch drift after learning");
        // A real turn is not learned away: 20 deg/s for 2 s still turns 40 degrees.
        run(t, {offset.x, offset.y + 20.0f, offset.z}, flat, 2.0, yaw, pitch);
        near(yaw / degree, 40.0, 0.8, "real turn after learning");
    }
    {
        // Tightening: tremor-sized motion moves the aim much less than its size.
        Tracker t;
        run(t, {0, 0.3f, 0}, flat, 1.0, yaw, pitch);
        // Rest learning starts after 0.5 s and eats part of it as bias, so only bound it.
        expect(std::fabs(yaw / degree) < 0.16, "tremor is tightened", yaw / degree, 0.15);
    }
    {
        // A huge single step is limited to 45 degrees per take.
        Tracker t;
        t.beginPicture();
        Rate r[20];
        for (auto& v : r) v = {0, 2000, 0};
        t.addBatch(r, 20, 0.2f, flat);
        float y = 0, x = 0;
        t.take(y, x);
        near(y / degree, 45.0, 0.01, "step clamp");
    }
    // Pictures of a console that `at` describes: true rates and gravity per
    // time, plus the sensor's zero rate and noise.
    const auto play = [](Tracker& t, double from, double seconds, Rate zero, double noise, auto at, double& yaw, double& pitch) {
        yaw = pitch = 0;
        static unsigned seed = 1;
        const auto random = [] {
            double sum = 0;
            for (int i = 0; i < 12; ++i) {
                seed = seed * 1664525u + 1013904223u;
                sum += double(seed >> 8) / double(1u << 24);
            }
            return sum - 6.0;
        };
        double owed = 0, time = from;
        for (int p = 0; p < int(seconds * 30.0); ++p) {
            t.beginPicture();
            owed += 100.0 / 30.0;
            const unsigned count = unsigned(owed);
            owed -= count;
            Rate rates[8];
            float accel[3]{};
            for (unsigned i = 0; i < count; ++i, time += 0.01) {
                double g[3];
                const Rate r = at(time, g);
                rates[i] = {float(r.x + zero.x + noise * random()), float(r.y + zero.y + noise * random()),
                            float(r.z + zero.z + noise * random())};
                for (int k = 0; k < 3; ++k) accel[k] = float(std::floor(g[k] * 500.0 + 3.0 * random()));
            }
            t.addBatch(rates, count, float(count * 0.01), accel);
            float y = 0, x = 0;
            t.take(y, x);
            yaw += y;
            pitch += x;
        }
    };
    const auto resting = [](double, double g[3]) { g[0] = g[2] = 0; g[1] = -1; return Rate{}; };
    // Tilt around the hinge axis by angle a(t): gravity turns the other way in the console.
    const auto held = [](double a, double speed, double turn, double g[3]) {
        g[0] = 0; g[1] = -std::cos(a * degree); g[2] = std::sin(a * degree);
        return Rate{float(speed), float(-turn * g[1]), float(-turn * g[2])};
    };
    for (const Rate zero : {Rate{4.0f, -2.5f, 1.0f}, Rate{-12.0f, 3.0f, 8.0f}, Rate{0.4f, 0.2f, -0.3f}, Rate{25.0f, 0, 0}}) {
        // A console with a real sensor's zero rate and noise, put down on a table.
        Tracker t;
        play(t, 0, 2.0, zero, 0.4, resting, yaw, pitch);
        expect(t.biasUpdates() > 0, "a large zero rate is learned", t.biasUpdates(), 1);
        play(t, 0, 60.0, zero, 0.4, resting, yaw, pitch);
        near(yaw / degree, 0.0, 1.0, "a minute at rest leaves yaw");
        near(pitch / degree, 0.0, 1.0, "a minute at rest leaves pitch");
        // It warms up in play: 2 degrees per second more, noticed at the next rest.
        const Rate warm = {zero.x + 2.0f, zero.y - 2.0f, zero.z};
        play(t, 0, 5.0, warm, 0.4, resting, yaw, pitch);
        play(t, 0, 30.0, warm, 0.4, resting, yaw, pitch);
        near(pitch / degree, 0.0, 1.0, "a zero rate that moved is learned again");
        // And turning is still one to one.
        play(t, 0, 2.0, warm, 0.4, [&](double, double g[3]) { return held(0, 0, 20, g); }, yaw, pitch);
        near(yaw / degree, 40.0, 1.5, "a slow even turn after a rest is a turn");
        play(t, 0, 1.0, warm, 0.4, [&](double x, double g[3]) { return held(20 * x, 20, 0, g); }, yaw, pitch);
        near(pitch / degree, 20.0, 1.0, "a tilt after a rest is one to one");
    }
    for (const double sign : {1.0, -1.0}) {
        // In the hands, never at rest: the tilt sways 1.5 degrees about 35 and
        // the body turns. Pitch still finds its zero rate, whichever way the
        // sensor counts a tilt.
        const Rate zero = {5.0f, 0.5f, 0.0f};
        const auto hands = [&](double x, double g[3]) {
            const double w = 2.9;
            return held(35 + 1.5 * std::sin(w * x), sign * 1.5 * w * std::cos(w * x), 15 * std::sin(1.7 * x), g);
        };
        Tracker t;
        play(t, 0, 60.0, zero, 0.4, hands, yaw, pitch);
        expect(t.tiltCorrections() > 2, "held in the hands: corrections", t.tiltCorrections(), 3);
        play(t, 60, 20.0, zero, 0.4, hands, yaw, pitch);
        expect(std::fabs(pitch / degree) < 12.0, "held in the hands the pitch hardly drifts (it was 100 degrees)", pitch / degree, 0);
    }
    {
        // The value stored in the console serves before the first rest.
        Tracker t;
        t.startBias({5, 0, 0});
        run(t, {5, 0, 0}, flat, 0.5, yaw, pitch);
        near(pitch / degree, 0.0, 0.01, "stored zero rate");
    }
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("gyro aim tracker: all checks passed\n");
    return 0;
}
