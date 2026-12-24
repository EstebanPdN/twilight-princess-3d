// Push colliders (cCcS::ChkCo, c_cc_s.cpp): pairs whose boxes are apart are passed over (logic.txt
// ccbox). The game's own checker, compiled as for the 3DS, plays the same random rooms with the rule
// on, beside the older pre-check in every mode, and in verify mode, against the loop as the original
// has it. After every tick each collider, its push, its hits and the order in which the actors'
// callbacks ran must be the same to the last bit. Then the pairs a box could lose by a rounding:
// those that touch by a hair, up to the largest sizes, and how short the GameCube's length can fall.
#include "repeated_work.hpp"
#include <cmath>
#include <limits>
#include <memory>
#include "d/dolzel.h"
#include "d/d_cc_d.h"
#include "d/d_cc_s.h"
#include "d/d_native_logic.h"
#include <dolphin/ppc_math.h>

namespace dNativeLogic {
Census census;
Config l_config;
const Config& config() { return l_config; }
}  // namespace dNativeLogic
void OSReport(const char*, ...) {}
OSTime OSGetTime() { return 0; }
// Named by code that no push runs.
void* fpcSch_JudgeByID(void*, void*) { return nullptr; }
Mtx mDoMtx_stack_c::now;

// The loop as the original has it, on the game's own checker.
struct Original : dCcS {
    void ChkCo();
};
#pragma push_macro("DUSK_TARGET_3DS")
#undef DUSK_TARGET_3DS
#include "cut_original.inc"
#pragma pop_macro("DUSK_TARGET_3DS")

namespace {
// A checker that hides from the loop that a callback ran: verify mode must see the old boxes.
struct Blind : dCcS {
    void SetCoGObjInf(bool a, bool b, cCcD_GObjInf* c, cCcD_GObjInf* d, cCcD_Stts* e, cCcD_Stts* f, cCcD_GStts* g, cCcD_GStts* h) override {
        dCcS::SetCoGObjInf(a, b, c, d, e, f, g, h);
        sNativeHitCallback = false;
    }
};

struct Peek : dCcD_GObjInf {
    static dCcD_GObjCo& co(dCcD_GObjInf& o) { return o.*(&Peek::mGObjCo); }
};

struct {
    unsigned long long ticks, pairs, reached, reachedBefore, hits, callbacks, hairs, blind;
} totals;

enum Kind { kCyl, kSph, kCps, kTri };
struct Part {  // a collider as the room describes it
    Kind kind;
    cXyz at, end;
    f32 radius, height;
    u32 prm;
    int actor;
    bool callback, null;
};
struct Body {  // an actor
    int weight;
    bool nobody;
};

struct Telling;
Telling* l_now;
void onHit(fopAc_ac_c*, dCcD_GObjInf* self, fopAc_ac_c*, dCcD_GObjInf* other);

// One telling of a room: its own colliders, in its own checker.
struct Telling {
    enum Way { kOriginal, kConsole, kBlind } way;
    unsigned pre = 0, box = 0;
    std::unique_ptr<dCcS> checker;
    std::vector<std::unique_ptr<dCcD_Stts>> bodies;
    std::vector<std::unique_ptr<dCcD_GObjInf>> parts;
    std::vector<Part> made;
    std::vector<u32> log;
    Random callbacks{1};

