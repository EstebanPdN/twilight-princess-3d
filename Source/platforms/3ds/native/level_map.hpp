#pragma once
#include "pack.hpp"
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
// Fewer triangles for what is small: other lists over the vertices a mesh
// already has, each with how far it may lie from the whole mesh
// (LEVEL_MAP_FORMAT.md, written by Tools/3ds/native_mesh_levels.py).
namespace dusk::pica {
// A shadow caster is drawn with the coarsest list that lies within this many
// texels of its tile (Renderer::drawCasters). 0: whole.
#if defined(DUSK_GAME_DIAGNOSTICS) || !defined(__3DS__)
inline std::atomic<float> casterTexels{.5f};
// The meshes of the picture take the coarsest list the size of a pixel allows
// there (level_choice.hpp).
inline std::atomic<bool> pictureLists{true};
#else
inline constexpr float casterTexels=.5f;
inline constexpr bool pictureLists=true;
#endif
struct Level {
    float error{};         // In the mesh's units: times its bones' stretch, the world's.
    std::uint32_t first{}; // Where its list starts, in bytes from the run's start. 0: the mesh's own list.
    std::uint16_t indices{},zero{}; // 0 indices: nothing of the mesh is left.
};
static_assert(sizeof(Level)==12&&offsetof(Level,indices)==8);
// Where the vertices of one bone lie, in the mesh's units: whatever the pose,
// none is nearer to the camera than the nearest of these boxes.
struct BoneBox {
    std::array<float,3> middle{},half{}; // half < 0: the bone has none.
};
static_assert(sizeof(BoneBox)==24);
// A mesh's run, 16-byte aligned: this, the levels (the picture's, then the
// shadow caster's; the finest of each first), the boxes, the lists, each
// 16-byte aligned like every index list the GPU is given.
struct LevelRun {
    std::uint8_t pictures{},casters{},bones{};
    // 1: the meshes of the model that say so change together in the picture: as
    // many levels each, and the first of them that is drawn chooses. 0: alone.
    std::uint8_t together{};
    float reach{}; // How much nearer to the camera than this mesh any other of those may come, in its units.
    static LevelRun of(const std::byte* run){LevelRun out;std::memcpy(static_cast<void*>(&out),run,sizeof out);return out;}
};
static_assert(sizeof(LevelRun)==8&&offsetof(LevelRun,reach)==4);
inline std::span<const Level> pictureLevels(const std::byte* run){
    return {reinterpret_cast<const Level*>(run+sizeof(LevelRun)),LevelRun::of(run).pictures};
}
inline std::span<const Level> casterLevels(const std::byte* run){
    const auto r=LevelRun::of(run);
    return {reinterpret_cast<const Level*>(run+sizeof(LevelRun))+r.pictures,r.casters};
}
inline std::span<const BoneBox> boneBoxes(const std::byte* run){
    const auto r=LevelRun::of(run);
    return {reinterpret_cast<const BoneBox*>(run+sizeof(LevelRun)+(r.pictures+r.casters)*sizeof(Level)),r.bones};
}
class LevelMap {
public:
    struct Mesh {std::uint32_t id{},vertices{},indices{};std::span<const std::byte> run{};};
    // Borrows the bytes, as long as the map is read.
    static PackError open(std::span<const std::byte> b,LevelMap& out){
        static_assert(std::endian::native==std::endian::little);
        out={};
        if(b.size()<headerBytes||std::memcmp(b.data(),"DUSKLV01",8)||word(b,8)!=1)return PackError::header;
        const unsigned count=word(b,16);
        if(word(b,12)!=b.size()||!count||count>maxModelParts||count>(b.size()-headerBytes)/rowBytes||word(b,20)||word(b,24))return PackError::bounds;
        if(crc32(b.first(28),b.subspan(headerBytes))!=word(b,28))return PackError::checksum;
        LevelMap map;map.bytes=b;
        std::size_t cursor=align16(headerBytes+count*rowBytes);std::uint32_t previous=0;unsigned together=0;
        for(auto v:b.subspan(headerBytes+count*rowBytes,std::min(cursor,b.size())-headerBytes-count*rowBytes))if(v!=std::byte{})return PackError::layout;
        for(unsigned n=0;n<count;++n){
            const auto at=headerBytes+n*rowBytes;
            const auto offset=word(b,at+12),size=word(b,at+16);
            if(offset!=cursor||size<16||size%16||cursor>b.size()||size>b.size()-cursor)return PackError::layout;
            const auto m=map.mesh(n);
            if(m.id<=previous||!m.vertices||m.vertices>65536||!m.indices||m.indices>65535||m.indices%3||!sound(m))return PackError::layout;
            if(const auto run=LevelRun::of(m.run.data());run.together){
                if(together&&together!=run.pictures)return PackError::layout;
                together=run.pictures;
            }
            previous=m.id;cursor+=size;
        }
        if(cursor!=b.size())return PackError::layout;
        out=map;return PackError::none;
    }
    unsigned size()const{return bytes.empty()?0:word(bytes,16);}
    Mesh mesh(unsigned n)const{
        const auto at=headerBytes+n*rowBytes;
        return {word(bytes,at),word(bytes,at+4),word(bytes,at+8),bytes.subspan(word(bytes,at+12),word(bytes,at+16))};
    }
    // The row of a mesh; without a run when it has no levels.
    Mesh find(std::uint32_t id)const{
        for(unsigned n=0;n<size();++n)if(word(bytes,headerBytes+n*rowBytes)==id)return mesh(n);
        return {};
    }
private:
    static constexpr unsigned headerBytes=32,rowBytes=20,maxLevels=15;
    static std::uint32_t word(std::span<const std::byte> b,std::size_t at){std::uint32_t v;std::memcpy(&v,b.data()+at,4);return v;}
    static bool sound(const Mesh& m){
        const auto run=LevelRun::of(m.run.data());
        const unsigned count=run.pictures+run.casters;
        const std::size_t boxes=sizeof run+count*sizeof(Level),lists=boxes+run.bones*sizeof(BoneBox);
        if(!count||run.pictures>maxLevels||run.casters>maxLevels||run.bones>paletteSize||!run.bones!=!run.pictures||
           run.together>unsigned(run.pictures>0)||!std::isfinite(run.reach)||run.reach<0||(run.reach>0&&!run.together)||lists>m.run.size())return false;
        float before=0;
        for(unsigned n=0;n<count;++n){
            Level l;std::memcpy(static_cast<void*>(&l),m.run.data()+sizeof run+n*sizeof l,sizeof l);
            if(n==run.pictures)before=0;
            if(!std::isfinite(l.error)||!(l.error>before)||l.zero||l.indices%3)return false;
            before=l.error;
            if(!l.first){if(l.indices!=m.indices)return false;continue;}
            if(l.indices>m.indices||l.first<lists||l.first%16||l.first>m.run.size()||2u*l.indices>m.run.size()-l.first)return false;
            for(unsigned i=0;i<l.indices;++i){
                const auto at=l.first+2*i;
                if((std::to_integer<unsigned>(m.run[at])|std::to_integer<unsigned>(m.run[at+1])<<8)>=m.vertices)return false;
            }
        }
        for(unsigned n=0;n<run.bones;++n){
            BoneBox b;std::memcpy(static_cast<void*>(&b),m.run.data()+boxes+n*sizeof b,sizeof b);
            for(unsigned k=0;k<3;++k)if(!std::isfinite(b.middle[k])||!std::isfinite(b.half[k])||(b.half[k]<0)!=(b.half[0]<0))return false;
        }
        return true;
    }
    std::span<const std::byte> bytes{};
};
}
