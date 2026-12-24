#pragma once
#include "gx_commands.hpp"
#include <algorithm>
#include <bit>
#include <cstring>

namespace dusk::native::gx {
// Diagnostic oracle. Re-expand the actual wire indices supplied to the
// adapter. This shares neither the hash nor the table lookup of the indexer.
inline bool sameLeafCorners(const CommandDraw& indexed,std::span<const u8> original){
    constexpr unsigned stride=18;
    if(indexed.primitive!=GX_TRIANGLES||!indexed.indexCount||indexed.indexCount%3||
       indexed.indexCount>65535||indexed.indexCount*stride!=original.size()||
       indexed.vertices.size()!=stride*indexed.vertexCount||
       indexed.indices.size()!=indexed.indexCount*sizeof(u16))return false;
    for(unsigned i=0;i<indexed.indexCount;++i){
        u16 at;
        std::memcpy(&at,indexed.indices.data()+i*sizeof(at),sizeof(at));
        if(at>=indexed.vertexCount||std::memcmp(indexed.vertices.data()+at*stride,original.data()+i*stride,stride))
            return false;
    }
    return true;
}

// Grass and flowers expand the original strips into GX_TRIANGLES with
// direct positions and colours. The same corner can occur several times.
// Reuse the processor's existing staging area, with a small direct-mapped
// table. Hash collisions only replace an entry after a full-byte comparison.
// Neither draw order nor winding changes. The arrays stay borrowed by the
// same synchronous call and indices are local to this single primitive.
inline bool indexLeafTriangles(CommandDraw& p,const aurora::gx::dl::VtxLayout& layout,
                               const PrimitiveBatchScratch& storage){
    constexpr unsigned stride=18,slots=256;
    const unsigned count=p.vertexCount;
    if(p.primitive!=GX_TRIANGLES||p.indexCount||!p.indices.empty()||count<6||count%3||
       layout.stride!=stride||p.vertices.size()!=count*stride||
       layout.attrs[GX_VA_POS].type!=GX_DIRECT||layout.attrs[GX_VA_POS].size!=12||
       layout.attrs[GX_VA_NRM].type!=GX_INDEX8||layout.attrs[GX_VA_NRM].offset!=12||
       layout.attrs[GX_VA_CLR0].type!=GX_DIRECT||layout.attrs[GX_VA_CLR0].size!=4||
       layout.attrs[GX_VA_TEX0].type!=GX_INDEX8||layout.attrs[GX_VA_TEX0].offset!=17||
       count>storage.maxVertices||p.vertices.size()>storage.vertices.size()||
       count>storage.indices.size()||storage.hashSlots.size()<slots)return false;
    auto out=storage.vertices.first(p.vertices.size());
    auto indices=storage.indices.first(count);
    auto table=storage.hashSlots.first(slots);
    const auto overlap=[](auto a,auto b){
        if(a.empty()||b.empty())return false;
        const auto x=reinterpret_cast<std::uintptr_t>(a.data()),y=reinterpret_cast<std::uintptr_t>(b.data());
        return x<=y?y-x<a.size_bytes():x-y<b.size_bytes();
    };
    const auto aliases=[&](auto in){return overlap(in,out)||overlap(in,indices)||overlap(in,table);};
    if(overlap(table,out)||overlap(table,indices)||overlap(out,indices)||aliases(p.vertices)||
       aliases(p.arrays[GX_VA_NRM].bytes)||aliases(p.arrays[GX_VA_TEX0].bytes))return false;
    std::fill(table.begin(),table.end(),0);
    unsigned unique=0;
    for(unsigned j=0;j<count;++j){
        const u8* v=p.vertices.data()+j*stride;
        u32 x,z;std::memcpy(&x,v,4);std::memcpy(&z,v+8,4);
        // Position and UV are usually distinct for adjacent corners.
        // All fields, including the normal, colour and signed zero bits
        // participate in equality even if a hash slot matches.
        const u32 key=x^std::rotl(z,7)^(u32(v[12])<<8)^v[17];
        u16& slot=table[(key*0x9e3779b1u)>>24];
        if(!slot||std::memcmp(v,out.data()+stride*(slot-1),stride)){
            std::memcpy(out.data()+stride*unique,v,stride);
            slot=u16(++unique);
        }
        indices[j]=slot-1;
    }
    if(unique<3||unique==count)return false;
    p.vertices=out.first(unique*stride);
    p.indices={reinterpret_cast<const u8*>(indices.data()),indices.size_bytes()};
    p.indexCount=count;p.vertexCount=u16(unique);
    return true;
}
}
