// The kept draws of picture panes (j2dnative::repeatPicture, I-HUD-19) against the same panes drawn anew.
//
// Real: J2DPictureEx, J2DNative, the material's blocks, JUTTexture and JUTPalette. Below them a renderer with room for a
// few looks and images. It gives the place of whatever this picture did not ask for to the next one without a word, and
// works out what a record shows from what its handles mean when the queue empties. So a byte that is not compared, a
// look or an image that is not asked for and a handle that went stale all end as another picture.
//
// Every bit of everything a draw reads is turned over by itself, for every size of TEV block, and every pointer is given
// another target. After that, and after it is taken back, the shipped way must draw what the control (way 1) draws and
// leave the same culling, position, counters and caches; the checked way (2, the console's verify) must find nothing.
// Then whole pictures of more panes than places, with what a game does to them between two draws, and pictures in which
// nothing changes: those must be sent again.
// Runner and planted mistakes: Tools/3ds/test_kept_panes.py.
#include "JSystem/J2DGraph/J2DAnimation.h"
#include "JSystem/J2DGraph/J2DMatBlock.h"
#include "JSystem/J2DGraph/J2DMaterial.h"
#include "JSystem/J2DGraph/J2DNative.h"
#include "JSystem/J2DGraph/J2DPictureEx.h"
#include "JSystem/J2DGraph/J2DScreen.h"
#include "JSystem/JKernel/JKRHeap.h"
#include "JSystem/JSupport/JSUMemoryStream.h"
#include "JSystem/JUtility/JUTPalette.h"
#include "JSystem/JUtility/JUTTexture.h"
#include "../native/flat_programs.hpp"
#include "../native/game_draw_api.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <span>
#include <type_traits>
#include <vector>

namespace {
namespace pica = dusk::pica;
using u64_ = std::uint64_t;

struct Random {
    u64_ s;
    u64_ next() {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        return s;
    }
    unsigned below(unsigned n) { return unsigned((next() >> 16) % n); }
    bool one(unsigned in) { return below(in) == 0; }
    u8 byte() { return u8(next() >> 24); }
    u32 word() { return u32(next() >> 24); }
    // Mostly the round numbers of a layout; some under the smallest number the GPU holds (settleFlat).
    f32 place() { return one(12) ? 1e-25f : one(3) ? (f32(below(1 << 20)) / f32(1 << 20) - 0.5f) * 700.0f : f32(int(below(9)) - 4) * 40.0f; }
    f32 scale() { return one(3) ? f32(below(1 << 20)) / f32(1 << 19) : f32(1 + below(3)) * 0.5f; }
};

u64_ mixBytes(u64_ h, const void* bytes, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) h = (h ^ static_cast<const u8*>(bytes)[i]) * 1099511628211ull;
    return h ^ h >> 29;
}
template <class... T> u64_ mix(u64_ h, const T&... value) {
    static_assert((... && (std::has_unique_object_representations_v<T> || std::is_same_v<std::remove_all_extents_t<T>, f32>)));
    ((h = mixBytes(h, &value, sizeof(value))), ...);
    return h;
}

// ---- the renderer -------------------------------------------------------------------------------------------------
struct Look { bool live; u32 fill; u64_ used, what; };
struct Picture { bool live; u32 handle; const void *header, *table; u64_ used, what; };
struct Record {
    u64_ plain;  // all of it but the handles
    u32 material;
    std::array<u32, 3> textures;
    u64_ shows;
};
constexpr u32 copyHandle = 0xffff;  // of the copy of the picture, at every size
unsigned pictureNow = 1;
const void* frameCopy = nullptr;
u64_ copyShows() { return mix(77, pictureNow); }

struct Renderer {
    std::vector<Look> looks;
    std::vector<Picture> images;
    u32 fills = 0, handles = 0;
    unsigned answered = 0, waits = 0;
    u64_ clock = 0, looksBegun = 0, imagesBegun = 0;  // asked for since then: in use
    std::vector<Record> records;
    std::size_t shown = 0;
    bool open = true;
    Renderer(unsigned looks, unsigned images) : looks(looks), images(images) {}

    // What the queued records show, with the handles as they are now.
    void drain() {
        for (; shown < records.size(); ++shown) {
            Record& r = records[shown];
            r.shows = mix(r.plain, looks[r.material - 1].what);
            for (u32 handle : r.textures) {
                const auto image = std::find_if(images.begin(), images.end(), [&](const Picture& p) { return p.live && p.handle == handle; });
                r.shows = mix(r.shows, handle == 0 ? u64_(0) : handle == copyHandle ? copyShows() : image != images.end() ? image->what : ~u64_(0));
            }
        }
    }
    void begin() { records.clear(), shown = 0, looksBegun = imagesBegun = clock; }
    // A free place, or the one unused for the longest: only one of this picture has the queue drawn first.
    template <class Pool> auto& place(Pool& pool, u64_& begun) {
        auto* oldest = &pool[0];
        for (auto& p : pool) if (!p.live || (oldest->live && p.used < oldest->used)) oldest = &p;
        clear(*oldest, begun);
        return *oldest;
    }
    template <class T> void clear(T& place, u64_& begun) {
        if (place.live && place.used > begun) {
            ++waits, drain();
            if (&begun == &looksBegun) begun = clock;  // compileNative; the images of a draw half asked for stay in use
        }
        place = {};
    }
    // The caches in the order of their last use: the same after the kept draw as after the new one.
    u64_ caches() const {
        u64_ h = 5;
        const auto order = [&](const auto& pool) {
            for (const auto& p : pool) h = mix(h, p.live, p.what, std::count_if(pool.begin(), pool.end(), [&](const auto& q) { return q.used < p.used; }));
        };
        order(looks), order(images);
        return h;
    }
} * renderer = nullptr;

