/**
 * d_map_path.cpp
 *
 */

#include "d/dolzel.h" // IWYU pragma: keep
#include "helpers/platform_features.h"
#if defined(DUSK_TARGET_3DS)
#include <dolphin/gx/GXAurora.h>
#endif

#include "JSystem/JHostIO/JORFile.h"
#include "JSystem/J2DGraph/J2DGrafContext.h"
#include "JSystem/JHostIO/JORFile.h"
#include "JSystem/JUtility/JUTTexture.h"
#include "d/d_com_inf_game.h"
#include "d/d_map_path.h"
#include "m_Do/m_Do_lib.h"
#include "helpers/native_immediate_merge.h"
#include <cstring>

#if TARGET_PC && !defined(DUSK_TARGET_3DS)
#include "dusk/settings.h"
#include "dusk/hq_minimap.hpp"
#include "m_Do/m_Do_graphic.h"
#include <dolphin/gx/GXAurora.h>
#include <aurora/math.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

u16 scaled_map_axis(u16 value, f32 scale) {
    const auto scaledValue =
        static_cast<u32>(std::max(1.0f, std::round(static_cast<f32>(value) * scale)));
    return static_cast<u16>(std::min<u32>(scaledValue, std::numeric_limits<u16>::max()));
}

aurora::Vec2<u16> map_render_size_for(u16 width, u16 height) {
    if (width == 0 || height == 0) {
        return {width, height};
    }

    u32 renderWidth = 0;
    u32 renderHeight = 0;
    AuroraGetRenderSize(&renderWidth, &renderHeight);

    const f32 logicalWidth = std::max(mDoGph_gInf_c::getWidthF(), 1.0f);
    const f32 logicalHeight = std::max(mDoGph_gInf_c::getHeightF(), 1.0f);
    const f32 irScaleX = renderWidth > 0 ? static_cast<f32>(renderWidth) / logicalWidth : 1.0f;
    const f32 irScaleY = renderHeight > 0 ? static_cast<f32>(renderHeight) / logicalHeight : 1.0f;
    const f32 hudScale = std::clamp(dusk::getSettings().game.hudScale.getValue(), 0.5f, 2.0f);
    return {
        scaled_map_axis(width, irScaleX * hudScale),
        scaled_map_axis(height, irScaleY * hudScale),
    };
}
#endif

#if defined(DUSK_PICA_GAME_DRAW)
#include "../../platforms/3ds/native/game_draw_api.hpp"
#include "../../platforms/3ds/runtime/map_markers.hpp"
#include "../../platforms/3ds/runtime/player_options.hpp"
#if defined(DUSK_GAME_DIAGNOSTICS)
#include "../../platforms/3ds/runtime/map_span.hpp"
#include "../../platforms/3ds/runtime/map_base.hpp"
#include <new>
#include "../../platforms/3ds/runtime/gx_profile.hpp"
#endif
#include <cmath>
#include <cstdlib>

