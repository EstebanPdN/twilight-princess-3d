#pragma once
#include "presentation.hpp"
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace dusk::native::presentation {
// The same physical bone may be submitted in several material passes.
// Match the model, resident geometry and palette index, never draw order.
// Only the current GPU owner touches the table, before the queue joins.
using Vector = std::array<float,4>;
struct Bone { Vector row[3]; };
struct Slot {
    std::uintptr_t mesh;
    unsigned instance, bone, last;
    Bone previous, current;
};
struct Poses {
    static constexpr unsigned capacity=2048;
    Slot slots[capacity]{};
    unsigned serial{}, samples{}, changed{}, misses{}, animated{}, key{}, shape{};
    void begin() {
        if (++serial==0) { std::memset(slots,0,sizeof slots); serial=1; }
        samples=changed=misses=animated=0;
        if(logoCut)--logoCut;
    }
    const Bone* history(std::uintptr_t mesh,unsigned instance,unsigned bone,const Bone& now) {
        unsigned h=unsigned(mesh>>4) ^ (instance*2654435761u) ^ (bone*2246822519u);
        h=(h^(h>>16))*0x7feb352du;
        Slot* free=nullptr;
        for(unsigned i=0;i!=4;++i) {
            auto& s=slots[((h>>12)+i)&(capacity-1)];
            if(s.last && s.mesh==mesh && s.instance==instance && s.bone==bone) {
                if(s.last==serial)
                    return !std::memcmp(&now,&s.current,sizeof now) ? &s.previous : nullptr;
                const bool valid=s.last+1==serial;
                s.previous=valid?s.current:now;
                s.current=now; s.last=serial;
                return valid ? &s.previous : nullptr;
            }
            if(!free || s.last<free->last)free=&s;
        }
        if(free->last!=serial)*free={mesh,instance,bone,serial,now,now};
        return nullptr;
    }
    // Positions are already in view space. Blending their endpoints also
    // blends camera movement exactly once. New or repeated scenery without
    // a stable identity follows the camera, never another instance's pose.
    bool midpoint(std::uintptr_t mesh,unsigned instance,unsigned bone,const Vector* rows,Bone& out) {
        Bone now;
        std::memcpy(now.row,rows,sizeof now);
        const auto* prior=mesh && instance ? history(mesh,instance,bone,now) : nullptr;
        if(!paired)return false;
        ++samples;
        if(prior) {
            for(unsigned a=0;a<3;++a) {
                if(std::fabs(prior->row[a][3]-now.row[a][3])>450.f) {
                    prior=nullptr;
                    break;
                }
            }
            // A size that jumps is another state, not a movement.
            if(prior) {
                float before=0.f,after=0.f;
                for(unsigned a=0;a<3;++a)for(unsigned c=0;c<3;++c) {
                    before+=prior->row[a][c]*prior->row[a][c];
                    after+=now.row[a][c]*now.row[a][c];
                }
                if((logo && logoCut) || before>after*2.25f || after>before*2.25f)prior=nullptr;
            }
        }
        if(prior) {
            if(!std::memcmp(&now,prior,sizeof now))return false;
            for(unsigned r=0;r<3;++r)for(unsigned c=0;c<4;++c)
                out.row[r][c]=(now.row[r][c]+prior->row[r][c])*.5f;
            ++animated;
        }else{
            ++misses;
            if(!camera.moving || logo)return false;
            for(unsigned r=0;r<3;++r){
                const auto* m=camera.halfway[r];
                for(unsigned c=0;c<4;++c)
                    out.row[r][c]=m[0]*rows[0][c]+m[1]*rows[1][c]+m[2]*rows[2][c]+(c==3?m[3]:0.f);
            }
        }
        ++changed;
        return true;
    }
};
inline Poses poses;
struct ModelPose {
    ModelPose(unsigned instance, unsigned part) { poses.key=instance; poses.shape=part; }
    ~ModelPose(){poses.key=poses.shape=0;}
};
struct Draw {
    unsigned base{},mask{};
    Bone mid[16]{};
};
inline Draw draw;
struct Scope {
    Scope(unsigned base,unsigned mask,const Vector* rows,std::uintptr_t mesh,unsigned instance) {
        if(!unlocked || !mask || base>1)return;
        draw.base=base;
        if(poses.key) {
            instance=poses.key;
            mesh^=std::uintptr_t(poses.shape)*0x9e3779b1u;
        }
        for(;mask;mask&=mask-1) {
            const unsigned n=std::countr_zero(mask);
            if(n<16 && poses.midpoint(mesh,instance,n,rows+3*n,draw.mid[n]))draw.mask|=1u<<n;
        }
    }
    ~Scope(){draw.mask=0;}
};
}
