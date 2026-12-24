#pragma once
#include "gx_commands.hpp"
#include "gx_pica_material.hpp"
#include "gx_texture_commands.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace dusk::native::gx::spirit {

// In the light-spirit material, two R8 > HALF predicates choose the detail
// colour and gate an animated highlight. They use clamped, untransformed
// TEX0. A mesh whose entire UV footprint selects the low branch on BOTH
// images needs neither detail, highlight nor the two predicate samples.
inline bool matches(const MaterialState& s){
    if((s.stageCount!=5&&s.stageCount!=6)||s.texgenCount!=(s.stageCount==6?7:5)||
       s.indirectCount!=(s.stageCount==6?1:0)||!(s.swapValid&1)||s.swaps[0]!=std::array<u8,4>{0,1,2,3}||
       !(s.colorValid&4)||(s.konstValid&10)!=10)return false;
    constexpr std::array<u8,4> rgb[]={{4,14,8,15},{8,13,12,15},{6,8,0,15},
                                      {15,14,8,15},{8,13,0,6},{0,15,15,15}};
    constexpr std::array<u8,4> pass{0,7,7,7},zero{7,7,7,7},scale{7,0,4,7};
    constexpr unsigned slot[]{0,3,1,4,2,5};
    const bool independent=s.stages[4].alpha==std::array<u8,4>{6,7,7,7};
    if(!independent&&s.stageCount!=6)return false;
    for(unsigned i=0;i<s.stageCount;++i){
        const auto& t=s.stages[i];const auto& c=t.colorOp;const auto& a=t.alphaOp;
        if(!t.textureEnabled||t.texture!=slot[i]||t.coordinate!=slot[i]||t.textureSwap||
           t.indirect!=(i==5?0x270u:0u)||t.color!=rgb[i]||c.operation!=(i==1||i==4?8:0)||
           c.bias||c.scale||!c.clamp||c.output!=(i==0||i==2?3:0)||
           a.operation||a.bias||a.scale||!a.clamp||a.output)return false;
        if(!i){
            if(t.konstColor!=13)return false;
            if(s.stageCount==6){
                if(t.alpha!=std::array<u8,4>{4,7,6,7}||t.konstAlpha!=31)return false;
            }else if(t.alpha!=zero)return false;
        }else if(i==4&&independent){if(t.konstAlpha!=31)return false;}
        else if(t.alpha!=(i==5?scale:independent?zero:pass))return false;
    }
    return true;
}
struct Bounds {
    std::array<float,2> low{1,1},high{0,0};
    bool extend(const float* uv){
        for(unsigned i=0;i<2;++i){
            const float x=uv[i];
            if(!(x>=0&&x<=1))return false;
            low[i]=std::min(x,low[i]);high[i]=std::max(x,high[i]);
        }
        return true;
    }
};
inline bool bounds(const CommandDraw& draw,Bounds& box){
    const auto& r=draw.registers;
    const unsigned stride=draw.plan.packedStride();
    if(!r.matrixIndexValid[0]||!stride||!draw.vertexCount||draw.vertexCount>draw.vertices.size()/stride)return false;
    for(unsigned c:{2u,3u}){
        if(!r.xfValid[0x1040+c]||!r.xfValid[0x1050+c]||(r.xf[0x1040+c]&0xfff)!=0x280||
           r.xf[0x1050+c]!=61)return false;
    }
    for(unsigned i=0;i<draw.vertexCount;++i){
        DecodedVertex v;
        if(!draw.vertex(i,v)||!(v.present&(1u<<GX_VA_TEX0)))return false;
        for(unsigned c:{2u,3u}){
            const unsigned m=v.present&(1u<<(GX_VA_TEX0MTXIDX+c))?v.matrix[1+c]:(r.matrixIndex[0]>>(6+6*c))&63;
            if(m!=60)return false;
        }
        if(!box.extend(v.texcoord[0]))return false;
    }
    return true;
}
// GX I4 uses 8x8 tiles, high nibble first. A zero top bit means at
// most 119/255. Both bilinear interpolation and a blend of adjacent
// levels preserve that strict bound. Test every authored level and
// include two extra texels around the edges for coordinate rounding.
inline bool low(const Texture& texture,const Bounds& box){
    if(texture.width!=256||texture.height!=256||texture.format!=0||texture.wrapS||texture.wrapT||
       !texture.mipCount||texture.mipCount>2||texture.maxLod>=texture.mipCount||
       texture.minLod>texture.maxLod||texture.minFilter>5||texture.magFilter>1)return false;
    for(unsigned axis=0;axis<2;++axis)
        if(!(0<=box.low[axis]&&box.low[axis]<=box.high[axis]&&box.high[axis]<=1))return false;
    auto bytes=texture.image;
    for(unsigned level=0;level<texture.mipCount;++level){
        const unsigned size=256u>>level,length=size*size/2;
        if(bytes.size()<length)return false;
        const auto start=[&](unsigned i){return unsigned(std::max(0,int(box.low[i]*size)-2));};
        const auto end=[&](unsigned i){return std::min(size-1,unsigned(box.high[i]*size)+2);};
        const unsigned left=start(0),right=end(0),top=start(1),bottom=end(1);
        for(unsigned ty=top/8;ty<=bottom/8;++ty)for(unsigned tx=left/8;tx<=right/8;++tx){
            const auto* tile=bytes.data()+32*(ty*(size/8)+tx);
            const unsigned x0=std::max(left,tx*8)-tx*8,x1=std::min(right,tx*8+7)-tx*8;
            const unsigned y0=std::max(top,ty*8)-ty*8,y1=std::min(bottom,ty*8+7)-ty*8;
            if(!x0&&x1==7){
                std::uint32_t bits=0;
                for(unsigned y=y0;y<=y1;++y){
                    std::uint32_t row;std::memcpy(&row,tile+4*y,4);bits|=row;
                }
                if(bits&0x88888888u)return false;
            }else for(unsigned y=y0;y<=y1;++y)for(unsigned x=x0;x<=x1;++x)
                if(tile[4*y+x/2]&(x&1?8:128))return false;
        }
        bytes=bytes.subspan(length);
    }
    return bytes.empty();
}
// Caller has proved the coordinate footprint and validated all original
// inputs, including the stages whose branches are unreachable. Keep the
// moving alpha mask on its authored coordinate with its indirect warp.
inline bool plan(const MaterialState& state,const Bounds& uv,const Texture& first,const Texture& second,
                 PicaMaterialPlan& out){
    if(!matches(state)||!low(first,uv)||!low(second,uv))return false;
    const bool independent=state.stages[4].alpha[0]==6;
    const auto& base=state.colors[2];
    for(unsigned c=0;c<3;++c)if(base[c]<0||base[c]>255)return false;
    const MaterialInput k{MaterialSource::constant,MaterialOperand::color};
    const MaterialInput ka{MaterialSource::constant,MaterialOperand::alpha};
    const MaterialInput t{MaterialSource::texture0,MaterialOperand::color};
    const MaterialInput ta{MaterialSource::texture0,MaterialOperand::alpha};
    const MaterialInput mask{MaterialSource::texture1,MaterialOperand::alpha};
    const MaterialInput prev{MaterialSource::previous,MaterialOperand::color};
    const MaterialInput opacity{MaterialSource::previous,MaterialOperand::alpha};
    PicaMaterialPlan m{};
    m.stageCount=2;m.textureCount=state.stageCount==6?2:1;
    m.textures[0]={0,0};if(m.textureCount==2)m.textures[1]={5,5};
    auto& a=m.stages[0];auto& b=m.stages[1];
    a.constant={u8(base[0]),u8(base[1]),u8(base[2]),state.konst[3][3]};
    a.rgb.inputs[0]=k;
    if(independent)a.alpha.inputs[0]=ka;
    else a.alpha={MaterialFunction::modulate,{ta,{ka.source,ka.operand,true},{}}};
    b.constant=state.konst[1];b.rgb={MaterialFunction::interpolate,{k,prev,t}};
    if(m.textureCount==2)b.alpha={MaterialFunction::modulate,{opacity,mask,{}}};
    else b.alpha.inputs[0]=opacity;
    out=m;return true;
}
}
