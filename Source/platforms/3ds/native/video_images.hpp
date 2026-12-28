#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace dusk::pica {
// Images in the PICA's own memory. Every line the texture unit's small caches
// miss is a trip to linear memory (FCRAM), and almost five of the six
// megabytes of VRAM are free in play. An image made from bytes nobody
// rewrites (a model's, a converted flat image's) gets a copy in VRAM at the
// start of the picture after its first draw, by the transfer engine, and is
// read there. Its linear bytes stay: the CPU reads them (textureStorage), and
// unit 1 never reads a four-bit image from VRAM (I-MEM-13).
// off: no copies. made: copies stand and nothing reads them (the control of
// the A/B "vramimages"). read: draws read them, in every
// build (New 3DS, 2026-12-22: 0.6 to 5.0 ms less GPU time a picture in eight
// rooms, 0.5 to 1.9 ms less on core 0, the same pictures).
enum class VideoImages:unsigned {off,made,read};
inline std::atomic<VideoImages> videoImages{VideoImages::read};
// Which image has the memory when it is not enough for all (New 3DS,
// 2026-12-27, pixels of 5.7 ns with any image from VRAM). One read at the level
// that fits the screen costs nothing more from FCRAM with half a byte a texel,
// and a tenth more with two. Read finer than that, by a negative bias or for
// want of smaller levels, one of two bytes costs 10 ns a pixel at two texels a
// pixel and 40 ns at four, against 5.6 and 10 to 15 from VRAM. So an image that
// needs it more takes the place of those that need it less, else whoever was
// drawn first keeps it (the control).
inline std::atomic<bool> imagesByNeed{true};
// Bytes that a pixel misses, in halves: four times as many with each whole level
// read too fine, up to two. `bias` in 256ths, as the PICA has it. An image of one
// level drawn without depth is one of the flat ones, close to its own size.
constexpr unsigned imageNeed(unsigned halfBytes,int bias,bool oneLevel,bool flat){
    const int finer=oneLevel?(flat?0:2):(128-bias)/256;
    return halfBytes<<2*std::clamp(finer,0,2);
}
// Meshes, the same way (A/B "vrammeshes"): the vertex unit reads every index of
// a draw, and the vertices it does not hold, from the memory the processor and
// the screen share. The CPU goes on reading the linear bytes (visibility, cuts).
// Their copies have a place of their own, taken before the images break up the
// rest, and the meshes drawn most for each byte have it (mesh_choice.hpp).
// vertices: draws read those from the copies and the lists where they were (the
// control of the A/B "vramlists"). read (New 3DS,
// 1.1 and 1.4 ms less GPU time a picture, 0.5 less on core 0).
enum class VideoMeshes:unsigned {off,made,vertices,read};
inline std::atomic<VideoMeshes> videoMeshes{VideoMeshes::read};
inline std::atomic<unsigned> videoMeshPlace{1024u<<10}; // Bytes, taken once.
inline unsigned meshChoicePeriod=16; // Pictures; set before the first (tests).

// VRAM that only a picture with two eyes uses: the left half of the pair's
// colour and depth and the left copy of the frame, 1,292,288 bytes together.
// Images have it while the 3D slider is down; the first picture with two eyes
// takes it back before its first draw, when the GPU is done with the one
// before (Renderer::makeCopies).
class VideoLoan {
public:
    struct Piece {std::uintptr_t at{};std::size_t bytes{};};
    void lend(void* p,std::size_t bytes){
        if(p&&count<places.size())places[count++]={reinterpret_cast<std::uintptr_t>(p),bytes};
    }
    // The first gap of `bytes`, from a multiple of 128 on, or null.
    void* take(std::size_t bytes){
        if(!bytes)return nullptr;
        for(unsigned n=0;n<count;++n){
            const auto end=places[n].at+places[n].bytes;auto at=aligned(places[n].at);
            auto next=std::lower_bound(taken.begin(),taken.end(),places[n].at,[](const Piece& p,std::uintptr_t a){return p.at<a;});
            for(;next!=taken.end()&&next->at<end&&next->at-at<bytes;++next)at=aligned(next->at+next->bytes);
            if(at+bytes>end)continue;
            taken.insert(next,{at,bytes});used+=bytes;return reinterpret_cast<void*>(at);
        }
        return nullptr;
    }
    bool holds(const void* p)const{
        const auto at=reinterpret_cast<std::uintptr_t>(p);
        for(unsigned n=0;n<count;++n)if(at-places[n].at<places[n].bytes)return true;
        return false;
    }
    void give(const void* p){
        const auto at=reinterpret_cast<std::uintptr_t>(p);
        const auto it=std::find_if(taken.begin(),taken.end(),[&](const Piece& t){return t.at==at;});
        if(it!=taken.end()){used-=it->bytes;taken.erase(it);}
    }
    std::size_t usedBytes()const{return used;}
private:
    static std::uintptr_t aligned(std::uintptr_t at){return (at+127)&~std::uintptr_t(127);}
    std::array<Piece,3> places{};unsigned count{};std::size_t used{};
    std::vector<Piece> taken; // By address.
};
// The place an image could take from its neighbours in VRAM.
struct CopyPlace {std::uintptr_t at{};std::size_t bytes{};std::uint64_t cost{};bool yields{};};
struct Stretch {std::size_t first{},count{};};
// Of the runs of copies that all yield, side by side by address, and leave
// `bytes` in one piece between those that stay, the one that costs least, if
// less than `worth`. `spare`: how many of the free bytes may be used at all.
// place(n): the n-th copy by address. Free bytes next to a run count as far as
// the next copy in its bank. Past the last one `spare` lies there at best: the
// targets and the meshes, which came first, are before the copies.
template<typename Place> Stretch cheapestStretch(std::size_t count,std::size_t bytes,std::size_t spare,std::uint64_t worth,Place&& place){
    constexpr std::uintptr_t bank=0x300000,start=0x1f000000;
    const auto side=[](const CopyPlace& p){return (p.at-start)/bank;};
    Stretch best;std::uint64_t least=worth;std::size_t fewest=~std::size_t(0);
    for(std::size_t first=0;first<count;++first){
        const auto head=place(first);if(!head.yields)continue;
        auto from=head.at;
        if(first)if(const auto before=place(first-1);side(before)==side(head))from=before.at+before.bytes;
        std::size_t freed=0;std::uint64_t cost=0;
        for(auto n=first;n<count;++n){
            const auto p=place(n);if(!p.yields||side(p)!=side(head))break;
            freed+=p.bytes;cost+=p.cost;if(cost>=least&&!(cost==least&&freed<fewest&&best.count))break;
            auto to=std::min(p.at+p.bytes+spare,start+(side(p)+1)*bank);
            if(n+1<count)if(const auto after=place(n+1);side(after)==side(head))to=after.at;
            if(to-((from+127)&~std::uintptr_t(127))<bytes||to<from||freed+spare<bytes)continue;
            best={first,n+1-first};least=cost;fewest=freed;break;
        }
    }
    return best;
}
}
#include "program_census.hpp"
