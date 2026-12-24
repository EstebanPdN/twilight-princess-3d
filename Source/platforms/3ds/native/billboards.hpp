#pragma once
// The weather's quads as compact records (QueuedKind::billboards): the dark
// mist sends one centre, one half size and one colour per quad, and the thread
// that holds the GPU writes the four corners straight into the renderer's
// transient buffer.
//
// The original (dKyr_evil_draw) built each corner on the CPU as
// centre + camMtx * (+-size, +-size, 0), with camMtx the inverse view
// rotation turned about Z, and the GameCube's transform unit took the corner
// through the view matrix. The same corner in view space is
//   view * centre + size * (sx * axisX + sy * axisY)
// with axisX, axisY the view matrix applied to camMtx's first two columns
// (and camMtx's translation folded into the centre). The producer gives the
// centre already in view space, so a quad costs one 28-byte record on the
// game thread instead of four 60-byte vertices.
//
// The frame names each corner's signs (sx, sy, sk, st): the mist's corners
// are (-1, +1), (+1, +1), (+1, -1), (-1, -1) in that order; the snow's flakes
// lean (their first and last corner move by -skew along axisY); the spores
// have a width of their own (skew), and those of the twilight stand upright
// and turn about the world's Y axis, which takes a third axis (turn):
//   corner = centre + size * (sx * axisX + sy * axisY) + skew * sk * axisY
//            + turn * st * axisZ.
// Triangles 0 1 2, 0 2 3, as the original quads. Header-only: the host test
// builds it alone.
#include "contracts.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace dusk::pica {
struct Billboard {
    std::array<float,3> centre{}; // view space
    float size{};                 // half size along the axes
    float skew{};                 // along axisY (corners with sk)
    float turn{};                 // along axisZ (corners with st)
    std::array<std::uint8_t,4> color{}; // the vertex colour, RGBA
};
static_assert(sizeof(Billboard)==28 && std::is_trivially_copyable_v<Billboard>);
struct BillboardFrame {
    std::array<float,3> axisX{},axisY{},axisZ{}; // view space, per unit of size
    // Per corner (sx, sy, sk, st), each within [-1, 1].
    std::array<std::array<float,4>,4> corner{{{-1,1,0,0},{1,1,0,0},{1,-1,0,0},{-1,-1,0,0}}};
    std::array<std::array<std::array<float,2>,3>,4> uv{}; // per corner, per texture unit
};
static_assert(std::is_trivially_copyable_v<BillboardFrame>);
// Quads one record carries (6 indices each, all of them below 65536).
inline constexpr unsigned maxBillboards=512;

namespace billboards {
// The vertex unit's form (native/billboard.v.pica, Renderer::drawBillboards):
// each corner of a quad is the quad's whole record (v0 centre and size, v1
// skew and turn, v2 colour) and a static stream gives its corner number
// (v3.x). The stride of the records is their size: the loaders add up to it.
inline constexpr std::array<VertexLoader,3> recordLoaders{{{0,3,4},{1,3,2},{2,1,4}}};
inline constexpr VertexLoader cornerLoader{3,1,4};
static_assert(vertexLoaderBytes(recordLoaders[0])+vertexLoaderBytes(recordLoaders[1])+vertexLoaderBytes(recordLoaders[2])==sizeof(Billboard));
static_assert(offsetof(Billboard,size)==12&&offsetof(Billboard,skew)==16&&offsetof(Billboard,turn)==20&&offsetof(Billboard,color)==24);
// The program's rows: offset[k] = sx*axisX + sy*axisY and lean[k] = sk*axisY
// (u0..3 and u4..7), turned[k] = st*axisZ (u16..19), the same values expand()
// starts from; the coordinates of units 0, 1 and 2 (u8..11, u12..15, u20..23)
// as the program puts them out whole, texcoord0w = 1.
struct Rows {std::array<Row,24> rows{};};
inline Rows rows(const BillboardFrame& f){
    Rows out;
    for(unsigned k=0;k<4;++k){
        for(unsigned i=0;i<3;++i){
            out.rows[k][i]=f.corner[k][0]*f.axisX[i]+f.corner[k][1]*f.axisY[i];
            out.rows[4+k][i]=f.corner[k][2]*f.axisY[i];
            out.rows[16+k][i]=f.corner[k][3]*f.axisZ[i];
        }
        out.rows[8+k]={f.uv[k][0][0],f.uv[k][0][1],1,0};
        out.rows[12+k]={f.uv[k][1][0],f.uv[k][1][1],0,0};
        out.rows[20+k]={f.uv[k][2][0],f.uv[k][2][1],0,0};
    }
    return out;
}
// What the program computes for corner k of quad b (float32 here, float24
// on the PICA): the view-space position expand() writes, before settle().
inline std::array<float,3> corner(const Rows& r,const Billboard& b,unsigned k){
    std::array<float,3> p{};
    for(unsigned i=0;i<3;++i)p[i]=b.centre[i]+((r.rows[k][i]*b.size+r.rows[4+k][i]*b.skew)+r.rows[16+k][i]*b.turn);
    return p;
}
}

