#pragma once
#include "game_source.hpp"
#include <string_view>

// Complete identities and source lengths from the audited model banks.
// Only stand-alone packs, never a stage-dependent texture alias. An unknown
// revision or an exhausted reserve falls back to checked on-demand loading.
namespace dusk::pica::ordon {
enum class Visit { other, village, house, spring, opening, crossing, waterfall };
constexpr unsigned delay(Visit v){return (v==Visit::opening||v==Visit::house)?3u:0u;}
constexpr Visit visit(std::string_view stage,int room,int point,int layer){
    if(stage=="F_SP108" && room==1 && point==21 && layer==13)return Visit::waterfall;
    if(stage=="F_SP104" && room==1 && point==24 && layer==13)return Visit::crossing;
    if(stage=="F_SP104" && room==1 && point==0)return Visit::spring;
    if(stage!="F_SP103")return Visit::other;
    if(room==0)return Visit::village;
    if(room!=1)return Visit::other;
    if(point==30 && layer==9)return Visit::opening;
    return Visit::house;
}

// Exact file identity rather than a prefix or an address. No hash parsing
// on the handheld.
consteval SourceIdentity bank(const char (&hex)[65],std::uint32_t size){
    SourceIdentity id{};
    id.bytes=size;
    auto digit=[](char c){return c<='9'?c-'0':c-'a'+10;};
    for(unsigned n=0;n<32;++n)
        id.sha256[n]=std::uint8_t(digit(hex[n*2])*16+digit(hex[n*2+1]));
    return id;
}
// Demo01_03: Uri and Colin appear together, then Ilia and the rancher.
inline constexpr SourceIdentity opening[]={
    bank("b62f72fa46f137dc113712d054c9528501e754108ff13153a72862ec29b1d43d",117536),
    bank("a8669a24f6f8fd2b3db2f208f6bb66faf819752f56c76c2b18d773ca670c6b53",118336),
    bank("94abc9b37ce06bcb635909acab4481a10ef12bdda1c129a643e086d4e2e5d488",166144),
    bank("892c4b30caf2f1d05b96a18d4dc9098766977885f2fda4d8b4ca66194b5e4df6",124224),
};
// First camera turn and the late group, frames 226–468.
inline constexpr SourceIdentity village[]={
    bank("6e07ac02a36dc1c73dc4e868589d4acce1a50454d877a90ed24c178fde2f7b26",3008),
    bank("e43491330925080f83ca962bef720f3692d693a61b2611806e49d30cd356e8e3",3168),
    bank("67294fb4966a70e798e0b0c79d414d36992c4869a7b8939ff168b2d520dc58a4",17888),
    bank("69a68d2d0a99f399e0b3d01eaf789192b0bfde78897331634a8effd394ef6809",17952),
    bank("29c85cc6eb0d338161583afa8839f3a5ec82eecc8eebd96bc9e56eae0d7743ee",12256),
    bank("31244652a24099100d17e875890ed5fd09876d5b6736544593f8620c10f0632b",2816),
    bank("a0e4d4f9cbd2bd48118abcad882e41e7be681b1d0c7fbc149e0fa892f0bdb467",23872),
    bank("580eeffeb88a7251fab46fdd78358da68c7849e5413f9bb844a5d0b7791de0a0",9248),
    bank("414f6ebf61fd000aa2b87af59d76ab9062ae8d58607bd10981d4e59ddd3dd419",10016),
    bank("74e9e07d0c6304efda3ad00e4ddb2d7f40da7c00a387902b69d78cc30764e39b",10688),
    bank("23a11d85529ed97758fc26bc77e9c529bd3d46081c2017daf9abb2e8733280c9",11456),
    bank("4c2ffdd5cfe23335f9d539110119df6af925fe2b797c1dbd72b9b8f4b0db31ba",9088),
};
// House details, the yellow attention cursor and the squirrel seen on return.
inline constexpr SourceIdentity house[]={
    // J_Hyosatu.arc/j_hyousatu.bmd first comes into view during the
    // outbound camera turn. Both measured exits paid a synchronous read.
    bank("414f6ebf61fd000aa2b87af59d76ab9062ae8d58607bd10981d4e59ddd3dd419",10016),
    bank("4a2189cec8e1d20ce67e26c16ceac792bce802d42fd6b0f7778a6616bd05b61a",18208),
    bank("026b98d726560493af9511c2c50a4248d4df2d7531d98b53824798849f7ae978",2336),
    bank("4c2ffdd5cfe23335f9d539110119df6af925fe2b797c1dbd72b9b8f4b0db31ba",9088),
    bank("74e9e07d0c6304efda3ad00e4ddb2d7f40da7c00a387902b69d78cc30764e39b",10688),
    bank("f0ac88f00a3ef3251f34e63a4336b8c83e745d1a650ef093993c23fc63cab981",28128),
};
// Ilia first draws after the bend, even before the spring event starts.
// Her model can otherwise enter well after the initial visibility set.
inline constexpr SourceIdentity ilia=bank("c727d31e6601b0be96858fecddfbc7d2adb9704c45492187dd47ba7ae592f335",165728);
// Bridge, grass and props at the forest entrance.
inline constexpr SourceIdentity spring[]={
    ilia,
    bank("88e9dee160002c456c9909415853e6e9f3611c8ee45a7d814b2152780bf0c503",13600),
    bank("c7dae5dc38cdb56871b972388a287e0e9e00a5d1747c5391d1333e5e990285a5",13152),
    bank("5143ccec0ed0f33e3673fa21fe98a8293e01887fe30183944a79e8370edf885e",10560),
    bank("fe12d77c67c5cac8938aeb5e9e339885ff31cdd046cf7d2c9bb23a69ef16fdd9",2624),
};
// Demo01_02: bridge gate, lock and grass.
inline constexpr SourceIdentity crossing[]={
    bank("9a9d17407609bc21749a85e920bfca16d4ec790f46f0a2f26a8c47a0b304c5db",55616),
    bank("192a11fa62f4f253bf23cb8fcdc313204c6229517c8fd6c97f0ce37b7bf49cda",5440),
    bank("c7dae5dc38cdb56871b972388a287e0e9e00a5d1747c5391d1333e5e990285a5",13152),
};
// Demo01_01: first appearances during dialogue and the cut away.
inline constexpr SourceIdentity waterfall[]={
    bank("e897028f8eef71e812e306d24af6a476d7b987f171bed2bbac640aaec66b5bd8",22400),
    bank("cf2d7b3f17a7687f51ab9d94903adcc9b5a74664f181de7570d218c1074e799b",8480),
    bank("69bfc12ab7c451a9e83fb56347a68f7b03034ff09012686286daef9690d17b95",86720),
};
constexpr std::span<const SourceIdentity> list(Visit v){
    switch(v){
    case Visit::opening:return opening;
    case Visit::village:return village;
    case Visit::house:return house;
    case Visit::spring:return spring;
    case Visit::crossing:return crossing;
    case Visit::waterfall:return waterfall;
    default:return {};
    }
}
// Late camera cuts can come well after the normal 360-picture expiry.
// A new zone or memory pressure still drops every unused reservation.
constexpr unsigned lifetime(const SourceIdentity& s){
    if(s==ilia)return 1100;
    for(const auto& id:opening)if(s==id)return 1500;
    for(const auto& id:crossing)if(s==id)return 1100;
    for(const auto& id:waterfall)if(s==id)return 2700;
    return 360;
}
}
