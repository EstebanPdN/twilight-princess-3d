#include "vertex_visibility.hpp"
#include "split_bounds.hpp"
#include "edge_planes.hpp"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>

using namespace dusk::pica;
using Clip=visibility::VertexVisibility;

// Independent double-precision execution of each matrix stage. Shared
// outside planes are necessary for rejection, including negative clip W.
static unsigned code(const DrawUniforms& u,const Vertex& v){
    double eye[4]{0,0,0,1},clip[4]{};
    for(int i=0;i<3;++i){
        eye[i]=u.palette.position[i][3];
        for(int j=0;j<3;++j)eye[i]+=double(u.palette.position[i][j])*v.position[j];
    }
    for(int i=0;i<4;++i)for(int j=0;j<4;++j)
        clip[i]+=double(u.viewProjection[i][j])*eye[j];
    return (clip[0]>clip[3])|((clip[0]<-clip[3])<<1)|
           ((clip[1]>clip[3])<<2)|((clip[1]<-clip[3])<<3);
}

static void splitBoundsCases(){
    using namespace visibility;
    std::mt19937 rng(173);
    unsigned omitted=0,retained=0;
    for(unsigned exponent=0;exponent<255;++exponent){
        for(unsigned sign=0;sign<2;++sign)for(unsigned hi=0;hi<128;++hi){
            for(unsigned low:{0u,1u,32768u,65535u}){
                const auto bits=(sign<<31)|(exponent<<23)|(hi<<16)|low;
                const float v=std::bit_cast<float>(bits);
                assert(CompactBox::decode(CompactBox::encode(v,false))<=v);
                assert(CompactBox::decode(CompactBox::encode(v,true))>=v);
            }
        }
    }
    DrawUniforms u;
    u.viewProjection={Row{1,0,0,0},Row{0,1,0,0},Row{0,0,1,0},Row{0,0,0,1}};
    for(unsigned count:{3u,12u,15u,21u,24u,27u,93u,96u,99u,387u,6147u,65535u}){
        std::vector<Vertex> vertices(count);
        std::vector<std::uint16_t> indices(count),out(count+1,0xffff);
        std::vector<Box> original(visibility::count(count)),packed(fineCount(count)+1);
        for(unsigned i=0;i<count;++i)indices[i]=std::uint16_t(i);
        for(unsigned trial=0;trial<50;++trial){
            float x{};
            for(unsigned i=0;i<count;++i){
                if(!(i%12))x=float(int(rng()%127)-63)*.04f;
                if(!trial)x=(i/12)%2?0.f:2.f;
                vertices[i].position={x,float(int(rng()%64)-32)*.03f,0};
            }
            const auto v=std::as_bytes(std::span(vertices)),ix=std::as_bytes(std::span(indices));
            build(original.data(),v,ix);
            packed.back().lo[0]=83;
            splitBuild(packed.data(),v,ix);
            assert(packed.back().lo[0]==83);
            SplitSelection selection;
            selection.select(Frustum(u),original.data(),packed.data(),count);
            assert(selection.begin%24==0 && selection.end<=count && selection.size%3==0);
            out[selection.size]=0xffff;
            selection.copy(out.data(),indices.data());
            assert(out[selection.size]==0xffff);
            unsigned used=0;
            for(unsigned i=0;i<count;i+=3){
                if(used<selection.size && out[used]==i){
                    assert(out[used+1]==i+1 && out[used+2]==i+2);
                    used+=3;++retained;
                }else{
                    assert(code(u,vertices[i])&code(u,vertices[i+1])&code(u,vertices[i+2]));
                    ++omitted;
                }
            }
            assert(used==selection.size);
        }
    }
    assert(omitted&&retained);
    std::printf("PASS compact bounds %u off-screen triangles, %u retained\n",omitted,retained);
}

