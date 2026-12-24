#pragma once
#include "contracts.hpp"
#include <bit>
#include <cmath>
#include <cstring>

namespace dusk::pica::queued_normals {
// Only independently normalized ConcatView joints are eligible. Their
// cofactors and determinant depend solely on the captured position rows.
// No matrices are borrowed from the game after the record is published.
struct Trial {
    bool requested{};
    unsigned mode{};
    // A single producer and the exclusive renderer each own their counters.
    struct alignas(32) {
        bool active{},selected{};
        unsigned slots{},offered{},fallback{};
    } source;
    struct alignas(32) {
        unsigned decoded{},joints{},verified{},different{},onWorker{};
    } sink;
};
inline Trial trial;
struct Scope {
    Scope(){
        auto& s=trial.source;
        s.active=trial.mode!=0;
        s.selected=false;
        if(trial.requested)++s.slots;
    }
    ~Scope(){trial.source.active=false;trial.source.selected=false;}
    Scope(const Scope&)=delete;
    Scope& operator=(const Scope&)=delete;
};
// Source values too small for the position record must still participate
// in the original inverse transpose. Fall back before changing any of them.
inline bool suitable(const float (*positions)[3][4],unsigned count){
    if(!positions||!count||count>separateNormals)return false;
    constexpr auto tiny=std::bit_cast<std::uint32_t>(0x1p-62f);
    for(unsigned i=0;i<count;++i)for(auto& row:positions[i])for(float x:row){
        const auto bits=std::bit_cast<std::uint32_t>(x)&0x7fffffffu;
        if((bits&&bits<tiny)||bits>std::bit_cast<std::uint32_t>(0x1p20f))return false;
    }
    return true;
}
inline void publish(const float (*positions)[3][4],unsigned count,Palette& out){
    for(unsigned i=0;i<count;++i)for(unsigned r=0;r<3;++r)for(unsigned j=0;j<4;++j){
        const float value=positions[i][r][j];
        out.position[3*i+r][j]=value==0.f?0.f:value;
    }
    out.count=count;
}
template<class Rows>
inline void independent(const Rows& m,float (&normal)[3][3]){
    for(unsigned i=0;i<3;++i){
        const auto& a=m[(i+1)%3];const auto& b=m[(i+2)%3];
        normal[i][0]=a[1]*b[2]-a[2]*b[1];
        normal[i][1]=a[2]*b[0]-a[0]*b[2];
        normal[i][2]=a[0]*b[1]-a[1]*b[0];
    }
    const float det=m[0][0]*normal[0][0]+m[0][1]*normal[0][1]+m[0][2]*normal[0][2];
    float largest=0.f;
    for(auto& row:normal)for(float v:row){
        const float magnitude=v<0.f?-v:v;
        if(magnitude>largest)largest=magnitude;
    }
    if(largest>0.f){
        const float scale=(det<0.f?-1.f:1.f)/largest;
        for(auto& row:normal)for(float& v:row)v*=scale;
    }
}
inline bool reconstruct(Palette& p,bool verify){
    if(!p.count||p.count>separateNormals||p.form!=NormalForm::rows)return false;
    auto& stats=trial.sink;
    ++stats.decoded;stats.joints+=p.count;
    bool match=true;
    for(unsigned i=0;i<p.count;++i){
        float normals[3][3];
        independent(p.position.data()+3*i,normals);
        for(unsigned j=0;j<3;++j){
            Row clean{};
            for(unsigned k=0;k<3;++k){
                const auto x=normals[j][k];
                clean[k]=std::fabs(x)<0x1p-62f?0.f:x;
            }
            auto& target=p.normal[3*i+j];
            if(verify)match=match&&!std::memcmp(target.data(),clean.data(),sizeof(Row));
            else target=clean;
        }
    }
    if(verify){++stats.verified;stats.different+=unsigned(!match);}
    return true;
}
}
