#pragma once
// The indirect warp of a 3D draw (contracts.hpp UnitWarp) for all its vertices
// in one run. warpCoordinate does one vertex in double precision and finds
// each of the four texels through divisions, some 2,250 cycles a vertex: a
// spirit of light has 7,000 of them a picture, more than the drawing core has
// for the whole picture (step 102). The PICA reads no texture through
// another, so the coordinate of every vertex has to be worked out here.
//
// Two steps, at most `piece` vertices at a time:
//   places  the warp image's coordinate in 1/256 texel, less half a texel, as
//           the last bits of a float (`magic`);
//   pairs   the four texels around it weighted in whole numbers, the matrix and
//           the unit's own coordinate.
// An image that does not repeat has its places folded into itself in between.
// The place is at most one and a half 256ths of a texel off warpCoordinate's
// (native_warp_test.cpp holds every format, wrap and source to that).
//
// False: this draw is not for the run (an image read between two levels or
// without weights, repeated with a side that is no power of two), or a vertex
// lies where only warpCoordinate can say what happens (behind the projection,
// not finite, 2^14 texels from the origin). The caller works the draw out a
// vertex at a time, over whatever the run has written.
#include "contracts.hpp"
#include "zero_uv.hpp"
#include <algorithm>
#include <bit>

namespace dusk::pica::warp_run {
constexpr unsigned piece=64;
// 1.5 * 2^23: the sum of it and x keeps round(x) in its last bits, and its
// upper nine bits are always the same while |x| < 2^22.
constexpr float magic=12582912.f;
constexpr std::uint32_t magicBits=0x4b400000u;
struct Place {std::uint32_t x,y;};

// The (S,T) of a UV channel, vertex after vertex.
struct Pairs {const float* first;unsigned step;}; // step in floats
inline Pairs channel(const Vertex* v,const GeometryInfo& info,unsigned source){
    static constexpr float none[2]{};
    if(info.zeroUV&&source)return {none,0}; // zero_uv.hpp: channels 1 and 2 are all zero.
    const auto* base=reinterpret_cast<const float*>(v)+offsetof(Vertex,uv)/sizeof(float);
    return {base+2*source,unsigned((info.zeroUV?zero_uv::stride:sizeof(Vertex))/sizeof(float))};
}

struct Plan {
    float place[2][3]{}; // (S,T,1) to 1/256 texel, `magic` in the constant
    float base[2][3]{};  // the unit's own coordinate, the bias in the constant
    float gain[2][3]{};  // what a unit of each of the image's channels adds
    std::uint32_t maskS{},maskT{};
    unsigned pitch{};
    const std::uint8_t* texels{};
};

// Of a UV channel.
inline std::uint32_t places(const Plan& k,Pairs from,unsigned n,Place* out){
    const float a=k.place[0][0],b=k.place[0][1],c=k.place[0][2],d=k.place[1][0],e=k.place[1][1],f=k.place[1][2];
    const float* p=from.first;const unsigned step=from.step;
    std::uint32_t bad=0;
    for(;n;--n,p+=step,++out){
        const float s=p[0],t=p[1];
        const auto x=std::bit_cast<std::uint32_t>(s*a+t*b+c),y=std::bit_cast<std::uint32_t>(s*d+t*e+f);
        bad|=(x^magicBits)|(y^magicBits);out->x=x;out->y=y;
    }
    return bad;
}
// Of the posed position (x,y,z,1) through three rows, the third dividing.
// `rows` take the mesh's own position where all its vertices have one matrix.
inline std::uint32_t places(const std::array<Row,3>& rows,const float* p,unsigned step,unsigned n,Place* out){
    std::uint32_t bad=0;
    for(;n;--n,p+=step,++out){
        const float x=p[0],y=p[1],z=p[2];
        const float q=rows[2][0]*x+rows[2][1]*y+rows[2][2]*z+rows[2][3];
        const auto sign=std::bit_cast<std::uint32_t>(q);
        const float inverse=1.f/q;
        const auto s=std::bit_cast<std::uint32_t>((rows[0][0]*x+rows[0][1]*y+rows[0][2]*z+rows[0][3])*inverse+(magic-128.f));
        const auto t=std::bit_cast<std::uint32_t>((rows[1][0]*x+rows[1][1]*y+rows[1][2]*z+rows[1][3])*inverse+(magic-128.f));
        // q below zero or infinite; at zero its inverse is, and so are s and t.
        bad|=(s^magicBits)|(t^magicBits)|((sign|(sign+0x00800000u))&0x80000000u);
        out->x=s;out->y=t;
    }
    return bad;
}
// One side of an image that does not repeat: the place of the same texels
// between 0 and the last one, so that `pairs` never reads past it.
inline std::uint32_t fold(std::uint32_t bits,int size,unsigned wrap){
    int p=int(bits-magicBits);
    if(wrap==1)return std::uint32_t(p); // Repeats: `pairs` masks it.
    if(wrap==2){
        p&=size*512-1;
        p=std::min(p,(2*size-1)*256-p);
    }
    return std::uint32_t(std::clamp(p,0,std::max((size-1)*256-1,0)));
}
inline void fold(const warp::Image& t,unsigned n,Place* at){
    for(;n;--n,++at){at->x=fold(at->x,t.width,t.wrapS);at->y=fold(at->y,t.height,t.wrapT);}
}

// Where a texel lies: the column's part and the row's part add up.
template<unsigned format> struct Texels;
template<> struct Texels<0> { // I4: tiles of 8x8, in half bytes.
    static constexpr unsigned across=8;
    static constexpr std::uint32_t column(std::uint32_t x){return x+(x&~7u)*7;}
    static constexpr std::uint32_t row(std::uint32_t y,unsigned pitch){return (y&~7u)*pitch+(y&7)*8;}
    static std::uint32_t read(const std::uint8_t* t,std::uint32_t at){return t[at>>1]>>((~at&1u)*4)&15u;}
};
template<> struct Texels<1> { // I8: tiles of 8x4.
    static constexpr unsigned across=8;
    static constexpr std::uint32_t column(std::uint32_t x){return x+(x&~7u)*3;}
    static constexpr std::uint32_t row(std::uint32_t y,unsigned pitch){return (y&~3u)*pitch+(y&3)*8;}
    static std::uint32_t read(const std::uint8_t* t,std::uint32_t at){return t[at];}
};
template<> struct Texels<2>:Texels<1> { // IA4: alpha in the low lane, intensity in the high one.
    static std::uint32_t read(const std::uint8_t* t,std::uint32_t at){const std::uint32_t b=t[at];return b>>4|(b&15u)<<16;}
};
template<> struct Texels<3> { // IA8: tiles of 4x4, alpha before intensity.
    static constexpr unsigned across=4;
    static constexpr std::uint32_t column(std::uint32_t x){return x*2+(x&~3u)*6;}
    static constexpr std::uint32_t row(std::uint32_t y,unsigned pitch){return (y&~3u)*pitch*2+(y&3)*8;}
    static std::uint32_t read(const std::uint8_t* t,std::uint32_t at){
        std::uint16_t v;std::memcpy(&v,__builtin_assume_aligned(t+at,2),2);
        return (v|std::uint32_t(v)<<8)&0x00ff00ffu;
    }
};
// I4, I8: one number a texel, for alpha and intensity alike. IA4, IA8: two.
template<unsigned format> void pairs(const Plan& plan,const Place* at,Pairs from,unsigned n,float* out,unsigned step){
    using T=Texels<format>;
    const std::uint32_t maskS=plan.maskS,maskT=plan.maskT;const unsigned pitch=plan.pitch;
    const std::uint8_t* texels=plan.texels;
    const float a=plan.base[0][0],b=plan.base[0][1],c=plan.base[0][2],d=plan.base[1][0],e=plan.base[1][1],f=plan.base[1][2];
    const float g0=plan.gain[0][0],g1=plan.gain[1][0],h0=plan.gain[0][1],h1=plan.gain[1][1];
    const float* uv=from.first;
    for(;n;--n,++at,uv+=from.step,out+=step){
        const float s=uv[0],t=uv[1];
        const float baseS=s*a+t*b+c,baseT=s*d+t*e+f;
        const std::uint32_t x=at->x,y=at->y,fx=x&255u,fy=y&255u;
        const std::uint32_t x0=x>>8&maskS,y0=y>>8&maskT,x1=(x0+1)&maskS,y1=(y0+1)&maskT;
        const std::uint32_t c0=T::column(x0),c1=T::column(x1),r0=T::row(y0,pitch),r1=T::row(y1,pitch);
        const std::uint32_t t0=T::read(texels,r0+c0),t1=T::read(texels,r0+c1),t2=T::read(texels,r1+c0),t3=T::read(texels,r1+c1);
        // Two lanes of 16 bits: neither sum leaves its lane.
        const std::uint32_t top=(t0<<8)+(t1-t0)*fx,low=(t2<<8)+(t3-t2)*fx;
        if constexpr(format<2){
            const float v=float(std::int32_t((top<<8)+(low-top)*fy));
            out[0]=baseS+v*g0;out[1]=baseT+v*g1;
        }else{
            const std::uint32_t alpha=top&0xffffu,shade=top>>16;
            const float v=float(std::int32_t((alpha<<8)+((low&0xffffu)-alpha)*fy));
            const float i=float(std::int32_t((shade<<8)+((low>>16)-shade)*fy));
            out[0]=baseS+v*g0+i*h0;out[1]=baseT+v*g1+i*h1;
        }
    }
}
// The colour formats: rare as a warp (three models have a CMPR one).
inline void colours(const Plan& plan,const warp::Image& image,const Place* at,Pairs from,unsigned n,float* out,unsigned step){
    const float* uv=from.first;
    for(;n;--n,++at,uv+=from.step,out+=step){
        const unsigned x0=at->x>>8&plan.maskS,y0=at->y>>8&plan.maskT,x1=(x0+1)&plan.maskS,y1=(y0+1)&plan.maskT;
        const float fx=float(at->x&255u)*(1.f/256),fy=float(at->y&255u)*(1.f/256);
        const auto t0=warp::texel(image,x0,y0),t1=warp::texel(image,x1,y0),t2=warp::texel(image,x0,y1),t3=warp::texel(image,x1,y1);
        for(unsigned r=0;r<2;++r){
            float sum=uv[0]*plan.base[r][0]+uv[1]*plan.base[r][1]+plan.base[r][2];
            for(unsigned k=0;k<3;++k){
                const float top=t0[k]+(t1[k]-t0[k])*fx,low=t2[k]+(t3[k]-t2[k])*fx;
                sum+=(top+(low-top)*fy)*plan.gain[r][k];
            }
            out[r]=sum;
        }
    }
}
// A coordinate that repeats is the same without its whole repeats, so a scroll
// that never comes back to zero stays in the range of `places`.
inline float within(float x,unsigned wrap){return wrap&&!(std::abs(x)<2.f)&&std::isfinite(x)?std::fmod(x,2.f):x;}

// `warp` and `whole` (warp.image(), valid: warp::valid) for the vertices of a
// mesh; `base`: the unit's own transform of a UV channel, null for the offset
// alone (warpOffset). A pair of floats every `step` of them from `out` on.
inline bool draw(const UnitWarp& w,const warp::Image& whole,const UvTransform* base,const Palette& palette,
                 const Vertex* v,const GeometryInfo& info,float* out,unsigned step){
    const float lod=warp::vertexLod(whole);
    unsigned level=0;
    if(lod>0){
        const bool between=whole.minFilter>=4;
        level=between?unsigned(lod):unsigned(lod+.5f);
        if(between&&lod>float(level))return false;
    }
    if(!(lod<=0?whole.magFilter:whole.minFilter&1))return false;
    const warp::Image image=level?warp::level(whole,level):whole;
    const unsigned width=image.width,height=image.height;
    if((image.wrapS&&!std::has_single_bit(width))||(image.wrapT&&!std::has_single_bit(height)))return false;
    if(!warp::imageFormat(image.format)||(base&&base->source>2))return false;
    const bool posed=w.source==UnitWarp::posedSource;
    if(!posed&&(w.source>2||w.projective))return false;

    Plan plan;
    plan.texels=image.texels.data();
    plan.maskS=std::bit_ceil(width)-1;plan.maskT=std::bit_ceil(height)-1;
    const unsigned across=image.format==3?4:8; // Only the four plain formats read it.
    plan.pitch=(width+across-1)&~(across-1);
    // I4 and IA4 hold sixteenths: 17 for each to reach 255.
    const float unit=image.format==0||image.format==2?17.f/65536:image.format<=3?1.f/65536:1.f;
    const float sizes[2]{float(w.width),float(w.height)};
    for(unsigned r=0;r<2;++r){
        float part[3],bias=0;
        for(unsigned c=0;c<3;++c){part[c]=w.effect.matrix[r][c]/sizes[r];if(w.effect.bias>>c&1u)bias+=part[c]*128.f;}
        if(image.format<=1)plan.gain[r][0]=(part[0]+part[1]+part[2])*unit;
        else if(image.format<=3){plan.gain[r][0]=part[0]*unit;plan.gain[r][1]=(part[1]+part[2])*unit;}
        else for(unsigned c=0;c<3;++c)plan.gain[r][c]=part[c];
        if(base)for(unsigned c=0;c<3;++c)plan.base[r][c]=base->rows[r][c];
        plan.base[r][2]-=bias;
    }
    const float scale[2]{w.effect.sourceScale[0]*float(width)*256.f,w.effect.sourceScale[1]*float(height)*256.f};
    std::array<Row,3> rows{};
    bool rigid=false;
    if(posed){
        // One matrix for the whole mesh goes into the rows once.
        rigid=info.rigidFirst&&palette.count==1;
        for(unsigned r=0;r<3;++r){
            const Row own=r<2||w.projective?w.rows[r]:Row{0,0,0,1};
            const float k=r<2?scale[r]:1.f;
            for(unsigned c=0;c<4;++c)
                rows[r][c]=rigid?(own[0]*palette.position[0][c]+own[1]*palette.position[1][c]+own[2]*palette.position[2][c]+(c==3?own[3]:0.f))*k:own[c]*k;
        }
    }else for(unsigned r=0;r<2;++r){
        const unsigned size=r?height:width,wrap=r?image.wrapT:image.wrapS;
        plan.place[r][0]=w.rows[r][0]*scale[r];plan.place[r][1]=w.rows[r][1]*scale[r];
        plan.place[r][2]=within(w.rows[r][2]*w.effect.sourceScale[r],wrap)*float(size)*256.f-128.f+magic;
    }
    const Pairs own=channel(v,info,base?base->source:info.zeroUV?1:0);
    const Pairs from=posed?Pairs{}:channel(v,info,w.source);
    const float* position=reinterpret_cast<const float*>(v);
    const unsigned stride=unsigned((info.zeroUV?zero_uv::stride:sizeof(Vertex))/sizeof(float));
    const bool folds=image.wrapS!=1||image.wrapT!=1;
    std::uint32_t bad=0;
    Place at[piece];
    for(unsigned done=0,n;done<info.vertices;done+=n){
        n=std::min(piece,info.vertices-done);
        if(!posed)bad|=places(plan,{from.first+std::size_t(done)*from.step,from.step},n,at);
        else if(rigid)bad|=places(rows,position+std::size_t(done)*stride,stride,n,at);
        else for(unsigned i=0;i<n;++i){
            Vertex unpacked;if(info.zeroUV)unpacked=zero_uv::unpack(v,done+i);
            std::array<float,3> x;
            if(!posedPosition(palette,info.zeroUV?unpacked:v[done+i],x))return false;
            bad|=places(rows,x.data(),0,1,at+i);
        }
        if(folds)fold(image,n,at);
        const Pairs mine{own.first+std::size_t(done)*own.step,own.step};
        float* to=out+std::size_t(done)*step;
        switch(image.format){
        case 0:pairs<0>(plan,at,mine,n,to,step);break;
        case 1:pairs<1>(plan,at,mine,n,to,step);break;
        case 2:pairs<2>(plan,at,mine,n,to,step);break;
        case 3:pairs<3>(plan,at,mine,n,to,step);break;
        default:colours(plan,image,at,mine,n,to,step);
        }
    }
    return !(bad&0xff800000u); // A place left the range `magic` can hold.
}
}
