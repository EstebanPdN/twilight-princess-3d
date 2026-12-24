// The native draw of a pane tree (J2DPane::walk) against the walk of the GX build (J2DPane::draw), which places
// every pane at every draw.
//
// Trees of panes that get the same random writes through every entry a game has, and through the ones only tests use:
// one tree drawn the shipped way, its twin with the whole walk, a third changing between them and the checked walk.
// After every draw the three must have drawn the same panes in the same order with the same matrix, colour alpha,
// clip, scissor and culling, and hold the same values in every pane, bit for bit. A second draw with nothing written in
// between must place the root alone. The checked walk must see a write that left no mark.
//
// Beside it CPaneMgr::getGlobalVtx, getGlobalVtxCenter and getBounds, which ask for the same places from below: the
// bits the original recursion gives, with one question a level.
// Runner and planted mistakes: Tools/3ds/test_pane_walk.py.
#include "JSystem/J2DGraph/J2DAnimation.h"
#include "JSystem/J2DGraph/J2DNative.h"
#include "JSystem/J2DGraph/J2DOrthoGraph.h"
#include "JSystem/J2DGraph/J2DPane.h"
#include "JSystem/J3DGraphBase/J3DTransform.h"
#include "JSystem/JKernel/JKRHeap.h"
#include "d/d_pane_class.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

