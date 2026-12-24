#pragma once
#include "pack.hpp"
#include <bit>
#include <cstring>
// Blend-shape faces: a .bls makes the game rewrite its model's position array,
// and a float normal array too, while it runs (J3DDeformer::deform). A native
// mesh has vertices of its own, so the bank of such a model says which array
// element each of them came from (DEFORM_MAP_FORMAT.md, written by
// Tools/3ds/native_deform_map.py), and every picture reads the arrays again.
namespace dusk::pica {
// The second vertex buffer of a deformed draw: each vertex's position and,
// with inputs 2, its normal after it.
struct DeformStream {const float* data{};unsigned inputs{};};
class DeformMap {
public:
    // The array element of every vertex of one mesh. The counts are the
    // elements each array must have; normals is null when they stay as baked.
    struct Mesh {
        std::uint32_t id{},vertices{},positionCount{},normalCount{};
        const std::uint16_t* positions{};const std::uint16_t* normals{};
    };
    // Borrows the bytes, four-byte aligned, as long as the map is read.
    // `summed`: their reader has checked a sum over them already (a ready
    // model's), so only the header and the rows are looked at.
    static PackError open(std::span<const std::byte> b,DeformMap& out,bool summed=false){
        static_assert(std::endian::native==std::endian::little);
        out={};
        if(b.size()<headerBytes||b.size()%4||reinterpret_cast<std::uintptr_t>(b.data())%4||std::memcmp(b.data(),"DUSKDM01",8)||word(b,8)!=1)return PackError::header;
        const unsigned count=word(b,16),positions=word(b,20),normals=word(b,24);
        if(word(b,12)!=b.size()||!count||count>maxModelParts||count>(b.size()-headerBytes)/rowBytes||
           !positions||positions>65536||normals>65536)return PackError::bounds;
        if(!summed&&crc32(b.first(28),b.subspan(headerBytes))!=word(b,28))return PackError::checksum;
        std::size_t cursor=headerBytes+count*rowBytes;std::uint32_t previous=0;
        // One index array: right after the one before it, padded with zero.
        const auto indices=[&](std::uint32_t offset,unsigned vertices,unsigned elements){
            const std::size_t bytes=std::size_t(vertices)*2,end=cursor+((bytes+3)&~std::size_t(3));
            if(offset!=cursor||end>b.size())return false;
            if(summed){cursor=end;return true;}
            for(std::size_t at=cursor;at<cursor+bytes;at+=2)
                if((std::to_integer<unsigned>(b[at])|std::to_integer<unsigned>(b[at+1])<<8)>=elements)return false;
            for(std::size_t at=cursor+bytes;at<end;++at)if(b[at]!=std::byte{})return false;
            cursor=end;return true;
        };
        for(unsigned n=0;n<count;++n){
            const unsigned at=headerBytes+n*rowBytes,vertices=word(b,at+4);
            if(word(b,at)<=previous||!vertices||vertices>65536||!indices(word(b,at+8),vertices,positions)||
               (normals?!indices(word(b,at+12),vertices,normals):word(b,at+12)!=0))return PackError::layout;
            previous=word(b,at);
        }
        if(cursor!=b.size())return PackError::layout;
        out.bytes=b;return PackError::none;
    }
    unsigned size()const{return bytes.empty()?0:word(bytes,16);}
    std::span<const std::byte> data()const{return bytes;}
    // The same map over a copy of its bytes.
    DeformMap over(const std::byte* copy)const{DeformMap m;m.bytes={copy,bytes.size()};return m;}
    Mesh mesh(unsigned n)const{
        const unsigned at=headerBytes+n*rowBytes,normals=word(bytes,24);
        return {word(bytes,at),word(bytes,at+4),word(bytes,20),normals,element(word(bytes,at+8)),normals?element(word(bytes,at+12)):nullptr};
    }
private:
    static constexpr unsigned headerBytes=32,rowBytes=16;
    static std::uint32_t word(std::span<const std::byte> b,std::size_t at){std::uint32_t v;std::memcpy(&v,b.data()+at,4);return v;}
    const std::uint16_t* element(std::size_t at)const{return reinterpret_cast<const std::uint16_t*>(bytes.data()+at);}
    std::span<const std::byte> bytes{};
};
// A resident mesh of a blend-shape model: where its vertices come from and the
// stream made of them in picture `picture` from the array `source` (no data:
// refused, the picture draws it at rest).
struct DeformedMesh {
    DeformMap::Mesh map{};
    const float* source{};std::uint64_t picture{};DeformStream stream{};
};
}