// The map's offscreen render on the CPU. GX drew the map into the EFB with
// palette indices as red and copied that channel into the C8 image
// (postRenderingMap); here the same indices go into a plane per image with
// GX's rules: triangles sampled at pixel centres, lines as quads widened
// width/12 pixels on each side across their minor axis, points as squares
// with GX_TO_ONE texcoords, the two TEV setups of the map (direct colour;
// intensity texture to colour index, Dolphin's TEV arithmetic, COMP_R8_GT,
// alpha GREATER 0). The engine publishes the plane resolved through the
// image's live palette. Game thread only (the map renders in copy2D).
namespace {
struct MapPlane {
    const u8* image;
    ResTIMG* header;
    u8* pixels;
    u16 width, height;
    u32 lastPaint;
    bool published;
    u32 lut[256];
    u8 used[32];
};
const int MAP_PLANES = 6;
MapPlane s_mapPlanes[MAP_PLANES];
u32 s_mapPaintClock;

struct MapPaint {
    MapPlane* plane;
    f32 rangeX, rangeY;
    f32 view[2][4];
    const BE(f32)* positions;
    u32 positionCount;
};
MapPaint s_mapPaint;
const ResTIMG* s_mapIcons[dMpath_n::dTexObjAggregate_c::TEX_OBJ_NUMBER];

// GX state of a map draw. direct: C0. decoration: C1 + KONST(1/4) * TEXC,
// one stage. compare: decoration then COMP_R8_GT against C2.
enum MapShadeMode { MAP_DIRECT, MAP_DECORATION, MAP_COMPARE };
struct MapShade {
    MapShadeMode mode;
    u8 c0, c1, c2;
    const ResTIMG* texture;
    int marker = 0;
};

MapPlane* mapPlaneOf(const u8* image) {
    if (image == NULL) {
        return NULL;
    }
    for (int i = 0; i < MAP_PLANES; i++) {
        if (s_mapPlanes[i].image == image) {
            return &s_mapPlanes[i];
        }
    }
    return NULL;
}

void mapPlaneRelease(MapPlane& plane) {
    if (plane.header != NULL) {
        dusk::pica::game::forgetFlatImage(plane.header);
    }
    std::free(plane.pixels);
    std::memset(&plane, 0, sizeof(plane));
}

void mapPaletteLut(const ResTIMG* header, u32* lut) {
    u32 count = header->numColors;
    if (count > 256) {
        count = 256;
    }
    const dMpath_RGB5A3_s* palette =
        reinterpret_cast<const dMpath_RGB5A3_s*>(reinterpret_cast<const u8*>(header) + s32(header->paletteOffset));
    for (u32 i = 0; i < count; i++) {
        GXColor c;
        dMpath_ColorCnv_n::convertRGB5A3_To_GXColor(c, palette[i]);
        lut[i] = u32(c.r) << 24 | u32(c.g) << 16 | u32(c.b) << 8 | c.a;
    }
    // Past the TLUT: transparent, like the translator's indexed decode.
    for (u32 i = count; i < 256; i++) {
        lut[i] = 0;
    }
}

void mapPublish(MapPlane& plane, bool repainted) {
    u32 lut[256];
    mapPaletteLut(plane.header, lut);
    if (repainted) {
        std::memset(plane.used, 0, sizeof(plane.used));
        const u8* p = plane.pixels;
        for (u32 n = u32(plane.width) * plane.height; n != 0; n--, p++) {
            plane.used[*p >> 3] |= u8(1 << (*p & 7));
        }
    } else if (plane.published) {
        bool same = true;
        for (int i = 0; i < 256 && same; i++) {
            if ((plane.used[i >> 3] >> (i & 7)) & 1) {
                same = lut[i] == plane.lut[i];
            }
        }
        if (same) {
            return;
        }
    }
    plane.published = dusk::pica::game::writeFlatIndexedImage(plane.header, plane.width, plane.height, plane.pixels,
                                                              plane.width, lut);
    std::memcpy(plane.lut, lut, sizeof(lut));
}

// Map coordinates to image pixels: the loaded matrix, then the ortho
// projection of preRenderingMap (rangeX x rangeY across the image, y down).
void mapToScreen(f32 x, f32 y, f32& sx, f32& sy) {
    const MapPaint& p = s_mapPaint;
    const f32 vx = p.view[0][0] * x + p.view[0][1] * y + p.view[0][3];
    const f32 vy = p.view[1][0] * x + p.view[1][1] * y + p.view[1][3];
    sx = (vx / p.rangeX + 0.5f) * p.plane->width;
    sy = (0.5f - vy / p.rangeY) * p.plane->height;
}

// Nearest texel intensity of an I4/I8 icon (its alpha too); -1: no texel.
int mapTexel(const ResTIMG* texture, f32 u, f32 v) {
    if (texture == NULL) {
        return -1;
    }
    const int w = texture->width, h = texture->height;
    if (w <= 0 || h <= 0) {
        return -1;
    }
    int x = int(std::floor(u * w)), y = int(std::floor(v * h));
    x = x < 0 ? 0 : (x >= w ? w - 1 : x);
    y = y < 0 ? 0 : (y >= h ? h - 1 : y);
    const u8* data = reinterpret_cast<const u8*>(texture) + s32(texture->imageOffset);
    const int blocksWide = (w + 7) / 8;
    if (texture->format == GX_TF_I4) {
        const u8 b = data[((y / 8) * blocksWide + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2];
        return ((x & 1) ? (b & 0xF) : (b >> 4)) * 17;
    }
    if (texture->format == GX_TF_I8) {
        return data[((y / 4) * blocksWide + x / 8) * 32 + (y % 4) * 8 + x % 8];
    }
    return -1;
}

void mapShade(u8* target, const MapShade& s, f32 u, f32 v) {
    if (s.mode == MAP_DIRECT) {
        *target = s.c0;
        return;
    }
    const int t = s.marker ? 17 * dusk::native::mapMarkerLevel(s.marker,
        std::clamp(int(u * 64), 0, 63), std::clamp(int(v * 64), 0, 63)) : mapTexel(s.texture, u, v);
    if (t <= 0) {
        return;  // Alpha (TEXA) compare GREATER 0.
    }
    // D + lerp(0, KONST 1/4 = 64, TEXC) with Dolphin's TEV rounding, clamped.
    int c = s.c1 + ((64 * (t + (t >> 7)) + 128) >> 8);
    if (c > 255) {
        c = 255;
    }
    if (s.mode == MAP_COMPARE && !(c > s.c2)) {
        c = 0;
    }
    *target = u8(c);
}

// One triangle in image pixels: pixel centres inside, shared edges owned by
// one side; texcoords interpolated affinely (orthographic).
void paintMapTriangle(const f32* x, const f32* y, const f32* u, const f32* v, const MapShade& s) {
    MapPlane* plane = s_mapPaint.plane;
    f32 area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
    if (!(area != 0.0f) || !std::isfinite(area)) {
        return;
    }
    int order[3] = {0, 1, 2};
    if (area < 0.0f) {
        order[1] = 2;
        order[2] = 1;
        area = -area;
    }
    f32 px[3], py[3], pu[3], pv[3];
    for (int i = 0; i < 3; i++) {
        px[i] = x[order[i]];
        py[i] = y[order[i]];
        pu[i] = u != NULL ? u[order[i]] : 0.0f;
        pv[i] = v != NULL ? v[order[i]] : 0.0f;
    }
    const f32 W = plane->width, H = plane->height;
    f32 minX = std::fmin(px[0], std::fmin(px[1], px[2])), maxX = std::fmax(px[0], std::fmax(px[1], px[2]));
    f32 minY = std::fmin(py[0], std::fmin(py[1], py[2])), maxY = std::fmax(py[0], std::fmax(py[1], py[2]));
    if (!(maxX > 0.0f) || !(maxY > 0.0f) || !(minX < W) || !(minY < H)) {
        return;
    }
    const int x0 = int(std::fmax(0.0f, std::ceil(minX - 0.5f)));
    const int x1 = int(std::fmin(W - 1.0f, std::floor(maxX - 0.5f)));
    const int y0 = int(std::fmax(0.0f, std::ceil(minY - 0.5f)));
    const int y1 = int(std::fmin(H - 1.0f, std::floor(maxY - 0.5f)));
    // Edge i runs from vertex i+1 to i+2; its weight belongs to vertex i.
    f32 ex[3], ey[3];
    bool owns[3];
    for (int i = 0; i < 3; i++) {
        const int a = (i + 1) % 3, b = (i + 2) % 3;
        ex[i] = px[b] - px[a];
        ey[i] = py[b] - py[a];
        owns[i] = ey[i] > 0.0f || (ey[i] == 0.0f && ex[i] < 0.0f);
    }
    const bool textured = s.mode != MAP_DIRECT;
#if defined(DUSK_GAME_DIAGNOSTICS)
    auto& trial=dusk::native::map_span::trial;
    if(trial.requested && !textured && x1-x0>=7 && y0<=y1){
        ++trial.triangles;
        trial.candidates+=unsigned(x1-x0+1)*unsigned(y1-y0+1);
        if(trial.enabled){
            for(int j=y0;j<=y1;++j){
                const auto run=dusk::native::map_span::clip(x0,x1+1,j+.5f,px,py,ex,ey,owns);
                if(run.begin<run.end){
                    std::memset(plane->pixels+j*plane->width+run.begin,s.c0,run.end-run.begin);
                    ++trial.spans;
                }
            }
            return;
        }
    }
#endif
    const f32 inverse = 1.0f / area;
    for (int j = y0; j <= y1; j++) {
        const f32 cy = j + 0.5f;
        u8* row = plane->pixels + j * plane->width;
        for (int i = x0; i <= x1; i++) {
            const f32 cx = i + 0.5f;
            f32 w[3];
            bool inside = true;
            for (int e = 0; e < 3 && inside; e++) {
                const int a = (e + 1) % 3;
                w[e] = ex[e] * (cy - py[a]) - ey[e] * (cx - px[a]);
                inside = w[e] > 0.0f || (w[e] == 0.0f && owns[e]);
            }
            if (!inside) {
                continue;
            }
            if (textured) {
                const f32 tu = (w[0] * pu[0] + w[1] * pu[1] + w[2] * pu[2]) * inverse;
                const f32 tv = (w[0] * pv[0] + w[1] * pv[1] + w[2] * pv[2]) * inverse;
                mapShade(row + i, s, tu, tv);
            } else {
                row[i] = s.c0;
            }
        }
    }
}

#if defined(DUSK_GAME_DIAGNOSTICS)
namespace base = dusk::native::map_base;
struct MapCache {
    // Owned for the duration of an explicit test. No JKR temporary heap.
    base::Cache<>* cache{};
    const ResTIMG* texture{};
    ~MapCache(){std::free(cache);}
    void begin(){
        texture=nullptr;
        const auto* plane=s_mapPaint.plane;
        if(!base::totals.mode||!plane)return;
        if(!cache){
            auto* p=std::malloc(sizeof(base::Cache<>));
            if(!p)return;
            cache=::new(p) base::Cache<>;
        }
        cache->begin(plane->pixels,plane->width,plane->height,base::totals);
    }
    void replay(const base::Triangle& t)const{
        MapShade shade{MAP_DIRECT,t.color,0,0,nullptr};
        if(!t.uv){paintMapTriangle(t.x,t.y,nullptr,nullptr,shade);return;}
        shade={MAP_DECORATION,0,t.color,0,texture,t.reserved};
        float u[3],v[3];
        for(unsigned i=0;i<3;++i){u[i]=float((t.uv>>i)&1);v[i]=float((t.uv>>(i+3))&1);}
        paintMapTriangle(t.x,t.y,u,v,shade);
    }
    void finish(){
        if(cache&&cache->active)
            cache->finish(s_mapPaint.plane->pixels,[this](const auto& t){replay(t);},base::totals);
        texture=nullptr;
    }
    bool record(const float* x,const float* y,const float* u,const float* v,const MapShade& shade){
        if(!cache||!cache->active)return false;
        auto decline=[this](bool full=false){
            cache->abandon([this](const auto& t){replay(t);},base::totals,full);
            texture=nullptr;
            return false;
        };
        base::Triangle t{};
        std::memcpy(t.x,x,sizeof t.x);std::memcpy(t.y,y,sizeof t.y);t.color=shade.c0;
        if(shade.mode!=MAP_DIRECT){
            const auto* icon=shade.texture;
            if(shade.mode!=MAP_DECORATION||!icon||!u||!v||icon!=s_mapIcons[6]||
               icon->width!=16||icon->height!=16||icon->format!=GX_TF_I4||
               (texture&&texture!=icon))return decline();
            texture=icon;
            cache->texture(reinterpret_cast<const u8*>(icon)+s32(icon->imageOffset));
            t.color=shade.c1;t.uv=128;t.reserved=shade.marker;
            for(unsigned i=0;i<3;++i){
                if((u[i]!=0.f&&u[i]!=1.f)||(v[i]!=0.f&&v[i]!=1.f))return decline();
                t.uv|=u8((unsigned(u[i])<<i)|(unsigned(v[i])<<(i+3)));
            }
        }
        if(!cache->append(t))return decline(true);
        return true;
    }
};
MapCache mapBaseCache;
#endif
void mapRasterTriangle(const f32* x,const f32* y,const f32* u,const f32* v,const MapShade& s){
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(mapBaseCache.record(x,y,u,v,s))return;
#endif
    paintMapTriangle(x,y,u,v,s);
}

// A screen quad (corners in order) as GX splits it: 0-1-2, 0-2-3.
void mapRasterQuad(const f32* x, const f32* y, const f32* u, const f32* v, const MapShade& s) {
    const f32 ax[3] = {x[0], x[1], x[2]}, ay[3] = {y[0], y[1], y[2]};
    const f32 bx[3] = {x[0], x[2], x[3]}, by[3] = {y[0], y[2], y[3]};
    if (u == NULL) {
        mapRasterTriangle(ax, ay, NULL, NULL, s);
        mapRasterTriangle(bx, by, NULL, NULL, s);
        return;
    }
    const f32 au[3] = {u[0], u[1], u[2]}, av[3] = {v[0], v[1], v[2]};
    const f32 bu[3] = {u[0], u[2], u[3]}, bv[3] = {v[0], v[2], v[3]};
    mapRasterTriangle(ax, ay, au, av, s);
    mapRasterTriangle(bx, by, bu, bv, s);
}

bool mapPosition(u16 index, f32& sx, f32& sy) {
    const MapPaint& p = s_mapPaint;
    if (p.positions == NULL || index >= p.positionCount) {
        return false;
    }
    mapToScreen(p.positions[index * 2], p.positions[index * 2 + 1], sx, sy);
    return true;
}

// A GX line (width in sixths of a pixel): a quad from end to end, widened
// across the minor axis.
void mapSegment(f32 ax, f32 ay, f32 bx, f32 by, int width, u8 index) {
    const f32 half = width / 12.0f;
    const bool tall = std::fabs(by - ay) > std::fabs(bx - ax);
    const f32 ox = tall ? half : 0.0f, oy = tall ? 0.0f : half;
    const f32 x[4] = {ax - ox, bx - ox, bx + ox, ax + ox};
    const f32 y[4] = {ay - oy, by - oy, by + oy, ay + oy};
    const MapShade s = {MAP_DIRECT, index, 0, 0, NULL};
    mapRasterQuad(x, y, NULL, NULL, s);
}

void mapLineStrip(const BE(u16)* data, int count, int width, u8 index) {
    if (s_mapPaint.plane == NULL) {
        return;
    }
    f32 ax, ay, bx, by;
    bool previous = mapPosition(data[0], ax, ay);
    for (int i = 1; i < count; i++) {
        const bool current = mapPosition(data[i], bx, by);
        if (previous && current) {
            mapSegment(ax, ay, bx, by, width, index);
        }
        ax = bx;
        ay = by;
        previous = current;
    }
}

void mapTriangleStrip(const BE(u16)* data, int count, u8 index) {
    if (s_mapPaint.plane == NULL) {
        return;
    }
    const MapShade s = {MAP_DIRECT, index, 0, 0, NULL};
    f32 x[3], y[3];
    bool valid[3] = {false, false, false};
    for (int i = 0; i < count; i++) {
        const int slot = i % 3;
        valid[slot] = mapPosition(data[i], x[slot], y[slot]);
        if (i >= 2 && valid[0] && valid[1] && valid[2]) {
            mapRasterTriangle(x, y, NULL, NULL, s);
        }
    }
}

// A GX point (size in sixths of a pixel) with GX_TO_ONE texcoords: 0 to 1
// from its top left corner.
void mapPoint(f32 sx, f32 sy, int width, const MapShade& s) {
    const f32 half = width / 12.0f;
    const f32 x[4] = {sx - half, sx + half, sx + half, sx - half};
    const f32 y[4] = {sy - half, sy - half, sy + half, sy + half};
    const f32 u[4] = {0.0f, 1.0f, 1.0f, 0.0f};
    const f32 v[4] = {0.0f, 0.0f, 1.0f, 1.0f};
    mapRasterQuad(x, y, u, v, s);
}
}  // namespace

void dMapNative::registerImage(ResTIMG* header, const u8* image, u16 width, u16 height) {
    MapPlane* plane = mapPlaneOf(image);
    if (plane == NULL) {
        for (int i = 0; i < MAP_PLANES && plane == NULL; i++) {
            if (s_mapPlanes[i].image == NULL) {
                plane = &s_mapPlanes[i];
            }
        }
        // Full: images freed without forgetImage (d_menu_dmap_map.cpp) are
        // still here; the one painted longest ago goes.
        if (plane == NULL) {
            plane = &s_mapPlanes[0];
            for (int j = 1; j < MAP_PLANES; j++) {
                if (s_mapPlanes[j].lastPaint < plane->lastPaint) {
                    plane = &s_mapPlanes[j];
                }
            }
        }
    }
    mapPlaneRelease(*plane);
    plane->image = image;
    plane->header = header;
    plane->width = width;
    plane->height = height;
    dusk::pica::game::reserveFlatImage(header);
}

void dMapNative::forgetImage(const u8* image) {
    if (MapPlane* plane = mapPlaneOf(image)) {
        mapPlaneRelease(*plane);
    }
}

void dMapNative::refreshPalette(const u8* image) {
    MapPlane* plane = mapPlaneOf(image);
    if (plane != NULL && plane->pixels != NULL && plane->header != NULL) {
        mapPublish(*plane, !plane->published);
    }
}

void dMapNative::setView(const Mtx view) {
    for (int i = 0; i < 2; i++) {
        for (int j = 0; j < 4; j++) {
            s_mapPaint.view[i][j] = view[i][j];
        }
    }
}

void dMapNative::triangle(const f32 xy[3][2], u8 index) {
    if (s_mapPaint.plane == NULL) {
        return;
    }
    f32 x[3], y[3];
    for (int i = 0; i < 3; i++) {
        mapToScreen(xy[i][0], xy[i][1], x[i], y[i]);
    }
    const MapShade s = {MAP_DIRECT, index, 0, 0, NULL};
    mapRasterTriangle(x, y, NULL, NULL, s);
}

void dMapNative::texturedQuad(const f32 xy[4][2], const u8 uv[8], int texture, u8 c1, u8 c2) {
    if (s_mapPaint.plane == NULL || texture < 0 || texture >= dMpath_n::dTexObjAggregate_c::TEX_OBJ_NUMBER) {
        return;
    }
    f32 x[4], y[4], u[4], v[4];
    for (int i = 0; i < 4; i++) {
        mapToScreen(xy[i][0], xy[i][1], x[i], y[i]);
        u[i] = uv[i * 2];
        v[i] = uv[i * 2 + 1];
    }
    const int marker = texture >= 2 && dusk::native::prefs::current.hqMarkers ? texture : 0;
    const MapShade s = {MAP_COMPARE, 0, c1, c2, s_mapIcons[texture], marker};
    mapRasterQuad(x, y, u, v, s);
}
#endif

void dMpath_n::dTexObjAggregate_c::create() {
    static int const data[7] = {
        79, // 0: im_map_icon_square_4i.bti
        80, // 1: im_map_icon_tresurebox_4i.bti
        77, // 2: im_map_icon_enter_4i.bti
        78, // 3: im_map_icon_nijumaru_4i.bti
        76, // 4: im_map_icon_circle_4i.bti
        81, // 5: im_map_icon_try_force_4i.bti
        82, // 6: map_icon_circle16x16_4i.bti
    };

    for (int lp1 = 0; lp1 < 7; lp1++) {
        mp_texObj[lp1] = JKR_NEW TGXTexObj();
        JUT_ASSERT(70, mp_texObj[lp1] != NULL);
        ResTIMG* image = (ResTIMG*)dComIfG_getObjectRes("Always", data[lp1]);
        JUT_ASSERT(72, image != NULL);
        JUT_ASSERT(73, image->minFilter == GX_NEAR);
        JUT_ASSERT(74, image->magFilter == GX_NEAR);
        DUSK_DESKTOP_ONLY(dusk::hq_minimap::register_pointer(data[lp1], reinterpret_cast<u8*>(image) + image->imageOffset));
        mDoLib_setResTimgObj(image, mp_texObj[lp1], 0, NULL);
#if defined(DUSK_PICA_GAME_DRAW)
        s_mapIcons[lp1] = image;
#endif
    }

    DUSK_DESKTOP_ONLY(dusk::hq_minimap::initialize_if_needed());
}

void dMpath_n::dTexObjAggregate_c::remove() {
    for (int i = 0; i < 7; i++) {
        JKR_DELETE(mp_texObj[i]);
        mp_texObj[i] = NULL;
#if defined(DUSK_PICA_GAME_DRAW)
        s_mapIcons[i] = NULL;
#endif
    }
}

void dMpath_ColorCnv_n::convertRGB5A3_To_GXColor(GXColor& color32, const dMpath_RGB5A3_s& color16) {
    int r, g, b, a;
    u16 color = color16.color;
    if (color & 0x8000) {
        r = color16.color >> 7 & 0xf8;
        r |= r >> 5;
        g = color16.color >> 2 & 0xf8;
        g |= g >> 5;
        b = color16.color << 3 & 0xf8;
        b |= b >> 5;
        a = 255;
    } else {
        r = color16.color >> 4 & 0xf0;
        r |= r >> 4;
        g = color16.color & 0xf0;
        g |= g >> 4;
        b = color16.color << 4 & 0xf0;
        b |= b >> 4;
        a = color16.color >> 7 & 0xe0;
        a |= a >> 3 | a >> 6;
    }
    color32.r = r;
    color32.g = g;
    color32.b = b;
    color32.a = a;
}

void dMpath_RGBA_c::setGXColor(const GXColor& color) {
    mColor = color;
}

void dMpath_RGBA_c::setRGB5A3_palDt(const dMpath_RGB5A3_palDt_s& pal_data) {
    GXColor color;
    dMpath_ColorCnv_n::convertRGB5A3_To_GXColor(color, pal_data.field_0x0);
    setGXColor(color);
}

#if DEBUG
void dMpath_HIO_n::hioList_c::gen(JORMContext* mctx) {
    static const char* number[] = {
        "00", "01", "02", "03", "04", "05", "06", "07",
        "08", "09", "10", "11", "12", "13", "14", "15",
        "16", "17", "18", "19", "20", "21", "22", "23",
        "24", "25", "26", "27", "28", "29", "30", "31",
        "32", "33", "34", "35", "36", "37", "38", "39",
        "40", "41", "42", "43", "44", "45", "46", "47",
        "48", "49", "50", "51", "52", "53", "54", "55",
        "56", "57", "58", "59", "60", "61", "62", "63",
    };
    // DEBUG NONMATCHING
}

void dMpath_HIO_n::hioList_c::update(JORMContext* mctx) {
    // DEBUG NONMATCHING
}

u32 dMpath_HIO_n::hioList_c::addString(char* param_1, u32 param_2, u32 param_3) const {
    // DEBUG NONMATCHING
    return param_2;
}

u32 dMpath_HIO_n::hioList_c::addStringBinary(char* param_1, u32 param_2, u32 param_3) const {
    // DEBUG NONMATCHING
    return param_2;
}

BOOL dMpath_HIO_file_base_c::writeHostioTextFile(const char* param_1) {
    JORFile file;
    BOOL result = 0;
    const char* r27 = "すべてのファイル(*.*)\0*.*\0";
    if (param_1) {
        r27 = param_1;
    }
    if (file.open(JORFile::EFlags_WRITE | JORFile::EFlags_UNK_0x4, r27, NULL, NULL, NULL)) {
        const u32 bufSize = 4000;
        u32 size = 0;
        char buffer[bufSize];
        memset(buffer, 0, bufSize);
        size = addString(buffer, size, bufSize);
        JUT_ASSERT(732, size < bufSize);
        file.writeData(buffer, s16(size));
        file.close();
        OSReport("write append success!::%6d\n", size);
        result = 1;
    } else {
        OSReport("write append failure!\n");
        result = 0;
    }
    return result;
}

BOOL dMpath_HIO_file_base_c::writeBinaryTextFile(const char* param_1) {
    JORFile file;
    BOOL result = 0;
    const char* r27 = "すべてのファイル(*.*)\0*.*\0";
    if (param_1) {
        r27 = param_1;
    }
    if (file.open(JORFile::EFlags_WRITE | JORFile::EFlags_UNK_0x4, r27, NULL, NULL, NULL)) {
        const u32 bufSize = 10000;
        u32 size = 0;
        char buffer[bufSize];
        memset(buffer, 0, bufSize);
        size = addStringBinary(buffer, size, bufSize);
        JUT_ASSERT(762, size < bufSize);
        file.writeData(buffer, s16(size));
        file.close();
        OSReport("write append success!::%6d\n", size);
        result = 1;
    } else {
        OSReport("write append failure!\n");
        result = 0;
    }
    return result;
}

BOOL dMpath_HIO_file_base_c::writeBinaryFile(const char* param_1) {
    JORFile file;
    BOOL result = 0;
    const char* r27 = "すべてのファイル(*.*)\0*.*\0";
    if (param_1) {
        r27 = param_1;
    }
    if (file.open(JORFile::EFlags_WRITE | JORFile::EFlags_UNK_0x4, r27, NULL, NULL, NULL)) {
        const u32 bufSize = 2000;
        u32 size = 0;
        char buffer[bufSize];
        memset(buffer, 0, bufSize);
        size = addData(buffer, size, bufSize);
        JUT_ASSERT(794, size < bufSize);
        file.writeData(buffer, s16(size));
        file.close();
        OSReport("write append success!::%6d\n", size);
        result = 1;
    } else {
        OSReport("write append failure!\n");
        result = 0;
    }
    return result;
}

void dMpath_HIO_file_base_c::binaryDump(const void* param_1, u32 param_2) {
    int r26 = 0;
    u8* r30 = (u8*)param_1;
    u8* r25 = r30;
    int r28;
    for (int i = 0; i < param_2; i++, r30++) {
        r28 = i % 8;
        if (r28 == 0) {
            OSReport("%04x : ",i);
        }
        OSReport("%02x", u8(*r30));
        if (r28 == 3) {
            OSReport(" - ");
        } else if (r28 == 7) {
            OSReport("\n");
        } else {
            OSReport(" ");
        }
    }
    if (r28 != 7) {
        OSReport("\n");
    }
    OSReport("startAdr<%08x>dataSize<%d><0x%04x>\n", param_1, param_2, param_2);
}

bool dMpath_HIO_file_base_c::readBinaryFile(const char* param_1)  {
    JORFile file;
    bool result = false;
    const char* r26 = "すべてのファイル(*.*)\0*.*\0";
    if (param_1) {
        r26 = param_1;
    }
    if (file.open(JORFile::EFlags_READ, r26, NULL, NULL, NULL)) {
        s32 r28 = file.getFileSize();
        char* buf = JKR_NEW_ARRAY(char, r28);
        JUT_ASSERT(855, buf != NULL);
        file.readData(buf, r28);
        copyReadBufToData(buf, r28);
        OSReport("write read success!::%6d\n", r28);
        result = true;
        JKR_DELETE_ARRAY(buf);
        buf = NULL;
        file.close();
    } else {
        OSReport("write append failure!\n");
        result = false;
    }
    return result;
}
#endif

void dDrawPath_c::rendering(dDrawPath_c::line_class const* p_line) {
    if (isDrawType(p_line->field_0x0)) {
        int width = getLineWidth(p_line->field_0x1);

        #if TARGET_PC
        f32 height = JUTVideo::getManager()->getRenderHeight() / 448.0f;
        if (height > 1.0f) {
            width /= 2;
        }
        #endif

        if (width > 0 && p_line->mDataNum >= 2) {
#if defined(DUSK_PICA_GAME_DRAW)
            mapLineStrip(p_line->mpData, p_line->mDataNum, width,
                         getLineColor(p_line->field_0x0 & 0x3F, p_line->field_0x1)->r);
#else
            GXSetLineWidth(width, GX_TO_ZERO);
            GXSetTevColor(GX_TEVREG0, *getLineColor(p_line->field_0x0 & 0x3F, p_line->field_0x1));
            GXBegin(GX_LINESTRIP, GX_VTXFMT0, p_line->mDataNum);

            BE(u16)* tmp = p_line->mpData;
            for (int i = 0; i < p_line->mDataNum; i++) {
                GXPosition1x16(*tmp);
                tmp++;
            }
            GXEnd();
#endif
        }
    }
}

void dDrawPath_c::rendering(dDrawPath_c::poly_class const* p_poly) {
    if (isDrawType(p_poly->field_0x0)) {
#if defined(DUSK_PICA_GAME_DRAW)
        const u8 index = getColor(p_poly->field_0x0 & 0x3F)->r;
        if (p_poly->mDataNum >= 3) {
            mapTriangleStrip(p_poly->mpData, p_poly->mDataNum, index);
        }
#else
        GXSetTevColor(GX_TEVREG0, *getColor(p_poly->field_0x0 & 0x3F));

        if (p_poly->mDataNum >= 3) {
            GXBegin(GX_TRIANGLESTRIP, GX_VTXFMT0, p_poly->mDataNum);

            BE(u16)* tmp = p_poly->mpData;
            for (int i = 0; i < p_poly->mDataNum; i++) {
                GXPosition1x16(*tmp);
                tmp++;
            }
            GXEnd();
        }
#endif
    }
}

void dDrawPath_c::rendering(dDrawPath_c::group_class const* p_group) {
    if (isSwitch(p_group)) {
        poly_class* poly = p_group->mpPoly;
        for (int i = 0; i < p_group->mPolyNum; i++) {
            rendering(poly);
            poly++;
        }

        line_class* line = p_group->mpLine;
        for (int i = 0; i < p_group->mLineNum; i++) {
            rendering(line);
            line++;
        }
    }
}

void dDrawPath_c::rendering(dDrawPath_c::floor_class const* p_floor) {
    if (p_floor->mpGroup != NULL) {
        group_class* group = p_floor->mpGroup;

        for (int i = 0; i < p_floor->mGroupNum; i++) {
            rendering(group);
            group++;
        }
    }
}

#ifdef TARGET_PC
u32 dMapRoomPositionBytes(const dDrawPath_c::room_class* room) {
    if (room->mpFloor == NULL || room->mpFloatData == NULL || room->mFloorNum == 0) {
        return 0;
    }
    const dDrawPath_c::group_class* firstGroup = room->mpFloor[0].mpGroup;
    JUT_ASSERT(0, firstGroup != NULL);
    JUT_ASSERT(0, (const u8*)firstGroup >= (const u8*)room->mpFloatData);
    return (const u8*)firstGroup - (const u8*)room->mpFloatData;
}
#endif

void dDrawPath_c::rendering(dDrawPath_c::room_class const* room) {
    JUT_ASSERT(1043, room != NULL);
    if (room != NULL) {
#if defined(DUSK_PICA_GAME_DRAW)
        s_mapPaint.positions = room->mpFloatData;
        s_mapPaint.positionCount = dMapRoomPositionBytes(room) / 8;
#else
        GXSetArray(GX_VA_POS, room->mpFloatData, dMapRoomPositionBytes(room), 8, false);
#endif
        floor_class* floor = room->mpFloor;

        if (floor != NULL) {
            for (int i = 0; i < room->mFloorNum; i++) {
                if (isRenderingFloor(floor->mFloorNo)) {
                    rendering(floor);
                }
                floor++;
            }
        }
    }
}

void dDrawPath_c::drawPath() {
    // Native 3DS: consecutive line strips of one width and colour are drawn
    // as one orthographic line list (CommandStream merge scope); any other
    // GX call inside draws what was collected first. Empty elsewhere.
#if !defined(DUSK_PICA_GAME_DRAW)
    NativeImmediateMerge merge;
#endif
    room_class* room = getFirstRoomPointer();
    while (room != NULL) {
        rendering(room);
        room = getNextRoomPointer();
    }
}

void dRenderingMap_c::makeResTIMG(ResTIMG* p_image, u16 width, u16 height, u8* p_data,
                                  u8* p_palette, u16 param_5) const {
    p_image->format = GX_TF_C8;
    p_image->alphaEnabled = 2;
#if TARGET_PC && !defined(DUSK_TARGET_3DS)
    const auto [rw, rh] = map_render_size_for(width, height);
    p_image->width = rw;
    p_image->height = rh;
#else
    p_image->width = width;
    p_image->height = height;
#endif
    p_image->wrapS = GX_CLAMP;
    p_image->wrapT = GX_CLAMP;
    p_image->indexTexture = true;
    p_image->colorFormat = 2;
    p_image->numColors = param_5 * 4;
    p_image->paletteOffset = p_palette - (u8*)p_image;
    p_image->mipmapEnabled = false;
    p_image->doEdgeLOD = false;
    p_image->biasClamp = false;
    p_image->maxAnisotropy = 0;
    p_image->minFilter = GX_LINEAR;
    p_image->magFilter = GX_LINEAR;
    p_image->minLOD = 0;
    p_image->maxLOD = 0;
    p_image->mipmapCount = 1;
    p_image->LODBias = 0;
    p_image->imageOffset = p_data - (u8*)p_image;
#if defined(DUSK_PICA_GAME_DRAW)
    dMapNative::registerImage(p_image, p_data, p_image->width, p_image->height);
#endif
}

#if defined(DUSK_TARGET_3DS) && !defined(DUSK_PICA_GAME_DRAW)
// GPU guard (gpu_canary_ctru.cpp): the transfer engine stopped twice on this
// console; offscreen targets are left alone and the map keeps its texture.
extern "C" bool duskNativeOffscreenRefused();
#endif

void dRenderingMap_c::renderingMap() {
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(DUSK_PICA_GAME_DRAW)
    auto& trial=dusk::native::map_span::trial;
    const auto start=trial.requested?dusk::native::gxProfileTick():0;
#endif
#if defined(DUSK_TARGET_3DS) && !defined(DUSK_PICA_GAME_DRAW)
    if (duskNativeOffscreenRefused()) {
        return;
    }
#endif
    preRenderingMap();
    if (isDrawPath()) {
        preDrawPath();
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(DUSK_PICA_GAME_DRAW)
        mapBaseCache.begin();
#endif
        beforeDrawPath();
        drawPath();
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(DUSK_PICA_GAME_DRAW)
        mapBaseCache.finish();
#endif
        afterDrawPath();
        postDrawPath();
    }
    postRenderingMap();
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(DUSK_PICA_GAME_DRAW)
    if(trial.requested){
        const auto elapsed=dusk::native::gxProfileTick()-start;
        trial.ticks+=elapsed;
        if(elapsed>trial.peak)trial.peak=elapsed;
        ++trial.pictures;
    }
#endif
}

void dRenderingFDAmap_c::setTevSettingNonTextureDirectColor() const {
#if !defined(DUSK_PICA_GAME_DRAW)
    // Native: each painter call carries its own shading (MapShade).
    GXSetNumTevStages(1);
    GXSetNumChans(1);
    GXSetNumTexGens(0);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
#endif
}

void dRenderingFDAmap_c::setTevSettingIntensityTextureToCI() const {
#if !defined(DUSK_PICA_GAME_DRAW)
    GXSetNumTevStages(2);
    GXSetNumChans(1);
    GXSetNumTexGens(1);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, 60);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    GXSetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_KONST, GX_CC_TEXC, GX_CC_C1);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevColorIn(GX_TEVSTAGE1, GX_CC_CPREV, GX_CC_C2, GX_CC_CPREV, GX_CC_ZERO);
    GXSetTevColorOp(GX_TEVSTAGE1, GX_TEV_COMP_R8_GT, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE,
                    GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_TEXA);
    GXSetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GXSetTevKColorSel(GX_TEVSTAGE0, GX_TEV_KCSEL_1_4);
