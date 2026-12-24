#pragma once
#include "game_source.hpp"
#include "mesh_visibility.hpp"

namespace dusk::pica::chain {
// Obj_keyh and Obj_bkey3 share this rigid mesh. Only its single material
// may use this path. Leave spot light uniforms at their original locations.
constexpr unsigned copies=4,vertexCount=96,indexCount=144;
static_assert(copies<=spotPaletteLimit && copies<=separateNormals);
// A batch with a four-matrix palette bypasses the ordinary one-matrix
// visibility path. Apply exactly its two original tests per link. Consecutive
// survivors share a draw without adding back any internal gaps.
struct Ranges {
    struct Run {unsigned start{},end{};};
    std::array<Run,copies> runs{};
    unsigned count{};
    static_assert(indexCount>visibility::block && indexCount<=2*visibility::block);
    static_assert(indexCount*sizeof(std::uint16_t)%16==0);
    void select(const DrawUniforms& u,const visibility::Box* source){
        count=0;
        for(unsigned n=0;n<copies;++n){
            const visibility::Frustum view(u,n);
            const bool first=!view.outside(source[0]),second=!view.outside(source[1]);
            if(!first&&!second)continue;
            const unsigned offset=n*indexCount;
            const unsigned start=offset+(first?0:visibility::block);
            const unsigned end=offset+(second?indexCount:visibility::block);
            if(count&&runs[count-1].end==start)runs[count-1].end=end;
            else runs[count++]={start,end};
        }
    }
};
constexpr std::array<std::uint8_t,32> key{
    0x96,0x0a,0x90,0x7b,0xc0,0x48,0x72,0xec,0x37,0x4f,0x42,0x46,0xe2,0x4a,0x17,0x2d,
    0x63,0x13,0xa9,0x1b,0x45,0x71,0x24,0x80,0xc4,0x28,0x39,0x5c,0x49,0x95,0xef,0x53};
struct Expanded {
    std::array<Vertex,copies*vertexCount> vertices;
    std::array<std::uint16_t,copies*indexCount> indices;
    bool build(const Vertex* v,const std::uint16_t* ix){
        for(unsigned n=0;n<copies;++n){
            const unsigned base=n*vertexCount;
            for(unsigned i=0;i<vertexCount;++i){
                auto& dest=vertices[base+i];
                dest=v[i];
                if(dest.boneRows[0]!=0||dest.weights!=std::array<std::uint8_t,4>{255,0,0,0})return false;
                for(auto coordinate:dest.position)
                    if(!(coordinate>=-16.f && coordinate<=16.f))return false;
                dest.boneRows[0]=std::uint8_t(3*n);
            }
            for(unsigned i=0;i<indexCount;++i){
                if(ix[i]>=vertexCount)return false;
                indices[n*indexCount+i]=std::uint16_t(base+ix[i]);
            }
        }
        return true;
    }
};
// The game thread supplies a group for the duration of one loose producer
// call. The queue owns the packed result, never these pointers.
using Transform=float[3][4];
inline bool enabled{};
inline const Transform* group{};
inline void copy(Palette& out,const Transform* transforms){
    out.count=copies;out.form=NormalForm::rows;
    for(unsigned n=0;n<copies;++n)for(unsigned i=0;i<3;++i){
        const auto& row=transforms[n][i];
        out.position[3*n+i]={row[0],row[1],row[2],row[3]};
        out.normal[3*n+i]={row[0],row[1],row[2],0};
    }
}
const UniformBinding* binding(const SourceIdentity& source);
inline bool resident(const SourceIdentity& source){return binding(source)!=nullptr;}
// Owner only. The packed command contains copies of the matrices. The
// producer never passes a live model address to the rendering worker.
inline const Palette* packets{};
inline unsigned candidates{},combined{},unavailable{},partial{};
inline bool append(Palette& batch,const Palette& part){
    if(part.count!=1||part.form!=NormalForm::rows||batch.count>=copies)return false;
    const unsigned start=3*batch.count;
    for(unsigned i=0;i<3;++i){
        batch.position[start+i]=part.position[i];
        batch.normal[start+i]=part.normal[i];
    }
    ++batch.count;
    return true;
}
}