// ---- the panes ----------------------------------------------------------------------------------------------------
struct Bti {
    alignas(32) ResTIMG header;
    u8 texels[32];
};
using Table = std::array<u8, 32>;
// Images and palettes several panes show, as in an archive.
struct Archive {
    std::array<Bti, 6> images{};
    alignas(32) std::array<Table, 3> tables{};
    explicit Archive(Random& r) {
        for (Bti& image : images) {
            static const struct { u8 format, width, height; } shapes[] = {{1, 8, 4}, {3, 4, 4}, {5, 4, 4}, {0, 8, 8}};
            const auto& shape = shapes[r.below(4)];
            image.header.format = shape.format;
            image.header.width = shape.width;
            image.header.height = shape.height;
            image.header.imageOffset = s32(offsetof(Bti, texels));
            image.header.mipmapCount = 1;
            for (u8& texel : image.texels) texel = r.byte();
        }
        for (Table& table : tables) for (u8& entry : table) entry = r.byte();
    }
};

// An object in zeroed memory that is never taken down.
template <class T> struct Raw {
    alignas(16) unsigned char bytes[sizeof(T)];
    template <class... A> T& make(A&&... a) {
        std::memset(bytes, 0, sizeof(bytes));
        return *::new (static_cast<void*>(bytes)) T(std::forward<A>(a)...);
    }
    T& operator*() { return *std::launder(reinterpret_cast<T*>(bytes)); }
    T* operator->() { return &**this; }
};

constexpr unsigned units = 3;
struct Material {
    Raw<J2DMaterial> material;
    Raw<J2DTevBlock16> tev;  // the largest
    Raw<J2DIndBlockFull> indirect;
    std::array<Raw<J2DTexMtx>, units> matrices;
    std::array<Raw<JUTTexture>, units> textures;
    std::array<Raw<JUTPalette>, 2> palettes;

    // plain: a look that must be kept while nothing changes.
    void make(Random& r, Archive& archive, unsigned stages, bool plain) {
        for (auto& palette : palettes) {
            std::memset(palette.bytes, 0, sizeof(palette.bytes));
            palette->mColorTable = reinterpret_cast<ResTLUT*>(archive.tables[r.below(3)].data());
            palette->mNumColors = 16;
            palette->mFormat = 2;
        }
        for (auto& texture : textures) {
            std::memset(texture.bytes, 0, sizeof(texture.bytes));
            texture->mTexInfo = &archive.images[r.below(6)].header;
            texture->mWrapS = r.below(3), texture->mWrapT = r.below(3), texture->mMagFilter = r.below(2);
            const unsigned kind = r.below(3);
            texture->mPalette = kind == 0 ? nullptr : &*palettes[0];
            texture->mEmbPalette = kind == 1 ? &*palettes[0] : nullptr;  // its own: not handed over
        }
        for (auto& matrix : matrices) {
            matrix.make();
            for (auto& row : matrix->mTexMtx) for (f32& v : row) v = r.one(3) ? r.scale() : 0.0f;
            matrix->mTexMtx[0][0] = matrix->mTexMtx[1][1] = 1.0f;
            matrix->mTexMtx[2][3] = 0.5f;  // a perspective divide for those that have one
        }
        J2DTevBlock& t = makeTev(stages);
        const unsigned used = stages == 1 ? 1 : 1 + r.below(stages), maps = 1 + r.below(std::min(stages, units));
        t.setTevStageNum(u8(used));
        for (unsigned i = 0; i < 4; ++i) {
            GXColorS10 color;
            color.r = s16(r.below(2048)) - 1024, color.g = r.byte(), color.b = r.byte(), color.a = r.byte();
            t.setTevColor(i, color);
            t.setTevKColor(i, JUtility::TColor(r.word()));
        }
        for (unsigned i = 0; i < stages; ++i) {
            J2DTevStage stage;
            stage.setColorABCD(r.below(16), r.below(16), r.below(16), r.below(16));
            stage.setAlphaABCD(r.below(8), r.below(8), r.below(8), r.below(8));
            stage.setTevColorOp(r.below(2), r.below(3), r.below(4), r.below(2), r.below(4));
            stage.setTevAlphaOp(r.below(2), r.below(3), r.below(4), r.below(2), r.below(4));
            t.setTevStage(i, stage);
            const u8 map = u8(i < maps ? i : r.one(3) ? 0xff : r.below(maps));
            J2DTevOrderInfo order;
            order.mTexCoord = map, order.mTexMap = map, order.mColor = r.one(3) ? 0xff : 4, order.field_0x3 = 0;
            t.setTevOrder(i, J2DTevOrder(order));
            t.setTevKColorSel(i, r.below(32));
            t.setTevKAlphaSel(i, r.below(32));
            t.setIndTevStage(i, J2DIndTevStage());
        }
        for (unsigned i = 0; i < std::min(stages, units); ++i) t.setTexture(i, &*textures[i]);
        std::memset(indirect.bytes, 0, sizeof(indirect.bytes));
        J2DIndBlockFull& bump = indirect.make();
        bump.setIndTexStageNum(1);
        bump.mIndTexOrder[0].mInfo.mTexCoordID = bump.mIndTexOrder[0].mInfo.mTexMapID = 0;
        for (auto& m : bump.mIndTexMtx) for (int row = 0; row < 2; ++row) for (int c = 0; c < 3; ++c) m.mIndTexMtxInfo.mMtx[row][c] = r.scale() * 0.4f;
        J2DMaterial& m = material.make();
        m.mTevBlock = &t;
        m.mIndBlock = &bump;
        m.mIndex = u16(r.below(9));
        m.mVisible = true;
        m.mMaterialAlphaCalc = u8(r.below(2));
        m.mColorBlock.mMatColor[0] = JUtility::TColor(r.word());
        m.mColorBlock.mMatColor[1] = JUtility::TColor(r.word());
        m.mColorBlock.mColorChanNum = plain || !r.one(4) ? 1 : 0;
        for (auto& channel : m.mColorBlock.mColorChan) std::memset(static_cast<void*>(&channel), r.below(2), sizeof(channel));
        m.mColorBlock.mCullMode = u8(plain ? 0 : r.below(3));
        m.mTexGenBlock.mTexGenNum = maps;
        for (unsigned i = 0; i < units; ++i) {
            m.mTexGenBlock.mTexMtx[i] = &*matrices[i];
            J2DTexCoordInfo coord{};
            coord.mTexGenType = u8(r.below(2)), coord.mTexGenSrc = r.one(4) ? 0 : 4, coord.mTexGenMtx = u8(r.one(3) ? 60 : 30 + 3 * i);
            m.mTexGenBlock.mTexGenCoord[i] = J2DTexCoord(coord);
        }
        auto& blend = m.mPEBlock.mBlend.mBlendInfo;
        blend.mType = 1, blend.mSrcFactor = 4, blend.mDstFactor = 5, blend.mOp = 3;
        m.mPEBlock.mAlphaComp.mAlphaCmp = u16(4 << 5 | 1 << 3 | 4);  // greater, or, greater
        if (!plain && r.one(4)) warp(true);
    }
    J2DTevBlock& makeTev(unsigned stages) {
        std::memset(tev.bytes, 0, sizeof(tev.bytes));
        void* const at = tev.bytes;
        switch (stages) {
        case 1: return *::new (at) J2DTevBlock1();
        case 2: return *::new (at) J2DTevBlock2();
        case 4: return *::new (at) J2DTevBlock4();
        case 8: return *::new (at) J2DTevBlock8();
        default: return *::new (at) J2DTevBlock16();
        }
    }
    // Its first stage moved by an image at every corner (j2dnative warpOf): matrix 0, eight bits.
    void warp(bool on) { material->mTevBlock->getIndTevStage(0)->mFlags = on ? 1u << 16 : 0u; }
};