#endif
}

void dRenderingFDAmap_c::drawBack() const {
#if defined(DUSK_PICA_GAME_DRAW)
    // A quad twice the projected area under the identity matrix: every pixel.
    if (MapPlane* plane = s_mapPaint.plane) {
        std::memset(plane->pixels, getBackColor()->r, u32(plane->width) * plane->height);
    }
#else
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_CLR_RGBA, GX_F32, 0);
    GXSetTevColor(GX_TEVREG0, *getBackColor());
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(-field_0x8, -field_0xc, 0);
    GXPosition3f32(field_0x8, -field_0xc, 0);
    GXPosition3f32(field_0x8, field_0xc, 0);
    GXPosition3f32(-field_0x8, field_0xc, 0);
    GXEnd();
#endif
}

void dRenderingFDAmap_c::preRenderingMap() {
#if defined(DUSK_PICA_GAME_DRAW)
    // The image's plane stands for the EFB (GXCreateFrameBuffer); the ortho
    // projection and identity matrix of drawBack become the painter's view.
    std::memset(&s_mapPaint, 0, sizeof(s_mapPaint));
    MapPlane* plane = mapPlaneOf(field_0x4);
    if (plane != NULL && plane->width == mTexWidth && plane->height == mTexHeight && plane->width != 0 &&
        plane->height != 0 && field_0x8 != 0.0f && field_0xc != 0.0f)
    {
        if (plane->pixels == NULL) {
            plane->pixels = static_cast<u8*>(std::malloc(u32(plane->width) * plane->height));
        }
        if (plane->pixels != NULL) {
            s_mapPaint.plane = plane;
        }
    }
    s_mapPaint.rangeX = field_0x8;
    s_mapPaint.rangeY = field_0xc;
    dMapNative::setView(cMtx_getIdentity());
    drawBack();
#else
#if TARGET_PC && !defined(DUSK_TARGET_3DS)
    const auto [rw, rh] = map_render_size_for(mTexWidth, mTexHeight);
    GXCreateFrameBuffer(rw, rh);
    // Set logical viewport dimensions
    GXSetViewport(0.0f, 0.0f, mTexWidth, mTexHeight, 0.0f, 1.0f);
    GXSetScissor(0, 0, mTexWidth, mTexHeight);
    // Set render viewport dimensions
    GXSetViewportRender(0.0f, 0.0f, rw, rh, 0.0f, 1.0f);
    GXSetScissorRender(0, 0, rw, rh);
#else
#if defined(DUSK_TARGET_3DS)
    GXCreateFrameBuffer(mTexWidth, mTexHeight);
#endif
    GXSetViewport(0.0f, 0.0f, mTexWidth, mTexHeight, 0.0f, 1.0f);
    GXSetScissor(0, 0, mTexWidth, mTexHeight);
#endif
    GXSetNumChans(1);
    GXSetNumTevStages(1);
    GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT_NULL, GX_DF_NONE,
                  GX_AF_NONE);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
    GXSetZCompLoc(GX_TRUE);
    GXSetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
    GXSetBlendMode(GX_BM_NONE, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetFog(GX_FOG_NONE, 0.0f, 0.0f, 0.0f, 0.0f, g_clearColor);
    GXSetCullMode(GX_CULL_NONE);
    GXSetDither(GX_FALSE);
    GXSetNumIndStages(0);
    GXSetClipMode(GX_CLIP_ENABLE);
    setTevSettingNonTextureDirectColor();
    f32 right = field_0x8 * 0.5f;
#if TARGET_PC && !defined(DUSK_TARGET_3DS)
    if (dusk::getSettings().game.enableMirrorMode) {
        right = field_0x8 * -0.5f;
    }
#endif

    f32 top = field_0xc * 0.5f;
    Mtx44 matrix;
    C_MTXOrtho(matrix, top, -top, -right, right, 0.0f, 10000.0f);
    GXSetProjection(matrix, GX_ORTHOGRAPHIC);
    GXLoadPosMtxImm(cMtx_getIdentity(), GX_PNMTX0);
    GXSetCurrentMtx(0);
    drawBack();
#endif
}

