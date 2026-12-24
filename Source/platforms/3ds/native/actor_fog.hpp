#pragma once
#include <array>
#include <cstdint>

namespace dusk::pica {
// Movable scenery can enter models from different rooms with a shared
// J3D material. Each GX list carries the fog from its own entry. Store
// those values separately, without mutating the shared material at draw.
struct ActorFog {
    struct Values {
        float start{},end{};
        std::uint32_t color{};
        unsigned type{};
        template<class Fog> static Values from(const Fog& fog){
            return {fog.mStartZ,fog.mEndZ,unsigned(fog.mColor.r)|(unsigned(fog.mColor.g)<<8)|
                (unsigned(fog.mColor.b)<<16)|0xff000000u,unsigned(fog.mType)};
        }
    };
    struct Entry {
        const void* owner{};
        const void* source{};
        unsigned serial{},offset{},count{};
        int room{};
    };
    // The painter consumes the previous list before entry of the next one.
    // All accesses are on the game thread. Keys are compared, never followed.
    std::array<Entry,128> entries{};
    std::array<Values,512> samples{};
    unsigned stamp{},used{},tracked{},hits{},changed{},applied{},full{},incompatible{};
    bool requested{},enabled{};
    bool watchLights{},restoreLights{};
    unsigned comparedLights{},lightChanges{},ambientChanges{};

    static unsigned key(const void* owner){
        return unsigned((reinterpret_cast<std::uintptr_t>(owner)>>5)*2654435761u)>>25;
    }
    Entry* entry(const void* owner){
        unsigned at=key(owner);
        for(unsigned n=0;n<entries.size();++n){
            auto& e=entries[(at+n)%entries.size()];
            if(!e.owner||e.serial!=stamp||e.owner==owner)return &e;
        }
        return nullptr;
    }
    Entry* lookup(unsigned serial,const void* owner,const void* data,unsigned material){
        if(!requested||!owner||!used||serial-stamp>1)return nullptr;
        auto* e=entry(owner);
        if(!e||e->owner!=owner||e->serial!=stamp||e->source!=data||material>=e->count)return nullptr;
        return e;
    }
    template<class Data> void remember(unsigned serial,const void* owner,Data* data,int room){
        if(!requested||!owner||!data)return;
        if(stamp!=serial){stamp=serial;used=0;}
        auto* e=entry(owner);
        const unsigned count=data->getMaterialNum();
        if(!e||!count||count>samples.size()-used){
            if(e)*e={owner,data,serial,0,0,room};
            ++full;return;
        }
        *e={owner,data,serial,used,count,room};
        for(unsigned i=0;i<count;++i){
            auto* mat=data->getMaterialNodePointer(i);
            const auto* fog=mat?mat->getFog():nullptr;
            samples[used++]=fog?Values::from(*fog):Values{};
        }
        ++tracked;
    }
    template<class Report>
    void resolve(unsigned serial,const void* owner,const void* data,unsigned material,
                 unsigned type,float& start,float& end,std::uint32_t& color,Report log){
        auto* e=lookup(serial,owner,data,material);
        if(!e||!type)return;
        const auto& v=samples[e->offset+material];
        if(type!=v.type||!(v.end-v.start>=.01f)){++incompatible;return;}
        ++hits;
        if(v.start==start&&v.end==end&&v.color==color)return;
        ++changed;
#if defined(DUSK_GAME_DIAGNOSTICS)
        if(changed<=12)log("DLFOG_CHANGE %u %d %u %.2f %.2f %08x %.2f %.2f %08x\n",
                          serial,e->room,material,double(start),double(end),color,
                          double(v.start),double(v.end),v.color);
#else
        (void)log;
#endif
        if(enabled){start=v.start;end=v.end;color=v.color;++applied;}
    }
};
#if defined(__3DS__) && defined(DUSK_PICA_GAME_DRAW)
// On in every build: a test shows the player's picture. The controls are
// actor-fog.txt and actor-light.txt (0), in diagnostic builds alone.
inline ActorFog actorFog{.requested=true,.enabled=true,.watchLights=true,.restoreLights=true};
#elif defined(DUSK_GAME_DIAGNOSTICS)
inline ActorFog actorFog{};
#endif
}
