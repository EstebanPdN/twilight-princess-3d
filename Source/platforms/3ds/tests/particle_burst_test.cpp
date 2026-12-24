// The points of a sphere burst with a fixed interval, from the real
// JPADynamicsBlock.cpp: rings of 1, 4, 8, ... 8, 4, 1 points, a ring's points
// 360/(size - 1) degrees apart from 180 on, so that the last is the first again
// (the original's formula). The guard of the one-point rings must not move them.
#include "JSystem/JSystem.h"

#include "JSystem/JParticle/JPADynamicsBlock.h"
#include "JSystem/JParticle/JPAEmitter.h"
#include "JSystem/JParticle/JPAResource.h"

#include <cmath>
#include <cstdio>
#include <initializer_list>

// Only JPADynamicsBlock::create needs it, which this test does not call.
JPABaseParticle* JPABaseEmitter::createParticle() {
    return nullptr;
}

namespace {

constexpr float radius = 50.0f;
// One step of the 8,192-entry sine table and the formula's integer division.
constexpr double tolerance = 0.06;

int failures = 0;

void expect(bool ok, const char* what, int size, int point, double got, double wanted) {
    if (ok) return;
    if (failures++ < 20) std::printf("FAIL %s: ring of %d, point %d: %.2f, not %.2f\n", what, size, point, got, wanted);
}

struct Burst {
    JPADynamicsBlockData data{};
    JPADynamicsBlock dynamics;
    alignas(JPAResource) unsigned char resource[sizeof(JPAResource)]{};
    alignas(JPABaseEmitter) unsigned char emitter[sizeof(JPABaseEmitter)]{};
    JPAEmitterWorkData work;

    static const u8* sphere(JPADynamicsBlockData& data) {
        data.mFlags = JPADynFlag_FixedInterval | 1 << 8;
        return reinterpret_cast<const u8*>(&data);
    }

    // As JPAResource::calcWorkData_c starts a tick.
    Burst(int divisions, float sweep) : dynamics(sphere(data)) {
        reinterpret_cast<JPAResource*>(resource)->pDyn = &dynamics;
        work.mpEmtr = reinterpret_cast<JPABaseEmitter*>(emitter);
        work.mpEmtr->pRes = reinterpret_cast<JPAResource*>(resource);
        work.mVolumeSize = radius;
        work.mVolumeMinRad = 1.0f;
        work.mVolumeSweep = sweep;
        work.mVolumeAngleNum = work.mVolumeX = 0;
        work.mVolumeAngleMax = 1;
        work.mDivNumber = divisions * 2 + 1;
        work.mGlobalScl.set(1.0f, 1.0f, 1.0f);
    }

    // The next point: its angle up from the lowest one, and its angle on the ring.
    void next(double& up, double& around) {
        dynamics.calc(&work);
        const auto& p = work.mVolumeCalcData.mVolumePos;
        const double flat = std::hypot(p.x, p.z);
        expect(std::fabs(std::hypot(flat, double(p.y)) - radius) < 0.01, "on the sphere", 0, 0,
               std::hypot(flat, double(p.y)), radius);
        up = std::atan2(flat, -p.y) * 180 / M_PI;
        // The height's cosine is negative in the original, so x and z come mirrored.
        around = std::fmod(std::atan2(-p.x, -p.z) * 180 / M_PI + 360, 360);
    }
};

double apart(double a, double b) {
    const double d = std::fmod(std::fabs(a - b), 360);
    return d > 180 ? 360 - d : d;
}

double expectedAngle(int size, int point, float sweep) {
    return point == size - 1 ? 180.0 : std::fmod(180.0 + sweep * 360.0 * point / (size - 1), 360);
}

void ring(int size, float sweep) {
    Burst burst(2, sweep);
    burst.work.mVolumeX = 2;  // The equator of a 5-ring sphere.
    burst.work.mVolumeAngleMax = size;
    for (int point = 0; point < size; ++point) {
        double up, around;
        burst.next(up, around);
        const double wanted = expectedAngle(size, point, sweep);
        expect(apart(around, wanted) < tolerance, "angle", size, point, around, wanted);
    }
}

unsigned wholeSphere(int divisions) {
    Burst burst(divisions, 1.0f);
    unsigned points = 0;
    for (int level = 0; level <= 2 * divisions; ++level) {
        const int fromPole = level < divisions ? level : 2 * divisions - level;
        const int size = fromPole ? 4 * fromPole : 1;
        const double height = 180.0 * level / (2 * divisions);
        for (int point = 0; point < size; ++point, ++points) {
            double up, around;
            burst.next(up, around);
            expect(apart(up, height) < tolerance, "height", size, point, up, height);
            if (size == 1) continue;  // At a pole every angle is the same point.
            const double wanted = expectedAngle(size, point, 1.0f);
            expect(apart(around, wanted) < tolerance, "sphere angle", size, point, around, wanted);
        }
    }
    return points;
}

}  // namespace

int main() {
    for (int size : {1, 2, 4, 16})
        for (float sweep : {1.0f, 0.5f}) ring(size, sweep);
    // The disc's bursts have 1 to 5 divisions; JPADynamicsBlock::create asks for 4 d d + 2 points.
    for (int divisions = 1; divisions <= 5; ++divisions) {
        const unsigned points = wholeSphere(divisions);
        if (points != 4u * divisions * divisions + 2) expect(false, "points of a sphere", divisions, 0, points, 0);
    }
    if (failures) return std::printf("%d failures\n", failures), 1;
    std::puts("Particle bursts: rings of 1, 2, 4 and 16 points and whole spheres as in the original");
}