void dRenderingFDAmap_c::postRenderingMap() {
#if defined(DUSK_PICA_GAME_DRAW)
    // GXCopyTex: the painted indices become the image, resolved through its
    // palette by the engine.
    if (MapPlane* plane = s_mapPaint.plane) {
        plane->lastPaint = ++s_mapPaintClock;
        mapPublish(*plane, true);
    }
    std::memset(&s_mapPaint, 0, sizeof(s_mapPaint));
#else
    GXSetCopyFilter(GX_FALSE, NULL, GX_FALSE, NULL);
#if TARGET_PC && !defined(DUSK_TARGET_3DS)
    const auto [rw, rh] = map_render_size_for(mTexWidth, mTexHeight);
    GXSetTexCopySrc(0, 0, rw, rh);
    GXSetTexCopyDst(rw, rh, GX_CTF_R8, GX_FALSE);
    GXCopyTex(field_0x4, GX_TRUE);
    GXRestoreFrameBuffer();
#else
    GXSetTexCopySrc(0, 0, mTexWidth, mTexHeight);
    GXSetTexCopyDst(mTexWidth, mTexHeight, GX_CTF_R8, GX_FALSE);
    GXCopyTex(field_0x4, GX_TRUE);
#if defined(DUSK_TARGET_3DS)
    GXRestoreFrameBuffer();
#endif
#endif
    GXPixModeSync();
    GXSetClipMode(GX_CLIP_ENABLE);
    GXSetDither(GX_TRUE);
#endif
    dComIfGp_getCurrentGrafPort()->setup2D();
}

