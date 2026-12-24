#pragma once
// The GPU guard's parse and draw signature as Alpha 6 had them, copied
// unchanged, one register write at a time: the reference its host tests
// compare the current reader with (gpu_canary_test.cpp,
// gpu_canary_late_test.cpp). The including file has u32 from <3ds.h>.
#include <array>
#include <cstdint>
#include <cstring>

namespace reference {
constexpr unsigned registerCount=0x300;
std::array<u32,registerCount> shadow{};
std::array<std::array<u32,4>,96> uniforms{};
std::array<std::uint8_t,96> uniformWordsStored{};
std::array<u32,4> uniformPending{};
unsigned uniformIndex{},uniformFill{};bool uniformFloat32{};
u32 codeRunning{0x811C9DC5u},programHash{};
std::array<std::uint8_t,registerCount> signatureRegister{};
bool signatureStale{true};
inline void applyWrite(unsigned reg,u32 value,unsigned mask){
    if(reg>=registerCount)return;
    u32 merged=value;
    if(mask!=0xf){
        u32 bits=0;for(unsigned b=0;b<4;++b)if(mask>>b&1)bits|=0xffu<<(8*b);
        merged=(shadow[reg]&~bits)|(value&bits);
    }
    if(merged!=shadow[reg]){shadow[reg]=merged;signatureStale|=bool(signatureRegister[reg]);}
    if(reg<0x2bf||reg>0x2d3)return;
    if(reg==0x2c0){uniformIndex=value&0xff;uniformFloat32=value>>31;uniformFill=0;}
    else if(reg>=0x2c1&&reg<=0x2c8){
        uniformPending[uniformFill++]=value;
        if(uniformFill==(uniformFloat32?4u:3u)){
            if(uniformIndex<uniforms.size()){uniforms[uniformIndex]=uniformPending;uniformWordsStored[uniformIndex]=std::uint8_t(uniformFill);}
            ++uniformIndex;uniformFill=0;
        }
    }
    else if(reg==0x2cb)codeRunning=0x811C9DC5u;
    else if(reg>=0x2cc&&reg<=0x2d3){codeRunning=(codeRunning^value)*0x9E3779B1u;codeRunning^=codeRunning>>15;}
    else if(reg==0x2bf){programHash=codeRunning;signatureStale=true;}
}
inline void feedUniformWords(const u32* words,unsigned count){
    const unsigned row=uniformFloat32?4u:3u;
    while(count&&uniformFill){
        uniformPending[uniformFill++]=*words++;--count;
        if(uniformFill==row){
            if(uniformIndex<uniforms.size()){uniforms[uniformIndex]=uniformPending;uniformWordsStored[uniformIndex]=std::uint8_t(row);}
            ++uniformIndex;uniformFill=0;
        }
    }
    for(;count>=row;words+=row,count-=row,++uniformIndex)if(uniformIndex<uniforms.size()){
        std::memcpy(uniforms[uniformIndex].data(),words,row*sizeof(u32));uniformWordsStored[uniformIndex]=std::uint8_t(row);
    }
    while(count){uniformPending[uniformFill++]=*words++;--count;}
}
u32 parse(const u32* list,u32 begin,u32 end){
    u32 trigger=~0u;
    for(u32 i=begin;i+1<end;){
        const u32 header=list[i+1];
        const unsigned reg=header&0xffff,mask=(header>>16)&0xf,extra=(header>>20)&0xff;
        if(i+2+extra>end)break;
        if(reg==0x2c1&&mask==0xf&&!(header>>31)){
            feedUniformWords(&list[i],1);feedUniformWords(&list[i+2],extra);
            shadow[reg]=extra?list[i+1+extra]:list[i];
            i+=2+extra;i+=i&1;continue;
        }
        applyWrite(reg,list[i],mask);
        if(reg==0x22e||reg==0x22f)trigger=i+1;
        for(unsigned n=0;n<extra;++n)applyWrite((header>>31)?reg+1+n:reg,list[i+2+n],mask);
        i+=2+extra;i+=i&1;
    }
    return trigger;
}
// `motion`: the native build also tells the skin motion stream's two buffers
// apart (gpu_canary_ctru.cpp hashMotionLayout, added after Alpha 6).
u32 signature(bool motion=false){
    u32 h=0x811C9DC5u;
    auto mix=[&h](u32 v){h=(h^v)*0x9E3779B1u;h^=h>>15;};
    static constexpr std::uint16_t plain[]={0x201,0x202,0x2bb,0x2bc,0x242,0x2b9,0x2ba,0x2bd,0x4f,0x50,0x51,0x52,0x53,0x54,0x55,0x56,
        0x64,0x6f,0x100,0x101,0x102,0x106,0x107,0x40,0x6d,0x62,0x118,0x61};
    for(const auto reg:plain)mix(shadow[reg]);
    if(motion&&shadow[0x204]==0xc6543210u)for(const unsigned reg:{0x204u,0x205u,0x207u,0x208u})mix(shadow[reg]);
    mix(programHash);mix(shadow[0x80]&0x3f07);mix(shadow[0xe0]&0x00ffff07);mix(shadow[0x104]&0xff);mix(shadow[0x105]&0xff);mix(shadow[0x25e]&0xffff);
    static constexpr std::uint16_t units[3][4]={{0x82,0x83,0x84,0x8e},{0x92,0x93,0x94,0x96},{0x9a,0x9b,0x9c,0x9e}};
    for(unsigned unit=0;unit<3;++unit){
        if(shadow[0x80]>>unit&1)for(const auto reg:units[unit])mix(shadow[reg]);
        else mix(0x55aa0000u+unit);
    }
    static constexpr std::uint16_t stages[]={0xc0,0xc8,0xd0,0xd8,0xf0,0xf8};
    for(const auto base:stages){mix(shadow[base]);mix(shadow[base+1]);mix(shadow[base+2]);mix(shadow[base+4]);}
    return h?h:1;
}
void markSignatureRegisters(){
    static constexpr std::uint16_t all[]={0x201,0x202,0x2bb,0x2bc,0x242,0x2b9,0x2ba,0x2bd,0x4f,0x50,0x51,0x52,0x53,0x54,0x55,0x56,
        0x64,0x6f,0x100,0x101,0x102,0x106,0x107,0x40,0x6d,0x62,0x118,0x61,0x80,0xe0,0x104,0x105,0x25e,
        0x82,0x83,0x84,0x8e,0x92,0x93,0x94,0x96,0x9a,0x9b,0x9c,0x9e};
    for(const auto reg:all)signatureRegister[reg]=1;
    for(const unsigned base:{0xc0u,0xc8u,0xd0u,0xd8u,0xf0u,0xf8u})for(const unsigned n:{0u,1u,2u,4u})signatureRegister[base+n]=1;
}
}
