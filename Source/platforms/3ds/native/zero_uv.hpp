#pragma once
#include "contracts.hpp"

namespace dusk::pica::zero_uv {
// A private resident representation only. The pack, validators, dynamic
// vertices and motion streams always use the original 60-byte vertex.
constexpr unsigned stride=48;
constexpr unsigned secondary=offsetof(Vertex,uv)+2*sizeof(float);
static_assert(secondary==32 && offsetof(Vertex,color)==48 && sizeof(Vertex)==60);
constexpr unsigned boneRows=36+offsetof(Vertex,boneRows)-offsetof(Vertex,color); // As store() leaves them.
inline bool eligible(std::span<const std::byte> input) {
    if(input.empty()||input.size()%sizeof(Vertex))return false;
    constexpr std::array<std::byte,16> zeros{};
    for(std::size_t i=0;i<input.size();i+=sizeof(Vertex))
        if(std::memcmp(input.data()+i+secondary,zeros.data(),zeros.size()))return false;
    return true;
}
inline void store(std::byte* dest,std::span<const std::byte> input){
    for(std::size_t i=0;i<input.size();i+=sizeof(Vertex),dest+=stride){
        std::memcpy(dest,input.data()+i,secondary);
        std::memset(dest+secondary,0,4);
        std::memcpy(dest+36,input.data()+i+48,12);
    }
}
inline Vertex unpack(const void* data,unsigned index){
    const auto* v=static_cast<const std::byte*>(data)+stride*index;
    Vertex out{};
    std::memcpy(static_cast<void*>(&out),v,secondary);
    std::memcpy(reinterpret_cast<std::byte*>(&out)+48,v+36,12);
    return out;
}
constexpr std::size_t indexOffset(const GeometryInfo& info){
    return (info.vertices*(info.zeroUV?stride:sizeof(Vertex))+15u)&~std::size_t(15);
}
// Where a mesh's levels (level_map.hpp) lie in its bytes.
constexpr std::size_t levelOffset(const GeometryInfo& info){return indexOffset(info)+align16(std::size_t(info.indices)*2);}
constexpr std::size_t uncompressedBytes(const GeometryInfo& info){
    return info.bytes+(info.zeroUV?align16(std::size_t(info.vertices)*sizeof(Vertex))-indexOffset(info):0);
}

// The generated stream supplies the UVs marked by mask, in float pairs.
// In the resident buffer occupy exactly four bytes for the two zero UVs.
// With one replaced, let the other read two zero shorts. With both
// replaced, use a four-byte padding field. Index 0xd pads eight bytes.
struct Layout {
    std::array<VertexLoader,8> loaders=vertexLoaders;
    std::uint64_t order{};
    unsigned count{};
    constexpr void field(unsigned id){order|=std::uint64_t(id)<<(4*count++);}
    constexpr explicit Layout(unsigned mask){
        field(0);field(1);field(mask&1?0xd:2);
        if(!(mask&6)){
            loaders[3]={3,1,2};loaders[4]={4,1,2};field(3);field(4);
        }else if((mask&6)==6){
            field(0xc);
        }else{
            const unsigned kept=mask&2?4:3;
            loaders[kept].format=2;
            field(kept);
        }
        field(5);field(6);field(7);
    }
};
constexpr std::array<Layout,8> layouts{Layout(0),Layout(1),Layout(2),Layout(3),
                                      Layout(4),Layout(5),Layout(6),Layout(7)};
constexpr bool valid(unsigned mask){
    const auto& spec=layouts[mask];
    unsigned consumed=0,seen=0;
    for(unsigned j=0;j<spec.count;++j){
        const unsigned k=(spec.order>>(j*4))&15;
        if(k==0xc||k==0xd){consumed+=k==0xc?4:8;continue;}
        if(k>=8||seen&(1u<<k)||spec.loaders[k].input!=k)return false;
        if(k==5&&consumed!=36)return false;
        seen|=1u<<k;
        consumed+=vertexLoaderBytes(spec.loaders[k]);
    }
    return consumed==stride&&seen==(255u^(mask<<2));
}
static_assert([]{for(unsigned i=0;i<8;++i)if(!valid(i))return false;return true;}());
#if defined(DUSK_GAME_DIAGNOSTICS) || defined(DUSK_TEST_ZERO_UV)
struct Trial {
    bool requested{},enabled{};
    unsigned total{},packed{};
    std::uint64_t vertices{},saved{};
    unsigned draws{},warped{},casters{},fastCasters{};
};
inline Trial trial;
#endif
}
