#pragma once
#include "source_material.hpp"

namespace dusk::pica::particles {
// One draw in place of two particles, one over the other: `out`, a stage that
// reads the particle's image and takes its alpha times the vertex's, becomes
// three that read the image twice (units 0 and 1, the second time turned over).
// Each pixel takes the colours of the two by how much each shows there, half
// of each where they show alike, and their alphas as the blend would have
// joined them. oneChannel: the image's alpha is its red value; added: the
// particle is added to the picture, not laid over it.
inline void joinImages(NativeProgram& out,bool oneChannel,bool added){
    const Stage shape=out.stages[0];
    Stage &part=out.stages[0],&colour=out.stages[1],&last=out.stages[2];
    // The second image's part, 1/2 + its alpha - the first's; the first alpha
    // waits in the combiner's buffer.
    part=Stage{};
    part.rgbFunction=Combine::addSigned;
    part.rgb={Source::texture1,Source::texture0,Source::primary};
    part.rgbOperand[0]=oneChannel?ColorOperand::red:ColorOperand::alpha;
    part.rgbOperand[1]=oneChannel?ColorOperand::oneMinusRed:ColorOperand::oneMinusAlpha;
    part.alphaFunction=shape.alphaFunction;part.alpha=shape.alpha;part.alphaOperand=shape.alphaOperand;
    out.bufferAlphaMask=1;
    colour=Stage{};
    colour.rgbFunction=Combine::interpolate;
    colour.rgb={Source::texture1,Source::texture0,Source::previous};
    colour.alphaFunction=shape.alphaFunction;colour.alphaOperand=shape.alphaOperand;
    colour.alpha={Source::primary,Source::texture1,Source::primary};
    // The shape's own formula, of the joined colour.
    last=shape;
    for(Source& source:last.rgb)if(source==Source::texture0)source=Source::previous;
    last.alphaOperand={};
    if(added){
        last.alphaFunction=Combine::add;
        last.alpha={Source::buffer,Source::previous,Source::primary};
    }else{
        // One over the other: 1 * second + first * (1 - second).
        last.alphaFunction=Combine::interpolate;
        last.alpha={Source::constant,Source::buffer,Source::previous};
    }
    out.stageCount=3;
    out.textureMask=3;
}
}
