#pragma once
#include <array>
#include <cstdint>

namespace dusk::native {
// Scoped to one original font parse. Positions, UVs and all four colors are
// copied at emission time; only adjacent glyphs with the same page are grouped.
// The caller flushes before any texture mutation or graphics-state change.
struct FontQuad {
    float left,top,right,bottom;
    std::array<std::uint32_t,4> colors;
    std::array<std::uint16_t,4> uv; // left, top, right, bottom
};
// Native PICA text (J2DNative.cpp): draws a run of glyph quads with the
// current text program; false sends them to GX. Set at startup.
struct FontImage {const void* texels;unsigned format,width,height;bool mutablePixels;};
inline bool (*fontBatchNative)(const FontQuad*,unsigned,const FontImage&)=nullptr;
// A font cache page was rewritten (JUTCacheFont).
inline void (*fontImageChanged)(const void*)=nullptr;
class FontBatch {
public:
    FontBatch()=default;
    FontBatch(const FontBatch&)=delete;
    FontBatch& operator=(const FontBatch&)=delete;
    ~FontBatch(){flush();}
    bool selectTexture(const void* image,unsigned format=0,unsigned width=0,unsigned height=0,bool mutablePixels=false){
        if(image==texture&&texture)return false;
        flush();texture=image;info={image,format,width,height,mutablePixels};return true;
    }
    void boundary(){flush();texture=nullptr;}
    void append(const FontQuad& quad){
        if(count==quads.size())flush();
        quads[count++]=quad;
    }
    void flush();
private:
    std::array<FontQuad,32> quads;
    unsigned count{};
    const void* texture{};
    FontImage info{};
};
}
