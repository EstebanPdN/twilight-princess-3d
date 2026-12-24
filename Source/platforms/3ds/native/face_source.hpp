#pragma once
#include "game_source.hpp"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <string_view>
#if defined(__3DS__)
#include <3ds.h>
#else
#include <mutex>
#endif

// Retain the original base image of facial CMPR textures before J3D
// mutates the archive. A bounded, owning cache: no game pointer escapes.
// Keyed by the full identity of the model, not a texture name or address.
namespace dusk::pica::portrait {
using U8=std::uint8_t;
using Bytes=std::span<const U8>;
constexpr unsigned limit=768*1024;
inline unsigned be16(const U8* b){return unsigned(b[0])*256+b[1];}
inline unsigned be32(const U8* b){return (be16(b)<<16)|be16(b+2);}
inline bool facial(std::string_view name){
    // Delimited asset names, not a substring of scenery such as surface.
    for(unsigned start=0;start<name.size();){
        const auto end=name.find_first_of("_.-",start);
        auto part=name.substr(start,end-start);
        char word[16]{};
        if(part.size()<sizeof(word)){
            for(unsigned j=0;j<part.size();++j)word[j]=char(part[j]>='A'&&part[j]<='Z'?part[j]+32:part[j]);
            std::string_view w(word);
            if(w=="face"||w=="kao"||w=="eye"||w=="eyes"||w=="eyeball"||w=="eyebrow"||
               w=="eyelid"||w=="mouth"||w=="lip"||w=="iris"||w=="pupil"||w=="highlight02"||
               w.starts_with("eyeball")||w.starts_with("eyelid"))return true;
        }
        if(end==name.npos)break;
        start=unsigned(end)+1;
    }
    return false;
}
// The base skin and animated eyelid carry skin pigment. The iris,
// highlights and eye shade have their own compositing and must not change.
enum class Pigment { none, skin, lid };
inline Pigment pigment(std::string_view name){
    char folded[128];
    if(name.empty() || name.size()>=sizeof folded)return Pigment::none;
    for(unsigned n=0;n<name.size();++n)
        folded[n]=name[n]>='A'&&name[n]<='Z'?char(name[n]+32):name[n];
    const std::string_view s(folded,name.size());
    const auto dot=s.find('.');
    const auto stem=s.substr(0,dot);
    if(stem.ends_with("_eye") && dot!=s.npos && dot+1<s.size() &&
       s.find_first_not_of("0123456789",dot+1)==s.npos)return Pigment::lid;
    // Close-up meshes may suffix the pigment with a variant, resolution
    // or codec. Do not include faceshadow, faceemboss or surface.
    auto base=stem;
    while(!base.empty()){
        const auto sep=base.rfind('_');
        const auto part=base.substr(sep+1);
        if(part=="kao" || part=="hiface" ||
           (part.starts_with("face") && part.find_first_not_of("0123456789",4)==part.npos))
            return Pigment::skin;
        if(sep==base.npos || part.empty() ||
           (part!="s3tc" && part.find_first_not_of("0123456789")!=part.npos))break;
        base=base.substr(0,sep);
    }
    return Pigment::none;
}
struct Image {unsigned offset{};std::uint16_t w{},h{};};
struct Record {
    SourceIdentity source{};
    std::uint64_t mask{},skin{};
    std::array<Image,64> images{};
    unsigned bytes{};
    U8* data{};
    bool selected(unsigned id)const{return id&&id<=64&&(mask&(std::uint64_t(1)<<(id-1)));}
};
inline bool inspect(Bytes file,Record& record){
    if(file.size()<32)return false;
    unsigned pos=32;
    for(unsigned index=0;index<be32(file.data()+12);++index){
        if(pos>file.size()||file.size()-pos<8)return false;
        const auto* b=file.data()+pos;
        const unsigned size=be32(b+4);
        if(size<8||size>file.size()-pos)return false;
        pos+=size;
        if(std::memcmp(b,"TEX1",4))continue;
        if(size<20)return false;
        const unsigned count=be16(b+8),headers=be32(b+12),names=be32(b+16);
        if(!count||count>64||headers<20||headers>size||count*32>size-headers||
           names<20||names>size||4+4*count>size-names||be16(b+names)!=count)return false;
        bool hasSkin=false;
        for(unsigned i=0;i<count;++i){
            const unsigned off=be16(b+names+6+4*i);
            if(off>=size-names)continue;
            auto* first=reinterpret_cast<const char*>(b+names+off);
            auto* stop=static_cast<const char*>(std::memchr(first,0,std::min(128u,size-names-off)));
            if(!stop)continue;
            const std::string_view name{first,std::size_t(stop-first)};
            const auto layer=pigment(name);
            if(layer!=Pigment::none){
                record.skin|=std::uint64_t(1)<<i;
                hasSkin|=layer==Pigment::skin;
            }
            // Lighting flags do not change the stored format or sampler.
            if(!facial(name))continue;
            record.mask|=std::uint64_t(1)<<i;
            const unsigned h=headers+32*i;
            const auto w=be16(b+h+2),height=be16(b+h+4),delta=be32(b+h+28);
            if(b[h]!=14||!delta||w<8||height<8||w>256||height>256||(w&(w-1))||(height&(height-1)))continue;
            const unsigned bytes=w*height/2;
            if(delta>size-h||bytes>size-h-delta||h+delta<headers+32*count||bytes>limit-record.bytes)continue;
            record.images[i]={unsigned(b-file.data())+h+delta,std::uint16_t(w),std::uint16_t(height)};
            record.bytes+=bytes;
        }
        // A combined body atlas does not identify the skin reliably.
        // Never brighten an isolated eyelid on such a model.
        if(!hasSkin)record.skin=0;
        return record.mask!=0 || record.skin!=0;
    }
    return false;
}
// Convert one original GX CMPR base level directly to the PICA RGBA8
// tile order. Keep the original fractional colour and transparent RGB.
inline void expand(const U8* in,U8* out,unsigned width,unsigned height){
    auto channel=[](unsigned c,unsigned bits){
        return U8((c<<(8-bits))|(c>>(2*bits-8)));
    };
    // Native T is inverted. Reverse tile rows, the vertical sub-block
    // bit and both Morton Y bits exactly as the offline packer does.
    const unsigned row=width*4;
    for(unsigned j=0;j<width*height/2;j+=8,in+=8){
        auto* tile=out+((height/8-1-j/row)*row+((j%row)^16))*8;
        const unsigned a=be16(in),b=be16(in+2);
        U8 colors[4][4]={{255,channel(a&31,5),channel((a>>5)&63,6),channel(a>>11,5)},
                         {255,channel(b&31,5),channel((b>>5)&63,6),channel(b>>11,5)},
                         {255,0,0,0},{U8(a>b?255:0),0,0,0}};
        for(unsigned k=1;k<4;++k){
            const auto x=colors[0][k],y=colors[1][k];
            colors[2][k]=U8(a>b?(5*x+3*y)/8:(x+y)/2);
            colors[3][k]=U8(a>b?(5*y+3*x)/8:(x+y)/2);
        }
        for(unsigned y=0;y<4;++y)for(unsigned x=0;x<4;++x){
            const auto ix=(x&1)+2*(y&1)+2*(x&2)+4*(y&2);
            std::memcpy(tile+4*(ix^10),colors[(in[4+y]>>(6-2*x))&3],4);
        }
    }
}
struct Cache {
#if defined(__3DS__)
    LightLock lock;
    Cache(){LightLock_Init(&lock);}
    void enter(){LightLock_Lock(&lock);}
    void leave(){LightLock_Unlock(&lock);}
#else
    std::mutex lock;
    void enter(){lock.lock();}
    void leave(){lock.unlock();}
#endif
    Record rows[32]{};
    unsigned next{},total{};
    ~Cache(){for(auto& r:rows)std::free(r.data);}
    struct Guard{Cache& c;explicit Guard(Cache& cache):c(cache){c.enter();}~Guard(){c.leave();}};
    void capture(const SourceIdentity& source,Bytes file){
        Record r{};
        if(!source.bytes||source.bytes!=file.size()||!inspect(file,r))return;
        Guard guard(*this);
        for(auto& row:rows)if(row.source==source)return;
        for(unsigned n=0;n<32;++n){
            auto& row=rows[next];
            total-=row.bytes;
            std::free(row.data);row={};
            if(r.bytes<=limit-total)break;
            next=(next+1)%32;
        }
        r.source=source;
        if(r.bytes){
            r.data=static_cast<U8*>(std::malloc(r.bytes));
            if(!r.data)r.bytes=0;
            else{
                unsigned at=0;
                for(auto& im:r.images)if(im.w){
                    auto bytes=unsigned(im.w)*im.h/2;
                    std::memcpy(r.data+at,file.data()+im.offset,bytes);
                    im.offset=at;at+=bytes;
                }
            }
        }
        total+=r.bytes;rows[next]=r;next=(next+1)%32;
    }
    std::uint64_t maskFor(const SourceIdentity& s,std::uint64_t* skin=nullptr){
        if(skin)*skin=0;
        Guard guard(*this);
        for(const auto& r:rows)if(r.source==s){if(skin)*skin=r.skin;return r.mask;}
        return 0;
    }
    U8* rgba(const SourceIdentity& s,unsigned id,unsigned w,unsigned h){
        Guard guard(*this);
        for(const auto& r:rows)if(r.source==s&&r.data&&r.selected(id)){
            const auto& im=r.images[id-1];
            if(!im.w||w!=im.w||h!=im.h)return nullptr;
            auto* out=static_cast<U8*>(std::malloc(w*h*4));
            if(out)expand(r.data+im.offset,out,w,h);
            return out;
        }
        return nullptr;
    }
};
inline Cache cache;
}
