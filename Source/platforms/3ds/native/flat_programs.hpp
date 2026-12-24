#pragma once
// The fixed 2D looks as native programs converted offline on the Mac
// (Tools/3ds/native_flat_programs.py writes flat_programs.inc): the fills of
// the 2D contexts, J2DPicture's direct draw and the resource fonts. Only the
// colours change from draw to draw; they travel as the draw's parameters
// (MaterialParameters vectors 0-2 = colour registers C0-C2, 3-6 = konst
// K0-K3), so the console plans no combiner for these looks.
#include "source_material.hpp"
namespace dusk::pica::flat {
// J2DGrafContext fills: the vertex colour (GX_PASSCLR).
const NativeProgram& fill();
// JUTResFont::setGX: texel x vertex colour, or (ramp) lerp(black, white,
// texel) x vertex colour (parameters: black in C0, white in C1).
const NativeProgram& font(bool ramp);
// J2DPicture::setTevMode with `count` textures (1..3; unit n samples map n
// through coordinate n), bit n of `transparent` set when texture n has its own
// alpha, `ramp` when black/white are set, `color` when the vertex colour
// multiplies. Parameters: black C0, white C1, C2 white (picture()), blend
// colour K0, blend alpha K2. Null for a count the PICA cannot sample.
const NativeProgram* picture(unsigned count,unsigned transparent,bool ramp,bool color);
// A parameter vector from a colour written red-high (JUtility::TColor, as the
// game passes it): `vector` 0-2 colour registers C0-C2, 3-6 konst K0-K3.
void setVector(MaterialParameters& p,unsigned vector,std::uint32_t redHigh);
// The parameters picture() reads.
MaterialParameters pictureParameters(std::uint32_t blendColor,std::uint32_t blendAlpha,std::uint32_t black,std::uint32_t white);
// The parameters font() reads.
MaterialParameters fontParameters(std::uint32_t black,std::uint32_t white);
// Programs in the table (tests).
unsigned programCount();
const NativeProgram& program(unsigned index);
}
