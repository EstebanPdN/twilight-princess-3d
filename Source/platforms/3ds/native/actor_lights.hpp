#pragma once
#include "actor_fog.hpp"

namespace dusk::pica {
// Each movable background owns one light rig. Save the values while the
// actor is alive. Material indices may have distinct ambient colours.
// Slot 1 stays with the renderer. The actor supplies only 0 and 2 to 7.
template<class Light> struct ActorLights {
    struct Material {
        std::uint8_t present{};
        bool hasAmbient{};
        std::array<std::uint8_t,3> ambient{};
    };
    struct Set {std::array<Light,7> lamps{};};
    std::array<Set,128> sets{};
    std::array<Material,512> materials{};
    static constexpr unsigned index(unsigned slot){return slot==0?0:slot-1;}
    template<class Data,class Environment>
    void remember(ActorFog& fog,unsigned serial,const void* owner,Data* data,Environment& actor){
        if(!fog.watchLights)return;
        auto* entry=fog.lookup(serial,owner,data,0);
        if(!entry)return;
        auto& set=sets[entry-fog.entries.data()];
        unsigned saved=0;
        for(unsigned i=0;i<entry->count;++i){
            auto& record=materials[entry->offset+i];
            record={};
            auto* mat=data->getMaterialNodePointer(i);
            auto* block=mat?mat->getColorBlock():nullptr;
            if(!block)continue;
            if(const auto* c=block->getAmbColor(0)){
                record.hasAmbient=true;record.ambient={c->r,c->g,c->b};
            }
            for(unsigned j=0;j<8;++j){
                if(j==1)continue;
                auto* expected=j==0?&actor.mLightObj:&actor.mLights[j-2];
                if(block->getLight(j)!=expected)continue;
                record.present|=1u<<j;
                if(saved&(1u<<j))continue;
                set.lamps[index(j)]=*expected->getLightInfo();
                saved|=1u<<j;
            }
        }
    }
    template<class Ambient> void applyAmbient(ActorFog& fog,const ActorFog::Entry& e,unsigned material,
                                             Ambient& value){
        const auto& r=materials[e.offset+material];
        if(!r.hasAmbient)return;
        bool differs=false;
        for(unsigned i=0;i<3;++i){
            const float saved=r.ambient[i]*(1.f/255);
            differs|=saved!=value[i];
            if(fog.restoreLights)value[i]=saved;
        }
        fog.ambientChanges+=differs;
    }
    const Light& choose(ActorFog& fog,const ActorFog::Entry& e,unsigned material,unsigned slot,Light& live){
        if(slot>=8||!(materials[e.offset+material].present&(1u<<slot)))return live;
        auto& saved=sets[&e-fog.entries.data()].lamps[index(slot)];
#if defined(DUSK_GAME_DIAGNOSTICS) || !defined(__3DS__)
        ++fog.comparedLights;
        fog.lightChanges+=!(saved==live);
#endif
        return fog.restoreLights?saved:live;
    }
};
#if defined(DUSK_GAME_DIAGNOSTICS) || (defined(__3DS__) && defined(DUSK_PICA_GAME_DRAW))
template<class Light> inline ActorLights<Light> actorLights;
#endif
}
