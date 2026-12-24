#include "flat_programs.hpp"
namespace dusk::pica::flat {
namespace {
using S=Source;using CO=ColorOperand;using AO=AlphaOperand;using C=Combine;
const NativeProgram table[]={
#include "flat_programs.inc"
};
constexpr unsigned fillIndex=0,fontIndex=1,pictureIndex=3;
// First picture of each texture count: 2^count masks x 2 ramps x 2 colours.
constexpr unsigned pictureOffset[4]={0,0,8,24};
static_assert(sizeof(table)/sizeof(table[0])==pictureIndex+8+16+32,"flat_programs.inc out of step with the table layout");
}
const NativeProgram& fill(){return table[fillIndex];}
const NativeProgram& font(bool ramp){return table[fontIndex+(ramp?1:0)];}
const NativeProgram* picture(unsigned count,unsigned transparent,bool ramp,bool color){
    if(count<1||count>3)return nullptr;
    const unsigned mask=transparent&((1u<<count)-1u);
    return &table[pictureIndex+pictureOffset[count]+(mask*2u+(ramp?1u:0u))*2u+(color?1u:0u)];
}
void setVector(MaterialParameters& p,unsigned vector,std::uint32_t redHigh){
    if(vector>=7)return;
    // Native packing: low byte red (contracts.hpp).
    p.colors[vector]=(redHigh>>24)|((redHigh>>8)&0xff00u)|((redHigh<<8)&0xff0000u)|(redHigh<<24);
    p.suppliedMask=std::uint8_t(p.suppliedMask|(1u<<vector));
}
MaterialParameters pictureParameters(std::uint32_t blendColor,std::uint32_t blendAlpha,std::uint32_t black,std::uint32_t white){
    MaterialParameters p{};
    setVector(p,0,black);setVector(p,1,white);setVector(p,2,0xffffffffu);
    setVector(p,3,blendColor);setVector(p,5,blendAlpha);
    return p;
}
MaterialParameters fontParameters(std::uint32_t black,std::uint32_t white){
    MaterialParameters p{};
    setVector(p,0,black);setVector(p,1,white);
    return p;
}
unsigned programCount(){return sizeof(table)/sizeof(table[0]);}
const NativeProgram& program(unsigned index){return table[index<programCount()?index:0];}
}
