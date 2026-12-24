#include "spatial_visibility.hpp"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>
using namespace dusk::pica;
using Index=visibility::Clusters;

int main(){
    static_assert(!Index::supported(383) && Index::supported(384) && Index::supported(65535) && !Index::supported(65538));
    std::mt19937 random(0x304);
    std::uniform_real_distribution<float> pos(-40,40);
    Index::Selection selection{};
    unsigned rejected=0,drawn=0;
    for(unsigned n:{128u,129u,319u,1025u,Index::maxTriangles}){
        std::vector<Vertex> points(n*3);
        std::vector<Index::Id> indices(n*3);
        for(unsigned i=0;i<n;++i){
            const float x=pos(random),y=pos(random),z=pos(random);
            for(unsigned j=0;j<3;++j){
                const unsigned id=3*i+j;
                points[id].position={x+j*.003f,y-j*.02f,z};
                indices[id]=Index::Id(id);
            }
        }
        // A long triangle spanning the screen must survive even though its
        // centroid lies far outside it. Include a grazing edge and duplicates.
        points[0].position={-300,0,0};points[1].position={1,0,0};points[2].position={1,1,0};
        for(unsigned j=3;j<30;++j)points[j].position={1,-1,0};
        std::vector<Index::Center> work(n);
        std::vector<std::uint32_t> storage((Index::bytes(n)+3)/4);
        Index::build(storage.data(),work.data(),std::as_bytes(std::span(points)),std::as_bytes(std::span(indices)));
        DrawUniforms u;
        u.viewProjection={Row{1,0,0,0},Row{0,1,0,0},Row{0,0,1,0},Row{0,0,0,1}};
        for(int trial=0;trial<64;++trial) {
            if(trial)for(auto& row:u.viewProjection)for(auto& x:row)x=pos(random);
            if(trial==1)u.viewProjection={Row{0,0,0,0},Row{0,0,0,0},Row{0,0,0,0},Row{0,0,0,1}};
            if(trial==2)u.viewProjection={Row{0,0,0,2},Row{0,0,0,0},Row{0,0,0,0},Row{0,0,0,1}};
            visibility::Frustum view(u);
            selection.select(view,storage.data(),indices.size());
            std::vector<Index::Id> ordered(3*selection.kept+1,0xffff);
            selection.copy(ordered.data(),indices.data());
            unsigned next=0;
            for(unsigned i=0;i<n;++i){
                if(next<selection.kept && ordered[3*next]==3*i){
                    for(unsigned j=0;j<3;++j)assert(ordered[3*next+j]==3*i+j);
                    ++next;++drawn;
                }else{
                    unsigned mask=15;
                    for(unsigned j=0;j<3;++j){
                        const auto& p=points[3*i+j].position;
                        double clip[4]{};
                        for(unsigned k=0;k<4;++k){
                            clip[k]=u.viewProjection[k][3];
                            for(unsigned a=0;a<3;++a)clip[k]+=double(u.viewProjection[k][a])*p[a];
                        }
                        mask&=(clip[0]>clip[3])|((clip[0]<-clip[3])<<1)|((clip[1]>clip[3])<<2)|((clip[1]<-clip[3])<<3);
                    }
                    assert(mask);++rejected;
                }
            }
            assert(next==selection.kept && ordered.back()==0xffff);
            if(trial==1)assert(selection.kept==n);
            if(trial==2)assert(!selection.kept);
        }
    }
    assert(rejected && drawn);
    std::printf("PASS spatial visibility: %u safely rejected, %u retained in order\n",rejected,drawn);
}