    Telling(Way w, const std::vector<Body>& actors, const std::vector<Part>& list, unsigned long long seed) : way(w), made(list), callbacks(seed) {
        checker.reset(w == kOriginal ? new Original : w == kBlind ? static_cast<dCcS*>(new Blind) : new dCcS);
        static u8 people[256][16];
        for (size_t i = 0; i < actors.size(); i++) {
            bodies.push_back(std::make_unique<dCcD_Stts>());
            bodies[i]->cCcD_Stts::Init(actors[i].weight, 0xFF, actors[i].nobody ? nullptr : people[i], fpc_ProcID(100 + i));
        }
        for (const Part& p : list) {
            dCcD_GObjInf* o;
            if (p.kind == kCyl) o = new dCcD_Cyl;
            else if (p.kind == kSph) o = new dCcD_Sph;
            else if (p.kind == kCps) o = new dCcD_Cps;
            else o = new dCcD_Tri;
            parts.emplace_back(o);
            o->SetStts(bodies[p.actor].get());
            o->SetCoSPrm(p.prm);
            if (p.callback) o->SetCoHitCallback(onHit);
            shape(int(parts.size()) - 1, p);
        }
    }
    void shape(int i, const Part& p) {
        made[i] = p;
        if (p.kind == kCyl) {
            auto& c = static_cast<dCcD_Cyl&>(*parts[i]);
            c.SetC(p.at), c.SetR(p.radius), c.SetH(p.height);
        } else if (p.kind == kSph) {
            auto& s = static_cast<dCcD_Sph&>(*parts[i]);
            s.SetC(p.at), s.SetR(p.radius);
        } else if (p.kind == kCps) {
            static_cast<dCcD_Cps&>(*parts[i]).cM3dGCps::Set(p.at, p.end, p.radius);
        } else {
            const cXyz third(p.at.x, p.at.y + p.height, p.at.z);
            static_cast<dCcD_Tri&>(*parts[i]).setPos(&p.at, &p.end, &third);
        }
    }
    cXyz* centre(int i) {
        return made[i].kind == kCyl ? static_cast<dCcD_Cyl&>(*parts[i]).GetCP()
             : made[i].kind == kSph ? static_cast<dCcD_Sph&>(*parts[i]).GetCP() : nullptr;
    }
    int number(const void* o) const {
        for (size_t i = 0; i < parts.size(); i++) {
            if (static_cast<const cCcD_Obj*>(parts[i].get()) == o) return int(i);
        }
        return o == nullptr ? -1 : -2;
    }
    template <typename T>
    void note(const T& value) {
        u32 words[(sizeof(T) + 3) / 4] = {};
        std::memcpy(words, &value, sizeof(T));
        log.insert(log.end(), std::begin(words), std::end(words));
    }
    void tick() {
        l_now = this;
        log.clear();
        dNativeLogic::l_config.ccPre = pre;
        dNativeLogic::l_config.ccBox = box;
        cCcS& c = *checker;
        c.mObjAtCount = c.mObjTgCount = c.mObjCoCount = c.mObjCount = 0;
        for (auto& part : parts) c.Set(part.get());
        c.CalcArea();
        for (int i = 0; i < c.mObjCoCount; i++) {
            const int n = number(c.mpObjCo[i]);
            if (n >= 0 && made[n].null) c.mpObjCo[i] = nullptr;
        }
        dNativeLogic::census = {};
        way == kOriginal ? static_cast<Original&>(*checker).ChkCo() : checker->ChkCo();
        for (size_t i = 0; i < parts.size(); i++) {
            dCcD_GObjInf& o = *parts[i];
            dCcD_GObjCo& co = Peek::co(o);
            if (cXyz* at = centre(int(i))) note(*at);
            note(o.GetObjCo().getSPrm()), note(o.GetObjCo().getRPrm()), note(number(o.GetObjCo().GetHitObj()));
            note(co.mGFlag), note(co.mRPrm), note(co.mApid), note(number(co.mAc));
            note(*o.GetStts()->GetCCMoveP()), note(o.GetStts()->GetWeightUc());
        }
    }
};

// What an actor does when it is pushed: any collider may move, grow, leave or join.
void onHit(fopAc_ac_c*, dCcD_GObjInf* self, fopAc_ac_c*, dCcD_GObjInf* other) {
    Telling& t = *l_now;
    Random& r = t.callbacks;
    const int me = t.number(self), it = t.number(other), any = int(r.below(unsigned(t.parts.size())));
    t.note(me), t.note(it);
    if (cXyz* at = t.centre(me)) t.note(*at);
    if (cXyz* at = t.centre(it)) t.note(*at);
    const unsigned what = r.below(8);
    const int which = r.below(2) ? any : r.below(2) ? me : it;
    if (what < 2 && t.centre(which)) {
        cXyz* at = t.centre(which);
        if (cXyz* near = t.centre(any); near != nullptr && r.below(2)) *at = *near;
        else at->x += f32(int(r.below(401)) - 200), at->z += f32(int(r.below(401)) - 200);
    } else if (what == 2) {
        t.parts[any]->OffCoSetBit();
    } else if (what == 3) {
        t.parts[any]->OnCoSetBit();
    } else if (what == 4 && t.made[any].kind == kCyl) {
        static_cast<dCcD_Cyl&>(*t.parts[any]).SetR(f32(r.below(300)));
    } else if (what == 5 && t.made[any].kind == kSph) {
        static_cast<dCcD_Sph&>(*t.parts[any]).SetR(f32(r.below(300)));
    }
}

struct Room {
    Random r;
    unsigned long long seed;
    std::vector<Body> actors;
    std::vector<Part> parts;
    f32 side, step;
    bool odd;
    f32 real(f32 low, f32 high) { return low + (high - low) * f32(r.below(100001)) / 100000.f; }
    f32 on(f32 value) { return step > 0.0f ? std::floor(value / step) * step : value; }  // whole steps: exact touches
    cXyz place() { return cXyz(on(real(-side, side)), on(real(-100.0f, 100.0f)), on(real(-side, side))); }

