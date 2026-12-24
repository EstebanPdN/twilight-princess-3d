#include "game_source.hpp"
#include "model_profile.hpp"
#include <bit>
#include <cmath>
#include <cstring>
#include <cassert>
#include <cstdio>
#include <random>

using namespace dusk::pica;

int main() {
    std::mt19937 rng(32157);
    constexpr std::uint32_t edges[]={
        0,1,0x007fffff,0x00800000,0x207fffff,0x20800000,0x20800001,
        0x437fffff,0x43800000,0x43800001,0x7f7fffff,0x7f800000,0x7fc01234};
    std::byte positions[8*48+4],normals[8*36+4];
    for(unsigned trial=0;trial<16384;++trial){
        const auto offset=trial%4;
        auto fill=[&](std::byte* p,unsigned bytes){
            for(unsigned i=0;i<bytes;i+=4){
                std::uint32_t v=rng();
                if(trial%3==0)v=edges[rng()%std::size(edges)]|(v&0x80000000u);
                if(trial%3==1)v&=0xbfffffffu;
                std::memcpy(p+i,&v,sizeof v);
            }
        };
        fill(positions+offset,8*48);fill(normals+offset,8*36);
        const auto* p=reinterpret_cast<const float(*)[3][4]>(positions+offset);
        const auto* n=reinterpret_cast<const float(*)[3][3]>(normals+offset);
        UniformBinding binding{};
        binding.paletteCount=1+rng()%8;
        for(auto& id:binding.palette)id=1+rng()%8;
        if(trial%17==0)binding.palette[binding.paletteCount-1]=9;
        if(trial%53==0)binding.paletteCount=0;
        Palette a=Palette::identity(),b=a;
        profile::rowBits=false;
        const bool ok=copyGamePalette(binding,8,p,n,a);
        profile::rowBits=true;
        assert(copyGamePalette(binding,8,p,n,b)==ok);
        assert(a.count==b.count && (ok || !a.count));
        assert(!std::memcmp(a.position.data(),b.position.data(),sizeof a.position));
        assert(!std::memcmp(a.normal.data(),b.normal.data(),sizeof a.normal));
    }
    assert(profile::rowFast>4000 && profile::rowCalls>profile::rowFast+4000);
    std::printf("PASS 16384 palettes, %u common, %u fallback\n",profile::rowFast,profile::rowCalls-profile::rowFast);
    // Without normal matrices: up to sixteen, the same position rows, and
    // whether one of them is mirrored (its determinant in long double).
    unsigned mirrored=0,far=0;
    for(unsigned trial=0;trial<16384;++trial){
        float m[16][3][4];
        for(auto& matrix:m)for(auto& row:matrix)for(float& x:row)x=float(int(rng()&65535)-32768)*0x1p-13f;
        // Most of them plain rotations by a scale: a mirrored one is rare.
        for(auto& matrix:m){
            long double d=0;
            for(unsigned c=0;c<3;++c)d+=(long double)matrix[0][c]*((long double)matrix[1][(c+1)%3]*matrix[2][(c+2)%3]-(long double)matrix[1][(c+2)%3]*matrix[2][(c+1)%3]);
            if((d<0)!=(rng()%16==0))for(float& x:matrix[1])x=-x;
            matrix[0][0]+=rng()%64?0.f:0x1p-70f;
        }
        UniformBinding binding{};
        binding.paletteCount=1+rng()%16;
        for(auto& id:binding.palette)id=std::uint16_t(1+rng()%16);
        const bool bad=trial%17==0;
        if(bad)binding.palette[binding.paletteCount-1]=17;
        Palette a=Palette::identity();
        assert(copyGamePalette(binding,16,m,nullptr,a)==!bad);
        if(bad){assert(!a.count);continue;}
        bool turned=false,near=false;
        for(unsigned n=0;n<binding.paletteCount;++n){
            const auto& s=m[binding.palette[n]-1];long double d=0;
            for(unsigned c=0;c<3;++c)d+=(long double)s[0][c]*((long double)s[1][(c+1)%3]*s[2][(c+2)%3]-(long double)s[1][(c+2)%3]*s[2][(c+1)%3]);
            near|=d>-1e-5L&&d<1e-5L;turned|=d<0;
            for(unsigned r=0;r<3;++r)for(unsigned c=0;c<4;++c)
                assert(a.position[3*n+r][c]==(std::fabs(s[r][c])<0x1p-62f?0.f:s[r][c]));
        }
        assert(a.count==binding.paletteCount&&a.form!=NormalForm::rows&&validPalette(a));
        if(!near){assert((a.form==NormalForm::mirrored)==turned);mirrored+=turned;++far;}
        binding.paletteCount=17;assert(!copyGamePalette(binding,16,m,nullptr,a)&&!a.count);
        binding.paletteCount=9;float n[16][3][3]{};assert(!copyGamePalette(binding,16,m,n,a)&&!a.count);
    }
    assert(mirrored>4000&&far-mirrored>4000);
    std::printf("PASS 16384 palettes without normal matrices, %u of %u with a mirrored one\n",mirrored,far);
}