DUSK_GAME_DATA dMpath_n::dTexObjAggregate_c dMpath_n::m_texObjAgg;

void dRenderingFDAmap_c::renderingDecoration(dDrawPath_c::line_class const* p_line) {
    s32 width = getDecorationLineWidth(p_line->field_0x1);
    if (width <= 0) {
        return;
    }

#if defined(DUSK_PICA_GAME_DRAW)
    // The TARGET_PC path below: segments in C0 (alpha KONST passes), then
    // points of the 16x16 circle, C1 = line colour - 4 plus a quarter of
    // the texel, alpha the texel.
    if (s_mapPaint.plane == NULL) {
        return;
    }
    {
        const BE(u16)* data = p_line->mpData;
        const s32 count = p_line->mDataNum;
        const GXColor lineColor = *getDecoLineColor(p_line->field_0x0 & 0x3f, p_line->field_0x1);
        for (int i = 0; i < count - 1; i++) {
            f32 ax, ay, bx, by;
            if (mapPosition(data[i], ax, ay) && mapPosition(data[i + 1], bx, by)) {
                mapSegment(ax, ay, bx, by, width, lineColor.r);
            }
        }
        const MapShade point = {MAP_DECORATION, 0, u8(lineColor.r - 4), 0, s_mapIcons[6],
                                dusk::native::prefs::current.hqMarkers ? 6 : 0};
        for (int i = 0; i < count; i++) {
            f32 x, y;
            if (mapPosition(data[i], x, y)) {
                mapPoint(x, y, width, point);
            }
        }
    }
#else
    setTevSettingIntensityTextureToCI();
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_INDEX16);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_POS_XYZ, GX_F32, 0);
    GXSetNumTevStages(1);
    GXLoadTexObj(dMpath_n::m_texObjAgg.getTexObjPointer(6), GX_TEXMAP0);

    BE(u16)* data_p = p_line->mpData;
    s32 data_num = p_line->mDataNum;
    GXSetLineWidth(width, GX_TO_ONE);
    GXSetPointSize(width, GX_TO_ONE);
    GXColor lineColor = *getDecoLineColor(p_line->field_0x0 & 0x3f, p_line->field_0x1);
    GXSetTevColor(GX_TEVREG0, lineColor);
    lineColor.r = lineColor.r - 4;
    GXSetTevColor(GX_TEVREG1, lineColor);

