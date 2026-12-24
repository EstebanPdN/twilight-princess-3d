// The floor under a model shadow (d_drawlist.cpp, d_bg_w_kcol.cpp). First the search: the game's own
// collision walk, compiled for this computer as the 3DS compiles it, asks for a polygon's plane before
// it makes its corners; the original's text of the same walk makes the corners of every polygon. Both
// hand their triangles to the game's callback and must leave the same list, bit for bit: the
// original's triangles, all lifted by one vector, and those the light only grazes. Then the cut of each triangle to its caster's tile, against the four passes it used to take.
//   repeated_work_shadows_test RUNS [FOLDER]   FOLDER: NAME.kcl and NAME.plc of a disc's rooms too
#include "repeated_work_collision.hpp"
#include <filesystem>
#include "d/d_com_inf_game.h"
#include "d/d_drawlist.h"
#include "SSystem/SComponent/c_bg_s_shdw_draw.h"

void dBgS_NativeNoteChange(const cBgW_BgId*, const char*) {}
void dBgW_Base::SetOldShapeAngleY(s16) {}
void dBgW_Base::includeWallPriority() const {}

// ---- the callback, the triangle list and the cut, from d_drawlist.cpp ----
static unsigned l_realPolygonCalls;
#include "cut_callback.inc"
namespace {
#include "cut_clip.inc"

// The original's walk: the same text without the 3DS's part.
#define MAX_DRAW_BIT 0x200
#pragma push_macro("DUSK_TARGET_3DS")
#undef DUSK_TARGET_3DS
struct Original : dBgWKCol {
    void ShdwDraw(cBgS_ShdwDraw* param_0) override;
};
#include "cut_walk.inc"
#pragma pop_macro("DUSK_TARGET_3DS")

struct {
    unsigned long long searches, triangles, polygons, corners, cuts, whole, none, steep, slanting, crowded;
} totals;

// ---- what the original's callback takes, and what the light only grazes ----
struct Taken {
    cXyz corner[3];
};
std::vector<Taken> steep, slanting;
int reference(cBgS_ShdwDraw* walk, cBgD_Vtx_t* corners, int a, int b, int c, cM3dGPla* plane) {
    ShdwDrawPoly_c* const draw = static_cast<ShdwDrawPoly_c*>(walk);
    const cXyz* const normal = plane->GetNP();
    const f32 towards = draw->getLightVec()->inprod(*normal);
    const cXyz* const center = draw->getCenter();
    if (!(towards < 0.0f) || !(normal->x * center->x + normal->y * center->y + normal->z * center->z + plane->GetD() > -90.f)) return 1;
    const cXyz *const low = draw->GetBndP()->GetMinP(), *const high = draw->GetBndP()->GetMaxP();
    const Taken t{{cXyz(corners[a].x, corners[a].y, corners[a].z), cXyz(corners[b].x, corners[b].y, corners[b].z), cXyz(corners[c].x, corners[c].y, corners[c].z)}};
    const auto beyond = [&](f32 cXyz::*axis) {
        const f32 x = t.corner[0].*axis, y = t.corner[1].*axis, z = t.corner[2].*axis;
        return (x < low->*axis && y < low->*axis && z < low->*axis) || (x > high->*axis && y > high->*axis && z > high->*axis);
    };
    if (!beyond(&cXyz::x) && !beyond(&cXyz::y) && !beyond(&cXyz::z)) (towards < -0.2f ? steep : slanting).push_back(t);
    return 1;
}

// A list with little room.
struct ShortList : dDlst_shadowPoly_c {
    dDlst_shadowTri_c tri[256];
    s32 most = 256;
    dDlst_shadowTri_c* getTri() override { return tri; }
    s32 getTriMax() override { return most; }
};

// ---- one search both ways ----
int counted(cBgS_ShdwDraw* walk, cBgD_Vtx_t* corners, int a, int b, int c, cM3dGPla* plane) {
    totals.corners++;
    return psdRealCallBack(walk, corners, a, b, c, plane);
}

template <typename Walk>
void search(Walk& ground, cXyz center, cXyz light, f32 reach, f32 height, bool plane, dDlst_shadowPoly_c& list, cBgS_ShdwDraw_Callback taking = nullptr) {
    // The box of realPolygonCheck.
    const f32 down = reach + height - std::min(reach * reach * 0.002f, 120.0f);
    cXyz low(std::min(center.x, center.x + light.x * down) - reach, center.y - down, std::min(center.z, center.z + light.z * down) - reach);
    cXyz high(std::max(center.x, center.x + light.x * down) + reach, center.y + reach * 0.15f, std::max(center.z, center.z + light.z * down) + reach);
    ShdwDrawPoly_c draw;
    draw.Set(low, high);
    draw.SetCallback(taking ? taking : plane ? counted : psdRealCallBack);
    draw.setCenter(&center);
    draw.setLightVec(&light);
    draw.setPoly(&list);
    if (plane) draw.mNativePlaneCheck = psdRealPlaneCheck;
    list.reset();
    ground.ShdwDraw(&draw);
    list.close();
}

// The list holds the original's triangles first, all of them while there is room, and behind them the
// slanting ones the rest has room for. Every corner is its own plus one lift: corners that were one stay one.
void compare(dDlst_shadowPoly_c& list, const cXyz& light, unsigned long long seed, unsigned n) {
    const size_t max = size_t(list.getTriMax()), first = std::min(steep.size(), max), rest = std::min(slanting.size(), max - first);
    // The first steep triangle too many ends the search; the slanting ones after it are never seen.
    expect(steep.size() > max ? size_t(list.mCount) == max : size_t(list.mCount) == first + rest, "the triangles of the original and the slanting ones",
           seed, list.mCount, first + rest);
    const cXyz lift = light * (-2.0f / std::max(-light.y, 0.5f));
    expect(light.y > -0.5f || std::fabs(lift.y - 2.0f) < 1e-5f, "two units up", seed, n);
    const auto same = [&](const dDlst_shadowTri_c& tri, const Taken& t) {
        for (int v = 0; v < 3; v++) {
            const cXyz at(t.corner[v].x + lift.x, t.corner[v].y + lift.y, t.corner[v].z + lift.z);
            if (std::memcmp(&at, &tri.mPos[v], sizeof at) != 0) return false;
        }
        return true;
    };
    for (size_t k = 0; k < first && k < list.mCount; k++) {
        expect(same(list.getTri()[k], steep[k]), "a triangle of the original", seed, n, k);
        expect(nativeShadowSlant(list.getTri()[k].mPos, light) > 0.999f, "a triangle of the original faded", seed, n, k);
    }
    for (size_t k = first; k < list.mCount; k++) {
        bool found = false;
        for (const Taken& t : slanting) found = found || same(list.getTri()[k], t);
        expect(found, "a slanting triangle", seed, n, k);
        const f32 shown = nativeShadowSlant(list.getTri()[k].mPos, light);
        expect(shown >= 0.0f && shown <= 1.0f, "how much a slanting triangle shows", seed, n, k);
    }
}

// The share a triangle shows against its angle to the light.
void slants(Random& r, unsigned long long seed) {
    const auto real = [&](f32 low, f32 high) { return low + (high - low) * f32(r.below(100001)) / 100000.f; };
    for (int n = 0; n < 200; n++) {
        const f32 towards = real(-0.3f, 0.6f), turn = real(-3.1f, 3.1f), size = real(5, 400);
        // A triangle whose normal is `towards` against a light from above, then all of it leaned.
        const f32 side = std::sqrt(1 - towards * towards);
        const cXyz normal(side * std::cos(turn), towards, side * std::sin(turn)), across(-std::sin(turn), 0, std::cos(turn));
        const cXyz up(normal.y * across.z - normal.z * across.y, normal.z * across.x - normal.x * across.z, normal.x * across.y - normal.y * across.x);
        const cXyz at(real(-900, 900), real(-900, 900), real(-900, 900)), light(0, -1, 0);
        const cXyz p[3] = {at, at + across * size, at + up * size};
        const f32 expected = std::clamp(towards / 0.2f, 0.0f, 1.0f), shown = nativeShadowSlant(p, light);
        expect(std::fabs(shown - expected) < 0.01f, "the share a triangle shows", seed, long(shown * 1000), long(expected * 1000));
    }
}

void searches(Random& r, unsigned long long seed, std::vector<u8>& kcl, std::vector<u8>& plc, unsigned count) {
    // The queries read the tables in host order, converted once at load.
    std::vector<u8> aligned(kcl);
    void* const data = dBgWKCol::initKCollision(aligned.data());
    dBgWKCol now;
    Original then;
    now.create(data, plc.data());
    then.create(data, plc.data());
    const unsigned prisms = unsigned(reinterpret_cast<u8*>(now.m_block_data) - reinterpret_cast<u8*>(now.m_prism_data)) / 16 - 1;
    static dDlst_shadowRealPoly_c a, b;
    for (unsigned n = 0; n < count; n++) {
        const Vec& at = now.m_pos_data[now.m_prism_data[1 + r.below(prisms)].pos_i];
        const auto real = [&](f32 low, f32 high) { return low + (high - low) * f32(r.below(100001)) / 100000.f; };
        const cXyz center(at.x + real(-60, 60), at.y + real(-20, 160), at.z + real(-60, 60));
        cXyz light(real(-0.7f, 0.7f), -real(0.3f, 1.0f), real(-0.7f, 0.7f));
        const f32 length = std::sqrt(light.x * light.x + light.y * light.y + light.z * light.z);
        light = cXyz(light.x / length, light.y / length, light.z / length);
        const f32 reach = real(40, 400), height = real(0, 300);
        search(then, center, light, reach, height, false, a);
        l_realPolygonCalls = 0;
        search(now, center, light, reach, height, true, b);
        expect(a.mCount == b.mCount, "the number of floor triangles", seed, a.mCount, b.mCount);
        expect(std::memcmp(a.mShadowTri, b.mShadowTri, sizeof(dDlst_shadowTri_c) * a.mCount) == 0, "a floor triangle", seed, n, a.mCount);
        steep.clear();
        slanting.clear();
        static dDlst_shadowRealPoly_c unused;
        search(then, center, light, reach, height, false, unused, reference);
        compare(b, light, seed, n);
        static ShortList little;
        little.most = 1 + r.below(unsigned(steep.size() + slanting.size()) + 2 > 255 ? 255 : unsigned(steep.size() + slanting.size()) + 2);
        search(now, center, light, reach, height, true, little);
        compare(little, light, seed, n);
        totals.steep += steep.size();
        totals.slanting += slanting.size();
        totals.crowded += steep.size() + slanting.size() > size_t(little.most) && steep.size() < size_t(little.most) && !slanting.empty();
        // Every one faces its light: seen from there, and not from its other side.
        for (int k = 0; k < b.mCount; k++) {
            const cXyz* const p = b.mShadowTri[k].mPos;
            const cXyz middle((p[0].x + p[1].x + p[2].x) / 3, (p[0].y + p[1].y + p[2].y) / 3, (p[0].z + p[1].z + p[2].z) / 3);
            const f32 far = real(20, 4000);
            const cXyz front(middle.x - light.x * far, middle.y - light.y * far, middle.z - light.z * far);
            const cXyz back(middle.x + light.x * far, middle.y + light.y * far, middle.z + light.z * far);
            expect(nativeShadowSeen(p, front), "a floor triangle seen from its front", seed, n, k);
            expect(!nativeShadowSeen(p, back), "a floor triangle seen from behind", seed, n, k);
        }
        totals.searches++;
        totals.triangles += a.mCount;
        totals.polygons += l_realPolygonCalls;
    }
}

// ---- the cut to the tile, as it was: four passes, whatever they cut ----
int oldClip(const NativeShadowPoint* in, int count, NativeShadowPoint* out, int axis, f32 limit, bool keepBelow) {
    int n = 0;
    for (int i = 0; i < count; i++) {
        const NativeShadowPoint& a = in[i];
        const NativeShadowPoint& b = in[(i + 1) % count];
        const f32 da = (axis ? a.t : a.s) - limit;
        const f32 db = (axis ? b.t : b.s) - limit;
        const bool ina = keepBelow ? da <= 0.0f : da >= 0.0f;
        const bool inb = keepBelow ? db <= 0.0f : db >= 0.0f;
        if (ina) out[n++] = a;
        if (ina != inb) {
            const f32 f = da / (da - db);
            NativeShadowPoint& o = out[n++];
            o.x = a.x + f * (b.x - a.x);
            o.y = a.y + f * (b.y - a.y);
            o.z = a.z + f * (b.z - a.z);
            o.s = a.s + f * (b.s - a.s);
            o.t = a.t + f * (b.t - a.t);
        }
    }
    return n;
}

void cuts(Random& r, unsigned long long seed, unsigned count) {
    for (unsigned n = 0; n < count; n++) {
        const f32 margin = r.below(2) ? 1.0f / 128 : 1.0f / 64;
        const auto real = [&](f32 low, f32 high) { return low + (high - low) * f32(r.below(100001)) / 100000.f; };
        // Small triangles in the tile, large ones across it, corners exactly on a side.
        const f32 size = r.below(2) ? 0.3f : 3.0f, s = real(-0.2f, 1.2f), t = real(-0.2f, 1.2f);
        NativeShadowPoint a[8], b[8], c[8], d[8];
        for (int v = 0; v < 3; v++) {
            a[v] = {real(-900, 900), real(-900, 900), real(-900, 900), s + real(-size, size), t + real(-size, size)};
            if (r.below(12) == 0) a[v].s = r.below(2) ? margin : 1.0f - margin;
            if (r.below(12) == 0) a[v].t = r.below(2) ? margin : 1.0f - margin;
            c[v] = a[v];
        }
        int old = oldClip(a, 3, b, 0, margin, false);
        if (old >= 3) old = oldClip(b, old, a, 0, 1.0f - margin, true);
        if (old >= 3) old = oldClip(a, old, b, 1, margin, false);
        if (old >= 3) old = oldClip(b, old, a, 1, 1.0f - margin, true);
        NativeShadowPoint* inside = c;
        const int now = nativeShadowClipToTile(inside, d, margin);
        expect((old < 3) == (now < 3), "a triangle inside the tile", seed, old, now);
        if (old >= 3 && now >= 3) {
            expect(old == now, "the corners inside the tile", seed, old, now);
            expect(std::memcmp(a, inside, sizeof(*a) * old) == 0, "a corner inside the tile", seed, n, old);
        }
        totals.cuts++;
        totals.none += old < 3;
        totals.whole += old == 3 && std::memcmp(a, c, sizeof(*a) * 3) == 0 && inside == c;
    }
}
}  // namespace

