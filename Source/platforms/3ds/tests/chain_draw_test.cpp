#include "chain_draw.hpp"
#include <cassert>
#include <cstring>
#include <cstdio>

static void visibilityEquivalence(){
    using namespace dusk::pica;
    visibility::Box bounds[2]={{{-2,-.5f,-1},{0,.5f,1}},{{0,-.5f,-1},{2,.5f,1}}};
    DrawUniforms joined;
    for(unsigned k=0;k<4;++k)joined.viewProjection[k][k]=1;
    joined.palette=Palette::identity();joined.palette.count=chain::copies;
    const float offsets[4]={0,-2,2,9};
    for(unsigned pattern=0;pattern<256;++pattern){
        std::array<bool,chain::copies*chain::indexCount> expected{},actual{};
        for(unsigned n=0;n<chain::copies;++n){
            const float displacement=offsets[(pattern>>(2*n))&3];
            joined.palette.position[3*n][3]=displacement;
            auto single=joined;
            single.palette.position[0][3]=displacement;single.palette.count=1;
            visibility::Selection selected;
            selected.select(visibility::Frustum(single),bounds,chain::indexCount);
            for(unsigned i=selected.begin;i<selected.end;++i)expected[n*chain::indexCount+i]=true;
        }
        chain::Ranges runs;
        runs.select(joined,bounds);
        for(unsigned n=0;n<runs.count;++n){
            const auto& r=runs.runs[n];
            assert(r.start<r.end&&r.end<=actual.size()&&r.start%8==0&&r.start%3==0&&r.end%3==0);
            if(n)assert(runs.runs[n-1].end<r.start);
            for(unsigned i=r.start;i<r.end;++i)actual[i]=true;
        }
        assert(expected==actual);
        if(!pattern)assert(runs.count==1);
        if(pattern==255)assert(!runs.count);
    }
}

int main(){
    using namespace dusk::pica;
    visibilityEquivalence();
    std::array<Vertex,chain::vertexCount> vertices{};
    std::array<std::uint16_t,chain::indexCount> indices{};
    chain::Transform transforms[chain::copies]{};
    for(unsigned n=0;n<vertices.size();++n) {
        vertices[n].position={float(n%8)-4.f,float(n%4)-2.f,float(n%14)-7.f};
        vertices[n].normal={0,1,0};
        vertices[n].color[2]=std::uint8_t(n);
    }
    for(unsigned n=0;n<indices.size();++n)indices[n]=std::uint16_t((n*13)%vertices.size());
    for(unsigned n=0;n<chain::copies;++n)for(unsigned i=0;i<3;++i) {
        transforms[n][i][i]=1;
        transforms[n][i][3]=float((i+3)*(n+1));
    }
    chain::Expanded batch{};
    assert(batch.build(vertices.data(),indices.data()));
    Palette palette{};
    chain::copy(palette,transforms);
    assert(palette.count==chain::copies);
    Palette joined{}, part{};
    joined.count=0;
    for (unsigned i=0;i<chain::copies;++i){
        part.count=1;
        for(unsigned row=0;row<3;++row){
            part.position[row]=palette.position[3*i+row];
            part.normal[row]=palette.normal[3*i+row];
            part.normal[row][1]=float(10*i+row)+.25f;
        }
        assert(chain::append(joined,part));
        for(unsigned row=0;row<3;++row){
            assert(joined.position[3*i+row]==part.position[row]);
            assert(joined.normal[3*i+row]==part.normal[row]);
        }
    }
    assert(!chain::append(joined,part));
    joined.count=0;
    for(unsigned count:{0u,2u,8u}){
        part.count=count;
        assert(!chain::append(joined,part)&&joined.count==0);
    }
    for(unsigned n=0;n<chain::copies;++n){
        for(unsigned j=0;j<3;++j){
            const auto row=3*n+j;
            for(unsigned k=0;k<4;++k){
                assert(palette.position[row][k]==transforms[n][j][k]);
                assert(palette.normal[row][k]==(k<3?transforms[n][j][k]:0.f));
            }
        }
        for(unsigned i=0;i<chain::indexCount;++i){
            const auto id=batch.indices[chain::indexCount*n+i];
            assert(id==n*chain::vertexCount+indices[i]);
            auto v=batch.vertices[id];
            assert(v.boneRows[0]==n*3);
            v.boneRows[0]=0;
            assert(!std::memcmp(&v,&vertices[indices[i]],sizeof(v)));
        }
    }
    indices.back()=vertices.size();
    assert(!batch.build(vertices.data(),indices.data()));
    indices.back()=0;
    vertices.back().weights={127,128,0,0};
    assert(!batch.build(vertices.data(),indices.data()));
    vertices.back().weights={255,0,0,0};
    vertices.back().position[0]=25;
    assert(!batch.build(vertices.data(),indices.data()));
    std::puts("PASS chain copies, exact order and vertex data, normal and position rows, rejection controls");
}
