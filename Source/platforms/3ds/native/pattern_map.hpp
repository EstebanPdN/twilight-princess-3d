#pragma once
#include "pack.hpp"
#include <bit>
#include <cstring>
// Texture patterns (BTP): while one plays, the game writes another number of
// the model's texture table into GX map 0 of a material: closed eyes, mouths.
// The bank of such a model names, for each native program that samples the
// map, its texture unit and the image and sampler of every number that can come
// (PATTERN_MAP_FORMAT.md, written by Tools/3ds/native_pattern_map.py).
namespace dusk::pica {
class PatternMap {
public:
    // program: a material ID of the bank (its pass in bits 16-18).
    // rest: the number the bank already draws there.
    struct Unit {std::uint32_t program{};std::uint8_t unit{},rest{};std::uint16_t first{},count{};};
    struct Choice {std::uint8_t number{};std::uint16_t image{};Sampler sampler{};};
    // Borrows the bytes, as long as the map is read.
    static PackError open(std::span<const std::byte> b,PatternMap& out){
        static_assert(std::endian::native==std::endian::little);
        out={};
        if(b.size()<headerBytes||std::memcmp(b.data(),"DUSKTP01",8)||word(b,8)!=1)return PackError::header;
        const unsigned units=word(b,16),choices=word(b,20);
        if(word(b,12)!=b.size()||!units||units>maxUnits||!choices||choices>units*maxNumbers||
           b.size()!=headerBytes+(units+choices)*rowBytes||word(b,24))return PackError::bounds;
        if(crc32(b.first(28),b.subspan(headerBytes))!=word(b,28))return PackError::checksum;
        PatternMap map;map.bytes=b;
        std::uint32_t previous=0;unsigned listed=0;
        for(unsigned n=0;n<units;++n){
            const auto u=map.unit(n);const std::size_t at=headerBytes+n*rowBytes;
            // Byte 5 is the GX map: the disc's patterns animate map 0 only.
            if(u.program<=previous||u.unit>2||u.rest>=maxNumbers||map.byte(at+5)||map.byte(at+7)||word(b,at+12)||
               !u.count||u.first>listed||u.first+u.count>choices)return PackError::layout;
            // A list starts where the one before it ends, or is one of those.
            if(u.first==listed)listed+=u.count;
            else if(u.first+u.count>listed)return PackError::layout;
            previous=u.program;
            for(unsigned i=0;i<u.count;++i){
                Choice c;
                if(!map.choice(u.first+i,c)||c.number==u.rest||(i&&c.number<=map.number(u.first+i-1)))return PackError::layout;
            }
        }
        if(listed!=choices)return PackError::layout;
        out=map;return PackError::none;
    }
    unsigned units()const{return bytes.empty()?0:word(bytes,16);}
    unsigned choices()const{return bytes.empty()?0:word(bytes,20);}
    Unit unit(unsigned n)const{
        const std::size_t at=headerBytes+n*rowBytes;
        return {word(bytes,at),byte(at+4),byte(at+6),half(at+8),half(at+10)};
    }
    bool choice(unsigned n,Choice& out)const{
        const std::size_t at=headerBytes+(units()+n)*rowBytes;
        out={byte(at),half(at+2),{}};
        return out.number<maxNumbers&&!byte(at+1)&&out.image&&out.image<=maxNumbers&&readSampler(bytes.subspan(at+4,samplerBytes),out.sampler);
    }
private:
    // A bank holds at most 64 images; a part keeps its unit in one byte.
    static constexpr unsigned headerBytes=32,rowBytes=16,maxUnits=255,maxNumbers=64;
    static std::uint32_t word(std::span<const std::byte> b,std::size_t at){std::uint32_t v;std::memcpy(&v,b.data()+at,4);return v;}
    std::uint8_t byte(std::size_t at)const{return std::to_integer<std::uint8_t>(bytes[at]);}
    std::uint16_t half(std::size_t at)const{return std::uint16_t(byte(at)|byte(at+1)<<8);}
    unsigned number(unsigned n)const{return byte(headerBytes+(units()+n)*rowBytes);}
    std::span<const std::byte> bytes{};
};
}
