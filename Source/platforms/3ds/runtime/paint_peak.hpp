#pragma once
#include <cstdint>

namespace dusk::native::paint {
// The main painter calls several independent lists in each GPU phase.
// Keep at most one expensive name per category, then publish after join.
struct Peak {
    const char* name{};
    std::uint64_t ticks{};
    void add(const char* what,std::uint64_t elapsed){
        if(elapsed>ticks){name=what;ticks=elapsed;}
    }
};
// Every painter call of the picture (DLPAINT): its name (the
// call's own label, one pointer per call site), ticks and calls; a full
// table keeps the first `capacity` names and counts the rest in `other`.
struct Lists {
    static constexpr unsigned capacity=48;
    const char* name[capacity]{};
    std::uint64_t ticks[capacity]{};
    std::uint16_t calls[capacity]{};
    unsigned count{};
    std::uint64_t other{};
    void clear(){count=0;other=0;}
    void add(const char* what,std::uint64_t elapsed){
        for(unsigned i=0;i<count;++i)if(name[i]==what){ticks[i]+=elapsed;++calls[i];return;}
        if(count==capacity){other+=elapsed;return;}
        name[count]=what;ticks[count]=elapsed;calls[count]=1;++count;
    }
};
// Packets of a J3D draw buffer that drew no model shape (no owner), by type
// (their vtable), on a profiled picture (J3DDrawBuffer.cpp nativeDrawPacket).
struct Packets {
    static constexpr unsigned capacity=32;
    const void* type[capacity]{};
    std::uint64_t ticks[capacity]{};
    std::uint16_t calls[capacity]{};
    unsigned count{};
    std::uint64_t other{};
    void clear(){count=0;other=0;}
    void add(const void* what,std::uint64_t elapsed){
        for(unsigned i=0;i<count;++i)if(type[i]==what){ticks[i]+=elapsed;++calls[i];return;}
        if(count==capacity){other+=elapsed;return;}
        type[count]=what;ticks[count]=elapsed;calls[count]=1;++count;
    }
};
struct Picture {
    Peak scene,overlay;
    Lists lists;
    Packets packets;
    bool recording{};
    void start(bool on){scene={};overlay={};lists.clear();packets.clear();recording=on;}
    void note(bool ui,const char* name,std::uint64_t duration){
        if(!recording)return;
        (ui?overlay:scene).add(name,duration);
        lists.add(name,duration);
    }
    void packet(const void* type,std::uint64_t duration){if(recording)packets.add(type,duration);}
};
#if defined(DUSK_GAME_DIAGNOSTICS)
inline Picture picture;
#endif
}
