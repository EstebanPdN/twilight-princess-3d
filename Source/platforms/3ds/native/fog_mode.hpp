#pragma once
#include "signed_sum.hpp"

namespace dusk::pica {
// Whether the fog, which only mixes the colour, finds a stage: one of the six
// that is not in use, or the colour half of the sixth when that only hands
// `previous` on (the converter ends many passes with a stage for their alpha
// alone). The sixth keeps its alpha half and its constant's alpha; the fog
// colour takes the constant's other three bytes.
inline bool fogStageFree(const Material& m){
    if(m.stageCount<=5)return true;
    const auto& last=m.stages[5];
    return last.rgbFunction==Combine::replace&&last.rgb[0]==Source::previous&&last.rgbOperand[0]==ColorOperand::color&&!last.rgbScale&&
           !(detail::constantReads(last.alpha,last.alphaOperand,last.alphaFunction)&7u);
}
// Inspect only live operands, never padded entries. The final combiner
// preserves the computed alpha and uses the free vertex alpha for fog.
inline bool fogInVertexAlpha(const Material& m){
    if(!m.perDrawFog||m.textureMask!=7||!fogStageFree(m))return false;
    const auto arity=[](Combine f){return f==Combine::replace?1u:
        (f==Combine::interpolate||f==Combine::multiplyAdd||f==Combine::addMultiply?3u:2u);};
    for(unsigned i=0;i<m.stageCount;++i){
        const auto& s=m.stages[i];
        for(unsigned j=0;j<arity(s.rgbFunction);++j){
            if(s.rgb[j]==Source::primary&&(s.rgbOperand[j]==ColorOperand::alpha||
               s.rgbOperand[j]==ColorOperand::oneMinusAlpha))return false;
        }
        for(unsigned j=0;j<arity(s.alphaFunction);++j){
            if(s.alpha[j]==Source::primary&&(s.alphaOperand[j]==AlphaOperand::alpha||
               s.alphaOperand[j]==AlphaOperand::oneMinusAlpha))return false;
        }
    }
    return true;
}
// How a per-draw fogged material receives its fog (when the draw has fog):
//  stage       free combiner stage, factor from the texture2 ramp coordinate
//  vertexAlpha free combiner stage, factor from the free vertex alpha
//  overlay     second RGB-only pass at equal depth (opaque, depth-writing,
//              or the last pass of a multipass material: Material::fogAfter)
//  constant    final combiner stage, one factor per draw (approximation)
//  none        six-stage translucent material: no free stage, no exact
//              second pass; fog left out (approximation, counted)
enum class FogRoute:std::uint8_t {stage,vertexAlpha,overlay,constant,none};
inline bool fogOverlayExact(const Material& m){
    const auto& b=m.customBlend;
    const bool replace=m.blend==Blend::opaque||(m.blend==Blend::custom&&
        b.color==BlendEquation::add&&b.colorSource==BlendFactor::one&&b.colorDestination==BlendFactor::zero);
    return replace&&m.depthTest&&m.depthWrite&&m.colorWrite&&
           m.depth==Compare::greaterEqual&&m.alpha==Compare::always;
}
inline FogRoute fogRoute(const Material& m){
    // The passes before it left the composed colour in the target; the
    // overlay fogs exactly that colour, at equal depth (multipass materials).
    if(m.fogAfter)return FogRoute::overlay;
    if(fogInVertexAlpha(m))return FogRoute::vertexAlpha;
    if(!(m.textureMask&4)&&fogStageFree(m))return FogRoute::stage;
    if(fogOverlayExact(m))return FogRoute::overlay;
    return m.stageCount<=5?FogRoute::constant:FogRoute::none;
}
}
