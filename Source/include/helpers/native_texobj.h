#pragma once
// Texture and palette descriptors as plain data (dtexobj).
//
// The game keeps its textures in GXTexObj / GXTlutObj records: an image
// address, its size, format, wrap and filters. In the GX build these calls
// are the GX entry points (the translator registers the image with the GPU).
// In the native build (DUSK_PICA_GAME_DRAW) nothing is registered: the native
// engine reads the game's images itself (image_cache.hpp), so a descriptor
// only has to remember what the game told it, for the game's own getters.
// The GX names stay out of the native build.
#include "dolphin/types.h"
#include "dolphin/gx/GXEnum.h"
#include "dolphin/gx/GXStruct.h"
#include <cstring>

#if defined(DUSK_PICA_GAME_DRAW)
namespace dtexobj {
struct Desc {
    u32 magic;
    const void* image;
    const void* header;  // the BTI (ResTIMG) the image belongs to, or null
    u16 width, height;
    u8 format, wrapS, wrapT, mipmap;
    u8 minFilter, magFilter, edgeLod, biasClamp;
    u8 anisotropy, indexed, pad0, pad1;
    u32 tlut;
    f32 minLod, maxLod, bias;
};
struct TlutDesc {
    const void* palette;
    u16 entries;
    u8 format, pad;
};
static_assert(sizeof(Desc) <= sizeof(GXTexObj), "descriptor fits the game's record");
static_assert(sizeof(TlutDesc) <= sizeof(GXTlutObj), "palette descriptor fits the game's record");
constexpr u32 kMagic = 0x44545831;  // 'DTX1'

inline Desc* desc(GXTexObj* o) { return reinterpret_cast<Desc*>(o); }
inline const Desc* desc(const GXTexObj* o) { return reinterpret_cast<const Desc*>(o); }

inline void init(GXTexObj* o, const void* image, u16 width, u16 height, u32 format, GXTexWrapMode s,
                 GXTexWrapMode t, GXBool mipmap) {
    std::memset(o, 0, sizeof(GXTexObj));
    Desc* d = desc(o);
    d->magic = kMagic;
    d->image = image;
    d->width = width;
    d->height = height;
    d->format = u8(format);
    d->wrapS = u8(s);
    d->wrapT = u8(t);
    d->mipmap = mipmap;
    d->minFilter = mipmap ? GX_LIN_MIP_LIN : GX_LINEAR;
    d->magFilter = GX_LINEAR;
}
inline void initCI(GXTexObj* o, const void* image, u16 width, u16 height, GXCITexFmt format, GXTexWrapMode s,
                   GXTexWrapMode t, GXBool mipmap, u32 tlut) {
    init(o, image, width, height, u32(format), s, t, mipmap);
    desc(o)->indexed = 1;
    desc(o)->tlut = tlut;
}
inline void initLOD(GXTexObj* o, GXTexFilter minFilter, GXTexFilter magFilter, f32 minLod, f32 maxLod, f32 bias,
                    GXBool biasClamp, GXBool edgeLod, GXAnisotropy anisotropy) {
    Desc* d = desc(o);
    d->minFilter = u8(minFilter);
    d->magFilter = u8(magFilter);
    d->minLod = minLod;
    d->maxLod = maxLod;
    d->bias = bias;
    d->biasClamp = biasClamp;
    d->edgeLod = edgeLod;
    d->anisotropy = u8(anisotropy);
}
inline void initTlut(GXTexObj* o, u32 tlut) { desc(o)->tlut = tlut; }
inline void setHeader(GXTexObj* o, const void* header) { desc(o)->header = header; }
inline void destroy(GXTexObj* o) { std::memset(o, 0, sizeof(GXTexObj)); }
inline bool valid(const GXTexObj* o) { return desc(o)->magic == kMagic; }
inline u16 width(const GXTexObj* o) { return valid(o) ? desc(o)->width : 0; }
inline u16 height(const GXTexObj* o) { return valid(o) ? desc(o)->height : 0; }
inline GXTexWrapMode wrapS(const GXTexObj* o) { return GXTexWrapMode(valid(o) ? desc(o)->wrapS : 0); }
inline GXTexWrapMode wrapT(const GXTexObj* o) { return GXTexWrapMode(valid(o) ? desc(o)->wrapT : 0); }
inline u32 tlut(const GXTexObj* o) { return valid(o) ? desc(o)->tlut : 0; }
inline const void* image(const GXTexObj* o) { return valid(o) ? desc(o)->image : nullptr; }
inline const void* header(const GXTexObj* o) { return valid(o) ? desc(o)->header : nullptr; }
inline u32 format(const GXTexObj* o) { return valid(o) ? desc(o)->format : 0; }

inline void tlutInit(GXTlutObj* o, const void* palette, GXTlutFmt format, u16 entries) {
    std::memset(o, 0, sizeof(GXTlutObj));
    auto* d = reinterpret_cast<TlutDesc*>(o);
    d->palette = palette;
    d->format = u8(format);
    d->entries = entries;
}
inline void tlutInitData(GXTlutObj* o, const void* palette) { reinterpret_cast<TlutDesc*>(o)->palette = palette; }
inline void tlutDestroy(GXTlutObj* o) { std::memset(o, 0, sizeof(GXTlutObj)); }

// The bytes of a tiled GX image (GXGetTexBufferSize): every level, down to
// 1x1 when mipmapped (maxLod levels), occupies whole tiles.
inline u32 bufferSize(u16 width, u16 height, u32 format, GXBool mipmap, u8 maxLod) {
    unsigned shiftX = 2, shiftY = 2;
    switch (format) {
    case GX_TF_I4: case GX_TF_C4: case GX_TF_CMPR: case GX_CTF_R4: case GX_CTF_Z4:
        shiftX = 3; shiftY = 3; break;
    case GX_TF_I8: case GX_TF_IA4: case GX_TF_C8: case GX_TF_Z8: case GX_CTF_RA4:
    case GX_CTF_A8: case GX_CTF_R8: case GX_CTF_G8: case GX_CTF_B8: case GX_CTF_Z8M: case GX_CTF_Z8L:
        shiftX = 3; shiftY = 2; break;
    default:
        shiftX = 2; shiftY = 2; break;
    }
    const u32 tileBytes = (format == GX_TF_RGBA8 || format == GX_TF_Z24X8) ? 64 : 32;
    u32 size = 0;
    unsigned levels = mipmap ? maxLod : 1;
    while (levels--) {
        size += tileBytes * ((width + (1u << shiftX) - 1) >> shiftX) * ((height + (1u << shiftY) - 1) >> shiftY);
        if (width == 1 && height == 1) break;
        width = width > 1 ? width / 2 : 1;
        height = height > 1 ? height / 2 : 1;
    }
    return size;
}
}  // namespace dtexobj
#else
#include "dolphin/gx.h"
namespace dtexobj {
inline void init(GXTexObj* o, const void* image, u16 width, u16 height, u32 format, GXTexWrapMode s,
                 GXTexWrapMode t, GXBool mipmap) {
    GXInitTexObj(o, const_cast<void*>(image), width, height, GXTexFmt(format), s, t, mipmap);
}
inline void initCI(GXTexObj* o, const void* image, u16 width, u16 height, GXCITexFmt format, GXTexWrapMode s,
                   GXTexWrapMode t, GXBool mipmap, u32 tlut) {
    GXInitTexObjCI(o, const_cast<void*>(image), width, height, format, s, t, mipmap, tlut);
}
inline void initLOD(GXTexObj* o, GXTexFilter minFilter, GXTexFilter magFilter, f32 minLod, f32 maxLod, f32 bias,
                    GXBool biasClamp, GXBool edgeLod, GXAnisotropy anisotropy) {
    GXInitTexObjLOD(o, minFilter, magFilter, minLod, maxLod, bias, biasClamp, edgeLod, anisotropy);
}
inline void initTlut(GXTexObj* o, u32 tlut) { GXInitTexObjTlut(o, tlut); }
inline void destroy(GXTexObj* o) { GXDestroyTexObj(o); }
inline u16 width(GXTexObj* o) { return GXGetTexObjWidth(o); }
inline u16 height(GXTexObj* o) { return GXGetTexObjHeight(o); }
inline GXTexWrapMode wrapS(GXTexObj* o) { return GXGetTexObjWrapS(o); }
inline GXTexWrapMode wrapT(GXTexObj* o) { return GXGetTexObjWrapT(o); }
inline u32 tlut(GXTexObj* o) { return GXGetTexObjTlut(o); }
inline void tlutInit(GXTlutObj* o, const void* palette, GXTlutFmt format, u16 entries) {
    GXInitTlutObj(o, const_cast<void*>(palette), format, entries);
}
inline void tlutInitData(GXTlutObj* o, const void* palette) { GXInitTlutObjData(o, const_cast<void*>(palette)); }
inline void tlutDestroy(GXTlutObj* o) { GXDestroyTlutObj(o); }
inline u32 bufferSize(u16 width, u16 height, u32 format, GXBool mipmap, u8 maxLod) {
    return GXGetTexBufferSize(width, height, format, mipmap, maxLod);
}
}  // namespace dtexobj
#endif
