#include "game_source.hpp"
#include "face_source.hpp"
#include "../runtime/data_file.hpp"
#if defined(DUSK_GAME_DIAGNOSTICS)
#include "model_profile.hpp"
#include <limits>
#endif
#include <cmath>
#include <algorithm>
#include "stage_key.hpp"
#include <bit>
#include <cstring>
namespace dusk::pica {
namespace {
using dusk::native::data::tagAt,dusk::native::data::tagBytes;
struct Hash {
    std::array<std::uint32_t,8> h{0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    std::array<std::uint8_t,64> block{};
    std::uint64_t bytes{};unsigned used{};
    void compress(){
        constexpr std::uint32_t k[]{0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
        std::array<std::uint32_t,64> w{};
        for(unsigned i=0;i<16;++i)for(unsigned j=0;j<4;++j)w[i]=(w[i]<<8)|block[4*i+j];
        for(unsigned i=16;i<64;++i){const auto a=w[i-15],b=w[i-2];w[i]=w[i-16]+(std::rotr(a,7)^std::rotr(a,18)^(a>>3))+w[i-7]+(std::rotr(b,17)^std::rotr(b,19)^(b>>10));}
        auto a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],z=h[7];
        for(unsigned i=0;i<64;++i){const auto t=z+(std::rotr(e,6)^std::rotr(e,11)^std::rotr(e,25))+((e&f)^(~e&g))+k[i]+w[i];
            const auto u=(std::rotr(a,2)^std::rotr(a,13)^std::rotr(a,22))+((a&b)^(a&c)^(b&c));z=g;g=f;f=e;e=d+t;d=c;c=b;b=a;a=t+u;}
        h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=z;
    }
    void put(std::uint8_t b){block[used++]=b;++bytes;if(used==64){compress();used=0;}}
    void append(std::span<const std::byte> s){for(auto b:s)put(std::to_integer<std::uint8_t>(b));}
    std::array<std::uint8_t,32> finish(){const auto bits=bytes*8;put(0x80);while(used!=56)put(0);for(unsigned i=0;i<8;++i)put(std::uint8_t(bits>>(56-8*i)));
        std::array<std::uint8_t,32> out{};for(unsigned n=0;n<32;++n)out[n]=std::uint8_t(h[n/4]>>(24-8*(n%4)));return out;}
};
}
std::array<std::uint8_t,32> sha256(std::span<const std::byte> bytes){
    Hash h;h.append(bytes);return h.finish();
}
bool includeStageImage(SourceIdentity& identity,unsigned slot,std::span<const std::byte> bytes){
    if(!identity.bytes||slot>=4096||bytes.size()<32||bytes.size()>(16u<<20)){
        identity={};return false;
    }
    Hash hash;
    for(unsigned char ch:std::array<unsigned char,8>{'D','L','S','T','G','0','0','1'})hash.put(ch);
    for(auto b:identity.sha256)hash.put(b);
    for(unsigned i=0;i<2;++i)hash.put(std::uint8_t(slot>>(8*i)));
    for(unsigned i=0;i<4;++i)hash.put(std::uint8_t(bytes.size()>>(8*i)));
    hash.append(bytes);
    identity.sha256=hash.finish();
    return true;
}
bool includeShareImage(SourceIdentity& identity,unsigned slot,unsigned shareSlot,const SourceIdentity& share){
    if(!identity.bytes||!share.bytes||slot>=4096||shareSlot>=4096){identity={};return false;}
    Hash hash;
    for(unsigned char ch:std::array<unsigned char,8>{'D','L','S','H','R','0','0','1'})hash.put(ch);
    for(auto b:identity.sha256)hash.put(b);
    for(unsigned i=0;i<2;++i)hash.put(std::uint8_t(slot>>(8*i)));
    for(unsigned i=0;i<2;++i)hash.put(std::uint8_t(shareSlot>>(8*i)));
    for(auto b:share.sha256)hash.put(b);
    for(unsigned i=0;i<4;++i)hash.put(std::uint8_t(share.bytes>>(8*i)));
    identity.sha256=hash.finish();
    return true;
}
bool identifyDeclaredSource(const void* data,std::size_t capacity,SourceIdentity& out){
    out={};
    if(!data||capacity<32)return false;
    const auto* b=static_cast<const std::uint8_t*>(data);
    const std::uint32_t declared=(std::uint32_t(b[8])<<24)|(std::uint32_t(b[9])<<16)|(std::uint32_t(b[10])<<8)|b[11];
    if(declared<32||declared>capacity)return false;
    return identifySource({static_cast<const std::byte*>(data),declared},out);
}
bool identifySource(std::span<const std::byte> original,SourceIdentity& out){
    out={};
    if(original.size()<32||original.size()>16u<<20)return false;
    if(std::memcmp(original.data(),"J3D2bmd3",8)&&std::memcmp(original.data(),"J3D2bmd2",8)&&
       std::memcmp(original.data(),"J3D2bdl3",8)&&std::memcmp(original.data(),"J3D2bdl4",8))return false;
    std::uint32_t declared=0;for(unsigned n=8;n<12;++n)declared=(declared<<8)|std::to_integer<unsigned>(original[n]);
    if(declared!=original.size())return false; // The archive supplies the actual expanded extent.
    // The hash goes over every byte of the model, here on the game thread.
    if(knownSources.tagged&&knownSources.tagged(original,out)){
        ++knownSources.tags;
        if(!knownSources.banked||!knownSources.banked(out))return true;
    }else{
        ++knownSources.hashes;
        if(std::memcmp(original.data()+tagAt,"DLID",4))out.sha256=sha256(original);
        else{
            // Tagged for another file: hash the bytes the disc has there.
            std::array<std::byte,tagBytes> disc;disc.fill(std::byte{0xff});
            std::memcpy(disc.data(),original[7]==std::byte{'2'}?"SVR2":"SVR3",4);
            Hash hash;hash.append(original.first(tagAt));hash.append(disc);hash.append(original.subspan(tagAt+tagBytes));
            out.sha256=hash.finish();
        }
        out.bytes=std::uint32_t(original.size());
    }
    portrait::cache.capture(out,{reinterpret_cast<const std::uint8_t*>(original.data()),original.size()});
    return true;
}
bool copyGamePalette(const UniformBinding& binding,unsigned count,const float (*position)[3][4],const float (*normal)[3][3],Palette& out){
    // Writes only the used rows, in place (the caller's palette is already
    // default-initialized; rows past count are never read). A rejected copy
    // leaves count 0, so no partially written palette can be drawn.
    out.count=0;
    if(!count||count>65535||!position||!binding.paletteCount||binding.paletteCount>(normal?separateNormals:paletteSize))return false;
    if(!normal){
        out.form=NormalForm::posed;
        for(unsigned n=0;n<binding.paletteCount;++n){const unsigned id=binding.palette[n];if(!id||id>count)return false;
            float m[3][4];std::memcpy(m,reinterpret_cast<const std::byte*>(position)+(id-1)*48,sizeof m);
            if(turned(m))out.form=NormalForm::mirrored;
            for(unsigned row=0;row<3;++row)for(unsigned c=0;c<4;++c)out.position[n*3+row][c]=std::fabs(m[row][c])<0x1p-62f?0:m[row][c];
        }
        out.count=binding.paletteCount;
        return true;
    }
    out.form=NormalForm::rows;
    for(unsigned n=0;n<binding.paletteCount;++n){const unsigned id=binding.palette[n];if(!id||id>count)return false;
        const auto* p=reinterpret_cast<const std::byte*>(position)+(id-1)*48;
        const auto* q=reinterpret_cast<const std::byte*>(normal)+(id-1)*36;
        for(unsigned row=0;row<3;++row){std::memcpy(out.position[n*3+row].data(),p+row*16,16);
            std::memcpy(out.normal[n*3+row].data(),q+row*12,12);out.normal[n*3+row][3]=0;}
    }
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(profile::rowBits){
        ++profile::rowCalls;
        // Absolute binary32 words are ordered like nonnegative numbers.
        // Avoid serial VFP comparisons and flag transfers on ARM11. Tiny
        // values (including -0) become +0 exactly as in the scalar path.
        // A normal outside the common range needs the original scaling.
        // Repeating cleanup there is safe: scaling only shrinks components.
        static_assert(std::numeric_limits<float>::is_iec559);
        constexpr auto tiny=std::bit_cast<std::uint32_t>(0x1p-62f);
        constexpr auto limit=std::bit_cast<std::uint32_t>(256.f);
        unsigned special=0;
        for(unsigned i=0;i<3*binding.paletteCount;++i){
            for(float& x:out.position[i]){
                const auto bits=std::bit_cast<std::uint32_t>(x);
                x=std::bit_cast<float>((bits&0x7fffffffu)<tiny?0u:bits);
            }
            for(unsigned j=0;j<3;++j){
                auto& x=out.normal[i][j];
                const auto bits=std::bit_cast<std::uint32_t>(x);
                const auto magnitude=bits&0x7fffffffu;
                special|=unsigned(magnitude>limit);
                x=std::bit_cast<float>(magnitude<tiny?0u:bits);
            }
        }
        if(!special){
            ++profile::rowFast;
            out.count=binding.paletteCount;
            return true;
        }
    }
#endif
    // The numeric contract (validPalette) is checked once per slot when the
    // record is drawn (Model::drawParts -> validateUniforms): a bad row
    // rejects the shape there, before any submission.
    // The lighting normalizes the posed normal, so one power-of-two factor
    // shared by every normal row changes nothing on screen (a coordinate from
    // the normal takes its length: J3DModel.cpp nativeNormalRows writes those
    // rows). Small or flattened models (the attention cursor) have
    // inverse-transpose rows past the 256 bound.
    float largest=0;
    for(unsigned i=0;i<3*binding.paletteCount;++i)for(unsigned c=0;c<3;++c)largest=std::max(largest,std::fabs(out.normal[i][c]));
    if(std::isfinite(largest)&&largest>256.f){
        int exponent=0;std::frexp(largest/256.f,&exponent); // largest/256 < 2^exponent
        for(unsigned i=0;i<3*binding.paletteCount;++i)for(unsigned c=0;c<3;++c)out.normal[i][c]=std::ldexp(out.normal[i][c],-exponent);
    }
    // Magnitudes under 2^-62 are below the smallest PICA float24 and the
    // contract refuses them (contracts.cpp bounded); the GPU would read zero.
    // A matrix scaled to almost nothing (the attention cursor's scale
    // animation) produces them.
    for(unsigned i=0;i<3*binding.paletteCount;++i){
        for(auto& x:out.position[i])if(std::fabs(x)<0x1p-62f)x=0;
        for(auto& x:out.normal[i])if(std::fabs(x)<0x1p-62f)x=0;
    }
    out.count=binding.paletteCount;
    return true;
}
}
