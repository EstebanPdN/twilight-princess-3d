#include "../native/orientation_bounds.hpp"
#include <cassert>
#include <random>

using namespace dusk::pica;
using namespace dusk::pica::orientation;

int main(){
    DrawUniforms u;
    u.viewProjection={Row{1,0,0,0},Row{0,1,0,0},Row{0,0,-.001f,-1.001f},Row{0,0,-1,0}};
    const Camera camera(u);
    std::array<Vertex,3> vertices{};
    auto& a=vertices[0].position;
    auto& b=vertices[1].position;
    auto& c=vertices[2].position;
    a={-1,-1,-10};b={1,-1,-10};c={0,1,-10};
    std::array<std::uint16_t,triangles*3> ix{};
    for(unsigned i=0;i<ix.size();++i)ix[i]=i%3;
    auto cone=[&]{return bound(vertices,ix);};
    assert(cone().sign(camera)==1&&oracle(u,camera,a,b,c)==1);
    std::swap(a,b);
    assert(cone().sign(camera)==-1&&oracle(u,camera,a,b,c)==-1);
    std::swap(a,b);
    std::swap(ix[0],ix[1]);assert(!cone().valid());
    std::swap(ix[0],ix[1]);
    ix.back()=1;assert(!cone().valid());
    ix.back()=3;assert(!cone().valid());
    ix.back()=2;
    assert(!bound(vertices,std::span(ix).first(21)).valid());
    auto original=vertices;
    c[1]=-1+1e-7f;
    assert(!cone().valid()&&!oracle(u,camera,a,b,c));
    c[1]=NAN;
    assert(!cone().valid()&&!oracle(u,camera,a,b,c));
    vertices=original;
    c[0]=11;assert(!oracle(u,camera,a,b,c)); // clipped side
    vertices=original;
    c[2]=-.9f;assert(!oracle(u,camera,a,b,c));
    c[2]=0;assert(!oracle(u,camera,a,b,c));
    c[2]=1;assert(!oracle(u,camera,a,b,c));
    for(float z:{-1.9f,1.f,-1100.f}){
        for(auto& v:vertices)v.position[2]=z;
        assert(!oracle(u,camera,a,b,c));
        if(z==-1.9f)assert(!cone().sign(camera));
    }
    a={0,1,-10};b={0,-1,-10};c={0,0,-12};
    assert(!cone().sign(camera)&&!oracle(u,camera,a,b,c));
    vertices=original;
    auto refuse=[&](const DrawUniforms& bad){
        assert(!cone().sign(Camera(bad))&&!oracle(bad,Camera(bad),a,b,c));
    };
    auto bad=u;bad.palette.position[0][0]=-1;refuse(bad);
    bad=u;bad.palette.position[1][1]=0;refuse(bad);
    bad=u;bad.palette.position[2][3]=INFINITY;refuse(bad);
    bad=u;bad.viewProjection[0][1]=.01f;refuse(bad);
    bad=u;bad.motionWidth=32;refuse(bad);
    bad=u;bad.warpCount=1;refuse(bad);
    bad=u;bad.sceneSnapshot=true;refuse(bad);
    Material m;
    assert(opaque(m));
    m.cull=Cull::none;assert(!opaque(m));
    m.cull=Cull::front;m.blend=Blend::custom;assert(opaque(m));
    m.customBlend.alphaDestination=BlendFactor::one;assert(!opaque(m));
    m=Material{};m.depthWrite=false;assert(!opaque(m));
    m=Material{};m.alpha=Compare::greater;assert(!opaque(m));
    m=Material{};m.route=Route::intermediate;assert(!opaque(m));
    m=Material{};m.fogAfter=true;assert(!opaque(m));

    // Different planes and distances in a group; move and rotate the camera.
    std::mt19937 random(104);
    std::uniform_real_distribution<float> f(-1,1);
    unsigned checked=0;
    std::array<Vertex,triangles*3> group{};
    for(unsigned i=0;i<ix.size();++i)ix[i]=i;
    for(unsigned n=0;n<5000;++n){
        const float angle=f(random)*.55f,x=std::cos(angle),z=std::sin(angle);
        u.palette.position[0]={x,0,z,2*f(random)};
        u.palette.position[2]={-z,0,x,2*f(random)};
        const Camera moved(u);
        for(unsigned i=0;i<ix.size();++i){
            auto& v=group[i].position;
            v=vertices[i%3].position;
            for(auto& value:v)value+=f(random)*.25f;
            if(n%2)v[0]=-v[0];
        }
        int sign=bound(group,ix).sign(moved);
        for(unsigned i=0;i<ix.size();i+=3){
            int actual=oracle(u,moved,group[i].position,group[i+1].position,group[i+2].position);
            if(sign&&actual){assert(sign==actual);++checked;}
        }
    }
    assert(checked>20000);
}
