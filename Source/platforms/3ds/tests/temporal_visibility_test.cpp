#include "../native/temporal_visibility.hpp"
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>

using namespace dusk::pica;
using namespace dusk::pica::visibility;
int main(){
    using Lists=VisibleLists;
    Lists list;
    alignas(32) std::array<std::uint16_t,Lists::bytes/2+16> arena{};
    arena.back()=0x1234;
    assert(!list.attach(nullptr)&&!list.attach(arena.data()+1)&&list.attach(arena.data())&&!list.attach(arena.data()));
    list.mode=1;list.requested=true;list.fence();
    constexpr unsigned count=3072;
    std::vector<Vertex> vertices(count);
    std::vector<std::uint16_t> indices(count);
    std::mt19937 rng(3412);
    for(unsigned i=0;i<count;++i){
        const auto triangle=i/3;
        vertices[i].position={float(int((triangle%4)*250)-500)+float(i%3),float(int(rng()%410)-205),float(int(rng()%30)-15)};
        indices[i]=std::uint16_t(i);
    }
    std::vector<Box> boxes(visibility::count(count));
    build(boxes.data(),std::as_bytes(std::span(vertices)),std::as_bytes(std::span(indices)));
    VertexVisibility scratch;
    DrawUniforms u;
    u.viewProjection={Row{1,0,0,0},Row{0,1,0,0},Row{0,0,1,0},Row{0,0,0,105}};
    unsigned length=0,publications=0;
    bool fail=false;
    auto query=[&](unsigned handle=1,unsigned base=count){
        return list.select(handle,Frustum(u),boxes.data(),vertices.data(),count,indices.data(),count,
                           base,length,scratch,[&](void* p,std::size_t bytes){
            assert(!(reinterpret_cast<std::uintptr_t>(p)&15u)&&!(bytes&15u));
            auto* start=static_cast<std::uint16_t*>(p);
            assert(start>=arena.data()&&start+bytes/2<=arena.data()+Lists::bytes/2);
            ++publications;return !fail;
        });
    };
    const auto* first=query();
    assert(first&&length+Lists::minimumSaving<=count&&length%3==0&&publications==1);
    const auto saved=std::vector<std::uint16_t>(first,first+length);
    assert(!query(1,500)); // too little advantage
    assert(!query(2)); // one reconstruction per picture
    u.palette.position[0][3]=320;
    assert(!query()&&std::equal(saved.begin(),saved.end(),first)); // still referenced
    list.fence();
    fail=true;
    assert(!query()&&list.failed==1);
    fail=false;
    u.palette.position[0][3]=0;
    auto check=[&](const Frustum& view,const std::uint16_t* result,unsigned n){
        // Independent clip coordinates of every omitted triangle.
        unsigned at=0;
        for(unsigned i=0;i<count;i+=3){
            if(at<n&&result[at]==indices[i]){
                assert(at+2<n&&result[at+1]==indices[i+1]&&result[at+2]==indices[i+2]);
                at+=3;continue;
            }
            bool reject=false;
            for(unsigned k=0;k<view.count;++k){
                bool all=true;
                for(unsigned v=i;v<i+3;++v){
                    double f=view.planes[k].v[3];
                    for(unsigned j=0;j<3;++j)f+=double(view.planes[k].v[j])*vertices[v].position[j];
                    all=all&&f<0;
                }
                reject|=all;
            }
            assert(reject);
        }
        assert(at==n);
    };
    unsigned successful=0;
    for(unsigned n=0;n<2400;++n){
        list.fence();
        const auto phase=n%120;
        u.palette.position[0][3]=float(int(n/120%3)-1)*170.f+phase*.9f;
        u.palette.position[1][3]=phase*.05f;
        u.palette.position[0][1]=float(phase)*.00025f;
        u.viewProjection[3][2]=n/120%2?-.75f:0.f;
        const auto* current=query();
        if(!current)continue;
        check(Frustum(u),current,length);
        ++successful;
    }
    assert(successful>1800&&list.hits>1600&&list.hits+list.builds==list.uses);
    list.mode=2;
    for(unsigned k=0;k<80;++k){
        list.fence();
        u.palette.position[0][3]+=1.f;
        assert(!query());
    }
    assert(list.verified>50&&!list.wrong);
    // Test a corrupted list in check-only mode.
    for(auto& item:list.records)if(item.pages){
        arena[item.page*(Lists::pageSize/2)]=0xffff;
    }
    assert(!query()&&list.wrong==1);
    const auto attempts=list.attempts;
    list.fence();assert(!query(2)&&list.attempts==attempts);
    list.epoch=~0u;list.fence();
    assert(list.reserve(Lists::pageCount)==0&&arena.back()==0x1234);
    std::printf("PASS temporal visibility, %u moving views, %u hits, %u lists published, bad list refused\n",
                 successful,list.hits,list.builds);
}
