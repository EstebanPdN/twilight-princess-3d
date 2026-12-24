#pragma once
#include "asset_pack.hpp"
#include "model_ranges.hpp"
#include <array>
#include <cstdio>
#include <memory>

namespace dusk::pica {
// Read-only bytes, no retained actor, handle, JKR heap or live scene.
// A source must match all 32 bytes. Model::load still checks the entire
// pack layout, its identity, every used resource and its bindings.
class WarmBanks {
public:
    static constexpr unsigned capacity=320u<<10;
    static constexpr const char* names[]={
        "17f7bbf6c80343a4a66c1fe0f1ce4c9ce497ed8edb0d805e7e3712b524aa436e", // fr
        "74e9e07d0c6304efda3ad00e4ddb2d7f40da7c00a387902b69d78cc30764e39b", // cursor
        "ca986d3aeb99cb9ab679620c614ac55795e934c4111646c0b18907a130b1ca6d", // lantern
        "69a68d2d0a99f399e0b3d01eaf789192b0bfde78897331634a8effd394ef6809", // cf
        "580eeffeb88a7251fab46fdd78358da68c7849e5413f9bb844a5d0b7791de0a0"  // knob
    };
    struct Slice {std::byte* data{};unsigned size{};};
    unsigned used{},count{};
    void clear(){
        count=used=0;
        memory.reset();
    }
    void prepare(const char* directory,const ModelRanges* ranges=nullptr){
        clear();
        if(!directory||!directory[0])return;
        memory.reset(static_cast<std::byte*>(std::malloc(capacity)));
        if(!memory)return;
        for(const auto* key:names){
            char path[272];
            const int n=std::snprintf(path,sizeof(path),"%s%s%s.dna",directory,
                       directory[std::strlen(directory)-1]=='/'?"":"/",key);
            if(n<1||std::size_t(n)>=sizeof(path))continue;
            constexpr char digits[]="0123456789abcdef";
            std::array<std::uint8_t,32> id{};
            if(std::strlen(key)!=64||std::strspn(key,digits)!=64)continue;
            for(unsigned j=0;j<32;++j)id[j]=std::uint8_t((std::strchr(digits,key[2*j])-digits)*16+
                                                         (std::strchr(digits,key[2*j+1])-digits));
            ModelFile f(path,ranges?ranges->lookup(id):ModelRange{});
            if(!f)continue;
            const auto size=f.size();
            const unsigned offset=(used+15u)&~15u;
            if(size<128||offset>capacity||size>long(capacity-offset))continue;
            auto* data=memory.get()+offset;
            if(!f.read(data,std::size_t(size)))continue;
            if(std::memcmp(data,"DUSKNA01",8)||!AssetPack::checksumMatches({data,std::size_t(size)}))continue;
            if(std::memcmp(data+24,id.data(),id.size()))continue;
            slices[count++]={data,unsigned(size)};
            used=offset+unsigned(size);
        }
        if(!count)clear();
    }
    Slice find(const SourceIdentity& id)const{
        for(unsigned n=0;n<count;++n)
            if(!std::memcmp(slices[n].data+24,id.sha256.data(),32))return slices[n];
        return {};
    }
private:
    struct Free {void operator()(void* data)const{std::free(data);}};
    std::unique_ptr<std::byte,Free> memory;
    Slice slices[std::size(names)]{};
};
}