struct Pane {
    Raw<J2DPictureEx> pane;
    Material own, other;  // `other`: what its pointers can point at instead
    alignas(16) Mtx context;

    void make(Random& r, Archive& archive, unsigned stages, bool plain) {
        own.make(r, archive, stages, plain);
        other.make(r, archive, stages, plain);
        makePane(r);
        for (auto& row : context) for (f32& v : row) v = 0.0f;
        context[0][0] = context[1][1] = context[2][2] = 1.0f, context[0][3] = -4.0f;
    }
    // As a layout makes it, in memory that held something else.
    void makePane(Random& r) {
        constexpr unsigned info = 0x48, bytes = 8 + info + sizeof(J2DScrnBlockPictureParameter);
        alignas(16) std::array<u8, bytes> block{};
        block[7] = bytes, block[8 + 7] = info;
        JSUMemoryInputStream stream(block.data(), bytes);
        std::memset(pane.bytes, 0xcd, sizeof(pane.bytes));
        J2DPictureEx& p = *::new (static_cast<void*>(pane.bytes)) J2DPictureEx(nullptr, &stream, 0, &*own.material);
        p.mColorAlpha = r.one(2) ? 255 : 1 + r.below(255);
        p.mIsInfluencedAlpha = r.one(2);
        for (auto& color : p.mCornerColor) color = JUtility::TColor(r.word());
        for (auto& row : p.mGlobalMtx) for (f32& v : row) v = 0.0f;
        p.mGlobalMtx[0][0] = r.scale(), p.mGlobalMtx[1][1] = r.scale(), p.mGlobalMtx[2][2] = 1.0f;
        p.mGlobalMtx[0][3] = r.place(), p.mGlobalMtx[1][3] = r.place(), p.mGlobalMtx[2][3] = r.place();
        p.mBounds.i.x = r.place(), p.mBounds.i.y = r.place(), p.mBounds.f.x = r.place() + 90.0f, p.mBounds.f.y = r.place() + 90.0f;
        for (auto& uv : p.field_0x10a) uv.x = s16(r.below(3) * 128), uv.y = s16(r.below(3) * 128);
    }
};

// ---- one draw -----------------------------------------------------------------------------------------------------
struct Outcome {
    u64_ shows = 3, left = 0;
    std::vector<u32> counted;
    bool operator==(const Outcome&) const = default;
};
struct Port {
    std::array<f32, 4> viewport{0, 0, 608, 448}, scissor{10, 20, 600, 400};
    Mtx44 projection{{0.003f, 0, 0, -1}, {0, -0.004f, 0, 1}, {0, 0, -0.5f, -0.5f}, {0, 0, 0, 1}};
    void set() const {
        j2dnative::setViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        j2dnative::setScissor(scissor[0], scissor[1], scissor[2], scissor[3]);
        j2dnative::setProjection(projection);
    }
};
struct Counters {
    j2dnative::Statistics before = j2dnative::statistics();
    std::vector<u32> since() const {
        std::vector<u32> a(sizeof(before) / 4), b(a);  // counters of one size
        std::memcpy(a.data(), &before, sizeof(before)), std::memcpy(b.data(), &j2dnative::statistics(), sizeof(before));
        for (std::size_t i = 0; i < a.size(); ++i) b[i] -= a[i];
        return b;
    }
};
const Mtx nowhere{};
u64_ leftBehind() {
    Mtx position;
    std::memcpy(position, j2dnative::position(), sizeof(position));
    return mix(9, j2dnative::cull(), position);
}
unsigned different() {
    unsigned totals[3];
    j2dnative::keptPictures(totals);
    return totals[2];
}
unsigned sentAgain() {
    unsigned totals[3];
    j2dnative::keptPictures(totals);
    return totals[0];
}

Outcome draw(Renderer& r, Pane& pane, unsigned way) {
    renderer = &r;
    r.begin();
    j2dnative::setKeptPictures(way);
    j2dnative::noteCull(9), j2dnative::setPosition(nowhere);
    const Counters counters;
    pane.pane->drawSelf(1.0f, 2.0f, &pane.context);
    r.drain();
    Outcome o;
    for (const Record& record : r.records) o.shows = mix(o.shows, record.shows);
    o.left = mix(leftBehind(), r.caches());
    o.counted = counters.since();
    return o;
}

