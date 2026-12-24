#pragma once
#include "asset_pack.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <memory>
#include <span>

namespace dusk::pica {
// The game thread resolves a range before publishing the reader slot.
// The reader owns the file and a copy of these two integers, never the index.
struct ModelRange {
    static constexpr std::uint32_t span=32u<<20;
    std::uint32_t start{},bytes{};
    unsigned part()const{return start/span;}
    unsigned offset()const{return start%span;}
};

class ModelRanges {
    using Key=std::array<std::uint8_t,32>;
    struct Entry {Key key;ModelRange where;};
    static_assert(sizeof(Entry)==40 && std::endian::native==std::endian::little);
    OwnedArray<Entry> rows; // Must outlive temporary gameplay heaps.
    // Only enter the directory on a damaged installation. An interrupted
    // update may leave the original standalone models next to a bad index.
    static bool hasLooseModels(const char* directory){
        if(!directory||!*directory)return false;
        auto* dir=opendir(directory);
        if(!dir)return false;
        bool found=false;
        while(auto* item=readdir(dir)){
            const char* name=item->d_name;
            if(std::strlen(name)==68&&!std::strcmp(name+64,".dna")&&
               std::strspn(name,"0123456789abcdef")==64){found=true;break;}
        }
        closedir(dir);
        return found;
    }
public:
    bool openOptional(const char* directory,bool& fallback){
        fallback=false;
        if(load(directory))return true;
        fallback=hasLooseModels(directory);
        return fallback;
    }
    bool load(const char* directory){
        rows.reset(0);
        if(!directory||!*directory)return false;
        char path[272];
        const int n=std::snprintf(path,sizeof path,"%s%smodels.dnx",directory,
                                  directory[std::strlen(directory)-1]=='/'?"":"/");
        if(n<=0||std::size_t(n)>=sizeof path)return false;
        std::unique_ptr<std::FILE,decltype(&std::fclose)> f(std::fopen(path,"rb"),std::fclose);
        if(!f)return errno==ENOENT;
        struct Header {char magic[8];std::uint32_t entries,crc;};
        Header h{};
        static_assert(sizeof h==16);
        if(std::fread(&h,1,sizeof h,f.get())!=sizeof h||std::memcmp(h.magic,"DUSKMR01",8)||
           !h.entries||h.entries>4096)return false;
        OwnedArray<Entry> next;
        if(!next.reset(h.entries)||std::fread(next.begin(),sizeof(Entry),h.entries,f.get())!=h.entries||
           std::fgetc(f.get())!=EOF||std::ferror(f.get())||
           crc32(std::as_bytes(std::span(next.begin(),h.entries)))!=h.crc)return false;
        f.reset();
        // A valid index alone is insufficient. Check the size of every
        // part once at entry. Never seek beyond a truncated chunk later.
        auto complete=[&](unsigned part,unsigned expected){
            std::snprintf(path+n-3,4,"%03u",part);
            std::unique_ptr<std::FILE,decltype(&std::fclose)> chunk(std::fopen(path,"rb"),std::fclose);
            return chunk&&!std::fseek(chunk.get(),0,SEEK_END)&&std::ftell(chunk.get())==long(expected);
        };
        unsigned part=0,offset=0;
        for(unsigned i=0;i<h.entries;++i){
            if(i && !(next[i-1].key<next[i].key))return false;
            const auto r=next[i].where;
            if(r.bytes<128||r.bytes>AssetPack::maxBytes)return false;
            if(r.bytes>ModelRange::span-offset){
                if(part>=127||!complete(part,offset))return false;
                ++part;offset=0;
            }
            if(r.part()!=part||r.offset()!=offset)return false;
            offset+=r.bytes;
        }
        if(!complete(part,offset))return false;
        rows=std::move(next);
        return true;
    }
    ModelRange lookup(const Key& key)const {
        if(!rows.size())return {};
        const auto* end=rows.end();
        const auto* p=std::lower_bound(rows.begin(),end,key,
            [](const Entry& e,const Key& k){return e.key<k;});
        return p!=end&&p->key==key?p->where:ModelRange{};
    }
};

// A range must be read in full. Only an individual file must end there.
// AssetPack still validates its checksum, source identity and all offsets.
class ModelFile {
    std::FILE* file{};
    ModelRange range;
    char loose[272]; // Initialized only for a well-formed grouped path.
    void reopenLoose(){
        if(file)std::fclose(file);
        file=std::fopen(loose,"rb");
        range={};
    }
    bool readBytes(std::byte* p,std::size_t n){
        return file&&!std::fseek(file,long(range.offset()),SEEK_SET)&&
               std::fread(p,1,n,file)==n&&(range.bytes||std::fgetc(file)==EOF)&&!std::ferror(file);
    }
public:
    ModelFile(const char* path,ModelRange r):range(r){
        if(!r.bytes){file=std::fopen(path,"rb");return;}
        const auto len=std::strlen(path);
        if(len<68||len>=272||r.bytes>ModelRange::span-r.offset()){errno=EINVAL;return;}
        std::memcpy(loose,path,len+1);
        char group[272];
        std::snprintf(group,sizeof group,"%.*smodels.%03u",int(len-68),path,r.part());
        file=std::fopen(group,"rb");
        if(!file)reopenLoose();
    }
    ModelFile(const ModelFile&)=delete;
    ModelFile& operator=(const ModelFile&)=delete;
    ~ModelFile(){if(file)std::fclose(file);}
    explicit operator bool()const{return file!=nullptr;}
    long size()const {
        if(range.bytes)return long(range.bytes);
        return std::fseek(file,0,SEEK_END)?-1:std::ftell(file);
    }
    bool read(std::byte* p,std::size_t n){
        if(!file||(range.bytes&&n!=range.bytes))return false;
        if(readBytes(p,n))return true;
        if(!range.bytes)return false;
        // A card read may still fail after startup. Only accept a complete
        // loose model of the exact requested size in the caller's buffer.
        reopenLoose();
        return readBytes(p,n);
    }
};
}