namespace {
u8 cullNow = 0;
std::array<f32, 4> scissorNow{};

struct Random {
    std::uint64_t s;
    std::uint64_t next() {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        return s;
    }
    unsigned below(unsigned n) { return unsigned((next() >> 16) % n); }
    bool one(unsigned in) { return below(in) == 0; }
    // Mostly the round numbers the game writes: equal results from other inputs are what a shortcut misses.
    f32 place() { return one(3) ? (f32(below(1 << 20)) / f32(1 << 20) - 0.5f) * 700.0f : f32(int(below(9)) - 4) * 40.0f; }
    f32 scale() { return one(3) ? f32(below(1 << 20)) / f32(1 << 19) : f32(below(4)) * 0.5f; }
    f32 turn() { return one(3) ? f32(below(3600)) * 0.1f : 0.0f; }
    int base() { return one(2) ? int(below(9)) : 0; }
};

struct Draw {
    int pane;
    f32 x, y;
    Mtx port, global;
    JGeometry::TBox2<f32> bounds, clip;
    u32 alpha, cull;
    std::array<f32, 4> scissor;
};
std::vector<Draw>* drawLog = nullptr;

struct Turn : J2DAnmTransform {
    J3DTransformInfo info{};
    Turn() : J2DAnmTransform(1, nullptr, nullptr, nullptr) {}
    void getTransform(u16, J3DTransformInfo* out) const override { *out = info; }
};

struct TestPane : J2DPane {
    int id;
    int kind;                    // 1 clips itself as J2DWindow, 2 takes its alpha from a material, 3 a screen, 4 moves another
    u8 material = 255;
    TestPane* other = nullptr;   // what kind 4 moves in its draw
    TestPane(TestPane* parent, int id, int kind, const JGeometry::TBox2<f32>& box, int base) : J2DPane(parent, true, id, box), id(id), kind(kind) {
        // As a layout's pane is read (makePaneStream): its box starts left of and above its place.
        mBounds.set(box);
        mBasePosition = base;
        changeUseTrans(parent);
        J2DPane::calcMtx();
    }
    void calcMtx() override { kind == 3 ? makeMatrix(mTranslateX, mTranslateY) : J2DPane::calcMtx(); }
    void rewriteAlpha() override {
        if (kind == 2) mAlpha = material;
    }
    void drawSelf(f32 x, f32 y, Mtx* port) override {
        Draw d{id, x, y, {}, {}, mGlobalBounds, mClipRect, mColorAlpha, cullNow, scissorNow};
        MTXCopy(*port, d.port);
        MTXCopy(mGlobalMtx, d.global);
        drawLog->push_back(d);
        if (kind == 1) clip(JGeometry::TBox2<f32>(5.0f, 5.0f, getWidth() - 5.0f, getHeight() - 5.0f));
        if (kind == 4 && other != nullptr) other->add(1.0f, 0.0f);
    }
    TestPane* parent() { return static_cast<TestPane*>(getParentPane()); }
    bool isAbove(TestPane* pane) {
        for (; pane != nullptr; pane = pane->parent()) if (pane == this) return true;
        return false;
    }
};

constexpr unsigned most = 40;
struct Tree {
    // Zeroed first: a pane that is never placed keeps what its memory held.
    alignas(16) unsigned char memory[most][sizeof(TestPane)]{};
    std::array<TestPane*, most> panes{};
    std::vector<Draw> draws;
    Turn animation;
    TestPane* make(TestPane* parent, int id, int kind, const JGeometry::TBox2<f32>& box, int base) {
        return panes[id] = new (memory[id]) TestPane(parent, id, kind, box, base);
    }
    ~Tree() {
        for (auto*& pane : panes) if (pane != nullptr && pane->getFirstChild() == nullptr) drop(pane);
        for (bool again = true; again;) {
            again = false;
            for (auto*& pane : panes) if (pane != nullptr && pane->getFirstChild() == nullptr) again = true, drop(pane);
        }
    }
    void drop(TestPane*& pane) {
        const int id = pane->id;
        pane->~TestPane();
        std::memset(memory[id], 0, sizeof(memory[id]));
        for (auto* p : panes) if (p != nullptr && p->other == pane) p->other = nullptr;
        pane = nullptr;
    }
};

struct Graph : J2DOrthoGraph {
    Graph(f32 left, f32 width) : J2DOrthoGraph(0, 0, 640, 480, -1.0f, 1.0f) { setOrtho(left, 0, width, 448, -1.0f, 1.0f); }
};

unsigned long long drawsCompared = 0, panesCompared = 0, treesDrawn = 0;
[[noreturn]] void fail(const char* what, unsigned seed, unsigned step, int pane) {
    std::printf("FAIL %s: seed %u step %u pane %d\n", what, seed, step, pane);
    std::exit(1);
}

void compare(Tree& a, Tree& b, unsigned seed, unsigned step) {
    if (a.draws.size() != b.draws.size()) fail("another number of draws", seed, step, int(a.draws.size()) - int(b.draws.size()));
    for (std::size_t i = 0; i < a.draws.size(); ++i, ++drawsCompared)
        if (std::memcmp(&a.draws[i], &b.draws[i], sizeof(Draw))) fail("another draw", seed, step, b.draws[i].pane);
    for (unsigned id = 0; id < most; ++id) {
        TestPane *p = a.panes[id], *q = b.panes[id];
        if (p == nullptr) continue;
        ++panesCompared;
        const auto same = [&](const auto& x, const auto& y) { return std::memcmp(&x, &y, sizeof(x)) == 0; };
        if (!same(p->mGlobalBounds, q->mGlobalBounds)) fail("another box", seed, step, id);
        if (!same(p->mGlobalMtx, q->mGlobalMtx)) fail("another matrix", seed, step, id);
        if (!same(p->mClipRect, q->mClipRect)) fail("another clip", seed, step, id);
        if (p->mColorAlpha != q->mColorAlpha || p->mAlpha != q->mAlpha) fail("another alpha", seed, step, id);
        if (!same(p->mBounds, q->mBounds) || p->getTranslateX() != q->getTranslateX()) fail("the trees were not written alike", seed, step, id);
    }
}

// CPaneMgr::getBounds and getGlobalVtx as the original wrote them.
JGeometry::TBox2<f32> originalBounds(J2DPane* pane) {
    JGeometry::TBox2<f32> bounds(pane->getBounds());
    if (J2DPane* parent = pane->getParentPane()) {
        const f32 y = originalBounds(parent).i.y;
        bounds.addPos(JGeometry::TVec2<f32>(originalBounds(parent).i.x, y));
    }
    const f32 x = -pane->getTranslateX(), y = -pane->getTranslateY();
    bounds.addPos(JGeometry::TVec2<f32>(x, y));
    return bounds;
}
Vec originalVtx(J2DPane* pane, Mtx* out, u8 corner) {
    Mtx m;
    if (J2DPane* parent = pane->getParentPane()) {
        originalVtx(parent, out, corner);
        MTXCopy(*out, m);
        MTXConcat(m, *pane->getMtx(), *out);
    } else {
        pane->calcMtx();
        MTXCopy(*pane->getMtx(), *out);
    }
    if (corner >= 4) return {0.0f, 0.0f, 0.0f};
    const JGeometry::TBox2<f32> bounds = originalBounds(pane);
    const f32 x = (corner & 1) ? bounds.f.x : bounds.i.x, y = (corner & 2) ? bounds.f.y : bounds.i.y;
    const MtxP mp = *out;
    Vec v;
    v.x = mp[0][3] + (x * mp[0][0] + (y * mp[0][1]));
    v.y = mp[1][3] + (x * mp[1][0] + (y * mp[1][1]));
    v.z = mp[2][3] + (x * mp[2][0] + (y * mp[2][1]));
    return v;
}
unsigned long long cornersCompared = 0;
// Asked by the game's code in two trees and by the original's in the third: the question builds the root's matrix, so
// the next draw compares what it leaves behind.
void corners(std::vector<Tree*>& trees, Random& r, unsigned seed, unsigned step) {
    const int id = int(r.below(most));
    if (trees[0]->panes[id] == nullptr) return;
    alignas(CPaneMgr) unsigned char memory[sizeof(CPaneMgr)]{};
    CPaneMgr& manager = reinterpret_cast<CPaneMgr&>(memory);  // none of its members is read
    const u8 corner = u8(r.below(5));
    struct Answer {
        Mtx matrix;
        Vec vertex, centre;
        JGeometry::TBox2<f32> box;
    } answer[3];
    for (unsigned n = 0; n < 3; ++n) {
        J2DPane* const pane = trees[n]->panes[id];
        Answer& a = answer[n];
        if (n != 1) {
            a.vertex = manager.getGlobalVtx(pane, &a.matrix, corner, false, 0);
            a.centre = manager.getGlobalVtxCenter(pane, false, 0);
            a.box = *manager.getBounds(pane);
            continue;
        }
        Mtx m;
        a.vertex = originalVtx(pane, &a.matrix, corner);
        const Vec v = originalVtx(pane, &m, 0), w = originalVtx(pane, &m, 3);
        a.centre = {(v.x + w.x) * 0.5f, (v.y + w.y) * 0.5f, (v.z + w.z) * 0.5f};
        a.box = originalBounds(pane);
    }
    for (unsigned n : {0u, 2u}) if (std::memcmp(&answer[n], &answer[1], sizeof(Answer))) fail("another corner over the screen", seed, step, id);
    cornersCompared += 2;
}

int freeId(const Tree& tree) { return int(std::find(tree.panes.begin(), tree.panes.end(), nullptr) - tree.panes.begin()); }

// One write, the same into every tree.
template <class Write> void each(std::vector<Tree*>& trees, int id, Write write) {
    for (Tree* tree : trees) write(*tree->panes[id], *tree);
}

void change(std::vector<Tree*>& trees, Random& r) {
    Tree& first = *trees[0];
    int id;
    do id = int(r.below(most)); while (first.panes[id] == nullptr);
    const f32 a = r.place(), b = r.place(), c = r.scale(), d = r.scale(), e = r.turn();
    const JGeometry::TBox2<f32> box(a, b, a + r.place() + 100.0f, b + r.place() + 100.0f);  // some are upside down
    switch (r.below(27)) {
    case 0: each(trees, id, [&](TestPane& p, Tree&) { p.translate(a, b); }); break;
    case 1: each(trees, id, [&](TestPane& p, Tree&) { p.scale(c, d); }); break;
    case 2: each(trees, id, [&](TestPane& p, Tree&) { p.rotate(e); }); break;
    case 3: {
        const J2DRotateAxis axis = J2DRotateAxis('x' + r.below(3));
        each(trees, id, [&](TestPane& p, Tree&) { p.rotate(a, b, axis, e); });
        break;
    }
    case 4: each(trees, id, [&](TestPane& p, Tree&) { p.rotateY(e); }); break;
    case 5: {
        const J2DBasePosition base = J2DBasePosition(r.below(5));
        each(trees, id, [&](TestPane& p, Tree&) { p.setBasePosition(base); });
        break;
    }
    case 6: each(trees, id, [&](TestPane& p, Tree&) { p.place(box); }); break;
    case 7: each(trees, id, [&](TestPane& p, Tree&) { p.move(a, b); }); break;
    case 8: each(trees, id, [&](TestPane& p, Tree&) { p.resize(a + 100.0f, b + 100.0f); }); break;
    case 9: each(trees, id, [&](TestPane& p, Tree&) { p.add(a, b); }); break;
    case 10: {
        Mtx m;
        for (auto& row : m) for (auto& v : row) v = r.scale();
        each(trees, id, [&](TestPane& p, Tree&) { p.setMtx(m); });
        break;
    }
    case 11: each(trees, id, [&](TestPane& p, Tree&) { p.makeMatrix(a, b, c, d); }); break;  // the panes' own draw(x, y, ...)
    case 12:
        each(trees, id, [&](TestPane& p, Tree&) {  // file select, name entry
            MtxP m = p.getGlbMtx();
            m[0][3] += a;
            m[1][1] *= c;
        });
        break;
    case 13:
        // Given the matrix of the next walk by hand (J2DPictureEx::drawRunQuad).
        if (id != 0) each(trees, id, [&](TestPane& p, Tree&) {
            p.scale(c, d);
            p.settleMtx();
            MTXConcat(p.parent()->mGlobalMtx, p.mPositionMtx, p.getGlbMtx());
        });
        break;
    case 14: case 15: {
        int above;
        do above = int(r.below(most)); while (first.panes[above] == nullptr);
        if (id == 0 || first.panes[id]->isAbove(first.panes[above])) break;
        const bool insert = r.one(2);
        each(trees, id, [&](TestPane& p, Tree& t) { insert ? t.panes[above]->insertChild(nullptr, &p) : t.panes[above]->appendChild(&p); });
        break;
    }
    case 16: {
        if (std::count(first.panes.begin(), first.panes.end(), nullptr) == 0) break;
        const int made = freeId(first);
        const int kind = int(r.below(5)), base = r.base();
        const int other = int(r.below(most));
        each(trees, id, [&](TestPane& p, Tree& t) { t.make(&p, made, kind, box, base)->other = kind == 4 ? t.panes[other] : nullptr; });
        break;
    }
    case 17:
        if (id != 0 && first.panes[id]->getFirstChild() == nullptr) for (Tree* tree : trees) tree->drop(tree->panes[id]);
        break;
    case 18: each(trees, id, [&](TestPane& p, Tree&) { p.hide(); }); break;
    case 19: case 20: each(trees, id, [&](TestPane& p, Tree&) { p.show(); }); break;
    case 21: {
        const u8 alpha = u8(r.next());
        each(trees, id, [&](TestPane& p, Tree&) { p.setAlpha(alpha), p.material = u8(alpha + 7), p.mCullMode = alpha & 3; });
        break;
    }
    case 22: {
        const bool influenced = r.one(2);
        each(trees, id, [&](TestPane& p, Tree&) { p.setInfluencedAlpha(influenced, false); });
        break;
    }
    case 23: {
        J3DTransformInfo info{};
        info.mScale.x = c, info.mScale.z = d, info.mRotation.y = s16(r.one(2) ? r.next() : 0), info.mTranslate.x = a, info.mTranslate.z = b;
        each(trees, id, [&](TestPane& p, Tree& t) {
            t.animation.info = info;
            p.field_0x4 = 0;
            p.setAnimation(static_cast<J2DAnmTransform*>(&t.animation));
            p.J2DPane::animationTransform();
            p.clearAnmTransform();
        });
        break;
    }
    case 24: each(trees, id, [&](TestPane& p, Tree&) { p.calcMtx(); }); break;
    case 25: each(trees, id, [&](TestPane& p, Tree&) { p.getMtx(); }); break;  // only read
    case 26: {
        // A screen of its own, drawn, then hung below a pane.
        if (std::count(first.panes.begin(), first.panes.end(), nullptr) < 2) break;
        const int top = freeId(first), kind = int(r.below(4)), base = r.base();
        const bool insert = r.one(2);
        for (Tree* tree : trees) tree->make(nullptr, top, kind, box, base);
        const int under = freeId(first);
        for (std::size_t n = 0; n < trees.size(); ++n) {
            Tree& t = *trees[n];
            t.make(t.panes[top], under, 0, JGeometry::TBox2<f32>(a, b, a + 40.0f, b + 40.0f), base);
            Graph graph(0, 608);
            drawLog = &t.draws;
            j2dnative::setPaneWalk(n);
            t.panes[top]->J2DPane::draw(a, 0, &graph, false, true);
            insert ? t.panes[id]->insertChild(nullptr, t.panes[top]) : t.panes[id]->appendChild(t.panes[top]);
        }
        break;
    }
    }
}

// The root drawn once in every tree. Tree 0 as shipped, tree 1 the whole walk, tree 2 whichever.
void draw(std::vector<Tree*>& trees, Random& r, unsigned seed, unsigned step, unsigned (&shipped)[5]) {
    const f32 x = r.one(4) ? r.place() : 0.0f, y = r.one(4) ? r.place() : 0.0f, width = r.one(4) ? 760.0f : 608.0f, left = r.one(8) ? -20.0f : 0.0f;
    const bool clips = r.one(3), shown = !r.one(12), flat = r.one(12);
    const unsigned way = r.below(3);
    int from = 0;
    if (r.one(8)) do from = int(r.below(most)); while (trees[0]->panes[from] == nullptr);
    u8 cull[3];
    std::array<f32, 4> scissor[3];
    for (unsigned n = 0; n < 3; ++n) {
        Graph graph(left, width);
        J2DGrafContext plain(0, 0, 640, 480);
        graph.scissor(10, 20, 600, 400);
        drawLog = &trees[n]->draws;
        drawLog->clear();
        cullNow = 9;
        scissorNow = {1, 2, 3, 4};
        unsigned counts[5];
        j2dnative::takePaneWalk(counts);
        j2dnative::setPaneWalk(n == 0 ? 0 : n == 1 ? 1 : way);
        trees[n]->panes[from]->J2DPane::draw(x, y, flat ? &plain : &graph, clips, shown);
        j2dnative::takePaneWalk(counts);
        if (counts[4] != 0) fail("the checked walk found a pane that was not placed again", seed, step, from);
        if (n == 0) std::memcpy(shipped, counts, sizeof(counts));
        cull[n] = cullNow, scissor[n] = scissorNow;
    }
    if (cull[0] != cull[1] || cull[2] != cull[1] || scissor[0] != scissor[1] || scissor[2] != scissor[1]) fail("another state left behind", seed, step, from);
    ++treesDrawn;
    compare(*trees[0], *trees[1], seed, step);
    compare(*trees[2], *trees[1], seed, step);
}

unsigned long long stillVisited = 0, stillPlaced = 0, stillDrawn = 0, stillPanes = 0, stillDraws = 0;
void runTree(unsigned seed) {
    Random r{seed * 0x9e3779b97f4a7c15ull + 7};
    auto owned = std::make_unique<std::array<Tree, 3>>();
    std::vector<Tree*> trees{&(*owned)[0], &(*owned)[1], &(*owned)[2]};
    const int rootBase = r.base();
    for (Tree* tree : trees) tree->make(nullptr, 0, 3, JGeometry::TBox2<f32>(0, 0, 608, 448), rootBase);
    for (int id = 1; id < 24; ++id) {
        const int above = int(r.below(id)), kind = int(r.below(5)), other = int(r.below(id)), base = r.base();
        const f32 a = r.place(), b = r.place(), c = r.place() + 160.0f, d = r.place() + 160.0f;
        for (Tree* tree : trees) tree->make(tree->panes[above], id, kind, JGeometry::TBox2<f32>(a, b, a + c, b + d), base)->other = kind == 4 ? tree->panes[other] : nullptr;
    }
    unsigned counts[5];
    for (unsigned step = 0; step < 60; ++step) {
        for (unsigned n = r.one(4) ? 0 : r.below(6); n != 0; --n) change(trees, r);
        if (r.one(3)) corners(trees, r, seed, step);
        draw(trees, r, seed, step, counts);
    }
    // Nothing written: only the root is placed, and of the panes only those shown are visited.
    for (Tree* tree : trees) for (TestPane* pane : tree->panes) if (pane != nullptr) {
        pane->kind = pane->kind == 4 ? 0 : pane->kind;
        pane->place(JGeometry::TBox2<f32>(0, 0, 50, 50));
        if (pane->id == 0) pane->show();
    }
    for (unsigned again = 0; again < 3; ++again) {
        for (Tree* tree : trees) {
            Graph graph(0, 608);
            drawLog = &tree->draws;
            drawLog->clear();
            j2dnative::takePaneWalk(counts);
            j2dnative::setPaneWalk(tree == trees[1] ? 1 : 0);
            tree->panes[0]->J2DPane::draw(0, 0, &graph, false, true);
            j2dnative::takePaneWalk(counts);
            if (tree == trees[0] && again != 0) {
                if (counts[1] != 1 || counts[0] != counts[2]) fail("a still tree was placed again", seed, again, int(counts[1]));
                stillVisited += counts[0], stillPlaced += counts[1], stillDrawn += counts[2], ++stillDraws;
                for (TestPane* pane : tree->panes) stillPanes += pane != nullptr;
            }
        }
        compare(*trees[0], *trees[1], seed, 1000 + again);
        compare(*trees[2], *trees[1], seed, 1000 + again);
    }
    // A write past every setter: the checked walk (the console's verify) reports it.
    TestPane& last = *trees[0]->panes[0];
    if (last.getFirstChildPane() != nullptr) {
        last.getFirstChildPane()->mTranslateX += 1.0f;
        Graph graph(0, 608);
        drawLog = &trees[0]->draws;
        j2dnative::setPaneWalk(2);
        last.J2DPane::draw(0, 0, &graph, false, true);
        j2dnative::takePaneWalk(counts);
        if (counts[4] == 0) fail("the checked walk missed a write without a mark", seed, 0, 0);
    }
}
}  // namespace