unsigned long long wrongDraws = 0, wrongChecks = 0, draws = 0;
std::string firstWrong;
void wrong(unsigned long long& count, const char* what, const std::string& where) {
    if (firstWrong.empty()) firstWrong = std::string(what) + ": " + where;
    ++count;
}

// ---- 1. one change at a time --------------------------------------------------------------------------------------
struct Bench {
    Archive archive;
    Pane pane;
    Renderer renderer;
    Port port;
    unsigned stages;
    Outcome base;
    unsigned long long shown = 0, tried = 0;  // changes the control draws differently

    Bench(Random& r, unsigned stages, bool plain) : archive(r), renderer(4, 5), stages(stages) {
        std::memset(static_cast<void*>(&pane), 0, sizeof(pane));
        pane.make(r, archive, stages, plain);
    }
    // The control from the same caches: they are given back as they were.
    Outcome control() {
        Renderer copy = renderer;
        return draw(copy, pane, 1);
    }
    void same(const Outcome& a, const Outcome& b, const char* what, const std::string& where) {
        ++draws;
        if (!(a == b)) wrong(wrongDraws, what, where);
    }
    template <class Change, class Undo> void probe(const std::string& where, Change change, Undo undo) {
        port.set();
        change(), port.set(), ++pictureNow;
        const Outcome anew = control();
        same(draw(renderer, pane, 0), anew, "after the change", where);
        same(draw(renderer, pane, 0), control(), "drawn once more", where);
        ++tried, shown += anew.shows != base.shows;
        undo(), port.set(), ++pictureNow;
        same(draw(renderer, pane, 0), control(), "taken back", where);
        // The checked way, from the draw kept before the change; then the shipped one on what that left.
        change(), port.set(), ++pictureNow;
        const unsigned found = different();
        same(draw(renderer, pane, 2), control(), "checked", where);
        if (different() != found) wrong(wrongChecks, "the check found another draw", where);
        same(draw(renderer, pane, 0), control(), "after the checked one", where);
        undo(), port.set(), ++pictureNow;
        same(draw(renderer, pane, 0), control(), "taken back again", where);
    }
    // Every bit of a block but those of `spared`: pointers that are followed, and the other bits of a bool.
    struct Spared { const void* at; std::size_t bytes; u8 bits; };
    template <std::size_t N> void bits(const char* name, void* block, std::size_t bytes, const Spared (&spared)[N]) {
        u8* const at = static_cast<u8*>(block);
        const unsigned long long before = shown;
        for (std::size_t i = 0; i < bytes; ++i) {
            u8 allowed = 0xff;
            for (const Spared& s : spared) if (std::uintptr_t(&at[i]) - std::uintptr_t(s.at) < s.bytes) allowed = s.bits;
            for (unsigned bit = 0; bit < 8; ++bit) {
                if (!(allowed >> bit & 1)) continue;
                const auto turn = [&] { at[i] ^= u8(1u << bit); };
                probe(std::string(name) + "+" + std::to_string(i) + " bit " + std::to_string(bit) + " of " + std::to_string(stages) + " stages", turn, turn);
            }
        }
        report(name, before);
    }
    void report(const char* name, unsigned long long before) { regions.push_back({name, shown - before}); }
    struct Region { std::string name; unsigned long long shown; };
    std::vector<Region> regions;
    template <class T> void exchange(const char* name, T*& pointer, std::initializer_list<std::type_identity_t<T>*> others) {
        T* const mine = pointer;
        const unsigned long long before = shown;
        for (T* target : others) probe(std::string(name) + " of " + std::to_string(stages) + " stages", [&] { pointer = target; }, [&] { pointer = mine; });
        report(name, before);
    }

