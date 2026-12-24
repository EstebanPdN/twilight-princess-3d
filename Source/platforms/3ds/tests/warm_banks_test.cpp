#include "warm_banks.hpp"
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <vector>

using namespace dusk::pica;
int main(int argc,char** argv){
    static_assert(WarmBanks::capacity==327680);
    assert(argc==4);
    const unsigned expected=std::strtoul(argv[2],nullptr,10);
    const bool real=!std::strcmp(argv[3],"real");
    ModelRanges ranges;
    if(!std::strcmp(argv[3],"invalid")){
        assert(!ranges.load(argv[1]));
        bool loose{};
        assert(ranges.openOptional(argv[1],loose)==bool(expected)&&loose==bool(expected));
        if(loose){
            WarmBanks storage;
            storage.prepare(argv[1],&ranges);
            assert(storage.count==expected);
        }
        return 0;
    }
    if(!std::strcmp(argv[3],"retry")){
        namespace fs=std::filesystem;
        const fs::path root=argv[1];
        assert(ranges.load(argv[1]));
        const auto path=root/(std::string(WarmBanks::names[0])+".dna");
        SourceIdentity id{};
        for(unsigned j=0;j<32;++j){
            unsigned byte=0;assert(std::sscanf(WarmBanks::names[0]+2*j,"%2x",&byte)==1);
            id.sha256[j]=std::uint8_t(byte);
        }
        const auto range=ranges.lookup(id.sha256);
        assert(range.bytes==fs::file_size(path));
        std::vector<std::byte> data(range.bytes);
        const auto chunk=root/"models.000";
        fs::resize_file(chunk,1);
        {
            ModelFile shortRead(path.c_str(),range);
            assert(shortRead&&shortRead.read(data.data(),data.size())&&AssetPack::checksumMatches(data));
        }
        fs::remove(chunk);
        ModelFile missing(path.c_str(),range);
        assert(missing&&missing.read(data.data(),data.size())&&AssetPack::checksumMatches(data));
        fs::remove(path);
        assert(!ModelFile(path.c_str(),range));
        return 0;
    }
    assert(ranges.load(argv[1]));
    if(!std::strcmp(argv[3],"packed")){
        namespace fs=std::filesystem;
        const fs::path packed=argv[1],original=argv[2];
        unsigned models=0;
        std::uint64_t bytes=0;
        for(const auto& path:fs::directory_iterator(original)){
            if(path.path().extension()!=".dna")continue;
            const auto name=path.path().stem().string();
            if(name.starts_with("._"))continue;
            assert(name.size()==64);
            SourceIdentity key{};
            for(unsigned i=0;i<32;++i){
                unsigned x;
                assert(std::sscanf(name.c_str()+2*i,"%2x",&x)==1);
                key.sha256[i]=std::uint8_t(x);
            }
            auto range=ranges.lookup(key.sha256);
            assert(range.bytes==path.file_size());
            ModelFile a(path.path().c_str(),{}),b((packed/path.path().filename()).c_str(),range);
            assert(a&&b&&a.size()==b.size());
            std::vector<std::byte> x(range.bytes),y(range.bytes);
            assert(a.read(x.data(),x.size()) && !b.read(y.data(),y.size()-1));
            assert(b.read(y.data(),y.size()) && x==y && AssetPack::checksumMatches(y));
            ++models;bytes+=y.size();
        }
        assert(models);
        std::printf("PASS indexed reader, %u models, %llu bytes\n",models,(unsigned long long)bytes);
        return 0;
    }
    WarmBanks storage;
    storage.prepare(argv[1],&ranges);
    assert(storage.count==expected&&storage.used<=storage.capacity);
    for(unsigned i=0;i<std::size(storage.names);++i){
        SourceIdentity id{};
        const char* key=storage.names[i];
        for(unsigned j=0;j<32;++j){
            unsigned byte=0;
            assert(std::sscanf(key+2*j,"%2x",&byte)==1);
            id.sha256[j]=std::uint8_t(byte);
        }
        const auto hit=storage.find(id);
        if(i>=expected){assert(!hit.data&&!hit.size);continue;}
        assert(hit.size>=128&&hit.data&&AssetPack::checksumMatches({hit.data,hit.size}));
        std::memcpy(&id.bytes,hit.data+16,4);
        AssetPack checked;
        auto result=AssetPack::open({hit.data,hit.size},id,checked,true);
        assert((result==PackError::none)==real);
        assert(storage.find(id).data==hit.data);
        id.bytes++;
        assert(AssetPack::open({hit.data,hit.size},id,checked,true)!=PackError::none);
        id.sha256.back()^=1;
        assert(!storage.find(id).data);
    }
    std::printf("PASS %s warm banks %u (%u bytes)\n",argv[3],storage.count,storage.used);
    storage.clear();
    assert(!storage.used&&!storage.count);
    storage.prepare("");
    assert(!storage.used&&!storage.count);
}
