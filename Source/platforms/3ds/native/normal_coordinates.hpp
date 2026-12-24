#pragma once
#include "contracts.hpp"
#include <cmath>
// Texture coordinates generated from the normal (environment maps) as the
// GameCube has them (docs/INVARIANTS.md I-PICA-43). GX never normalizes the
// normal of a coordinate, so the length of the matrix it goes through is part
// of the picture: demo22 squashes the joints of Midna's hair to a tenth of
// their length, the normals grow ten times as long and the coordinate leaves
// the bright middle of a clamped ramp for its dark rim.
namespace dusk::pica::normal_coordinates {
// One bone of a post-matrix model (J3DSysFlag_PostTexMtx, UvTransform::
// normalSource): the matrix J3DShapeMtx*ConcatView::loadNrmMtx puts in the
// texture matrix the coordinate reads first, from the bone's model-view rows.
// `unscaled` is the game's flag of the joint: its 3x3 goes as it is, any
// other's is the exact inverse transpose (J3DPSCalcInverseTranspose). False:
// a singular matrix, `normal` is left as it was (J3D leaves its output too).
inline bool posed(const Row* modelView,bool unscaled,Row* normal){
    float n[3][3];
    if(unscaled){
        for(unsigned r=0;r<3;++r)for(unsigned c=0;c<3;++c)n[r][c]=modelView[r][c];
    }else{
        for(unsigned r=0;r<3;++r){
            const auto& a=modelView[(r+1)%3];const auto& b=modelView[(r+2)%3];
            n[r][0]=a[1]*b[2]-a[2]*b[1];
            n[r][1]=a[2]*b[0]-a[0]*b[2];
            n[r][2]=a[0]*b[1]-a[1]*b[0];
        }
        const float inverse=1.f/(modelView[0][0]*n[0][0]+modelView[0][1]*n[0][1]+modelView[0][2]*n[0][2]);
        if(!std::isfinite(inverse))return false;
        for(auto& row:n)for(float& x:row)x*=inverse;
    }
    float largest=0;
    for(const auto& row:n)for(float x:row)largest=std::fabs(x)>largest?std::fabs(x):largest;
    // validPalette's bound. A normal this long is far past the rim of any map
    // in this direction already, which the factor keeps.
    const float fit=largest>256.f?256.f/largest:1.f;
    for(unsigned r=0;r<3;++r)for(unsigned c=0;c<3;++c){
        const float x=n[r][c]*fit;
        normal[r][c]=std::fabs(x)<0x1p-62f?0.f:x; // Below the smallest float24.
    }
    return true;
}
// The other models (UvTransform::ownNormalSource): J3DDifferedTexMtx::
// loadExecute multiplies the texture matrix by the model-view's 3x3 and GX
// applies the product to the vertex's own normal. `out`: `rows` rows of it.
template<class Texture,class ModelView,class Out>
inline void own(const Texture& texture,const ModelView& modelView,unsigned rows,Out& out){
    for(unsigned r=0;r<rows;++r)for(unsigned c=0;c<3;++c)
        out[r][c]=texture[r][0]*modelView[0][c]+texture[r][1]*modelView[1][c]+texture[r][2]*modelView[2][c];
}
}