    void run() {
        J2DPictureEx& p = *pane.pane;
        J2DMaterial& m = *pane.own.material;
        port.set();
        draw(renderer, pane, 0);
        base = control();
        const std::size_t tevBytes = stages == 1 ? sizeof(J2DTevBlock1) : stages == 2 ? sizeof(J2DTevBlock2) : stages == 4 ? sizeof(J2DTevBlock4)
                                   : stages == 8 ? sizeof(J2DTevBlock8) : sizeof(J2DTevBlock16);
        J2DTevBlock* const t = m.mTevBlock;
        const void *fontFlag = nullptr, *used = nullptr;
        JUTTexture** slots = nullptr;
        const auto of = [&](auto& block) {
            slots = block.mTexture;
            if constexpr (requires { block.mTevStageNum; }) used = &block.mTevStageNum;
            if constexpr (requires { block.mFontUndeleteFlag; }) fontFlag = &block.mFontUndeleteFlag;
        };
        switch (stages) {
        case 1: of(static_cast<J2DTevBlock1&>(*t)); break;
        case 2: of(static_cast<J2DTevBlock2&>(*t)); break;
        case 4: of(static_cast<J2DTevBlock4&>(*t)); break;
        case 8: of(static_cast<J2DTevBlock8&>(*t)); break;
        default: of(static_cast<J2DTevBlock16&>(*t)); break;
        }
        constexpr std::size_t pointer = sizeof(void*);
        bits("pane", &p, sizeof(p), {{&p, pointer, 0}, {&p.mMaterial, pointer, 0}, {&p.mIsInfluencedAlpha, 1, 1}, {&p.mVisible, 1, 1}, {&p.mConnected, 1, 1}});
        bits("context", pane.context, sizeof(pane.context), {{nullptr, 0, 0}});
        bits("material", &m, sizeof(m), {{&m, pointer, 0}, {&m.mTevBlock, pointer, 0}, {&m.mIndBlock, pointer, 0}, {&m.mVisible, 1, 1},
                                         {m.mTexGenBlock.mTexMtx, sizeof(m.mTexGenBlock.mTexMtx), 0}});
        bits("TEV block", t, tevBytes, {{t, pointer, 0}, {slots, pointer * std::min(stages, 8u), 0}, {fontFlag, 1, 1}, {used, 1, 0}});
        for (auto& matrix : pane.own.matrices) bits("texture matrix", matrix->mTexMtx, sizeof(Mtx), {{nullptr, 0, 0}});
        for (auto& texture : pane.own.textures) bits("texture", &*texture, sizeof(JUTTexture), {{&texture->mTexInfo, pointer, 0}, {&texture->mPalette, pointer, 0}});
        for (Bti& image : archive.images) bits("image", &image, sizeof(image), {{nullptr, 0, 0}});
        for (auto& palette : pane.own.palettes) bits("palette", &*palette, sizeof(JUTPalette), {{&palette->mColorTable, pointer, 0}});
        for (Table& table : archive.tables) bits("colours", table.data(), sizeof(table), {{nullptr, 0, 0}});
        bits("viewport", port.viewport.data(), sizeof(port.viewport), {{nullptr, 0, 0}});
        bits("scissor", port.scissor.data(), sizeof(port.scissor), {{nullptr, 0, 0}});
        bits("projection", port.projection, sizeof(port.projection), {{nullptr, 0, 0}});
        if (used != nullptr) {
            const u8 mine = t->getTevStageNum();
            const unsigned long long before = shown;
            for (unsigned n = 0; n <= stages + 1; ++n) probe("another number of stages", [&] { t->setTevStageNum(u8(n <= stages ? n : 17)); }, [&] { t->setTevStageNum(mine); });
            report("number of stages", before);
        }
        exchange("another material", p.mMaterial, {&*pane.other.material});
        exchange("another TEV block", m.mTevBlock, {pane.other.material->mTevBlock});
        for (unsigned i = 0; i < units; ++i) exchange("another matrix", m.mTexGenBlock.mTexMtx[i], {&*pane.other.matrices[i], nullptr});
        for (unsigned i = 0; i < std::min(stages, units); ++i) {
            JUTTexture& texture = *pane.own.textures[i];
            exchange("another texture", slots[i], {&*pane.other.textures[i], nullptr});
            const ResTIMG* others[] = {&archive.images[0].header, &archive.images[3].header, nullptr};
            const ResTIMG* const mine = texture.mTexInfo;
            const unsigned long long before = shown;
            for (const ResTIMG* image : others) probe("another image", [&] { texture.mTexInfo = image; }, [&] { texture.mTexInfo = mine; });
            report("another image", before);
            exchange("another palette", texture.mPalette, {&*pane.own.palettes[1], nullptr, texture.mEmbPalette});
        }
        exchange("other colours", pane.own.palettes[0]->mColorTable, {reinterpret_cast<ResTLUT*>(archive.tables[1].data()), nullptr});
        // A draw the queue refuses, between two it takes.
        const auto shut = [&] { renderer.open = false, ++p.mColorAlpha; };
        const auto opened = [&] { renderer.open = true, --p.mColorAlpha; };
        probe("a full queue", shut, opened);
        // Nothing changed: sent again, as long as a place holds what it reads.
        const unsigned again = sentAgain();
        same(draw(renderer, pane, 0), control(), "still", "nothing changed");
        kept = sentAgain() != again;
    }
    bool kept = false;
};

// ---- 2. whole pictures --------------------------------------------------------------------------------------------
constexpr unsigned most = 90;
struct World {
    Archive archive;
    std::vector<std::unique_ptr<Pane>> panes;
    Renderer renderer;
    std::vector<u64_> marks;
    bool refuses = true;  // the queue takes no draw now and then: the checked way would count it

