// Gyroscope aiming on the console: reads HID's gyroscope and accelerometer
// rings straight from the shared memory once per picture and feeds the
// tracker in gyro_aim.hpp. See there for the frame and the rules.
#include "player_options.hpp"
#include "gyro_aim.hpp"
#include <cstdlib>
#include <cstring>

// libctru's headers carry no extern "C" of their own (only <3ds.h> wraps them):
// without the block, svcGetSystemTick is looked up under a C++ name and the link fails.
extern "C" {
#include <3ds/types.h>
#include <3ds/result.h>
#include <3ds/svc.h>
#include <3ds/ipc.h>
#include <3ds/os.h>
#include <3ds/services/hid.h>
extern Handle hidHandle;  // libctru's open session (hid.c), in no header
}

extern "C" void OSReport(const char*, ...);

namespace dusk::native {
namespace {
gyro::Tracker tracker;
bool enabled{}, primed{}, gameInput{};
u32 lastIndex{};
u64 lastWall{};
float rawPerDps = 14.375f;  // Azahar's hardware-test value; the console's own is asked at start
unsigned pictures{}, idlePictures{}, reenables{};
// The first report says what the sensors read at rest on this console.
unsigned reportedAt{};
double batchSamples{}, batchSeconds{};
float accelSum[3]{};
unsigned accelCount{};

// HID shared memory (libctru hid.c): accelerometer section at word 66, gyroscope
// at word 86. Each section: u64 tick when entry 0 was last written, u64 the
// one before, u32 newest index, then the ring at +0x20 (accelerometer 8 entries, gyroscope
// 32 entries, three s16 each in x, y, z order).
// HID writes a gyroscope entry about every 10 ms (99.6 to 99.7 a second on the
// console). The section's own tick only moves when the ring begins again, so it
// is no clock for a batch.
constexpr double entrySeconds = 0.01;
constexpr unsigned accelSection = 66 * 4, gyroSection = 86 * 4;
const volatile u8* section(unsigned offset) {
    return reinterpret_cast<const volatile u8*>(hidSharedMem) + offset;
}
void readEntry(const volatile u8* base, unsigned index, s16 out[3]) {
    const volatile s16* entry = reinterpret_cast<const volatile s16*>(base + 0x20 + index * 6);
    out[0] = entry[0];
    out[1] = entry[1];
    out[2] = entry[2];
}
void enableSensors() {
    const Result accel = HIDUSER_EnableAccelerometer();
    const Result gyro = HIDUSER_EnableGyroscope();
    if (R_FAILED(accel) || R_FAILED(gyro))
        OSReport("Native gyro aim: enabling the sensors returned accelerometer %08lx gyroscope %08lx\n",
                 static_cast<unsigned long>(accel), static_cast<unsigned long>(gyro));
}
// GetGyroscopeLowCalibrateParam (0x16): for x, y and z the raw value at rest and
// at a known turn each way. libctru has no call for it.
bool storedZero(s16 zero[3]) {
    u32* command = getThreadCommandBuffer();
    command[0] = IPC_MakeHeader(0x16, 0, 0);
    if (R_FAILED(svcSendSyncRequest(hidHandle)) || R_FAILED(Result(command[1]))) return false;
    s16 values[9];
    std::memcpy(values, command + 2, sizeof values);
    for (int i = 0; i < 3; ++i) zero[i] = values[i * 3];
    return true;
}
}  // namespace

void gyroAimStart(bool on) {
    enabled = on && hidSharedMem != nullptr;
    if (!enabled) {
        OSReport("Native gyro aim: off%s\n", on ? " (no HID shared memory)" : " (SD switch gyro-off.txt)");
        return;
    }
    enableSensors();
    float coefficient = 0.0f;
    const Result asked = HIDUSER_GetGyroscopeRawToDpsCoefficient(&coefficient);
    // HID answers raw units per degree per second (14.375 on hardware tests),
    // despite the name; accept the inverse too.
    if (R_SUCCEEDED(asked) && coefficient > 1.0f && coefficient < 100.0f) rawPerDps = coefficient;
    else if (R_SUCCEEDED(asked) && coefficient > 0.01f && coefficient < 1.0f) rawPerDps = 1.0f / coefficient;
    OSReport("Native gyro aim: sensors ready for aiming and lock-on; %.3f raw units per degree per second (HID %08lx said %.4f)\n",
             double(rawPerDps), static_cast<unsigned long>(asked), double(coefficient));
    s16 zero[3]{};
    const bool stored = storedZero(zero);
    // More than 30 degrees per second at rest is no zero rate of this sensor.
    const bool usable = stored && std::abs(zero[0]) < 30 * rawPerDps && std::abs(zero[1]) < 30 * rawPerDps &&
                        std::abs(zero[2]) < 30 * rawPerDps;
    if (usable) tracker.startBias({zero[0] / rawPerDps, zero[1] / rawPerDps, zero[2] / rawPerDps});
    OSReport("Native gyro aim: zero rate stored in the console %s, raw %d %d %d\n",
             usable ? "used" : stored ? "out of range" : "unavailable", zero[0], zero[1], zero[2]);
}

void gyroAimScan(bool gameOwnsPad) {
    tracker.beginPicture();
    gameInput = gameOwnsPad && enabled;
    if (!enabled) return;
    ++pictures;
    const volatile u8* gyroBase = section(gyroSection);
    const volatile u8* accelBase = section(accelSection);
    u32 index = *reinterpret_cast<const volatile u32*>(gyroBase + 0x10);
    if (index > 31) index = 31;
    const u64 wall = svcGetSystemTick();
    if (!primed) {
        primed = true;
        lastIndex = index;
        lastWall = wall;
        return;
    }
    u32 accelIndex = *reinterpret_cast<const volatile u32*>(accelBase + 0x10);
    if (accelIndex > 7) accelIndex = 7;
    s16 accelRaw[3];
    readEntry(accelBase, accelIndex, accelRaw);
    const float accel[3] = {float(accelRaw[0]), float(accelRaw[1]), float(accelRaw[2])};
    const unsigned count = (index - lastIndex) & 31u;
    if (!count) {
        // No new gyroscope entry for about two seconds: ask HID again (after
        // HOME or sleep the sensors may have been switched off).
        if (++idlePictures >= 60) {
            idlePictures = 0;
            if (reenables < 8) {
                ++reenables;
                enableSensors();
                OSReport("Native gyro aim: no new gyroscope entries; enabled the sensors again (%u)\n", reenables);
            }
        }
        tracker.addBatch(nullptr, 0, 0.0f, accel);
        lastWall = wall;
        return;
    }
    idlePictures = 0;
    const double away = double(wall - lastWall) / SYSCLOCK_ARM11;
    const double seconds = count * entrySeconds;
    lastIndex = index;
    lastWall = wall;
    // The ring holds 32 entries (about 0.3 s at HID's ~100 Hz): a longer gap
    // (loading, HOME, a long picture) may have wrapped it, so it is dropped.
    if (away > 0.25) {
        tracker.addBatch(nullptr, 0, 0.0f, accel);
        gameInput = false;
        tracker.gap();
        return;
    }
    gyro::Rate rates[32];
    for (unsigned k = 1; k <= count; ++k) {
        s16 raw[3];
        readEntry(gyroBase, (index - count + k) & 31u, raw);
        rates[k - 1] = {float(raw[0]) / rawPerDps, float(raw[1]) / rawPerDps, float(raw[2]) / rawPerDps};
    }
    tracker.addBatch(rates, count, float(seconds), accel);
    if (!gameOwnsPad) tracker.drop();
    batchSamples += count;
    batchSeconds += away;
    for (int i = 0; i < 3; ++i) accelSum[i] += accel[i];
    ++accelCount;
    // Two reports: what the sensors read at about 10 s and at about 2 min.
    if ((pictures >= 300 && reportedAt < 300) || (pictures >= 3600 && reportedAt < 3600)) {
        reportedAt = pictures;
        const auto bias = tracker.bias();
        const float* g = tracker.gravity();
        OSReport("Native gyro aim: %.1f samples per second; bias %.2f %.2f %.2f deg/s (%u rest updates, %u tilt); "
                 "mean accelerometer %.0f %.0f %.0f; gravity direction %.2f %.2f %.2f\n",
                 batchSeconds > 0 ? batchSamples / batchSeconds : 0.0, double(bias.x), double(bias.y), double(bias.z),
                 tracker.biasUpdates(), tracker.tiltCorrections(), double(accelSum[0] / accelCount), double(accelSum[1] / accelCount),
                 double(accelSum[2] / accelCount), double(g[0]), double(g[1]), double(g[2]));
    }
}

bool gyroLockTake(float& yawLeft, float& pitchDown) {
    yawLeft = pitchDown = 0.f;
    if (!gameInput || !prefs::current.lockGyro) return false;
    tracker.take(yawLeft, pitchDown);
    const float gain = prefs::current.gyro / 100.f;
    yawLeft *= gain;
    pitchDown *= gain;
    return true;
}

bool gyroAimTake(float& yawLeft, float& pitchDown) {
    yawLeft = pitchDown = 0.0f;
    if (!enabled || !prefs::current.aim) return false;
    static bool announced;
    const bool moved = tracker.take(yawLeft, pitchDown);
    const float gain = prefs::current.gyro / 100.f;
    yawLeft *= gain;
    pitchDown *= gain;
    if (moved && !announced) {
        announced = true;
        OSReport("Native gyro aim: first aim movement from the gyroscope (yaw %.4f pitch %.4f rad)\n", double(yawLeft),
                 double(pitchDown));
    }
    return moved;
}

}  // namespace dusk::native
