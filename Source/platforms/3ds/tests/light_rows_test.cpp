// light_rows.hpp. Without an argument: the properties of the quad, of the rows
// for the lights beyond it and of the ranges over random draws. With one: how
// Renderer::emit sends the lights of each draw on stdin, for the pictures of
// Tools/3ds/test_light_rows.py.
#include "light_rows.hpp"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <vector>
using namespace dusk::pica;
namespace {
struct Draw {std::uint32_t form,matrices,units,projected,lights,alpha;float light[maxLights][16];};
struct Sent {std::uint32_t packed,singles,first,step,anyCone;std::array<Row,quadRows> rows;std::array<Row,2> curve;std::array<Row,3*(maxLights-quadLights)> single;};
std::uint64_t state=20261221;
unsigned below(unsigned n){state=state*6364136223846793005ull+1442695040888963407ull;return unsigned((state>>33)%n);}
float in(float a,float b){return a+(b-a)*float(below(1<<20))/float(1<<20);}
// The rows such a draw reads besides its single lights (renderer.cpp emit, fast_world.py).
std::array<bool,96> readBy(const SingleRows& r,unsigned matrices){
    std::array<bool,96> used{};const auto take=[&](unsigned a,unsigned n){for(unsigned k=a;k<a+n;++k){assert(!used[k]);used[k]=true;}};
    for(unsigned m=0;m<16;++m)if(matrices>>m&1u){take(3*m,3);if(r.form==NormalForm::rows)take(24+3*m,3);}
    take(48,5);take(63,1);take(67,1);take(70,12);take(quadRow,quadRows);take(94,2);
    for(unsigned n=0;n<3;++n)if(r.units>>n&1u)take(57+2*n,2);
    if(r.projected)take(64,3);
    if(r.anyCone)take(curveRow,2);
    return used;
}
void places(){
    unsigned draws=0,usual=0,none=0;
    for(unsigned round=0;round<400000;++round){
        const auto form=NormalForm(below(3));const unsigned limit=form==NormalForm::rows?8:16,count=below(5);
        const SingleRows r{std::uint8_t(count),std::uint8_t(below(8)),below(4)==0,below(2)==0,form};const unsigned each=singleRows(r.anyCone);
        unsigned matrices=0;
        if(below(2))matrices=(1u<<(1+below(limit)))-1; // A whole mesh.
        else for(unsigned n=0,most=1+below(limit);n<most;++n)matrices|=1u<<below(limit);
        const auto used=readBy(r,matrices);const auto at=r.in(matrices);++draws;
        const auto fits=[&](unsigned first,unsigned step){
            for(unsigned n=0;n<count;++n)for(unsigned k=0;k<each;++k)if(const unsigned row=first+n*step+k;row>=96||used[row])return false;
            return true;
        };
        if(at.step){assert(fits(at.first,at.step)&&at.step>=each);usual+=at.first==53&&at.step==each;continue;}
        // No room: there is none, and any triangle has some.
        ++none;for(unsigned step=each;step<96;++step)for(unsigned first=0;first<96;++first)assert(!fits(first,step));
        assert(std::popcount(matrices)>3);
    }
    assert(usual>200000&&none>5000);
    std::printf("PASS single lights: %u draws, never on a row the draw reads for something else, %u in their usual rows; %u without room, where no even spacing has any\n",draws,usual,none);
}
void ranges(){
    unsigned meshes=0,pieces=0;
    for(unsigned round=0;round<20000;++round){
        const auto form=NormalForm(below(3));const unsigned matrices=form==NormalForm::rows?8:16;
        const SingleRows rows{std::uint8_t(3+below(2)),std::uint8_t(below(8)),below(2)==0,below(2)==0,form};
        std::vector<std::uint16_t> ix(3*(1+below(60)));std::array<std::uint8_t,200> of;for(auto& m:of)m=std::uint8_t(below(matrices));
        for(std::size_t n=0;n<ix.size();n+=3){const unsigned near=below(200);for(unsigned k=0;k<3;++k)ix[n+k]=std::uint16_t(below(3)?near:below(200));}
        std::size_t next=0;unsigned before=0;
        const auto fit=[&](unsigned m){return rows.in(m).step!=0;};
        const auto triangle=[&](std::size_t n){return 1u<<of[ix[n]]|1u<<of[ix[n+1]]|1u<<of[ix[n+2]];};
        assert(matrixRanges(ix,fit,[&](unsigned i){return unsigned(of[i]);},[&](const MatrixRange& r){
            assert(r.first==next&&r.indices&&r.indices%3==0);
            unsigned bits=0;for(;next<std::size_t(r.first+r.indices);next+=3)bits|=triangle(next);
            // Cut only where the next triangle left no room.
            assert(bits==r.matrices&&fit(bits)&&(!before||!fit(before|triangle(r.first))));before=bits;++pieces;
        }));
        assert(next==ix.size());++meshes;
    }
    // One triangle that does not fit: refused.
    const std::array<std::uint16_t,6> two{0,0,0,1,1,1};unsigned drawn=0;
    assert(!matrixRanges(two,[](unsigned m){return m==1;},[](unsigned i){return i;},[&](const MatrixRange&){++drawn;})&&!drawn);
    assert(pieces>meshes+5000);
    std::printf("PASS matrix ranges: %u meshes in %u ranges, every triangle once and in order, cut only where a light had no rows\n",meshes,pieces);
}
enum Kind {plain,straight,curved};
PointLight light(Kind kind){
    PointLight l{{in(-90,90),in(-90,90),in(-90,90)},{in(0,1),in(0,1),in(0,1)},{1,in(0,.1f),in(0,.1f)}};
    if(kind)l.direction={in(-1,1),in(-1,1),in(-1,1)};
    if(kind==straight)l.angle={in(-3,0),in(.1f,4),0};
    if(kind==curved)l.angle={in(-3,1),in(-4,4),in(-2,2)};
    return l;
}
void quads(){
    unsigned pairs=0,bent=0,five=0;
    for(unsigned round=0;round<40000;++round){
        DrawUniforms u;u.lit=true;u.pointCount=2+below(7);std::array<unsigned,3> kinds{};const unsigned limit=1+below(3);
        for(unsigned n=0;n<u.pointCount;++n){const auto kind=Kind(below(limit));++kinds[kind];u.points[n]=light(kind);}
        const unsigned cones=kinds[straight]+kinds[curved];const bool any=kinds[curved]||cones>4;
        LightQuad q,room;
        if(kinds[curved]>4){assert(!packLights(u,q));continue;}
        if(u.pointCount==2&&!cones){assert(!packLights(u,q));++pairs;continue;}
        assert(packLights(u,q)&&q.singleCount==(u.pointCount>4?u.pointCount-4:0)&&q.anyCone==any);
        bent+=kinds[curved]!=0;five+=cones>4;
        // Each light once: in a lane or on its own. A curved cone has a lane, a
        // straight one before a plain light, and without anyCone every cone.
        unsigned found=0,lines=0,own=0;const unsigned each=singleRows(any);
        for(unsigned n=0;n<u.pointCount;++n){
            const auto& l=u.points[n];const bool cone=l.spot(),line=cone&&straightCone(l);unsigned times=0;lines+=line;
            for(unsigned lane=0;lane<4;++lane){
                bool same=q.rows[6][lane]==l.angle[0]&&q.rows[7][lane]==l.falloff[1]&&q.rows[8][lane]==l.falloff[2];
                if(any)same=same&&q.curve[0][lane]==l.angle[1]&&q.curve[1][lane]==l.angle[2];
                for(unsigned k=0;k<3;++k)same=same&&q.rows[k][lane]==l.position[k]&&q.rows[9+k][lane]==l.color[k]&&
                    q.rows[3+k][lane]==(!cone?0.f:any?l.direction[k]:l.direction[k]*l.angle[1]);
                times+=same;own+=same&&!cone;
            }
            for(unsigned k=0;k<q.singleCount;++k){
                const Row at{l.position[0],l.position[1],l.position[2],l.falloff[1]},colour{l.color[0],l.color[1],l.color[2],l.falloff[2]};
                if(q.singles[each*k]!=at||q.singles[each*k+1]!=colour)continue;
                assert(!cone||(any&&line));++times;
                if(any){const auto& r=q.singles[3*k+2];assert(r[3]==l.angle[0]);for(unsigned k=0;k<3;++k)assert(r[k]==(cone?l.direction[k]*l.angle[1]:0.f));}
            }
            assert(times==1);++found;
        }
        assert(found==u.pointCount&&lines==kinds[straight]&&own==(cones<4?std::min(4-cones,kinds[plain]):0));
        // The lanes no light has add nothing.
        for(unsigned lane=u.pointCount;lane<4;++lane){for(const auto& r:q.rows)assert(r[lane]==0.f);for(const auto& r:q.curve)assert(r[lane]==0.f);}
        // An actor's own light comes before the room's: the rest stays where it was.
        if(u.pointCount<maxLights&&u.pointCount>=4){
            auto actor=u;for(unsigned n=u.pointCount++;n--;)actor.points[n+1]=u.points[n];
            actor.pointCount=u.pointCount;actor.points[0]=light(plain);assert(packLights(actor,room));
            assert(room.rows==q.rows&&room.curve==q.curve&&room.anyCone==any&&room.singleCount==q.singleCount+1);
            for(unsigned k=0;k<each*q.singleCount;++k)assert(room.singles[k]==q.singles[k]);
        }
    }
    assert(bent>5000&&five>2000);
    // What goes as a pair or one by one.
    DrawUniforms u;u.lit=true;u.pointCount=6;for(unsigned n=0;n<8;++n)u.points[n]=light(n<4?straight:plain);
    LightQuad q;assert(packLights(u,q)&&!q.anyCone);const auto good=u;
    const auto refused=[&](auto&& change){u=good;change();const bool no=!packLights(u,q);u=good;return no;};
    const auto any=[&](auto&& change){u=good;change();const bool yes=packLights(u,q)&&q.anyCone;u=good;return yes;};
    assert(refused([&]{u.alphaLit=true;})&&refused([&]{u.pointCount=1;})&&refused([&]{u.pointCount=0;}));
    assert(refused([&]{u.points[5].falloff[0]=.5f;})&&refused([&]{u.points[2].falloff[0]=NAN;})&&refused([&]{for(unsigned n=0;n<5;++n)u.points[n]=light(curved);}));
    // A fifth cone, and those the short sum would get wrong.
    assert(any([&]{u.points[5]=light(straight);})&&any([&]{u.points[2].angle[2]=.5f;})&&any([&]{u.points[2].angle[1]=-1;})&&any([&]{u.points[2].angle[0]=.5f;}));
    const auto line=[&](std::array<float,3> angle){u.points[2].angle=angle;return packLights(u,q)&&!q.anyCone;};
    assert(line({0,0,0})); // Never shines.
    // 90 degrees as dKy_nativeGlobalLights and GXInitLightSpot make it.
    const float cr=std::cos(3.14159265358979f*90.f/180.f);assert(cr<0);
    assert(line({-cr/(1-cr),1/(1-cr),0})&&line({-1000*cr,1000,0}));
    u.pointCount=8;assert(line({0,1,0})&&q.singleCount==4);
    // Two lights without a cone, or whose cones have no rows one by one: a pair.
    u.pointCount=2;u.palette.count=5;assert(!packLights(u,q));u.pointCount=3;assert(packLights(u,q));
    u.pointCount=2;u.palette.count=4;assert(packLights(u,q));u.palette.count=16;u.palette.form=NormalForm::posed;assert(packLights(u,q));
    for(unsigned n=0;n<8;++n)u.points[n]=light(plain);
    for(const auto form:{NormalForm::rows,NormalForm::posed,NormalForm::mirrored}){
        u.palette.form=form;u.palette.count=4;u.pointCount=2;assert(!packLights(u,q));u.pointCount=3;assert(packLights(u,q));
    }
    // The term once a draw: at the mean of the origins, no cosine below 0.
    Palette p;p.count=2;p.position[0][3]=1;p.position[3][3]=3;p.position[1][3]=p.position[4][3]=5;
    PointLight l;l.position={2,5,7};l.direction={0,0,1};l.angle={-1,3,-.5f};assert(foldedCone(p,l)==1.5f);
    l.direction={0,0,-1};assert(foldedCone(p,l)==0.f);l.angle={.25f,-3,0};assert(foldedCone(p,l)==.25f);l.direction={0,0,1};assert(foldedCone(p,l)==0.f);
    std::printf("PASS light quad: 40000 draws of 2-8 lights, each once with its cone, %u with curved ones and %u with more than four; the room's lights on the same rows whatever light an actor adds; a lone light, two without a cone (%u) or with it in the colour, lit alpha, a fifth curved cone and another k0 go elsewhere\n",bent,five,pairs);
}
}
int main(int argc,char**){
    if(argc==1){quads();places();ranges();return 0;}
    static Draw d;
    while(std::fread(&d,sizeof d,1,stdin)==1){
        DrawUniforms u;u.lit=true;u.alphaLit=d.alpha;u.pointCount=d.lights;u.palette.form=NormalForm(d.form);u.palette.count=unsigned(std::bit_width(d.matrices));
        for(unsigned n=0;n<d.lights;++n){
            const float* x=d.light[n];auto& l=u.points[n];
            for(auto* to:{&l.position,&l.color,&l.falloff,&l.direction,&l.angle}){std::copy_n(x,3,to->begin());x+=3;}
            l.alpha=*x;
        }
        Sent out{};LightQuad q;
        if(packLights(u,q)){
            const auto at=SingleRows{q.singleCount,std::uint8_t(d.units),d.projected!=0,q.anyCone,u.palette.form}.in(d.matrices);
            out.packed=1;out.singles=q.singleCount;out.first=at.first;out.step=at.step;out.anyCone=q.anyCone;out.rows=q.rows;out.curve=q.curve;
            std::copy_n(q.singles.begin(),singleRows(q.anyCone)*q.singleCount,out.single.begin());
        }
        std::fwrite(&out,sizeof out,1,stdout);
    }
}