    explicit Room(unsigned long long number) : r(number), seed(number) {
        static const f32 sides[] = {150.0f, 400.0f, 1000.0f, 1000.0f, 3000.0f, 20000.0f, 270000.0f};
        static const int weights[] = {0, 1, 2, 60, 100, 100, 150, 200, 240, 0xFE, 0xFF};
        side = sides[r.below(7)], step = r.below(3) ? 0.0f : 0.5f, odd = r.below(4) == 0;
        const int people = r.below(20) == 0 ? 90 : 2 + int(r.below(25));
        for (int i = 0; i < people; i++) {
            actors.push_back({weights[r.below(11)], r.below(12) == 0});
            const cXyz at = place();
            for (int k = 0, n = 1 + int(r.below(5)); k < n; k++) {
                Part p = {r.below(3) ? kSph : kCyl, at, at, on(real(5.0f, 90.0f)), on(real(0.0f, 250.0f)), 0x75, i, r.below(6) == 0, false};
                p.at.y = on(p.at.y + 45.0f * f32(k)), p.at.x = on(p.at.x + real(-20.0f, 20.0f));
                if (r.below(3) == 0) p.prm = 0x79;
                if (r.below(4) == 0) p.prm = 1 | r.below(0x800);
                if (r.below(30) == 0) p.at.x = 90000.0f, p.at.y = -90000.0f;  // put out of the way
                if (odd) strange(p);
                parts.push_back(p);
            }
        }
    }
    void strange(Part& p) {
        const f32 inf = std::numeric_limits<f32>::infinity();
        f32* values[] = {&p.at.x, &p.at.y, &p.at.z, &p.radius, &p.height};
        switch (r.below(24)) {
        case 0: p.kind = kCps, p.end = place(); break;
        case 1: p.kind = kTri, p.end = place(); break;
        case 2: p.radius = -p.radius; break;
        case 3: p.height = -p.height; break;
        case 4: p.radius = 0.0f; break;
        case 5: p.radius *= 5000.0f; break;
        case 6: p.null = true; break;
        case 7: if (r.below(8) == 0) *values[r.below(5)] = r.below(2) ? NAN : r.below(2) ? inf : -inf; break;
        case 8: p.at.x = real(-1.0e9f, 1.0e9f); break;
        }
    }
    void play() {
        std::vector<Telling> told;
        told.emplace_back(Telling::kOriginal, actors, parts, seed);
        told.emplace_back(Telling::kConsole, actors, parts, seed);
        told.emplace_back(Telling::kConsole, actors, parts, seed);
        told.emplace_back(Telling::kBlind, actors, parts, seed);
        told[1].pre = dNativeLogic::On, told[1].box = dNativeLogic::On;
        told[2].pre = r.below(3), told[2].box = r.below(3);
        told[3].pre = dNativeLogic::On, told[3].box = dNativeLogic::Verify;
        for (int tick = 0; tick < 12; tick++) {
            unsigned long long reached[4];
            for (size_t w = 0; w < told.size(); w++) {
                told[w].tick();
                const dNativeLogic::Census& c = dNativeLogic::census;
                reached[w] = c.ccCoArea;
                if (w == 1) totals.pairs += c.ccCoPairs, totals.hits += c.ccCoHits;
                if (w == 3) totals.blind += c.ccBoxMismatches;
                else expect(c.ccPreMismatches == 0 && c.ccBoxMismatches == 0, "a verify mode's count", seed, tick, w);
                expect(told[w].log == told[0].log, w == 1 ? "the rule" : w == 2 ? "the rule beside the pre-check" : "verify mode", seed, tick,
                       w == 2 ? told[2].pre * 10 + told[2].box : 0);
            }
            if (told[2].box != dNativeLogic::On) totals.reached += reached[1], totals.reachedBefore += reached[2];
            totals.ticks++;
            if (failures) return;
            // The actors walk on, the same in every telling.
            for (size_t i = 0; i < parts.size(); i++) {
                Part p = parts[i];
                p.at.x += on(real(-60.0f, 60.0f)), p.at.z += on(real(-60.0f, 60.0f));
                const bool kept = r.below(3) == 0, wakes = r.below(4) == 0;
                for (Telling& t : told) {
                    if (!kept) t.shape(int(i), p);
                    if (wakes) t.parts[i]->SetCoSPrm(p.prm);
                }
            }
        }
    }
};

// Two shapes on one axis whose edges stand on both sides of a whole number, at the farthest places
// where the original still finds a touch.
void hairs(Random& r, unsigned long long seed) {
    const f32 size = std::ldexp(1.0f + f32(r.below(1 << 20)) / f32(1 << 20), 4 + int(r.below(23)));
    const auto part = [&](f32 v) { return v * (0.01f + 0.99f * f32(r.below(1 << 20)) / f32(1 << 20)); };
    const f32 whole = std::floor(part(size) * (r.below(2) ? 1.0f : -1.0f));
    const f32 ra = part(size), rb = part(size);
    f32 a = whole - ra;
    while (a + ra >= whole) a = std::nextafter(a, -INFINITY);  // its edge just below the whole number
    f32 b = whole + rb;
    while (b - rb < whole) b = std::nextafter(b, INFINITY);  // and the other's on it or just above
    const unsigned axis = r.below(3), kinds = axis == 1 ? 3 : r.below(4);  // up and down only two spheres round
    const std::vector<Body> actors{{100, false}, {100, false}};
    std::vector<Part> parts;
    for (int i = 0; i < 2; i++) {
        Part p = {kinds >> i & 1 ? kSph : kCyl, cXyz(0, 0, 0), cXyz(0, 0, 0), i ? rb : ra, 100.0f, 0x75, i, false, false};
        (axis == 0 ? p.at.x : axis == 1 ? p.at.y : p.at.z) = i ? b : a;
        parts.push_back(p);
    }
    if (r.below(2)) std::swap(parts[0], parts[1]), parts[0].actor = 0, parts[1].actor = 1;
    Telling original(Telling::kOriginal, actors, parts, 1), console(Telling::kConsole, actors, parts, 1);
    console.pre = r.below(2), console.box = dNativeLogic::On;
    for (int step = 0; step < 6; step++) {
        for (Telling* t : {&original, &console}) {
            t->shape(0, parts[0]), t->shape(1, parts[1]);
            t->tick();
        }
        totals.hairs += original.parts[0]->GetObjCo().ChkHit() != 0;
        expect(original.log == console.log, "a touch by a hair", seed, axis, kinds);
        Part& far = parts[parts[0].radius == ra ? 1 : 0];
        f32& at = axis == 0 ? far.at.x : axis == 1 ? far.at.y : far.at.z;
        at = std::nextafter(at, INFINITY);
    }
}

// The length of a sphere's distance is the square times an estimate of its root's inverse. All
// mantissas, both parities of the exponent: it falls short of the true length by less than 2^-21.
void lengths() {
    double low = 0.0;
    for (u32 bits = 0x40000000u; bits < 0x41000000u; bits++) {
        f32 square;
        std::memcpy(&square, &bits, sizeof(square));
        const double length = double(square * ppc_rsqrte(square));
        low = std::min(low, length * length / double(square) - 1.0);  // twice the length's own error
    }
    expect(low > std::ldexp(-1.0, -20), "the estimated length", 0, static_cast<long long>(low * 1e12));
}
}  // namespace

int main(int argc, char** argv) {
    const unsigned long long rooms = argc > 1 ? std::strtoull(argv[1], nullptr, 10) : 200;
    lengths();
    for (unsigned long long seed = 1; seed <= rooms * 150 && !failures; seed++) {
        Random r(seed + 77777);
        hairs(r, seed);
    }
    for (unsigned long long seed = 1; seed <= rooms * 3 && !failures; seed++) Room(seed).play();
    // The boxes must do their work, the hair tests must touch, and verify mode must see old boxes.
    expect(totals.reached * 2 < totals.reachedBefore, "pairs passed over", 0, totals.reached, totals.reachedBefore);
    expect(totals.hairs > rooms * 20, "touches by a hair", 0, totals.hairs);
    expect(totals.blind > 0, "old boxes seen by verify mode", 0);
    std::printf("pushes: %llu rooms, %llu ticks, %llu pairs, %llu of %llu that passed the area test left to look at, %llu pushes, "
                "%llu touches by a hair, %llu old boxes seen by verify mode, %d differences\n",
                rooms * 3, totals.ticks, totals.pairs, totals.reached, totals.reachedBefore, totals.hits, totals.hairs, totals.blind, failures);
    return finish();
}
