#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

namespace dusk::pica {
// Which meshes the PICA reads from its own memory. A room's weigh 3 to 7 MB
// and their place there is one. What a copy saves is paid by index drawn, and
// what it takes by byte: the ones drawn most for each byte go there. A mesh's
// vertices, its list and its lists of fewer triangles (level_map.hpp) go
// apart: an index takes two bytes and the vertices it names twenty to forty,
// and a mesh far away is drawn with the shorter lists only.
enum class MeshPart:std::uint8_t {vertices,list,levels}; // As they lie in its bytes.
inline constexpr unsigned meshParts=3;
struct MeshPiece {
    std::uint32_t mesh{},bytes{}; // Its handle, and what it takes of the place.
    std::uint32_t indices{};      // Drawn lately (MeshUse::settle).
    float worth{};                // worthOf.
    MeshPart part{};
    bool placed{},wanted{};
};
// A piece in the place counts for an eighth more, so that two alike do not
// take turns.
inline float worthOf(std::uint32_t indices,std::uint32_t bytes,bool placed){
    return bytes?float(indices)*(placed?1.125f:1.f)/float(bytes):0.f;
}
// The best first, with the ones that go into `room` bytes marked: what does not
// fit any more leaves its turn to the next.
inline void choosePieces(std::span<MeshPiece> pieces,std::size_t room){
    std::sort(pieces.begin(),pieces.end(),[](const MeshPiece& a,const MeshPiece& b){
        if(a.worth!=b.worth)return a.worth>b.worth;
        return a.mesh!=b.mesh?a.mesh<b.mesh:a.part<b.part;
    });
    for(auto& p:pieces){
        p.wanted=p.worth>0&&p.bytes<=room;
        if(p.wanted)room-=p.bytes;
    }
}
// One mesh's draws: the indices since the last choice, then the smoothed number
// of the choices before. The vertices are read by every draw, a list only by
// those that leave no part of the mesh out.
struct MeshUse {
    std::uint32_t drawn[meshParts]{},smoothed[meshParts]{};
    std::uint32_t copies{}; // Its parts in the place, drawn or not.
    bool idle()const{return !drawn[0]&&!smoothed[0]&&!smoothed[1]&&!smoothed[2]&&!copies;} // Every draw reads vertices.
    std::uint32_t settle(unsigned part){
        auto& s=smoothed[part];
        s=std::uint32_t(std::uint64_t(s)*3/4)+drawn[part];drawn[part]=0;return s;
    }
};
// The part of the drawn indices whose vertices, and whose lists, a place of
// `room` bytes would hold, for pieces in the order of choosePieces.
struct MeshShare {float vertices{},lists{};};
inline MeshShare shareOf(std::span<const MeshPiece> pieces,std::size_t room){
    std::uint64_t held[meshParts]{},all=0;
    for(const auto& p:pieces){
        if(p.part==MeshPart::vertices)all+=p.indices;
        if(!p.indices||p.bytes>room)continue;
        room-=p.bytes;held[unsigned(p.part)]+=p.indices;
    }
    return all?MeshShare{float(held[0])/float(all),float(held[1]+held[2])/float(all)}:MeshShare{};
}
}
