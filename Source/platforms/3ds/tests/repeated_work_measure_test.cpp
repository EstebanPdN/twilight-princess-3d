#include "repeated_work.hpp"
#include "d/d_native_lod.h"  // the part shared by every target: Config, roomShapeSmall

// A room shape's size on the screen (dNativeLod::roomShapeTooSmall): both measures are made only
// for the census, which compares them; otherwise only the one that decides.
using Mtx = f32[3][4];
struct Vec {
    f32 x, y, z;
};
namespace dusk::native::features {
enum class Id { bgDistance };
bool byDistance;
bool on(Id) { return byDistance; }
}  // namespace dusk::native::features
namespace dNativeLod {
Config l_config;
const Config& config() { return l_config; }
struct Census {
    unsigned bgTested, bgHidden, bgOtherMeasure;
} census;
// Rule "zoom": what a narrow view (a close shot) brings a distance nearer by; 1 in normal play.
f32 nearer = 1.0f;
#include "cut_measure.inc"

// The old way: both measures for every shape.
bool bothMeasures(const Mtx mtx, const Vec& min, const Vec& max, f32 minPixels, bool wasHidden, Census& counted) {
    if (minPixels <= 0.0f) {
        return false;
    }
    const Vec center = {(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f, (min.z + max.z) * 0.5f};
    const f32 dx = max.x - min.x, dy = max.y - min.y, dz = max.z - min.z;
    const f32 scale = std::sqrt(mtx[0][0] * mtx[0][0] + mtx[1][0] * mtx[1][0] + mtx[2][0] * mtx[2][0]);
    const f32 r = 0.5f * std::sqrt(dx * dx + dy * dy + dz * dz) * scale;
    const f32 x = mtx[0][0] * center.x + mtx[0][1] * center.y + mtx[0][2] * center.z + mtx[0][3];
    const f32 y = mtx[1][0] * center.x + mtx[1][1] * center.y + mtx[1][2] * center.z + mtx[1][3];
    const f32 z = mtx[2][0] * center.x + mtx[2][1] * center.y + mtx[2][2] * center.z + mtx[2][3];
    const bool distanceSmall = roomShapeSmall(r, (std::sqrt(x * x + y * y + z * z) - r) * nearer, minPixels, wasHidden);
    const bool depthSmall = tooSmall(mtx, center, 0.5f * std::sqrt(dx * dx + dy * dy + dz * dz), minPixels);
    const bool byDistance = dusk::native::features::on(dusk::native::features::Id::bgDistance);
    ++counted.bgTested;
    counted.bgHidden += byDistance ? distanceSmall : depthSmall;
    counted.bgOtherMeasure += byDistance ? (distanceSmall && !depthSmall) : (depthSmall && !distanceSmall);
    return byDistance ? distanceSmall : depthSmall;
}
}  // namespace dNativeLod

int main(int argc, char** argv) {
    const unsigned runs = argc > 1 ? unsigned(std::strtoul(argv[1], nullptr, 10)) : 200;
    using namespace dNativeLod;
    unsigned hidden = 0, apart = 0, asked = 0;
    for (unsigned seed = 1; seed <= runs; seed++) {
        Random r(seed);
        const auto spread = [&r](f32 size) { return (f32(r.below(20001)) - 10000.0f) * size / 10000.0f; };
        for (unsigned step = 0; step < 500; step++) {
            // A view turned about two axes, sometimes scaled, over a box anywhere around it.
            const f32 a = spread(3.14f), b = spread(1.5f), s = r.below(4) ? 1.0f : 0.25f + r.below(100) * 0.02f;
            const f32 ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b);
            const Mtx view = {{s * ca, 0.0f, s * sa, spread(8000.0f)},
                              {s * sa * sb, s * cb, -s * ca * sb, spread(3000.0f)},
                              {-s * sa * cb, s * sb, s * ca * cb, spread(9000.0f)}};
            const Vec min = {spread(6000.0f), spread(2000.0f), spread(6000.0f)};
            const f32 size = r.below(3) ? 120.0f : 2500.0f;
            const Vec max = {min.x + r.below(1000) * size / 1000.0f, min.y + r.below(1000) * size / 1000.0f,
                             min.z + r.below(1000) * size / 1000.0f};
            const f32 pixels = r.below(16) ? 6.0f + r.below(3) * 7.0f : 0.0f;
            const bool before = r.below(2);
            nearer = r.below(3) ? 1.0f : 1.0f / (1.0f + r.below(300) * 0.01f);
            for (int mode = 0; mode < 4; mode++) {
                dusk::native::features::byDistance = (mode & 1) != 0;
                l_config.census = (mode & 2) != 0;
                census = Census{};
                Census both{};
                const bool want = bothMeasures(view, min, max, pixels, before, both);
                const bool got = roomShapeTooSmall(view, min, max, pixels, before);
                expect(got == want, "shape left out", seed, step, mode);
                if (l_config.census) {
                    expect(std::memcmp(&both, &census, sizeof(both)) == 0, "size census", seed, step, mode);
                    apart += both.bgOtherMeasure;
                } else {
                    expect(census.bgTested == 0, "counted without being asked", seed, step, mode);
                }
                hidden += got;
                asked++;
            }
        }
    }
    expect(hidden > asked / 20 && apart > asked / 200, "shapes at the limit met", 0, hidden, apart);
    std::printf("room shape sizes: %u asked, %u left out, %u where the two measures differ, the same answers\n", asked,
                hidden, apart);
    return finish();
}
