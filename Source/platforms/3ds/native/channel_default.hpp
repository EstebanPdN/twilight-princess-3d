#pragma once

namespace dusk::pica {
// The Metal reference reads zero for an absent colour array. The first
// native bank series stored opaque white in its fixed vertex layout. Use
// the existing per-channel material override only for an omitted attribute.
// Preserve register alpha, authored colours, geometry and depth writes.
struct ChannelDefault {
    bool requested{},enabled{};
    unsigned absent{},applied{};
    template<class D> static bool missing(const D* descriptor,unsigned colour,unsigned end){
        if(!descriptor)return false;
        for(unsigned n=0;n<32;++n){
            if(unsigned(descriptor[n].attr)==end)return true;
            if(unsigned(descriptor[n].attr)==colour && descriptor[n].type!=0)return false;
        }
        return false;
    }
    template<class U> void apply(U& u){
        ++absent;
        if(enabled){
            u.channelColor&=0xff000000u;
            u.channelMask|=1u;
            ++applied;
        }
    }
};
#if defined(__3DS__) && defined(DUSK_PICA_GAME_DRAW)
// On in every build; vertex-default.txt 0 is a diagnostic build's control.
inline ChannelDefault vertexDefault{.requested=true,.enabled=true};
#elif defined(DUSK_GAME_DIAGNOSTICS)
inline ChannelDefault vertexDefault;
#endif
}
