#include "asset_pack.hpp"
#include <cstring>
namespace dusk::pica {
namespace {
std::uint32_t word(std::span<const std::byte> b,std::size_t at){std::uint32_t v=0;for(unsigned n=0;n<4;++n)v|=std::to_integer<unsigned>(b[at+n])<<(8*n);return v;}
}
bool AssetPack::checksumMatches(std::span<const std::byte> b){
    return b.size()>=128&&crc32(b.first(124),b.subspan(128))==word(b,124);
}
PackError AssetPack::open(std::span<const std::byte> b,const SourceIdentity& expected,AssetPack& out,bool checksumChecked){
    out={};
    if(b.size()<128||b.size()>maxBytes||std::memcmp(b.data(),"DUSKNA01",8)||word(b,8)!=1)return PackError::header;
    const unsigned count=word(b,20);
    if(word(b,12)!=b.size()||!expected.bytes||word(b,16)!=expected.bytes||!count||count>maxModelParts||std::memcmp(b.data()+24,expected.sha256.data(),32))return PackError::layout;
    if(word(b,96)>1)return PackError::layout;
    if(!checksumChecked&&crc32(b.first(124),b.subspan(128))!=word(b,124))return PackError::checksum;
    std::array<std::span<const std::byte>,8> parts{};std::size_t cursor=128;
    for(unsigned n=0;n<8;++n){const unsigned at=n<5?56+n*8:100+(n-5)*8;
        const auto offset=word(b,at),bytes=word(b,at+4);
        if(n>=5&&!offset&&!bytes)continue; // No deformation, pattern or level map.
        if(offset!=cursor||bytes>b.size()-cursor||(!bytes&&n!=1))return PackError::layout;
        parts[n]=b.subspan(cursor,bytes);const auto next=align16(cursor+bytes);if(next>b.size())return PackError::bounds;
        for(auto v:b.subspan(cursor+bytes,next-cursor-bytes))if(v!=std::byte{})return PackError::layout;
        cursor=next;
    }
    if(cursor!=b.size()||parts[4].size()!=count*4)return PackError::layout;
    if(auto e=MeshPack::open(parts[0],out.meshes);e!=PackError::none)return e;
    if(!parts[1].empty())if(auto e=TexturePack::open(parts[1],out.images);e!=PackError::none)return e;
    if(auto e=MaterialPack::open(parts[2],out.materials);e!=PackError::none)return e;
    if(!parts[5].empty())if(auto e=DeformMap::open(parts[5],out.deform);e!=PackError::none)return e;
    if(!parts[6].empty())if(auto e=PatternMap::open(parts[6],out.patterns);e!=PackError::none)return e;
    if(!parts[7].empty())if(auto e=LevelMap::open(parts[7],out.levels);e!=PackError::none)return e;
    if(auto e=ModelPlan::open(parts[3],out.plan);e!=PackError::none)return e;
    if(out.plan.size()!=count){out.plan={};return PackError::layout;}
    if(!out.shapes.reset(count)){out.plan={};return PackError::allocation;}
    for(unsigned n=0;n<count;++n){out.shapes[n]=word(parts[4],n*4);if(out.shapes[n]>=4096){out.plan={};return PackError::layout;}}
    out.requiresTextureContext=word(b,96)!=0;return PackError::none;
}
}
