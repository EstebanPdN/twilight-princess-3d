#pragma once
#include <algorithm>
#include <cstdint>
namespace dusk::pica::snapshot {
// The disc specifies texel offsets in a 304 x 224 copy. Preserve those
// units in the animation and render one physical sample per LCD pixel.
// Both layouts fit the same 512 x 256 allocation.
constexpr unsigned storageW=512, storageH=256, imageW=304, imageH=224;
constexpr unsigned lcdW=400, lcdH=240;
static_assert(lcdW<=storageW && lcdH<=storageH);
constexpr float scaleX=float(lcdW)/imageW, scaleY=float(lcdH)/imageH;
// PICA uses physical addresses in eight-byte units. Both images belong to
// the renderer. A mono picture must invalidate the previous stereo pair.
struct Eyes {
    std::uint32_t right{},left{};
    std::uint64_t picture{};
    bool select(const std::uint32_t* textures,std::uint32_t* replacements,std::uint64_t frame)const{
        if(!left||!right||frame!=picture)return false;
        bool changed=false;
        for(unsigned k=0;k<3;++k)if(textures[k]==right){replacements[k]=left;changed=true;}
        return changed;
    }
};
#if defined(__3DS__)
inline Eyes eyes;
inline thread_local bool projectedCopy=false;
#endif
struct Layout { float x, y; bool classic = false; };
constexpr Layout layout(unsigned width,unsigned height) {
    return width==imageW && height==imageH ? Layout{scaleX,scaleY} : Layout{1,1};
}
// Past the image a copy repeats its last column and row, as GX clamps there,
// over this many of the image's texels. No reader goes further: the disc's
// models and particles read the copy in their own place on the screen, and
// their widest warp is 16 texels (ef_nsbarrier01).
constexpr float edge=16;
// Where that ends in the storage, with the half texel a linear filter adds.
constexpr unsigned end(unsigned size,float scale,unsigned storage) {
    const float at=(size+edge)*scale+.5f;
    const auto whole=unsigned(at);
    return std::min(storage,whole+(at>whole));
}
// A picture's first copy, which the refracting water and the heat haze read,
// is half the screen and goes through the linear filter: the original's is half
// its frame, the Mac build's half its picture. In one as large as the screen
// every bright patch of a water stays a grain of single pixels (F_SP113). The
// later copies are as large as the screen, as in the Mac build.
enum class Size:std::uint8_t {lcd,disc,half};
constexpr Layout smaller(Size size) {
    return size==Size::half ? Layout{.5f*lcdW/imageW,.5f*lcdH/imageH} : Layout{1,1};
}
// A copy's horizontal coordinate over one unit of clip space: half its image.
// It grows against clip Y (the left eye's row, gpu_canary_ctru.cpp).
// In 4:3 the game still produces UVs in [0,1]. The copied image must
// cover just the 320 active columns. The pillarboxes are never scene data.
constexpr unsigned inset(bool classic) { return classic ? 40u : 0u; }
constexpr unsigned span(bool classic) { return lcdW - 2*inset(classic); }
constexpr float sourceX(float x, float canvas, bool classic) {
    return inset(classic) + x * span(classic) / canvas;
}
constexpr float perNdc(const Layout& copy) {
    return -.5f*imageW*copy.x/storageW * (float(lcdW)/span(copy.classic));
}
#if defined(DUSK_GAME_DIAGNOSTICS)
// A/B "snapshothalf": B takes the first one as large as the screen too. So does
// B of "snapshotsize", whose A takes it at the disc's 304 x 224.
inline Size wanted=Size::half;                // Game thread, as the next line.
inline unsigned smallerCopies=0,fullCopies=0; // DLSNAPSHOT
#else
constexpr Size wanted=Size::half;
#endif
// The layout of the copy the image holds as the drawing side goes on, set by
// the copy's own record.
inline Layout drawn{scaleX,scaleY};
}
