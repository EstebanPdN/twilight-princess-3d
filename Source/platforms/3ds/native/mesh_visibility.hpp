#pragma once
#include "contracts.hpp"
#include "../runtime/stereo_math.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace dusk::pica::visibility {
// Preserve triangle order. A block never straddles a triangle. Both ends
// of every full block are aligned to a GPU index-buffer boundary.
constexpr unsigned block=96,maxBlocks=1024,fineBlock=24;
static_assert(block%fineBlock==0&&fineBlock%3==0&&(fineBlock*sizeof(std::uint16_t))%16==0);
inline unsigned fineCount(unsigned indices){return (indices+fineBlock-1)/fineBlock;}
struct Box {std::array<float,3> lo,hi;};
inline unsigned count(unsigned indices){return (indices+block-1)/block;}
template<unsigned step=block>
inline void build(Box* bounds,std::span<const std::byte> points,std::span<const std::byte> indices) {
    for(unsigned i=0;i<indices.size()/2;++i){
        std::uint16_t index;
        std::memcpy(&index,indices.data()+2*i,2);
        std::array<float,3> x;
        std::memcpy(x.data(),points.data()+sizeof(Vertex)*index,sizeof x);
        auto& b=bounds[i/step];
        if(i%step==0)b={x,x};
        else for(unsigned j=0;j<3;++j){
            b.lo[j]=std::min(b.lo[j],x[j]);b.hi[j]=std::max(b.hi[j],x[j]);
        }
    }
}
// Cull only single-matrix rigid geometry. The position shader transforms
// local coordinates into view space before applying the clip projection.
// Bound rounding error against absolute products before any cancellation.
// A conservative margin also retains grazing triangles and near-zero W.
struct Plane {Row v,round;};
// One clip row over one matrix of the palette: its value for a local point
// and the absolute products behind it.
struct ClipRow {
    Row v,sum;
    ClipRow(const DrawUniforms& u,unsigned matrix,const Row& r) {
        const Row* m=u.palette.position.data()+matrix*3;
        for(unsigned j=0;j<4;++j){
            const float a=r[0]*m[0][j],b=r[1]*m[1][j],c=r[2]*m[2][j];
            v[j]=a+b+c;sum[j]=std::abs(a)+std::abs(b)+std::abs(c);
        }
        v[3]+=r[3];sum[3]+=std::abs(r[3]);
    }
};
struct Frustum {
    Plane planes[5]{};
    unsigned count=4;
    // The four side planes. With `eye` a fifth plane, clip w = 0, rejects
    // boxes wholly behind the eye: the PICA never draws a point with w <= 0,
    // and the side planes alone keep a box behind the eye that spans them.
    explicit Frustum(const DrawUniforms& u,unsigned matrix=0,bool eye=false) {
        const ClipRow w(u,matrix,u.viewProjection[3]);
        sides(planes,ClipRow(u,matrix,u.viewProjection[0]),w);
        sides(planes+2,ClipRow(u,matrix,u.viewProjection[1]),w);
        if(!eye)return;
        count=5;planes[4].v=w.v;
        for(unsigned j=0;j<4;++j)planes[4].round[j]=w.sum[j]*(1.f/512);
    }
    // w - p and w + p, which share their rounding bound.
    static void sides(Plane* out,const ClipRow& p,const ClipRow& w) {
        for(unsigned j=0;j<4;++j){
            out[0].v[j]=w.v[j]-p.v[j];out[1].v[j]=w.v[j]+p.v[j];
            out[0].round[j]=out[1].round[j]=(w.sum[j]+p.sum[j])*(1.f/512);
        }
    }
    bool outside(const Box& b)const {
        const float x=std::max(std::abs(b.lo[0]),std::abs(b.hi[0]));
        const float y=std::max(std::abs(b.lo[1]),std::abs(b.hi[1]));
        const float z=std::max(std::abs(b.lo[2]),std::abs(b.hi[2]));
        for(unsigned n=0;n<count;++n){
            const auto& p=planes[n];
            const auto& a=p.v;const auto& e=p.round;
            float high=a[3]+e[3]+e[0]*x+e[1]*y+e[2]*z;
            for(unsigned j=0;j<3;++j)high+=a[j]*(a[j]>=0?b.hi[j]:b.lo[j]);
            if(high < -0.01f)return true;
        }
        return false;
    }
    // outside() for the whole box, or inside: every corner within every
    // active plane by more than the rounding bound. A box made from a subset of
    // the same vertices is then never outside, so its test can be skipped.
    enum class Side {outside,across,inside};
    Side side(const Box& b)const {return side(planes,count,b);}
    static Side side(const Plane* planes,unsigned count,const Box& b) {
        const float x=std::max(std::abs(b.lo[0]),std::abs(b.hi[0]));
        const float y=std::max(std::abs(b.lo[1]),std::abs(b.hi[1]));
        const float z=std::max(std::abs(b.lo[2]),std::abs(b.hi[2]));
        bool inside=true;
        for(unsigned n=0;n<count;++n){
            const auto& a=planes[n].v;const auto& e=planes[n].round;
            const float margin=e[3]+e[0]*x+e[1]*y+e[2]*z;
            float high=a[3]+margin,low=a[3]-margin;
            for(unsigned j=0;j<3;++j){
                const bool up=a[j]>=0;
                high+=a[j]*(up?b.hi[j]:b.lo[j]);
                low+=a[j]*(up?b.lo[j]:b.hi[j]);
            }
            if(high < -0.01f)return Side::outside;
            inside=inside&&low>0.01f;
        }
        return inside?Side::inside:Side::across;
    }
};
// The left eye's clip y row of a stereo picture: moved by T * (w - D)
// (stereo_math.hpp leftRow, the row gpu_canary_ctru.cpp secondEye sends). A
// draw without perspective keeps its own.
inline Row leftRow(const Matrix& rows,float separation,float convergence) {
    const auto& y=rows[1];const auto& w=rows[3];
    const dusk::native::stereo::Row divisor{w[0],w[1],w[2],w[3]};
    if(!dusk::native::stereo::perspective(divisor))return y;
    const auto r=dusk::native::stereo::leftRow({y[0],y[1],y[2],y[3]},divisor,separation,convergence);
    return {r.x,r.y,r.z,r.w};
}
// Both eyes of a stereo picture draw the same indices. The left eye keeps
// the right eye's x and w and has its own y (leftRow), so the pair shares
// the x planes. A box is outside only when no eye can show it, and inside
// once one eye holds it whole: no part of it is then outside that eye.
struct EyePair {
    using Side=Frustum::Side;
    Frustum right;
    Plane left[2];
    EyePair(const DrawUniforms& u,float separation,float convergence):right(u) {
        const auto& rows=u.viewProjection;
        Frustum::sides(left,ClipRow(u,0,leftRow(rows,separation,convergence)),ClipRow(u,0,rows[3]));
    }
    bool outside(const Box& b)const {return side(b)==Side::outside;}
    // Out of line: 3D pictures alone pay the call, no build three copies.
    [[gnu::noinline]] Side side(const Box& b)const {
        const Side x=Frustum::side(right.planes,2,b);
        if(x==Side::outside)return x;
        Side y=Frustum::side(right.planes+2,2,b);
        if(y==Side::outside)y=Frustum::side(left,2,b);
        return y==Side::inside?x:y;
    }
};
template<unsigned step> struct Ranges {
    static_assert(step==block||step==fineBlock||step==fineBlock/2);
    std::uint32_t mask[maxBlocks/32*(block/step)]{};
    unsigned begin{},end{},size{};
    // Empty or one interval needs no index copy.
    template<class View> void select(const View& view,const Box* boxes,unsigned indices) {
        for(unsigned i=0;i<(indices+step-1)/step;++i) {
            if(view.outside(boxes[i]))continue;
            keep(i,indices);
        }
    }
    // The 24-index boxes under each 96-index box (the same index order):
    // the same blocks as select(view,fine,indices) with fewer tests.
    template<class View>
    void select(const View& view,const Box* coarse,const Box* fine,unsigned indices) requires(step==fineBlock) {
        constexpr unsigned per=block/step;
        const unsigned total=(indices+step-1)/step;
        for(unsigned c=0;c*per<total;++c){
            const auto where=view.side(coarse[c]);
            if(where==Frustum::Side::outside)continue;
            for(unsigned i=c*per;i<std::min(total,(c+1)*per);++i){
                if(where==Frustum::Side::across && view.outside(fine[i]))continue;
                keep(i,indices);
            }
        }
    }
    void keep(unsigned i,unsigned indices) {
        if(!size)begin=i*step;
        end=std::min(indices,(i+1)*step);
        size+=end-i*step;
        mask[i/32]|=1u<<(i%32);
    }
    void copy(std::uint16_t* dst,const std::uint16_t* src)const {
        for(unsigned at=begin;at<end;at+=step){
            unsigned i=at/step;
            if(!(mask[i/32]>>(i%32)&1))continue;
            const unsigned n=std::min(end-at,step);
            std::memcpy(dst,src+at,n*2);dst+=n;
        }
    }
};
using Selection=Ranges<block>;
using FineSelection=Ranges<fineBlock>;
}
