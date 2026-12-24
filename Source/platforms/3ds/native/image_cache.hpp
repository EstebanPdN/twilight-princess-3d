#pragma once
// Original images (BTI: header, texels, optional palette) as native PICA
// textures, for the code that draws with its own images: 2D panes and fonts,
// particles, effects. An image is converted once, at its first use (packed
// on the console, image_pack.hpp, or copied from the Mac's image bank,
// image_bank.hpp: PICA tiled storage, compact formats), and answered from
// the cache afterwards while its identity and a sampled fingerprint of its
// bytes hold. Nothing is translated per draw.
#include "contracts.hpp"
#include "image_reach.hpp"
#include <span>
namespace dusk::pica {class Renderer;}
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
namespace dusk::pica {
// What a flat draw takes from an earlier one instead of working it out again
// (recallLook, an image sampled in this picture). mode 0: as every build; 1:
// nothing (A/B "flatrecall", the control); 2: both ways, compared
// ("flatverify", dev_console.cpp). Owner thread.
struct Recall {unsigned mode,looks,images,different;};
inline Recall recall{};
}
#endif
namespace dusk::pica::images {
// The image bank of the formats the console does not pack (images.dni of
// data.twilight, image_bank.hpp). Once at start, after the log is set.
bool openBank();
struct BankStatistics {
    unsigned long packed,fromBank,missing,chunkReads,directReads,fromWindow;
    std::uint64_t bytesRead,readMicroseconds;
};
BankStatistics bankStatistics();
// Texture bytes the cache may hold (the renderer budget adds them to the models').
inline constexpr std::size_t budgetBytes=2u<<20;
struct View {
    TextureHandle texture{};
    // Texel extent of the image inside its power-of-two storage: UV scale.
    float scaleU=1,scaleV=1;
    std::uint16_t width{},height{};
    std::uint8_t mipLevels=1;
    bool padded{};
    // One channel (TextureFormat::l8): the image's alpha is the red value.
    bool intensity{};
    // The texture has one level more than the image: its first at half the
    // size, for a caller that draws it that small (sampler() leaves it out).
    bool halved{};
};
// Optional palette that does not live in the image's own file (a TLUT object).
struct Palette {
    std::span<const std::uint8_t> entries{};
    std::uint8_t format{}; // authored palette format (IA8, RGB565, RGB5A3)
    std::uint16_t count{};
};
// Owner thread of the renderer. identity: the image's header address (what
// the game passes around). header: the 32-byte authored header followed, at
// its own offsets, by the texels and the palette. mutablePixels: images the
// game writes at run time (their bytes are sampled again at every use; those
// of the others at the first use in each picture).
// beforeRenderer: empties the draw queue. An image whose bytes changed calls it
// before its old texture goes; a new one does not wait (make).
// intensity: the caller's combiner can take the alpha from the red value, so
// an I8 image is stored as one byte a texel instead of the same byte twice:
// half the memory the texture unit reads (view.intensity says it was). One
// without levels of its own gets the level view.halved describes.
bool acquire(Renderer&,const void* header,View&,const Palette* palette=nullptr,bool mutablePixels=false,void (*beforeRenderer)()=nullptr,
             bool intensity=false);
// Texels without a header (font pages, the cape): GX format code, size and,
// for C4/C8/C14X2 texels, the palette they index (entries, format, count).
bool acquireRaw(Renderer&,const void* texels,unsigned format,unsigned width,unsigned height,View&,bool mutablePixels=false,
                void (*beforeRenderer)()=nullptr,const Palette* palette=nullptr);
// A new texture made of the texels `fill` writes. The draws queued before run
// on: Renderer::admitTexture takes a slot and memory none of them names. What
// it refuses goes the old way: the queue empties first (beforeRenderer), then
// createTexture tries (failure(): why not). For images made outside this cache
// too.
TextureHandle make(Renderer&,const TextureInfo&,bool (*fill)(void*,std::span<std::byte>),void* context,void (*beforeRenderer)());
template<class Fill> TextureHandle make(Renderer& r,const TextureInfo& info,Fill& fill,void (*beforeRenderer)()){
    return make(r,info,[](void* c,std::span<std::byte> texels){return (*static_cast<Fill*>(c))(texels);},&fill,beforeRenderer);
}
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
// Every new image waits for the queued draws, as before admitTexture
// (flat-wait.txt, like source_material.hpp newLooksWait).
inline bool newImagesWait{};
#else
constexpr bool newImagesWait=false;
#endif
// Where one of these images has how much alpha, worked out at the first call;
// the last 64 stay. Null: a format that does not say (image_pack.hpp reach),
// levels of its own, or no image of this cache.
const Reach* reach(Renderer&,const View&);
// The bytes behind an identity changed: looked up again on the next use.
void forget(const void* identity);
// The game rewrote an image's pixels, or released the memory that held it.
void invalidate(const void* header);
void invalidateRange(const void* begin,const void* end);
// The renderer's context ends.
void forgetAll();
// made: textures of make(). waited: the draw queue emptied, for one of them or
// for changed bytes. beside: refused beside the queued draws (the old way next).
struct Statistics {unsigned long lookups,converted,refused,evicted,stale,hits,made,waited,beside;unsigned resident;std::size_t bytes;};
Statistics statistics();
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
// The images packed on the console since the last call (game thread): how many,
// their stored texels, the ticks of all and of the longest. With i4-tiles.txt 2
// also texel by texel: those ticks, and the images whose bytes differ.
struct Packing {unsigned images,texels,different;std::uint64_t ticks,longest,slowTicks,slowLongest;};
Packing takePacking();
#endif
const char* failure();
// Authored sampler of an image (wrap, filters, LOD) as the native sampler of
// a unit. wrap: 0 clamp, 1 repeat, 2 mirror. filter: authored min/mag codes.
Sampler sampler(const View&,unsigned wrapS,unsigned wrapT,unsigned minFilter,unsigned magFilter);
}
