#pragma once
#include "mesh_visibility.hpp"
#include <bit>

namespace dusk::pica::visibility {
// Two independent four-triangle bounds use exactly the same storage
// as the old eight-triangle bound. Round towards the outside. Lost bits
// can only enlarge a box. Input coordinates passed inspectPackedGeometry.
struct CompactBox {
    std::uint16_t lo[3],hi[3];
    static std::uint16_t encode(float v,bool upper){
        auto bits=std::bit_cast<std::uint32_t>(v);
        const bool negative=(bits>>31)!=0;
        return std::uint16_t((bits+((upper!=negative)?65535u:0u))>>16);
    }
    static float decode(std::uint16_t bits){
        return std::bit_cast<float>(std::uint32_t(bits)<<16);
    }
    static CompactBox pack(const Box& b){
        CompactBox out{};
        for(unsigned i=0;i<3;++i){
            out.lo[i]=encode(b.lo[i],false);
            out.hi[i]=encode(b.hi[i],true);
        }
        return out;
    }
    Box unpack()const{
        Box b{};
        for(unsigned i=0;i<3;++i){b.lo[i]=decode(lo[i]);b.hi[i]=decode(hi[i]);}
        return b;
    }
};
static_assert(sizeof(CompactBox)*2==sizeof(Box));
inline constexpr unsigned smallBlock=fineBlock/2;
static_assert(smallBlock==12 && block%smallBlock==0);
inline void splitBuild(Box* storage,std::span<const std::byte> vertices,std::span<const std::byte> indices){
    const std::size_t stride=2*fineBlock;
    for(std::size_t start=0;start<indices.size();start+=stride){
        Box cells[2]{};
        build<smallBlock>(cells,vertices,indices.subspan(start,std::min(stride,indices.size()-start)));
        const CompactBox pair[]{CompactBox::pack(cells[0]),CompactBox::pack(cells[1])};
        std::memcpy(static_cast<void*>(storage+start/stride),pair,sizeof pair);
    }
}
struct SplitSelection:Ranges<smallBlock> {
    void select(const Frustum& view,const Box* coarse,const Box* storage,unsigned indices){
        constexpr unsigned per=block/smallBlock;
        const unsigned total=(indices+smallBlock-1)/smallBlock;
        for(unsigned c=0;c*per<total;++c){
            const auto side=view.side(coarse[c]);
            if(side==Frustum::Side::outside)continue;
            const auto end=std::min(total,(c+1)*per);
            for(unsigned i=c*per;i<end;++i){
                if(side==Frustum::Side::across){
                    CompactBox box;
                    std::memcpy(&box,reinterpret_cast<const std::byte*>(storage)+i*sizeof box,sizeof box);
                    if(view.outside(box.unpack()))continue;
                }
                // PICA reads the first index from an aligned address.
                // A partial leading pair keeps its clipped first half too.
                if(!size && (i&1))keep(i-1,indices);
                keep(i,indices);
            }
        }
    }
};
#if defined(DUSK_GAME_DIAGNOSTICS)
struct SplitTrial {
    bool requested{},enabled{};
    unsigned meshes{},draws{};
    std::uint64_t considered{},submitted{};
};
inline SplitTrial splitTrial;
#endif
}