namespace billboards {
// What the renderer accepts of a position word (contracts.cpp vertexValid):
// magnitudes under 2^-62 are written as zero, as drawFlat does.
inline float settle(float x){
    std::uint32_t bits;std::memcpy(&bits,&x,4);
    const std::uint32_t magnitude=bits&0x7fffffffu;
    return magnitude&&magnitude<0x20800000u?0.f:x;
}
// Below the renderer's position bound (2^20) with room for the rounding of
// the drawing side's sums.
inline constexpr float reach=1040000.f;
inline bool finite(float x){std::uint32_t bits;std::memcpy(&bits,&x,4);return (bits&0x7f800000u)!=0x7f800000u;}
// A frame every corner can use: finite axes, texture coordinates within the
// renderer's bound (tiny magnitudes settled to zero by prepare()).
inline bool prepare(BillboardFrame& f){
    for(const auto* axis:{&f.axisX,&f.axisY,&f.axisZ})for(float x:*axis)
        if(!finite(x)||!(x>-reach&&x<reach))return false;
    for(const auto& corner:f.corner)for(float x:corner)if(!(x>=-1.f&&x<=1.f))return false;
    for(auto& corner:f.uv)for(auto& unit:corner)for(float& x:unit){
        if(!(x>-32768.f&&x<32768.f))return false;
        x=settle(x);
    }
    return true;
}
// A quad whose four corners stay inside the renderer's position bound.
inline bool valid(const BillboardFrame& f,const Billboard& b){
    for(float x:{b.size,b.skew,b.turn})if(!finite(x)||!(x>-reach&&x<reach))return false;
    const float s=b.size<0?-b.size:b.size,k=b.skew<0?-b.skew:b.skew,t=b.turn<0?-b.turn:b.turn;
    for(unsigned i=0;i<3;++i){
        const float c=b.centre[i];
        if(!finite(c))return false;
        const float ax=f.axisX[i]<0?-f.axisX[i]:f.axisX[i],ay=f.axisY[i]<0?-f.axisY[i]:f.axisY[i],
                    az=f.axisZ[i]<0?-f.axisZ[i]:f.axisZ[i];
        const float extent=s*(ax+ay)+k*ay+t*az;
        if(!finite(extent)||!(c-extent>-reach&&c+extent<reach))return false;
    }
    return true;
}
// The same answer for all the quads of a draw with a few integer compares
// each (both threads ask it of every record): with axes no longer than 2, a
// centre under 2^19 and sizes under 2^15 no corner reaches the bound (2^19 +
// 8 * 2^15 < reach). Any other quad is asked with valid().
inline bool allValid(const BillboardFrame& f,const std::byte* quads,unsigned count){
    bool plain=true;
    for(const auto* axis:{&f.axisX,&f.axisY,&f.axisZ})for(float x:*axis)plain=plain&&x>=-2.f&&x<=2.f;
    for(unsigned q=0;q<count;++q){
        std::uint32_t w[6];std::memcpy(w,quads+std::size_t(q)*sizeof(Billboard),sizeof w);
        // Doubled, a word loses its sign: magnitudes compare as integers.
        if(plain&&w[0]<<1<0x49000000u<<1&&w[1]<<1<0x49000000u<<1&&w[2]<<1<0x49000000u<<1&&
           w[3]<<1<0x47000000u<<1&&w[4]<<1<0x47000000u<<1&&w[5]<<1<0x47000000u<<1)continue;
        Billboard b;std::memcpy(&b,quads+std::size_t(q)*sizeof b,sizeof b);
        if(!valid(f,b))return false;
    }
    return true;
}
// Leaves out, in place and in order, the quads no picture can show: a place
// or size that is no number, or a corner past the renderer's position bound
// (far beyond any far plane; the GameCube clips such a quad). One of them is
// enough to refuse a whole draw. How many stay.
inline unsigned keepValid(const BillboardFrame& f,Billboard* quads,unsigned count){
    unsigned kept=0;
    for(unsigned q=0;q<count;++q)if(valid(f,quads[q])){
        if(kept!=q)quads[kept]=quads[q];
        ++kept;
    }
    return kept;
}
// The four corners of `count` quads (records `quads`, word aligned, read
// with memcpy) and their indices, for a flat draw.
inline void expand(const BillboardFrame& f,const std::byte* quads,unsigned count,Vertex* out,std::uint16_t* ix){
    std::array<Vertex,4> corner{};
    std::array<std::array<float,3>,4> offset{},lean{},turned{};
    for(unsigned k=0;k<4;++k){
        corner[k].normal={0,0,0};
        corner[k].uv=f.uv[k];
        for(unsigned i=0;i<3;++i){
            offset[k][i]=f.corner[k][0]*f.axisX[i]+f.corner[k][1]*f.axisY[i];
            lean[k][i]=f.corner[k][2]*f.axisY[i];
            turned[k][i]=f.corner[k][3]*f.axisZ[i];
        }
    }
    for(unsigned q=0;q<count;++q){
        Billboard b;std::memcpy(&b,quads+std::size_t(q)*sizeof(Billboard),sizeof b);
        for(unsigned k=0;k<4;++k){
            Vertex& v=corner[k];
            for(unsigned i=0;i<3;++i)v.position[i]=settle(b.centre[i]+b.size*offset[k][i]+b.skew*lean[k][i]+b.turn*turned[k][i]);
            v.color=b.color;
            std::memcpy(out+std::size_t(q)*4+k,&v,sizeof v);
        }
        const auto base=std::uint16_t(q*4);
        std::uint16_t* t=ix+std::size_t(q)*6;
        t[0]=base;t[1]=std::uint16_t(base+1);t[2]=std::uint16_t(base+2);
        t[3]=base;t[4]=std::uint16_t(base+2);t[5]=std::uint16_t(base+3);
    }
}
}
}
