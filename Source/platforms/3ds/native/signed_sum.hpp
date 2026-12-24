#pragma once
#include <algorithm>
#include "contracts.hpp"

// A live colour register below zero, added by a converted program.
//
// A GX stage gives clamp((d + lerp(a,b,c)) << scale). It reads a, b and c as
// bytes but keeps the sign of d (S10): a register at -63 darkens the picture
// by 63 before the scale. The converted program adds the register as a
// constant of the PICA, whose bytes have no sign, so a value below zero added
// nothing (Midna's skin in demo21: register 0 at -63, scale x4, turned white).
//
// Adding d < 0 is subtracting -d: the same single stage with the other
// operand on the left. Of the 8,444 places where the converted models add a
// live register, 8,408 are this plain `add` (2,484 banks). The
// others keep 0 and are reported once each.
namespace dusk::pica {
constexpr unsigned constantChannels(ColorOperand o){
    constexpr std::uint8_t channels[]{7,8,1,2,4};
    return channels[unsigned(o)/2];
}
constexpr unsigned constantChannels(AlphaOperand o){
    constexpr std::uint8_t channels[]{8,1,2,4};
    return channels[unsigned(o)/2];
}
// One lane of a stage that adds a live register (vectors 0-2, as converted:
// bindings 1-12): the bytes of the constant it adds (0: it adds none), the
// constant's operand, and the other operand.
struct AddedRegister {
    std::uint16_t channels:4{},operand:4{},other:4{},otherOperand:4{};
};
struct SignedStage {
    AddedRegister rgb{},alpha{};
    // The vectors (bits 0-2) some lane adds in a form this file does not turn
    // around: multiplyAdd, addMultiply, addSigned, bytes another operand reads.
    std::uint8_t otherForms{};
};
namespace detail {
constexpr unsigned operands(Combine f){
    return f==Combine::replace?1u:(f==Combine::interpolate||f==Combine::multiplyAdd||f==Combine::addMultiply)?3u:2u;
}
template<class Operand> constexpr unsigned constantReads(const std::array<Source,3>& sources,const std::array<Operand,3>& operand,Combine f){
    unsigned read=0;
    for(unsigned k=0;k<operands(f);++k)if(sources[k]==Source::constant)read|=constantChannels(operand[k]);
    return read;
}
template<class Operand> constexpr AddedRegister added(const std::array<Source,3>& sources,const std::array<Operand,3>& operand,Combine f,
                                                      const std::array<std::uint8_t,4>& bindings,unsigned otherLane,std::uint8_t& otherForms){
    // The live vectors operand k adds.
    const auto adds=[&](unsigned k){
        const bool sum=f==Combine::add||f==Combine::addSigned?k<2:f==Combine::multiplyAdd?k==2:f==Combine::addMultiply&&k<2;
        unsigned vectors=0;
        if(!sum||sources[k]!=Source::constant||(unsigned(operand[k])&1u))return vectors; // odd: one minus the register
        for(unsigned c=0;c<4;++c)if((constantChannels(operand[k])>>c&1u)&&bindings[c]&&bindings[c]<=12)vectors|=1u<<((bindings[c]-1)/4);
        return vectors;
    };
    unsigned place=3,vectors=0;
    for(unsigned k=0;k<operands(f);++k)if(const unsigned v=adds(k)){place=k;vectors|=v;}
    if(place==3)return {};
    const unsigned channels=constantChannels(operand[place]);
    if(f!=Combine::add||sources[1-place]==Source::constant||(channels&otherLane)){otherForms=std::uint8_t(otherForms|vectors);return {};}
    AddedRegister a;
    a.channels=std::uint16_t(channels);a.operand=std::uint16_t(operand[place]);
    a.other=std::uint16_t(sources[1-place]);a.otherOperand=std::uint16_t(operand[1-place]);
    return a;
}
}
constexpr SignedStage signedStage(const Stage& s){
    SignedStage out;
    out.rgb=detail::added(s.rgb,s.rgbOperand,s.rgbFunction,s.constantBindings,
                          detail::constantReads(s.alpha,s.alphaOperand,s.alphaFunction),out.otherForms);
    out.alpha=detail::added(s.alpha,s.alphaOperand,s.alphaFunction,s.constantBindings,
                            detail::constantReads(s.rgb,s.rgbOperand,s.rgbFunction),out.otherForms);
    return out;
}
// How the lane adds its registers in this draw. `replace`: as converted (no
// register below zero). `subtract`: other - constant, exact. `addSigned`:
// other + constant - 128, for channels of both signs within -128..127.
// Beyond that `exact` is false and the lane stays as converted.
struct SignedSum {Combine function=Combine::replace;std::uint32_t constant=0;bool exact=true;};
constexpr SignedSum signedSum(const AddedRegister& a,const std::array<std::uint8_t,4>& bindings,const MaterialParameters& m,std::uint32_t constant){
    std::array<int,4> value{};int low=0,high=0;
    for(unsigned c=0;c<4;++c)if(a.channels>>c&1u){
        const unsigned b=bindings[c];
        value[c]=b&&b<=12&&(m.belowZero>>((b-1)/4)&1u)?m.registers[b-1]:int(constant>>(8*c)&255u);
        low=std::min(low,value[c]);high=std::max(high,value[c]);
    }
    if(!low)return {};
    if(high&&(low<-128||high>127))return {Combine::replace,constant,false};
    for(unsigned c=0;c<4;++c)if(a.channels>>c&1u){
        const int byte=high?value[c]+128:std::min(-value[c],255);
        constant=(constant&~(255u<<(8*c)))|(std::uint32_t(byte)<<(8*c));
    }
    return {high?Combine::addSigned:Combine::subtract,constant,true};
}
}
