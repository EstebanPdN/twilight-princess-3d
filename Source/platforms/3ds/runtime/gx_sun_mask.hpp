#pragma once
#include "gx_material.hpp"
#include "gx_state.hpp"
#include <cstring>

namespace dusk::native::gx::sunmask {

// F_SP103 and Death Mountain. The middle TEV stage adds K1.r to a
// projected image, clamps the sum into C2 and passes APREV unchanged.
// When the sum is always white, the next stage can use ONE directly.
// Keep the raster, the base map and both alpha operations intact.
inline bool matches(const MaterialState& m){
    if(m.stageCount!=3||m.indirectCount||m.texgenCount!=2||!m.channelCount||
       !(m.swapValid&1)||m.swaps[0]!=std::array<std::uint8_t,4>{0,1,2,3}||
       (m.konstValid&11)!=11||!(m.colorValid&2))return false;
    constexpr std::array<std::uint8_t,4> rgb[]={{15,8,10,15},{15,12,14,8},{14,6,0,2}};
    constexpr std::array<std::uint8_t,4> alpha[]={{7,5,4,7},{7,7,7,0},{7,6,0,7}};
    for(unsigned i=0;i<3;++i){
        const auto& t=m.stages[i];const auto& c=t.colorOp;const auto& a=t.alphaOp;
        if(t.color!=rgb[i]||t.alpha!=alpha[i]||t.indirect||t.rasterSwap||t.textureSwap||
           c.operation||c.bias||c.scale!=(i==2?2:0)||!c.clamp||c.output!=(i==1?3:0)||
           a.operation||a.bias||a.scale||a.output||(i==0&&!a.clamp))return false;
        if(i<2&&(!t.textureEnabled||t.texture!=i||t.coordinate!=i))return false;
    }
    return m.stages[0].raster==0&&m.stages[1].konstColor==17&&!m.stages[2].textureEnabled&&
           m.stages[2].konstColor==12&&m.stages[2].konstAlpha==31;
}

// The low nibble is intensity. For K1.r >= 188, intensity >= 4/15
// puts every endpoint above 255/255, including every stored mip.
// A bilinear or trilinear blend stays inside that interval. A handle
// identifies one registration for its lifetime and is never recycled.
// Writable textures are inspected anew, even on a consecutive use.
struct Scan {
    TextureHandle handle{};
    bool proven{};
    bool saturated(const Texture& tex,unsigned k){
        if(k==255)return true;
        if(k<188||k>255||tex.format!=2||tex.width!=128||tex.height!=128||tex.mipCount!=3||
           tex.image.size()!=21504||tex.minLod>tex.maxLod||tex.maxLod>=tex.mipCount||
           tex.minFilter>5||tex.magFilter>1||tex.wrapS>2||tex.wrapT>2)return false;
        if(tex.immutablePixels&&tex.handle&&tex.handle==handle)return proven;
        std::uint32_t all=0x01010101;
        for(unsigned i=0;i<tex.image.size();i+=4){
            std::uint32_t word;std::memcpy(&word,tex.image.data()+i,4);
            all&=(word>>2)|(word>>3);
            if(all!=0x01010101)break;
        }
        const bool ok=all==0x01010101;
        if(tex.immutablePixels&&tex.handle){handle=tex.handle;proven=ok;}
        return ok;
    }
};
inline bool reduce(MaterialState& m,Scan& scan,const Texture& tex){
    if(!matches(m)||!scan.saturated(tex,m.konst[1][0]))return false;
    m.stages[1]=m.stages[2];
    m.stages[1].color[1]=12; // GX_CC_ONE
    m.stageCount=2;
    return true;
}
}