    // From far too little room for a picture's looks and images to enough.
    World(Random& r, unsigned count, unsigned looks, bool plain) : archive(r), renderer(looks, 7 + looks / 8) {
        for (unsigned i = 0; i < count; ++i) {
            static const unsigned sizes[] = {1, 2, 2, 4, 4, 4, 8, 16};
            const unsigned stages = sizes[r.below(plain ? 6 : 8)];
            panes.push_back(std::make_unique<Pane>());
            std::memset(static_cast<void*>(panes.back().get()), 0, sizeof(Pane));
            panes.back()->make(r, archive, stages, plain);
        }
    }
    // What a game does to a pane between two of its draws.
    void change(Random& r) {
        Pane& pane = *panes[r.below(unsigned(panes.size()))];
        J2DPictureEx& p = *pane.pane;
        J2DMaterial& m = *p.mMaterial;
        Material& matter = p.mMaterial == &*pane.own.material ? pane.own : pane.other;
        J2DTevBlock& t = *m.mTevBlock;
        const unsigned which = r.below(4), unit = r.below(units);
        const u32 word = r.word();
        const f32 place = r.place(), scale = r.scale();
        switch (r.below(24)) {
        case 0: p.mColorAlpha = u8(word); break;
        case 1: p.mColorAlpha = 0; break;
        case 2: p.mIsInfluencedAlpha = !p.mIsInfluencedAlpha; break;
        case 3: p.mCornerColor[which] = JUtility::TColor(word); break;
        case 4: p.mGlobalMtx[unit][3] = place; break;
        case 5: p.mGlobalMtx[0][0] = scale; break;
        case 6: p.mBounds.f.x = place; break;
        case 7: p.field_0x10a[which].x = s16(word % 3 * 128); break;
        case 8: pane.context[0][3] = place; break;
        case 9: m.mVisible = !m.mVisible; break;
        case 10: m.mColorBlock.mMatColor[0] = JUtility::TColor(word); break;
        case 11: m.mColorBlock.mCullMode = u8(word & 3); break;
        case 12: t.setTevKColor(which, JUtility::TColor(word)); break;
        case 13: t.getTevColor(which)->g = s16(word & 255); break;
        case 14: t.setTevStageNum(u8(1 + word % t.getMaxStage())); break;
        case 15: matter.matrices[unit]->mTexMtx[1][3] = scale; break;
        case 16: matter.textures[unit]->mTexInfo = &archive.images[word % archive.images.size()].header; break;
        case 17: matter.textures[unit]->mFlags ^= 1; break;  // a copy of the picture, or no longer
        case 18: archive.images[word % archive.images.size()].texels[which] ^= 1 + (word >> 24); break;
        case 19: archive.tables[unit][which] ^= 1 + (word >> 24); break;
        case 20: p.mMaterial = &*(&matter == &pane.own ? pane.other : pane.own).material; break;
        case 21: std::swap(pane.own.material->mTevBlock, pane.other.material->mTevBlock); break;
        case 22: pane.makePane(r); break;  // another one at the same address
        case 23: {
            // A stage moved by an image, and what moves it.
            t.getIndTevStage(0)->mFlags = word & 1 ? 1u << 16 : 0;
            static_cast<J2DIndBlockFull*>(m.mIndBlock)->mIndTexMtx[0].mIndTexMtxInfo.mMtx[0][0] = scale * 0.4f;
            break;
        }
        }
    }
    void mark() { marks.push_back(mix(leftBehind(), renderer.records.size())); }
    void show(Pane& pane) {
        pane.pane->drawSelf(0, 0, &pane.context);
        mark();
    }
    // A picture, all of it decided by `r`: its twin plays the same.
    Random play(Random r, unsigned way) {
        ::renderer = &renderer;
        renderer.begin();
        marks.clear();
        j2dnative::setKeptPictures(way);
        j2dnative::noteCull(9), j2dnative::setPosition(nowhere);
        Port port;
        j2dnative::resetPort();
        port.set();
        if (r.one(2)) for (unsigned n = r.below(12); n != 0; --n) change(r);
        const bool menu = r.one(2);  // the last panes come and go
        for (unsigned i = 0; i < panes.size(); ++i) {
            if (i >= 50 && (!menu || r.one(5))) continue;
            if (r.one(800)) port.scissor[2] = f32(300 + r.below(3) * 100), port.set();
            if (r.one(60)) change(r);
            renderer.open = !r.one(50) || !refuses;
            if (r.one(12)) {
                // The letters' glow: one pane at several places in one draw, and another pane in between.
                j2dnative::beginRun();
                show(*panes[i]);
                const u32 colors[4] = {r.word(), r.word(), r.word(), r.word()};
                if (j2dnative::runHeld()) j2dnative::runQuad(panes[i]->context, colors, r.word());
                if (r.one(2)) show(*panes[r.below(50)]);
                j2dnative::endRun();
                mark();
            } else {
                show(*panes[i]);
                if (r.one(20)) change(r), show(*panes[i]);
            }
        }
        renderer.open = true;
        renderer.drain();
        for (const Record& record : renderer.records) marks.push_back(record.shows);
        return r;
    }
};

unsigned long long pictures = 0, records = 0, waits = 0, kept = 0;
void sequence(unsigned seed, unsigned way) {
    Random build{seed * 0x9e3779b97f4a7c15ull + 7}, twinBuild = build;
    const unsigned looks = seed % 4 == 0 ? 6 : 50 + seed % 4 * 25;
    const auto world = std::make_unique<World>(build, most, looks, false), twin = std::make_unique<World>(twinBuild, most, looks, false);
    world->refuses = twin->refuses = way != 2;
    Random r = build;
    const unsigned before = different(), again = sentAgain();
    for (unsigned n = 0; n < 40; ++n) {
        ++pictureNow;
        const std::string where = "seed " + std::to_string(seed) + " picture " + std::to_string(n) + " way " + std::to_string(way);
        const auto images = [](World& w) { return static_cast<const void*>(&w.archive.images[5].header); };  // the copy of the picture
        frameCopy = images(*world);
        const Counters counters;
        const Random a = world->play(r, way);
        const auto counted = counters.since();
        frameCopy = images(*twin);
        const Counters twinCounters;
        const Random b = twin->play(r, 1);
        if (a.s != b.s) wrong(wrongDraws, "the twins were not played alike", where);
        if (world->marks != twin->marks) wrong(wrongDraws, "another picture", where);
        if (counted != twinCounters.since()) wrong(wrongDraws, "other counters", where);
        r = a;
        ++pictures, records += twin->renderer.records.size();
    }
    frameCopy = nullptr;
    if (way == 2 && different() != before) wrong(wrongChecks, "the check found another draw", "seed " + std::to_string(seed));
    if (way == 0) kept += sentAgain() - again;
    waits += world->renderer.waits;
}

// ---- 3. pictures in which nothing changes ---------------------------------------------------------------------------
// Every pane that can be kept is sent again while there are places. A pane more is drawn without one: it takes none from
// a pane still drawn, only from those no longer drawn.
void still(bool places) {
    Random r{99};
    World world(r, 100, 200, true);
    // Panes `first` to 99, then those from 0 on, up to `count`: how many were sent again.
    const auto picture = [&](unsigned first, unsigned count) {
        ++pictureNow;
        renderer = &world.renderer;
        world.renderer.begin();
        j2dnative::setKeptPictures(0);
        const unsigned again = sentAgain();
        for (unsigned i = 0; i < count; ++i) world.show(*world.panes[(first + i) % 100]);
        world.renderer.drain();
        return sentAgain() - again;
    };
    const auto expect = [&](const char* what, unsigned got, unsigned wanted) {
        if (got != (places ? wanted : 0)) wrong(wrongDraws, what, std::to_string(got) + " sent again, not " + std::to_string(wanted));
    };
    Port().set();
    for (unsigned n = 0; n < 3; ++n) picture(0, 0);  // the places of the panes before
    picture(0, 64);
    for (unsigned n = 0; n < 5; ++n) expect("64 panes", picture(0, 64), 64);
    for (unsigned n = 0; n < 5; ++n) expect("20 more, drawn before them", picture(80, 84), 64);
    picture(80, 20), picture(80, 20);
    expect("those 20 alone", picture(80, 20), 20);
}
}  // namespace

