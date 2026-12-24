#pragma once
#include "game_source.hpp"
#include "free_reserve.hpp"
#include <array>
#include <algorithm>
#include <cstdint>

namespace dusk::pica {
// Keys select expensive first appearances seen during 022 and 023. A hint
// alone does not load anything. Admission requires a real model creation,
// its complete identity and the ordinary checked asset path.
struct EntranceModels {
    static constexpr std::array<std::uint64_t,13> keys{
        0x0e368f421733a78fULL,0xdc05ad71242f4568ULL,0x7f32ab769b61e8b3ULL, // field, pumpkin, wheel
        0xb62f72fa46f137dcULL,0x825a2461ebcd7173ULL,0x066996fe7228c26fULL,
        0x727ea8ebf8970e8eULL,0x23fb819f99d03209ULL,0x0ffce08b4b68b161ULL,
        0xa44d2114f92e72e6ULL,0x69a0307a34475917ULL, // villagers and accessories
        0x8a2d263df06e0f25ULL,0x05528b70d1afe7deULL // common rupee and cursor
    };
    static constexpr unsigned groupKeys=keys.size()-2;
    static constexpr unsigned lifetime=180;
    static constexpr unsigned budget=3u<<20;
    struct Candidate { SourceIdentity source; unsigned seen{}; };
    std::array<Candidate,keys.size()> candidates{};
    // Every native model constructor contributes a hint. Give repeated
    // scenery priority (rocks, vegetation, doors); only the immutable
    // identity survives, never a J3D pointer. Old rooms age out.
    struct Recent {SourceIdentity source{};unsigned seen{},uses{};};
    std::array<Recent,96> recent{};
    unsigned next{};
    void remember(const SourceIdentity& source,unsigned now){
        if(!source.bytes)return;
        for(auto& c:recent)if(c.source==source){
            c.uses=now-c.seen<=lifetime?std::min(c.uses+1,255u):1;
            c.seen=now;return;
        }
        recent[next]={source,now,1};
        next=(next+1)%recent.size();
    }
    template<class Load> void surroundings(unsigned now,Load load){
        // Larger actors cost more than several tiny props together when
        // their first visible draw admits the mesh, materials and skin.
        for(unsigned pass=0;pass<3;++pass){
            for(unsigned i=0;i<recent.size();++i){
                const auto& c=recent[(next+recent.size()-1-i)%recent.size()];
                if(!c.source.bytes || now-c.seen>lifetime)continue;
                const unsigned priority=c.source.bytes>=96*1024 ? 0u : c.uses>1 ? 1u : 2u;
                if(priority!=pass)continue;
                if(!load(c.source))return;
            }
        }
    }
    void clearRecent(){recent={};next=0;}
    bool requested{},enabled{},previous{};
    unsigned hints{},prepared{},skipped{},failed{},used{};
    static std::uint64_t key(const SourceIdentity& source){
        std::uint64_t id=0;
        for(unsigned i=0;i<8;++i)id=id*256+source.sha256[i];
        return id;
    }
    void note(const SourceIdentity& src,unsigned now){
        if(!requested||!src.bytes)return;
        if(enabled)remember(src,now);
        const auto id=key(src);
        for(unsigned i=0;i<keys.size();++i)if(id==keys[i]){
            candidates[i]={src,now};
            ++hints;return;
        }
    }
    template<class Load> void collect(unsigned now,bool warming,Load load){
        if(!requested)return;
        if(warming){
            // A common item alone does not predict that the camera will
            // reveal this group. In 028 those false positives caused 15
            // unused reservations. Require two distinct, recent group
            // members in the same entry, before admitting any image.
            unsigned matches=0;
            for(unsigned i=0;i<groupKeys;++i)
                if(candidates[i].source.bytes&&now-candidates[i].seen<=lifetime)++matches;
            for(auto& c:candidates)if(c.source.bytes){
                const auto copy=c;
                c={};
                if(enabled && matches>=2 && now-copy.seen<=lifetime)load(copy.source);
                else ++skipped;
            }
        }else if(previous)candidates={};
        previous=warming;
    }
    // Offer only the amount that fits the reserve. The file length is
    // checked against this allowance before allocating or reading payloads.
    static constexpr unsigned allowance(unsigned free,unsigned pool,unsigned retained){
        if(!pool || free>pool || retained>=budget)return 0;
        const unsigned floor=freeReserve(pool)+(1u<<20);
        if(free<=floor)return 0;
        const unsigned room=free-floor;
        const unsigned limit=budget-retained < (512u<<10)?budget-retained:(512u<<10);
        return room<limit?room:limit;
    }
    static bool roomFor(unsigned free,unsigned pool,unsigned bytes){
        // A model's packed size bounds its raw input, not every GPU
        // allocation. Keep a separate 1 MiB cushion for transient content.
        if(!pool||free>pool||bytes>budget)return false;
        return std::uint64_t(free)>=std::uint64_t(freeReserve(pool))+(1u<<20)+bytes;
    }
};
}
