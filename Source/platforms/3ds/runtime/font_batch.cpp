#include "font_batch.hpp"
#if !defined(DUSK_PICA_GAME_DRAW)
#include <dolphin/gx.h>
#endif
namespace dusk::native {
void FontBatch::flush(){
    if(!count)return;
    if(fontBatchNative&&info.texels&&info.texels==texture&&info.width&&fontBatchNative(quads.data(),count,info)){count=0;return;}
#if defined(DUSK_PICA_GAME_DRAW)
    // Native build: no GX to fall back to; a run the native text refuses is
    // not drawn.
    count=0;
#else
    GXBegin(GX_QUADS,GX_VTXFMT0,count*4);
    for(unsigned i=0;i<count;++i){const auto& q=quads[i];
        GXPosition3f32(q.left,q.top,0);GXColor1u32(q.colors[0]);GXTexCoord2u16(q.uv[0],q.uv[1]);
        GXPosition3f32(q.right,q.top,0);GXColor1u32(q.colors[1]);GXTexCoord2u16(q.uv[2],q.uv[1]);
        GXPosition3f32(q.right,q.bottom,0);GXColor1u32(q.colors[3]);GXTexCoord2u16(q.uv[2],q.uv[3]);
        GXPosition3f32(q.left,q.bottom,0);GXColor1u32(q.colors[2]);GXTexCoord2u16(q.uv[0],q.uv[3]);
    }
    GXEnd();count=0;
#endif
}
}