static void edgePlaneCases(){
    using namespace visibility;
    std::mt19937 rng(5611);
    std::uniform_real_distribution<float> pos(-128.f,128.f);
    std::uint64_t selected=0;
    PlaneTrial stats;
    auto check=[&](const DrawUniforms& u,unsigned count,bool eye){
        const Frustum view(u,0,eye);
        std::vector<Box> coarse(visibility::count(count)),fine(fineCount(count));
        for(unsigned n=0;n<fine.size();++n){
            auto& f=fine[n];auto& c=coarse[n/4];
            for(unsigned k=0;k<3;++k){
                const float x=pos(rng);
                f.lo[k]=x;f.hi[k]=x+float(rng()%31);
                if(n%4==0){c.lo[k]=f.lo[k];c.hi[k]=f.hi[k];}
                else{c.lo[k]=std::min(c.lo[k],f.lo[k]);c.hi[k]=std::max(c.hi[k],f.hi[k]);}
            }
        }
        FineSelection reference,trial;
        reference.select(view,coarse.data(),fine.data(),count);
        edgeSelect(trial,view,coarse.data(),fine.data(),count,&stats);
        assert(sameSelection(reference,trial));
        selected+=trial.size;
    };
    DrawUniforms u;
    u.viewProjection={Row{1,0,0,0},Row{0,1,0,0},Row{0,0,1,0},Row{0,0,0,512}};
    for(unsigned count=3;count<=3102;count+=3)check(u,count,false);
    for(unsigned k=0;k<10000;++k){
        for(unsigned i=0;i<3;++i)for(auto& v:u.palette.position[i])v=pos(rng)/32.f;
        u.viewProjection[3]={0,0,-1,float(k%65)};
        if(k%16==0){
            // Large cancelling terms close to a clipping plane.
            u.viewProjection[3]={1,0,0,0};
            u.palette.position[0][3]=float(1<<(k%20));
        }
        check(u,k%93==0?65535:3*(1+rng()%1500),bool(k&1));
    }
    assert(stats.remaining&&stats.remaining<stats.fullPlanes&&selected);
    std::printf("PASS 11034 edge masks and %llu selected indices, %llu vs %llu candidate fine planes\n",
                (unsigned long long)selected,(unsigned long long)stats.remaining,(unsigned long long)stats.fullPlanes);
}

int main(){
    edgePlaneCases();
    splitBoundsCases();
    static_assert(Clip::supported(16384,65535)&&Clip::supported(44,384));
    static_assert(!Clip::supported(0,384)&&!Clip::supported(16385,65535)&&
                  !Clip::supported(16384,65536)&&!Clip::supported(1,385));
    std::mt19937 random(0x4203);
    std::uniform_real_distribution<float> dist(-40,40);
    Clip clipper{};
    unsigned dropped=0,kept=0;
    for(unsigned count:{384u,387u,2049u,65535u}){
        const auto vertices=std::min(count,Clip::maxVertices);
        std::vector<Vertex> v(vertices);
        std::vector<std::uint16_t> indices(count),out(count+1,0xffff);
        for(unsigned i=0;i<count;++i)indices[i]=std::uint16_t(i<vertices?i:random()%vertices);
        for(auto& a:v)a.position={dist(random),dist(random),dist(random)};
        // Cover all four sides, points on a plane, and a large cancellation.
        v[0].position={-2,-1,0};v[1].position={2,-1,0};v[2].position={0,2,0};
        v[3].position={1,-1,0};v[4].position={1,1,0};v[5].position={1.0001f,0,0};
        v[6].position={500000,0,0};v[7].position={500000,1,0};v[8].position={500000,2,0};
        std::vector<visibility::Box> boxes(visibility::count(count));
        for(unsigned trial=0;trial<80;++trial){
            if(trial==4)for(unsigned i=6;i<=8;++i)v[i].position[0]=32;
            visibility::build(boxes.data(),std::as_bytes(std::span(v)),std::as_bytes(std::span(indices)));
            const auto box=clipper.extent(boxes.data(),count);
            DrawUniforms u;
            u.viewProjection={Row{1,0,0,0},Row{0,1,0,0},Row{0,0,1,0},Row{0,0,0,1}};
            for(int i=0;i<3;++i){
                u.palette.position[i]={};
                u.palette.position[i][i]=1;
            }
            if(trial==1)u.palette.position[0][3]=-499999.f;
            if(trial==2)u.viewProjection[3][3]=1000000;
            if(trial==3)u.viewProjection[3][3]=-1;
            if(trial>=4){
                for(auto& row:u.viewProjection)for(float& x:row)x=dist(random);
                for(int i=0;i<3;++i)for(float& x:u.palette.position[i])x=dist(random);
            }
            visibility::Frustum f(u);
            const bool active=clipper.classify(f,box,v.data(),vertices);
            if(trial==2)assert(!active);
            if(!active)continue;
            const auto n=clipper.compact(indices.data(),count,out.data());
            assert(n<=count&&n%3==0&&out.back()==0xffff);
            unsigned next=0;
            for(unsigned i=0;i<count;i+=3){
                const auto a=indices[i],b=indices[i+1],c=indices[i+2];
                if(clipper.codes[a]&clipper.codes[b]&clipper.codes[c]){
                    assert(code(u,v[a])&code(u,v[b])&code(u,v[c]));
                    ++dropped;
                }else{
                    assert(next+3<=n&&out[next]==a&&out[next+1]==b&&out[next+2]==c);
                    next+=3;++kept;
                }
            }
            if(trial==0)assert(n>=6&&out[0]==0&&out[3]==3);
            if(trial==1)assert(!(clipper.codes[6]&clipper.codes[7]&clipper.codes[8]));
            assert(next==n);
        }
    }
    assert(dropped&&kept);
    std::printf("PASS triangle clip: %u independently rejected, %u retained in order\n",dropped,kept);
}
