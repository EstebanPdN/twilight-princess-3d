#pragma once
#include "../runtime/gx_ordered_strip.hpp"
#include "../runtime/vertex_store.hpp"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <span>

namespace dusk::pica::strips {
using Index=std::uint16_t;

// Compare the final triangle sequence, including parity across restart
// bridges. Only a cyclic permutation may change. Repeated vertex indices
// are degenerate regardless of the later transform.
inline bool verify(std::span<const Index> list,std::span<const Index> strip){
    if(list.empty()||list.size()%3||strip.size()<3)return false;
    std::size_t cursor=0;
    auto skip=[&]{
        while(cursor<list.size()){
            const Index a=list[cursor],b=list[cursor+1],c=list[cursor+2];
            if(a!=b&&a!=c&&b!=c)break;
            cursor+=3;
        }
    };
    skip();
    for(std::size_t i=2;i<strip.size();++i){
        Index a=strip[i-2],b=strip[i-1],c=strip[i];
        if(a==b||b==c||a==c)continue;
        if(cursor==list.size())return false;
        if(i&1)std::swap(a,b);
        auto t=list.subspan(cursor,3);
        const unsigned j=a==t[0]?0:a==t[1]?1:2;
        if(a!=t[j]||b!=t[(j+1)%3]||c!=t[(j+2)%3])return false;
        cursor+=3;
        skip();
    }
    return cursor==list.size();
}
template<unsigned N> inline unsigned misses(std::span<const Index> values){
    native::vertex_store::Arrivals<N> store;
    unsigned n=0;
    for(auto i:values)n+=unsigned(store.miss(i));
    return n;
}
enum class Result:std::uint8_t { shorter,insufficient,moreMisses,invalid };
inline Result select(std::span<const Index> source,std::span<Index> dest,unsigned& length){
    length=0;
    if(source.empty()||source.size()>65535||source.size()%3)return Result::invalid;
    const auto n=native::gx::buildOrderedStrip(source,dest);
    if(n<3||n*8>7*source.size())return Result::insufficient;
    auto strip=dest.first(n);
    if(!verify(source,strip))return Result::invalid;
    // Both ends of the measured FIFO size range. Repeated endpoints can
    // affect arrival order even when every face has exactly the same pose.
    if(misses<24>(strip)>misses<24>(source)||misses<31>(strip)>misses<31>(source))
        return Result::moreMisses;
    length=unsigned(n);
    return Result::shorter;
}
struct View {
    const Index* list{};
    const Index* strip{};
    unsigned count{},length{};
    bool matches(const Index* ix,unsigned size)const{
        return strip&&ix==list&&count==size&&length>=3&&length<count;
    }
};
// One producer owns the upload stage. Only the renderer counts submissions.
// Both modes build the same alternate buffers and keep the original list
// for partial visibility, CPU inspection and all unsupported draw paths.
struct Trial {
    bool requested{};
    unsigned mode{};
    static constexpr unsigned budget=256u<<10;
    struct alignas(32) {
        unsigned inspected{},selected{},limited{},moreMisses{},invalid{},current{},peak{};
    } upload;
    struct alignas(32) {
        unsigned draws{},eligible{},converted{};
        std::uint64_t original{},possible{},actual{};
    } draw;
    bool use(View view,const Index* indices,unsigned count){
        if(!requested)return false;
        ++draw.draws;draw.original+=count;
        const bool possible=view.matches(indices,count);
        if(possible)++draw.eligible;
        draw.possible+=possible?view.length:count;
        const bool active=possible&&mode==1;
        if(active)++draw.converted;
        draw.actual+=active?view.length:count;
        return active;
    }
};
inline Trial trial;
// Input banks can have byte alignment. Both arrays in the scratch block
// have native index alignment. Keep a single owner until publication.
struct Staging {
    Index* data{};
    unsigned length{};
    Staging()=default;
    Staging(const Staging&)=delete;
    Staging& operator=(const Staging&)=delete;
    ~Staging(){std::free(data);}
    unsigned build(std::span<const std::byte> bytes,unsigned room){
        if(!trial.requested||data||bytes.size()<48||bytes.size()>65535u*2||bytes.size()%6)return 0;
        auto& stats=trial.upload;
        ++stats.inspected;
        const unsigned capacity=std::min(room,Trial::budget-stats.current);
        if(capacity<16){++stats.limited;return 0;}
        data=static_cast<Index*>(std::malloc(2*bytes.size()));
        if(!data){++stats.limited;return 0;}
        const unsigned count=unsigned(bytes.size()/2);
        std::memcpy(data+count,bytes.data(),bytes.size());
        const auto result=select({data+count,count},{data,count},length);
        if(result==Result::invalid)++stats.invalid;
        if(result==Result::moreMisses)++stats.moreMisses;
        if(result!=Result::shorter)return 0;
        const unsigned need=(length*2+15)&~15u;
        if(need>capacity){++stats.limited;return 0;}
        return need;
    }
};
struct Scope {
    View& active;
    const View saved;
    Scope(View& current,View next):active(current),saved(current){active=next;}
    ~Scope(){active=saved;}
    Scope(const Scope&)=delete;
    Scope& operator=(const Scope&)=delete;
};
}
