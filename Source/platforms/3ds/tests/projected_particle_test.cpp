// Independent tests of clipping a projected sprite against the actual PICA depth range.
#include "../native/projected_particle.hpp"
#include <cassert>
#include <cstdio>
#include <limits>
#include <random>
using namespace dusk::pica;
using namespace dusk::pica::particles;

namespace {
constexpr Matrix camera{{{0,1.809f,0,0},{-1.33294737f,0,0,0},
                         {0,0,-6.25003895e-06f,-1.0000062f},{0,0,-1,0}}};
constexpr float tex[3][4]{{.666473685f,0,-.5f,0},{0,-.9045f,-.5f,0},{0,0,-1,0}};
constexpr float scaleU=240.f/256.f,scaleV=400.f/512.f;
Vertex make(float x,float y,float z){
    Vertex v{};
    v.position={x,y,z};
    v.uv[0]={scaleU*(.5f+.666473685f*x/-z),1.f-scaleV*(.5f-.9045f*y/-z)};
    v.uv[1]={x*.0005f+.25f,y*.0002f+.75f};
    v.color={23,50,77,142};
    return v;
}
void inspect(const Clipped& c){
    if(!c.count){assert(c.indices().empty());return;}
    assert(c.count>=3&&c.count<=5);
    assert(c.indices().size()==3*(c.count-2));
    GeometryInfo info;
    assert(inspectGeometry({c.points.data(),c.count},c.indices(),info));
    for(unsigned i=0;i<c.count;++i){
        const auto& p=c.points[i];
        const auto z=p.position[2];
        assert(z<=-.9999f&&z>=-160001.f);
        const auto expected=make(p.position[0],p.position[1],z);
        assert(expected.color==p.color);
        for(unsigned unit=0;unit<2;++unit)for(unsigned xy=0;xy<2;++xy){
            const auto a=expected.uv[unit][xy],b=p.uv[unit][xy];
            assert(std::abs(a-b)<.0002f*std::max(1.f,std::abs(a)));
        }
    }
}
}

int main(){
    // 078, D_SB09/4 at 1948. The other two corners are synthetic.
    auto failed=make(342.24f,-197.344f,-.000709534f);
    failed.uv[0]={251174.f,-235871.f};
    const auto f=make(50,20,-10),g=make(-15,32,-16),h=make(-4,0,-50);
    std::array<Vertex,3> src{failed,f,g};
    constexpr std::array<std::uint16_t,3> tri{0,1,2};
    GeometryInfo info;
    assert(!inspectGeometry(src,tri,info));
    Clipped c;
    assert(needsClip(failed.uv[0][0],failed.uv[0][1]));
    assert(unsafeProjection(tex,failed)&&!unsafeProjection(nullptr,failed));
    Vertex origin{};
    assert(unsafeProjection(tex,origin));
    origin.position[2]=-5.f;
    assert(!unsafeProjection(tex,origin));
    assert(!needsClip(0,0)&&!needsClip(32768,-32767));
    assert(needsClip(std::numeric_limits<float>::infinity(),0));
    assert(clipTriangle(camera,tex,scaleU,scaleV,src,c)&&c.count==4);
    inspect(c);
    const auto first=c;
    assert(clipTriangle(camera,tex,scaleU,scaleV,{failed,g,h},c)&&c.count==4);
    // Shared diagonal intersects in exactly the same point in either direction.
    assert(c.points[1].position==first.points[0].position&&c.points[1].uv==first.points[0].uv);
    src={f,g,h};
    assert(clipTriangle(camera,tex,scaleU,scaleV,src,c)&&c.count==3);
    for(unsigned i=0;i<3;++i)assert(src[i].position==c.points[i].position&&src[i].uv==c.points[i].uv);
    assert(clipTriangle(camera,tex,scaleU,scaleV,{failed,failed,failed},c)&&c.count==0);
    assert(clipTriangle(camera,tex,scaleU,scaleV,{make(0,1,-170000),failed,g},c)&&c.count==5);
    inspect(c);
    assert(!clipTriangle(camera,nullptr,scaleU,scaleV,src,c));
    assert(!clipTriangle(camera,tex,1.1f,scaleV,src,c));
    Matrix bad=camera;bad[2][0]=std::numeric_limits<float>::quiet_NaN();
    assert(!clipTriangle(bad,tex,scaleU,scaleV,src,c));
    constexpr float singular[3][4]{};
    assert(!clipTriangle(camera,singular,1,1,{failed,f,g},c));
    std::mt19937 generator(780300);
    std::uniform_real_distribution<float> xy(-520.f,520.f),z(-120.f,120.f);
    unsigned outside=0,crossed=0,complete=0;
    for(unsigned it=0;it<32768;++it){
        unsigned in=0;
        for(auto& v:src){
            float depth=z(generator);
            if(std::abs(depth)<.00001f)depth=.00001f;
            v=make(xy(generator),xy(generator),depth);
            if(::dusk::pica::particles::depth(camera,v,0)>=0)++in;
        }
        assert(clipTriangle(camera,tex,scaleU,scaleV,src,c));
        inspect(c);
        if(in==0){assert(c.count==0);++outside;}
        else if(in==3){assert(c.count==3);++complete;}
        else{assert(c.count==in+2);++crossed;}
    }
    std::printf("PASS 078 corner, %u depth crossings, %u intact, %u outside\n",crossed,complete,outside);
}