// ---- what the real units call ---------------------------------------------------------------------------------------
namespace dusk::pica {
SourceCombiner passColor() { std::abort(); }
SourcePixel blendedPixel() { std::abort(); }
LookPlace lastLook() { return {renderer->looks[renderer->answered].fill, u8(renderer->answered)}; }
bool askLook(LookPlace look) {
    Look& l = renderer->looks[look.entry];
    if (!l.live || l.fill != look.fill) return false;
    l.used = ++renderer->clock;
    renderer->answered = look.entry;
    return true;
}
namespace flat {
const NativeProgram* picture(unsigned, unsigned, bool, bool) { std::abort(); }
MaterialParameters pictureParameters(std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t) { std::abort(); }
const NativeProgram& font(bool) { std::abort(); }
MaterialParameters fontParameters(std::uint32_t, std::uint32_t) { std::abort(); }
const NativeProgram& fill() { std::abort(); }
}  // namespace flat
namespace images {
Sampler sampler(const View& view, unsigned wrapS, unsigned wrapT, unsigned minFilter, unsigned magFilter) {
    Sampler s;
    const u64_ h = mix(1, wrapS, wrapT, minFilter, magFilter, view.mipLevels);
    s.lodBias = s16(h), s.firstLevel = u8(h >> 16), s.lastLevel = u8(h >> 24);
    return s;
}
}  // namespace images
namespace game {
bool frameActive() { return true; }
bool flatInPlace() { return pictureNow & 1; }
unsigned pictureNumber() { return pictureNow; }
bool isSnapshot(const void* identity) { return identity != nullptr && identity == frameCopy; }
void forgetFlatImage(const void*) { std::abort(); }
bool prepareFlatCamera(FlatDraw&) { std::abort(); }
bool drawBillboards(const FlatDraw&, const BillboardFrame&, std::span<const Billboard>) { std::abort(); }
bool compileFlatNative(const NativeProgram&, const SourcePixel&, CompiledSource&, SourceError*) { std::abort(); }
bool flatRawImage(const void*, unsigned, unsigned, unsigned, images::View&, bool, const images::Palette*) { std::abort(); }
bool prepareFlat(const Matrix& projection, const CameraRegion& viewport, const CameraRegion& scissor, FlatDraw& out) {
    if (!(viewport.width > 0)) return false;
    for (int row = 0; row < 4; ++row) for (int c = 0; c < 4; ++c) {
        out.viewProjection[row][c] = projection[row][c] * (row == 0 ? viewport.width : viewport.height) + (row == 0 ? viewport.x : viewport.y) * projection[3][c];
        if (!std::isfinite(out.viewProjection[row][c])) return false;
    }
    const auto edge = [](f32 v) { return std::uint16_t(v > 0 ? std::min(v, 65535.0f) : 0.0f); };
    out.scissor = {edge(scissor.x), edge(scissor.y), edge(scissor.x + scissor.width), edge(scissor.y + scissor.height)};
    return true;
}
// An image by its header and palette: the same handle while its bytes are the same.
bool flatImage(const void* header, images::View& out, const images::Palette* palette, bool, bool) {
    out = {};
    if (isSnapshot(header)) {
        out.texture.value = copyHandle;
        out.width = std::uint16_t(100 + pictureNow % 3), out.scaleU = out.width / 256.0f;  // its size is the picture's
        return true;
    }
    const Bti& image = *static_cast<const Bti*>(header);
    u64_ what = mixBytes(11, &image, sizeof(image));
    if (palette != nullptr) what = mix(mixBytes(what, palette->entries.data(), std::min<std::size_t>(palette->entries.size(), sizeof(Table))), palette->format, palette->count);
    const void* const table = palette != nullptr ? palette->entries.data() : nullptr;
    if (image.header.format == 0x81) return false;  // one that cannot be converted
    auto& pool = renderer->images;
    auto found = std::find_if(pool.begin(), pool.end(), [&](const Picture& p) { return p.live && p.header == header && p.table == table; });
    if (found != pool.end() && found->what != what) renderer->clear(*found, renderer->imagesBegun), found = pool.end();
    if (found == pool.end()) {
        Picture& place = renderer->place(pool, renderer->imagesBegun);
        place = {true, ++renderer->handles, header, table, 0, what};
        found = pool.begin() + (&place - pool.data());
    }
    found->used = ++renderer->clock;
    out.texture.value = found->handle;
    out.width = image.header.width, out.height = image.header.height;
    out.scaleU = out.width / 64.0f, out.scaleV = out.height / 32.0f;
    return true;
}
// A look is everything of the program but its colours, which are the draw's.
bool compileFlatLook(const SourceCombiner& c, const SourcePixel& p, CompiledSource& out, MaterialParameters& parameters, SourceError* error) {
    out = {};
    if (p.blendType == 2 && (p.logicOp & 1)) return *error = SourceError::pixel, false;
    u64_ what = mix(21, p.blendType, p.blendSource, p.blendDestination, p.logicOp, p.alphaCompare0, p.alphaReference0, p.alphaOp, p.alphaCompare1);
    what = mix(what, p.alphaReference1, p.depthCompare, p.depthTest, p.depthWrite, p.cull, p.colorWrite, p.alphaWrite, p.perDrawFog);
    what = mix(what, c.swaps, c.swapValid, c.stageCount, c.texgenCount, c.channelCount, c.indirectCount);
    for (unsigned i = 0; i < c.stageCount; ++i) {
        const auto& s = c.stages[i];
        what = mix(what, s.color, s.alpha, s.colorOp, s.alphaOp, s.coordinate, s.texture, s.raster, s.rasterSwap, s.textureSwap);
        what = mix(what, s.konstColor, s.konstAlpha, s.textureEnabled, s.indirect);
        if (!s.textureEnabled) continue;
        unsigned u = 0;
        while (u < out.units && (out.maps[u] != s.texture || out.coordinates[u] != s.coordinate)) ++u;
        if (u == 3) return *error = SourceError::combiner, false;
        if (u == out.units) out.maps[u] = s.texture, out.coordinates[u] = s.coordinate, ++out.units;
    }
    parameters = {};
    for (unsigned i = 0; i < 4; ++i) std::memcpy(&parameters.colors[i], c.konst[i].data(), 4);
    for (unsigned i = 0; i < 12; ++i) parameters.registers[i] = c.colors[1 + i / 4][i % 4];
    parameters.colors[4] = u32(mix(1, c.colors[0]));
    parameters.suppliedMask = u8(c.colorValid | c.konstValid << 4);
    out.nothing = p.cull == 3 || p.alphaCompare0 == 0;
    auto& looks = renderer->looks;
    auto found = std::find_if(looks.begin(), looks.end(), [&](const Look& l) { return l.live && l.what == what; });
    if (found == looks.end()) {
        Look& place = renderer->place(looks, renderer->looksBegun);
        place = {true, ++renderer->fills, 0, what};
        found = looks.begin() + (&place - looks.data());
    }
    found->used = ++renderer->clock;
    renderer->answered = unsigned(found - looks.begin());
    out.material.value = renderer->answered + 1;  // the place: nothing in it tells that another look came in
    return true;
}
static bool queue(const FlatDraw& d, std::span<const Vertex> vertices, std::span<const std::uint16_t> indices) {
    if (!renderer->open) return false;
    if (d.fog.supplied) std::abort();
    Record r{mixBytes(mixBytes(31, vertices.data(), vertices.size_bytes()), indices.data(), indices.size_bytes()), d.material.value, {}, 0};
    const auto& p = d.parameters;
    r.plain = mix(mixBytes(r.plain, &d.viewProjection, sizeof(d.viewProjection)), d.samplerMask, d.scissor, p.colors, p.registers, p.suppliedMask, p.belowZero, p.pattern);
    for (unsigned u = 0; u < 3; ++u) {
        if (!(d.samplerMask >> u & 1)) continue;
        const Sampler& s = d.samplers[u];
        r.textures[u] = d.textures[u].value;
        r.plain = mix(r.plain, s.wrapS, s.wrapT, s.magnify, s.minify, s.mipmap, s.firstLevel, s.lastLevel, s.lodBias);
    }
    renderer->records.push_back(r);
    return true;
}
bool drawFlatFilled(const FlatDraw& d, std::size_t count, std::span<const std::uint16_t> indices, bool (*fill)(void*, Vertex*), void* context, bool settled) {
    std::vector<Vertex> vertices(count);
    if (!fill(context, vertices.data())) return false;
    for (Vertex& v : vertices) {
        const Vertex given = v;
        for (f32& x : v.position) x = settleFlat(x);
        for (auto& uv : v.uv) for (f32& x : uv) x = settleFlat(x);
        if (settled && std::memcmp(&given, &v, sizeof(v)) != 0) wrong(wrongDraws, "a corner the renderer refuses", "settleFlat");
    }
    return queue(d, vertices, indices);
}
bool drawFlat(const FlatDraw& d, std::span<const Vertex> vertices, std::span<const std::uint16_t> indices) {
    const auto copy = [](void* from, Vertex* to) {
        const auto& v = *static_cast<std::span<const Vertex>*>(from);
        std::copy(v.begin(), v.end(), to);
        return true;
    };
    return drawFlatFilled(d, vertices.size(), indices, copy, &vertices);
}
}  // namespace game
}  // namespace dusk::pica

