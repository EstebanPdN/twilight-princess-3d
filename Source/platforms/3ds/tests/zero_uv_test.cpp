#include "zero_uv.hpp"
#include "pack.hpp"
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

using namespace dusk::pica;

static void checkLayout(unsigned mask) {
    const auto& layout=zero_uv::layouts[mask];
    unsigned offset=0,seen=0;
    for(unsigned i=0;i<layout.count;++i){
        unsigned code=(layout.order>>(i*4))&15;
        if(code>=12){offset+=4*(code-11);continue;}
        assert(code<8 && !(seen&(1u<<code)));
        seen|=1u<<code;
        auto f=layout.loaders[code];
        assert(f.input==code);
        if(code==3||code==4){
            assert(f.components==2 && (f.format==1||f.format==2));
            assert(offset==32 || (offset==34&&code==4));
        }else{
            constexpr unsigned offsets[]={0,12,24,0,0,36,40,44};
            assert(offset==offsets[code]);
        }
        offset+=f.components*(1u<<(f.format-1));
    }
    assert(offset==48);
    for(unsigned i=0;i<3;++i)if(mask&(1u<<i)){
        const auto& f=layout.loaders[2+i];
        assert(f.components==2 && f.format==3 && !(seen&(1u<<f.input)));
        seen|=1u<<f.input;
    }
    assert(seen==255);
}

static void roundtrip(std::span<const std::byte> input){
    const auto count=input.size()/60;
    std::vector<std::byte> packed(48*count+32,std::byte{0xef});
    zero_uv::store(packed.data()+16,input);
    for(unsigned i=0;i<count;++i){
        auto result=zero_uv::unpack(packed.data()+16,i);
        assert(!std::memcmp(&result,input.data()+60*i,60));
        for(unsigned j=32;j<36;++j)assert(packed[16+48*i+j]==std::byte{});
    }
    for(unsigned i=0;i<16;++i)assert(packed[i]==std::byte{0xef}&&packed[16+48*count+i]==std::byte{0xef});
}

static unsigned word(const std::byte* p){
    std::uint32_t result;
    std::memcpy(&result,p,sizeof result);
    return result;
}

int main(int argc,char** argv){
    for(unsigned mask=0;mask<8;++mask)checkLayout(mask);
    for(unsigned n=1;n<=128;++n){
        std::vector<std::byte> buffer(n*60+1);
        auto input=std::span(buffer).subspan(1);
        GeometryInfo g{};
        g.vertices=n;g.bytes=align16(60*n)+32;
        assert(zero_uv::uncompressedBytes(g)==g.bytes);
        g.zeroUV=true;g.bytes=48*n+32;
        assert(zero_uv::uncompressedBytes(g)==align16(60*n)+32);
        for(unsigned i=0;i<input.size();++i)if(i%60<32||i%60>=48)input[i]=std::byte(i*23);
        assert(zero_uv::eligible(input));roundtrip(input);
        for(unsigned offset=32;offset<48;++offset){
            auto& b=input[(n-1)*60+offset];
            b=std::byte{128};assert(!zero_uv::eligible(input));b={};
        }
    }
    if(argc<2)return 0;
    std::uint64_t models=0,total=0,kept=0,saved=0,meshes=0;
    for(const auto& f:std::filesystem::directory_iterator(argv[1])){
        if(f.path().extension()!=".dna")continue;
        std::vector<std::byte> bytes(f.file_size());
        std::ifstream stream(f.path(),std::ios::binary);
        assert(stream.read(reinterpret_cast<char*>(bytes.data()),bytes.size()) && bytes.size()>=128);
        auto start=word(bytes.data()+56),size=word(bytes.data()+60);
        assert(std::size_t(start)+size<=bytes.size());
        auto data=std::span(bytes).subspan(start,size);
        MeshPack pack;
        assert(MeshPack::open(data,pack)==PackError::none);
        for(unsigned i=0;i<word(data.data()+16);++i){
            MeshView v;
            assert(pack.mesh(word(data.data()+32+32*i),v)==PackError::none);
            const unsigned n=v.vertices.size()/60;
            total+=n;
            if(v.motionWidth||(n==96&&v.indices.size()==288)||!zero_uv::eligible(v.vertices))continue;
            roundtrip(v.vertices);
            kept+=n;++meshes;saved+=align16(v.vertices.size())-n*48;
        }
        ++models;
    }
    assert(models&&kept);
    std::printf("PASS %llu models, %llu eligible meshes, %llu/%llu vertices, %llu resident bytes avoided across the corpus\n",
                (unsigned long long)models,(unsigned long long)meshes,(unsigned long long)kept,
                (unsigned long long)total,(unsigned long long)saved);
}
