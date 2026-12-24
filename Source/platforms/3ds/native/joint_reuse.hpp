#pragma once
#include <array>
#include <cstdint>
#include <cstring>

namespace dusk::pica {
// ConcatView produces one 3x4 position and one 3x3 normal transform from
// two 3x4 inputs. Cache the raw results before palette-wide normalization.
// A reused address is only a bucket hint. Both source matrices must match
// bit for bit, including the view translation and negative zeroes.
struct JointReuse {
    struct Entry {
        float view[3][4],joint[3][4],position[3][4],normal[3][3];
        unsigned mode{};
        bool matches(const void* v,const void* j,unsigned m) const {
            return mode==m && !std::memcmp(view,v,sizeof view) && !std::memcmp(joint,j,sizeof joint);
        }
    };
    std::array<Entry,32> table{};
    unsigned probes{},hits{};
    bool enabled{};
    void begin(bool on) {
        enabled=on;probes=hits=0;
        if(on)for(auto& entry:table)entry.mode=0;
    }
    Entry& bucket(const void* matrix){
        const auto bits=reinterpret_cast<std::uintptr_t>(matrix);
        return table[((bits>>4)^(bits>>9))&(table.size()-1)];
    }
    bool lookup(const void* v,const void* j,unsigned m,void* p,void* n) {
        ++probes;
        const auto& entry=bucket(j);
        if(!m || !entry.matches(v,j,m))return false;
        ++hits;
        std::memcpy(p,entry.position,sizeof entry.position);
        std::memcpy(n,entry.normal,sizeof entry.normal);
        return true;
    }
    void remember(const void* v,const void* j,unsigned m,const void* p,const void* n) {
        auto& entry=bucket(j);
        std::memcpy(entry.view,v,sizeof entry.view);
        std::memcpy(entry.joint,j,sizeof entry.joint);
        std::memcpy(entry.position,p,sizeof entry.position);
        std::memcpy(entry.normal,n,sizeof entry.normal);
        entry.mode=m;
    }
};
static_assert(sizeof(JointReuse)<6*1024);
inline JointReuse jointReuse;
}
