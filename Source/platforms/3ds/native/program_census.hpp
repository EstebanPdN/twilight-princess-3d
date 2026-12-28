#pragma once
// Which vertex programs a picture runs, and with which of their tests on: the
// measuring way `programs` (runtime/measure_3d.hpp) counts them for a stretch.
#include "../runtime/vertex_store.hpp"
#include "fast_world.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>

namespace dusk::pica::program_census {
struct Entry {std::uint32_t key{},tail{},draws{};std::uint64_t indices{},computed{};};
inline std::atomic<bool> wanted{false};
inline std::array<Entry,160> entries{};inline unsigned used{},lost{};
// Draws after one of another slot, and of the common cases after another draw or back.
inline unsigned binds{},turns{};inline int before{-1};inline bool commonBefore{};
inline constexpr std::uint16_t common[]{0x1383,0x630e,0x1303,0x430f,0x438f,0x4303,0x4383};
// Program slot, its sixteen bools and how many times its loop runs. The PICA
// keeps 31 computed vertices by index (vertex-probe, 2026-12-27).
constexpr std::uint32_t keyOf(unsigned slot,unsigned bools,unsigned loops){return slot|bools<<8|loops<<24;}
// What the block of b7 does: rows 57, 59, 61, 63, 67 and 94 of the draw.
template<typename Rows> std::uint32_t tailOf(const Rows* u){
    std::uint32_t out=0;const auto digit=[&](float x){out=out*16+std::uint32_t(x>0?2*x+.5f:0);};
    for(unsigned n=0;n<3;++n){digit(u[63][n]);digit(u[63][n]==1?u[57+2*n][3]:0);}
    digit(u[63][3]);out=out*16+std::uint32_t(u[67][1]>0?1+u[67][0]:0)+4*std::uint32_t(u[94][3]>0?u[94][3]:0);
    return out;
}
template<typename Index> void count(std::uint32_t key,std::uint32_t tail,unsigned count,const Index* indices){
    unsigned n=0;while(n<used&&(entries[n].key!=key||entries[n].tail!=tail))++n;
    const int slot=int(key&255u);const bool mine=std::find(std::begin(common),std::end(common),std::uint16_t(key>>8))!=std::end(common);
    binds+=slot!=before;turns+=slot!=before||mine!=commonBefore;before=slot;commonBefore=mine;
    if(n==used){if(used==entries.size()){++lost;return;}entries[used++]={key,tail};}
    native::vertex_store::Arrivals<31> store;unsigned computed=0;
    for(unsigned i=0;i<count;++i)computed+=store.miss(indices[i]);
    auto& e=entries[n];++e.draws;e.indices+=count;e.computed+=computed;
}
inline void sort(){std::sort(entries.begin(),entries.begin()+used,[](const Entry& a,const Entry& b){return a.computed>b.computed;});}
inline void clear(){used=lost=binds=turns=0;}
}