// What the pane and its contexts call.
void j2dnative::noteCull(u8 cull) { cullNow = cull; }
void j2dnative::setScissor(f32 x, f32 y, f32 width, f32 height) { scissorNow = {x, y, width, height}; }
void j2dnative::setPosition(const f32 (*)[4]) {}
void j2dnative::setViewport(f32, f32, f32, f32) {}
void j2dnative::setProjection(const f32 (*)[4]) {}
namespace dusk::pica::game { void notifyCameraChange() {} }
extern "C" void OSReport(const char*, ...) {}
void operator delete(void*, JKRHeapToken) noexcept { std::abort(); }  // only panes without children are taken away

int main(int argc, char** argv) {
    const unsigned seeds = argc > 1 ? unsigned(std::atoi(argv[1])) : 400;
    for (unsigned seed = 1; seed <= seeds; ++seed) runTree(seed);
    std::printf("%llu draws of a tree, %llu panes drawn and %llu panes compared: all equal to the whole walk; still trees of %.1f panes: %.1f visited, "
                "%.1f drawn, %.1f placed; %llu corners over the screen as the original gives them\n",
                treesDrawn, drawsCompared, panesCompared, double(stillPanes) / double(stillDraws), double(stillVisited) / double(stillDraws),
                double(stillDrawn) / double(stillDraws), double(stillPlaced) / double(stillDraws), cornersCompared);
}