int main(int argc, char** argv) {
    const unsigned runs = argc > 1 ? unsigned(std::strtoul(argv[1], nullptr, 10)) : 200;
    if (argc > 2) {
        for (const auto& entry : std::filesystem::directory_iterator(argv[2])) {
            if (entry.path().extension() != ".kcl") continue;
            auto kcl = loadFile(entry.path()), plc = loadFile(std::filesystem::path(entry.path()).replace_extension(".plc"));
            Random r(std::hash<std::string>{}(entry.path().filename().string()));
            searches(r, 0, kcl, plc, runs);
        }
    } else {
        for (unsigned seed = 1; seed <= runs && failures < 10; seed++) {
            Random r(seed);
            r.next();
            RoomMaker maker(r);
            const cXyz low(maker.real(-9000, 9000), maker.real(-3000, 3000), maker.real(-9000, 9000));
            const unsigned codes = 1 + r.below(12);
            auto kcl = maker.kcl(maker.triangles(low), low, codes);
            auto plc = maker.plc(codes);
            searches(r, seed, kcl, plc, 40);
            cuts(r, seed, 2000);
            slants(r, seed);
        }
        expect(totals.whole && totals.none, "a case of the cut never happened", 0, totals.whole);
        expect(totals.steep && totals.slanting && totals.crowded, "a case of the list never happened", 0, totals.slanting, totals.crowded);
    }
    expect(totals.triangles && totals.corners < totals.polygons, "a case of the search never happened", 0, totals.triangles, totals.corners);
    std::printf("shadows: %llu searches, %llu polygons asked, the corners of %llu made, %llu floor triangles; %llu triangles cut to a tile, "
                "%llu whole inside, %llu outside; %llu slanting beside %llu of the original, %llu lists too short for both\n", totals.searches, totals.polygons, totals.corners, totals.triangles, totals.cuts, totals.whole, totals.none, totals.slanting, totals.steep, totals.crowded);
    return finish();
}