#if TARGET_PC
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXBegin(GX_LINESTRIP, GX_VTXFMT0, 2 * (data_num - 1));
    for (int i = 0; i < data_num - 1; i++) {
        GXPosition1x16(data_p[i]);
        GXTexCoord2f32(0, 0);
        GXPosition1x16(data_p[i + 1]);
        GXTexCoord2f32(0, 0);
    }
    GXEnd();

    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_KONST, GX_CC_TEXC, GX_CC_C1);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_TEXA);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXBegin(GX_POINTS, GX_VTXFMT0, data_num);
    for (int i = 0; i < data_num; i++) {
        GXPosition1x16(data_p[i]);
        GXTexCoord2f32(0, 0);
    }
    GXEnd();
#else
    for (int i = 0; i < data_num; i++) {
        if (i < data_num - 1) {
            GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
            GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE,
                            GX_TEVPREV);
            GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST);
            GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE,
                            GX_TEVPREV);
            GXBegin(GX_LINESTRIP, GX_VTXFMT0, 2);
            GXPosition1x16(data_p[0]);
            GXTexCoord2f32(0, 0);
            GXPosition1x16(data_p[1]);
            GXTexCoord2f32(0, 0);
            GXEnd();
        }
        GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_KONST, GX_CC_TEXC, GX_CC_C1);
        GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_TEXA);
        GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

        GXBegin(GX_POINTS, GX_VTXFMT0, 1);
        GXPosition1x16(data_p[0]);
        GXTexCoord2f32(0, 0);
        GXEnd();
        data_p++;
    }
#endif

    setTevSettingNonTextureDirectColor();
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_INDEX16);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_CLR_RGB, GX_F32, 0);
#endif
}

const GXColor* dRenderingFDAmap_c::getDecoLineColor(int param_0, int param_1) {
    return getLineColor(param_0, param_1);
}

s32 dRenderingFDAmap_c::getDecorationLineWidth(int param_0) {
    return getLineWidth(param_0);
}
