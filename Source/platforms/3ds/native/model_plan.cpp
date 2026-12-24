#include "model_plan.hpp"
#include <bit>
#include <cstring>
namespace dusk::pica {
namespace {
unsigned byte(std::span<const std::byte> d,unsigned at){return std::to_integer<unsigned>(d[at]);}
std::uint32_t word(std::span<const std::byte> d,unsigned at){std::uint32_t value=0;for(unsigned n=0;n<4;++n)value|=byte(d,at+n)<<(8*n);return value;}
}
bool readSampler(std::span<const std::byte> b,Sampler& s){
    if(b.size()!=samplerBytes||byte(b,7)||byte(b,10)||byte(b,11))return false;
    s.wrapS=Wrap(byte(b,0));s.wrapT=Wrap(byte(b,1));s.magnify=Filter(byte(b,2));s.minify=Filter(byte(b,3));s.mipmap=Filter(byte(b,4));
    s.firstLevel=std::uint8_t(byte(b,5));s.lastLevel=std::uint8_t(byte(b,6));
    s.lodBias=std::bit_cast<std::int16_t>(std::uint16_t(byte(b,8)|(byte(b,9)<<8)));
    return validateSampler(s,8);
}
PackError ModelPlan::open(std::span<const std::byte> data,ModelPlan& out){
    out.count=out.uniformsCount=out.requirements=0;
    if(data.size()<48||data.size()>48+maxModelParts*(64+48)||std::memcmp(data.data(),"DUSKML01",8)||word(data,8)<1||word(data,8)>4)return PackError::header;
    // Version 3 = version 2 plus multipass parts (uniform material IDs carry
    // a pass index in bits 16-18); older runtimes refuse it at the header.
    // Version 4 = version 3 with up to sixteen 16-bit matrix IDs in the 32
    // bytes that held eight 32-bit ones.
    const unsigned version=word(data,8),most=version>=4?paletteSize:separateNormals;
    const auto count=word(data,16),slots=word(data,20),requirements=word(data,24),offset=word(data,32);
    if(!count||count>maxModelParts||!slots||slots>maxModelParts||requirements>63||word(data,12)!=data.size()||word(data,28)!=48||
       offset!=48+count*64||word(data,36)!=slots*48||data.size()!=offset+slots*48||word(data,40))return PackError::layout;
    if(crc32(data.first(44),data.subspan(48))!=word(data,44))return PackError::checksum;
    if(!out.parts.reset(count)||!out.passes.reset(count)||!out.uniforms.reset(slots))return PackError::allocation;
    OwnedArray<bool> used;if(!used.reset(slots))return PackError::allocation;
    for(unsigned n=0;n<count;++n){const auto at=48+n*64;auto& p=out.parts[n];p={};
        p.mesh=word(data,at);p.material=word(data,at+4);p.uniformSlot=word(data,at+8);const auto mask=word(data,at+12),pass=word(data,at+16);
        if(!p.mesh||!p.material||p.uniformSlot>=slots||mask>7||pass>1||word(data,at+20)!=n||word(data,at+60))return PackError::layout;
        p.samplerMask=std::uint8_t(mask);out.passes[n]=std::uint8_t(pass);used[p.uniformSlot]=true;
        for(unsigned unit=0;unit<3;++unit)
            if(!readSampler(data.subspan(at+24+unit*samplerBytes,samplerBytes),p.samplers[unit]))return PackError::layout;
    }
    for(unsigned i=0;i<slots;++i)if(!used[i])return PackError::layout;
    for(unsigned n=0;n<slots;++n){const auto at=offset+n*48;auto& u=out.uniforms[n];u={};
        // From version 3: the material ID is the source material | pass index<<16.
        const auto id=word(data,at);u.material=version>=3?id&0xffffu:id;u.pass=version>=3?std::uint8_t(id>>16):0;
        u.anchor=word(data,at+4);u.paletteCount=word(data,at+8);
        if((version>=3&&(id>>16)>7)||!u.material||!u.anchor||u.anchor>4096||!u.paletteCount||u.paletteCount>most)return PackError::layout;
        const unsigned map=word(data,at+44);
        u.mapped=version>=2;
        if(!u.mapped&&map)return PackError::layout;
        u.sceneInputs=std::uint8_t((map>>20)&(lightingInput|fogInput));
        if(u.sceneInputs&~requirements)return PackError::layout;
        u.motionCode=(map>>24)&7;
        u.phaseAtlas=(map&(1u<<21))!=0;
        // Bit 30: a scene read (codes 4/5) whose warp matrix scales by 7, or,
        // without a code, images that stand for the indirect stages.
        u.depthSnapshot=(map>>30)==3;
        u.warpScale7=(map>>30)==1;
        if(u.warpScale7&&(u.phaseAtlas||(u.motionCode&&u.motionCode!=4&&u.motionCode!=5)))return PackError::layout;
        u.vertexColor=(map&(1u<<20))!=0;
        if((u.sceneInputs&lightingInput)&&u.vertexColor)return PackError::layout;
        u.parameterColors=std::uint8_t(map&255);
        u.parameterSigned=std::uint8_t((map>>27)&7);
        if(u.parameterSigned&~u.parameterColors)return PackError::layout;
        if((u.parameterColors&128)&&!(u.sceneInputs&lightingInput))return PackError::layout;
        if(u.parameterColors&&!(requirements&colorInput))return PackError::layout;
        for(unsigned unit=0;unit<3;++unit){
            const unsigned coord=(map>>(8+4*unit))&15;
            if(coord>8||(coord&&!(requirements&texgenInput)))return PackError::layout;
            u.coordinates[unit]=std::uint8_t(coord);
        }
        // Codes 4-6 read one projected or cursor unit; 1-3 and 7 are the
        // two-lookup shine/crest programs with vertex color.
        if(u.motionCode>=4&&u.motionCode<7&&(u.phaseAtlas||
           u.coordinates!=std::array<std::uint8_t,3>{1,0,0}))return PackError::layout;
        if(u.motionCode&&(u.motionCode<4||u.motionCode==7)&&(!u.vertexColor||u.phaseAtlas||
           u.coordinates!=std::array<std::uint8_t,3>{1,2,0}))return PackError::layout;
        if(u.phaseAtlas&&((u.coordinates!=std::array<std::uint8_t,3>{2,0,0}&&u.coordinates!=std::array<std::uint8_t,3>{2,3,0})||u.vertexColor))return PackError::layout;
        // Bit 31: unit 0 reads the game's frame copy (fbtex_dummy/dummy),
        // projected or from a UV channel; the frame snapshot replaces the
        // bank image there (game_assets.cpp).
        u.sceneSnapshot=(map&(1u<<31))!=0;
        if(u.depthSnapshot&&(u.coordinates!=std::array<std::uint8_t,3>{1,3,0}||u.parameterSigned!=1))return PackError::layout;
        if(u.sceneSnapshot&&(u.motionCode||u.phaseAtlas||!u.coordinates[0]))return PackError::layout;
        for(unsigned p=0;p<most;++p){
            const auto joint=version>=4?byte(data,at+12+p*2)|(byte(data,at+13+p*2)<<8):word(data,at+12+p*4);
            if(p<u.paletteCount?(!joint||joint>65535):joint!=0)return PackError::layout;
            u.palette[p]=std::uint16_t(joint);
        }
    }
    for(unsigned n=0;n<count;++n){
        const auto& p=out.parts[n];const auto& u=out.uniforms[p.uniformSlot];
        if(p.material!=(u.material|std::uint32_t(u.pass)<<16))return PackError::layout;
        // Pass index 7: the composite of an intermediate chain samples the
        // intermediate colour on unit0 at its screen position (no UVs);
        // units 1-2 keep their coordinates.
        if(u.pass==7){
            if(!(p.samplerMask&1)||u.coordinates[0])return PackError::layout;
            for(unsigned i=1;i<3;++i)if(bool(p.samplerMask&(1u<<i))!=bool(u.coordinates[i]))return PackError::layout;
        }
        else if(u.mapped)for(unsigned i=0;i<3;++i)
            if(bool(p.samplerMask&(1u<<i))!=bool(u.coordinates[i]))return PackError::layout;
    }
    out.count=count;out.uniformsCount=slots;out.requirements=requirements;return PackError::none;
}
bool ModelPlan::entry(unsigned index,PartBinding& part,unsigned& pass)const{
    part={};pass=0;if(index>=count)return false;part=parts[index];pass=passes[index];return true;
}
}
