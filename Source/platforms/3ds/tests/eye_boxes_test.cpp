// The visibility boxes of a stereo picture (mesh_visibility.hpp EyePair)
// against each eye's own clip positions: a rejected box shows nothing in
// either eye, one eye is enough to keep it, and the nested pass keeps the
// blocks the 24-index pass keeps.
#include "mesh_visibility.hpp"
#include <cstdio>
#include <vector>
#undef NDEBUG
#include <cassert>

using namespace dusk::pica;
using namespace dusk::pica::visibility;
namespace stereo=dusk::native::stereo;

static unsigned seed=2026;
static float rnd(){seed=seed*1664525u+1013904223u;return float(int(seed>>16)-32768)/32768.f;}
// A game view: a turned camera and a GX perspective as the PICA takes it (y
// is the LCD's horizontal axis from GX's -x, w = -z).
static void gameView(DrawUniforms& u){
    const float a=rnd()*3.2f,b=rnd()*1.2f,ca=std::cos(a),sa=std::sin(a),cb=std::cos(b),sb=std::sin(b);
    const float turn[3][3]{{ca,0,sa},{sb*sa,cb,-sb*ca},{-cb*sa,sb,cb*ca}};
    const float scale=.5f+std::abs(rnd())*2;
    u.palette=Palette::identity();
    for(unsigned i=0;i<3;++i)for(unsigned j=0;j<4;++j)
        u.palette.position[i][j]=j<3?turn[i][j]*scale:rnd()*(i==2?6000.f:3000.f)-(i==2?3000.f:0.f);
    const float cot=1.f/std::tan((15+25*std::abs(rnd()))*3.14159265f/180),n=1+std::abs(rnd())*20,f=2e4f+std::abs(rnd())*2e5f;
    u.viewProjection={Row{0,cot,0,0},Row{-cot*.6f,0,0,0},Row{0,0,n/(f-n),f*n/(f-n)},Row{0,0,-1,0}};
}
// The left eye's uniforms as gpu_canary_ctru.cpp secondEye sends them.
static DrawUniforms leftEye(const DrawUniforms& u,float t,float d){
    auto left=u;
    const auto& y=u.viewProjection[1];const auto& w=u.viewProjection[3];
    const stereo::Row divisor{w[0],w[1],w[2],w[3]};
    if(stereo::perspective(divisor)){
        const auto r=stereo::leftRow({y[0],y[1],y[2],y[3]},divisor,t,d);
        left.viewProjection[1]={r.x,r.y,r.z,r.w};
    }
    return left;
}
// Bits of the side planes that all eight corners lie beyond (reject) or that
// any corner lies beyond (leave), in double precision.
struct Corners {unsigned beyond=15,any=0;};
static Corners corners(const DrawUniforms& u,const Box& b){
    Corners c;
    for(unsigned corner=0;corner<8;++corner){
        double p[4]{},eye[4]{},clip[4]{};
        p[3]=eye[3]=1;
        for(unsigned j=0;j<3;++j)p[j]=(corner>>j)&1?b.hi[j]:b.lo[j];
        for(unsigned i=0;i<3;++i)for(unsigned j=0;j<4;++j)eye[i]+=double(u.palette.position[i][j])*p[j];
        for(unsigned i=0;i<4;++i)for(unsigned j=0;j<4;++j)clip[i]+=double(u.viewProjection[i][j])*eye[j];
        const unsigned out=unsigned(clip[0]>clip[3])|unsigned(clip[0]<-clip[3])<<1|unsigned(clip[1]>clip[3])<<2|unsigned(clip[1]<-clip[3])<<3;
        c.beyond&=out;c.any|=out;
    }
    return c;
}
int main(){
    unsigned rejected=0,leftOnly=0,rightOnly=0,whole=0,flat=0;
    for(unsigned k=0;k<120000;++k){
        DrawUniforms u;
        gameView(u);
        const bool plain=k%16==0;
        if(plain)u.viewProjection[3]={0,0,0,1}; // an orthographic draw: both eyes alike
        // The slider up to 40 px of separation, the screen depths the easing allows.
        const float t=k%8==1?0.f:std::abs(rnd())*.2f,d=20+std::abs(rnd())*1180;
        const EyePair both(u,t,d);
        const auto left=leftEye(u,t,d);
        const Frustum right(u),other(left);
        for(unsigned n=0;n<4;++n)for(unsigned j=0;j<4;++j)assert(both.right.planes[n].v[j]==right.planes[n].v[j]);
        for(unsigned n=0;n<24;++n){
            Box b;
            for(unsigned j=0;j<3;++j){b.lo[j]=rnd()*(n&1?2500.f:200.f);b.hi[j]=b.lo[j]+std::abs(rnd())*(n%5?120.f:3000.f);}
            const auto where=both.side(b);
            // Out for the pair is out for each eye's own boxes, no more and no less.
            assert((where==Frustum::Side::outside)==both.outside(b));
            assert(both.outside(b)==(right.outside(b)&&other.outside(b)));
            const auto r=corners(u,b),l=corners(left,b);
            if(where==Frustum::Side::outside){++rejected;assert(r.beyond&&l.beyond);}
            else{leftOnly+=right.outside(b);rightOnly+=other.outside(b);}
            if(where==Frustum::Side::inside){++whole;assert(!r.any||!l.any);}
            if(plain||t==0.f){++flat;assert(both.outside(b)==right.outside(b)&&where==right.side(b));}
        }
    }
    assert(rejected>100000&&leftOnly>1000&&rightOnly>1000&&whole>10000&&flat>100000);
    // The nested pass keeps exactly the 24-index blocks the 24-index pass
    // keeps, and every block either eye alone would keep.
    unsigned partly=0,wider=0;
    for(unsigned k=0;k<3000;++k){
        DrawUniforms u;
        gameView(u);
        std::vector<Vertex> points(256);
        const float spread=400+float(k%7)*600;
        const float at[3]{rnd()*1500,rnd()*1500,rnd()*1500};
        for(unsigned i=0;i<points.size();++i){
            const float s=(float(i)/points.size()-.5f)*2*spread;
            points[i].position={at[0]+s,at[1]+s*rnd()*.1f,at[2]+rnd()*60};
        }
        const unsigned n=3*(1+(seed>>8)%700);
        std::vector<std::uint16_t> order(n);
        for(unsigned i=0;i<n;++i){rnd();order[i]=std::uint16_t((i*points.size()/n+(seed>>8)%5)%points.size());}
        std::vector<Box> coarse(count(n)),fine(fineCount(n));
        build(coarse.data(),std::as_bytes(std::span(points)),std::as_bytes(std::span(order)));
        build<fineBlock>(fine.data(),std::as_bytes(std::span(points)),std::as_bytes(std::span(order)));
        const float t=std::abs(rnd())*.2f,d=80+std::abs(rnd())*1120;
        const EyePair both(u,t,d);
        FineSelection alone,nested,one[2];
        alone.select(both,fine.data(),n);
        nested.select(both,coarse.data(),fine.data(),n);
        one[0].select(Frustum(u),coarse.data(),fine.data(),n);
        one[1].select(Frustum(leftEye(u,t,d)),coarse.data(),fine.data(),n);
        assert(alone.begin==nested.begin&&alone.end==nested.end&&alone.size==nested.size);
        for(unsigned w=0;w<std::size(alone.mask);++w)
            assert(alone.mask[w]==nested.mask[w]&&alone.mask[w]==(one[0].mask[w]|one[1].mask[w]));
        partly+=alone.size&&alone.size<n;wider+=alone.size>one[0].size;
    }
    assert(partly>300&&wider>50);
    std::printf("PASS two-eye boxes: %u rejected by both eyes, %u kept for the left eye alone, %u for the right eye alone, %u wholly inside one eye; "
                "%u partial lists, %u longer than the right eye's\n",rejected,leftOnly,rightOnly,whole,partly,wider);
}