// Linked, not used: textures, fonts and animations made by name.
extern "C" void OSPanic(const char*, int, const char*, ...) { std::abort(); }
void* J2DScreen::getNameResource(char const*) { std::abort(); }
void J2DAnmVisibilityFull::getVisibility(u16, u8*) const { std::abort(); }
extern "C" void font() __asm__("__ZN10JUTResFontC1EPK7ResFONTP7JKRHeap");  // its constructor, without the class
extern "C" void font() { std::abort(); }
void* operator new(std::size_t, JKRHeapToken) noexcept { std::abort(); }
void operator delete(void*, JKRHeapToken) noexcept { std::abort(); }

int main(int argc, char** argv) {
    const unsigned seeds = argc > 1 ? unsigned(std::atoi(argv[1])) : 60;
    const bool places = argc < 3;  // else a build that got no memory for them
    const auto finish = [&] {
        std::printf("%s%llu wrong draws, %llu wrong checks: %s\n", wrongDraws + wrongChecks ? "FAIL " : "", wrongDraws, wrongChecks, firstWrong.c_str());
        std::exit(wrongDraws + wrongChecks != 0);
    };
    std::vector<Bench::Region> regions;
    unsigned long long tried = 0;
    for (unsigned stages : {1u, 2u, 4u, 8u, 16u}) for (bool plain : {true, false}) {
        Random r{stages * 1000003ull + plain};
        const auto bench = std::make_unique<Bench>(r, stages, plain);
        bench->run();
        if (plain && bench->kept != (places && stages <= 4)) wrong(wrongDraws, bench->kept ? "kept" : "not kept", std::to_string(stages) + " stages");
        tried += bench->tried;
        for (const auto& region : bench->regions) {
            const auto known = std::find_if(regions.begin(), regions.end(), [&](const auto& k) { return k.name == region.name; });
            known == regions.end() ? regions.push_back(region) : void(known->shown += region.shown);
        }
        if (wrongDraws != 0 && wrongChecks != 0) finish();
    }
    std::string blind;
    for (const auto& region : regions) if (region.shown == 0) blind += " " + region.name;
    if (!blind.empty()) wrong(wrongDraws, "no change showed in", blind);
    for (unsigned seed = 1; seed <= seeds; ++seed) sequence(seed, 0), sequence(seed, 2);
    still(places);
    std::printf("%llu changes of one bit or one pointer (", tried);
    for (const auto& region : regions) std::printf("%s%s %llu", &region == regions.data() ? "showed in the draw: " : ", ", region.name.c_str(), region.shown);
    std::printf("), %llu draws like the control; %llu pictures, %llu records like their twins, %llu panes sent again, %llu waits\n", draws, pictures, records, kept, waits);
    finish();
}
