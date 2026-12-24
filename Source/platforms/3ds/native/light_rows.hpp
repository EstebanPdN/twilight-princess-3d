#pragma once
// The lights of a draw as the fast world program takes them from three up, and
// two where a cone shines on it (Tools/3ds/fast_world.py quad).
//
// One by one a light cost a vertex 13 instructions, 17 beside a cone and 26
// with one. The arithmetic of four fits the vertex unit's vectors, a lane
// each: 36 for all four, cones or not, and 12 for each light more. Of the
// game's 443 light sets 181 have a cone; D_SB00, with five lights and four
// cones, ran 173 instructions a vertex and runs 83. Without a cone three
// lights went from 80 to 70, four from 93 to 70, five from 106 to 83 and six
// from 119 to 95, and as much less where the draw has no normal rows. A cone
// that is no line of its cosine, or a fifth one (19 rooms), costs four
// instructions more for all four and three for each light beyond them: the
// castle's throne room D_MN09A R51 went from 130 to 74, and D_MN11 R9, under
// five cones, from 182 to 90.
//
// It also gives lights and cones that had no rows theirs. The throne of
// Hyrule Castle showed both: in story-077 Ganondorf has seven
// lights, the seventh a narrow one aimed at the throne, and past four matrices
// a cone was taken once a piece, at the middle of its joints. He had 0.66 to
// 0.75 of his light; Zelda on the same throne in story-078 0.83 to 0.87.
#include "contracts.hpp"
#include <bit>
#include <bitset>
#include <cmath>
namespace dusk::pica {
constexpr unsigned quadRow=82,quadRows=12,quadLights=4;
struct LightQuad {
    // The positions' x, y and z; the cones' directions times a1, x, y and z; a0;
    // the falloffs' k1 and k2; the colours' r, g and b.
    std::array<Row,quadRows> rows;
    // anyCone: the cones' a1 and a2 (rows 68 and 69). The directions above are
    // then as they are.
    std::array<Row,2> curve;
    // The lights with no lane, singleRows(anyCone) each: position and k1, colour
    // and k2; with anyCone also the direction times a1, and a0.
    std::array<Row,3*(maxLights-quadLights)> singles;
    std::uint8_t singleCount;
    // Some cone is no line of its cosine, or there are more than four.
    bool anyCone;
};
constexpr unsigned curveRow=68;
constexpr unsigned singleRows(bool anyCone){return anyCone?3:2;}
// A cone as GX's COS and FLAT make it: a0 + a1 c, clamped at 0. That the
// program does not clamp the cosine first makes no difference while a0 <= 0 <=
// a1. A cutoff of 90 degrees, the widest, has a cosine of -4e-8 in floats: a0 is
// 4e-8 there, 4e-5 in a FLAT one, a hundredth of a step of 255.
inline bool straightCone(const PointLight& l){return l.angle[2]==0.f&&l.angle[1]>=0.f&&l.angle[0]<=1e-4f;}
// False: as a pair or one by one. One or two lights without a cone, or whose
// cones have no rows there and go into the colour (foldedCone), cost a vertex
// 55 instructions as a pair (Tools/3ds/fast_world.py) against 70. A lit alpha,
// a k0 that is not 1 and a fifth cone that is no line of its cosine have no
// place here. u is a record that validateUniforms takes.
inline bool packLights(const DrawUniforms& u,LightQuad& out){
    if(u.alphaLit||u.pointCount<2)return false;
    unsigned cones=0,curved=0;
    for(unsigned n=0;n<u.pointCount;++n){
        const auto& l=u.points[n];
        if(l.falloff[0]!=1.f)return false;
        if(l.spot()){++cones;curved+=!straightCone(l);}
    }
    if(curved>quadLights)return false;
    if(u.pointCount==2&&!(cones&&(u.palette.form!=NormalForm::rows||spotRowsFree(u.palette.count,u.palette.form))))return false;
    out.rows={};out.curve={};out.singleCount=0;out.anyCone=curved||cones>quadLights;
    // The curved cones have a lane each, the straight ones come before the plain
    // lights. The room's lights come last in every record: from the end on, its
    // models and the actors in it share these rows, whatever light an actor adds.
    unsigned lane=0,straight=quadLights-curved,plain=cones<quadLights?quadLights-cones:0;
    for(unsigned n=u.pointCount;n--;){
        const auto& l=u.points[n];const bool spot=l.spot();
        if(!spot||straightCone(l)){
            unsigned& lanes=spot?straight:plain;
            if(!lanes){
                Row* at=&out.singles[singleRows(out.anyCone)*out.singleCount++];
                at[0]={l.position[0],l.position[1],l.position[2],l.falloff[1]};
                at[1]={l.color[0],l.color[1],l.color[2],l.falloff[2]};
                if(out.anyCone){at[2]={0,0,0,l.angle[0]};if(spot)for(unsigned k=0;k<3;++k)at[2][k]=l.direction[k]*l.angle[1];}
                continue;
            }
            --lanes;
        }
        for(unsigned k=0;k<3;++k){
            out.rows[k][lane]=l.position[k];
            if(spot)out.rows[3+k][lane]=out.anyCone?l.direction[k]:l.direction[k]*l.angle[1];
            out.rows[9+k][lane]=l.color[k];
        }
        out.rows[6][lane]=l.angle[0];
        out.rows[7][lane]=l.falloff[1];out.rows[8][lane]=l.falloff[2];
        out.curve[0][lane]=l.angle[1];out.curve[1][lane]=l.angle[2];
        ++lane;
    }
    return true;
}
// Rows for the lights with no lane, among those such a draw reads for nothing
// else: lights 1 and 2's own, matrices its vertices do not use, the texture
// rows of units that make no coordinate, the projection's. Evenly apart: a
// loop steps over them.
struct SingleRows {
    std::uint8_t count,units; // units: those whose coordinate the program makes.
    bool projected,anyCone;
    NormalForm form;
    bool operator==(const SingleRows&)const=default;
    struct Place { std::uint8_t first,step; }; // step 0: no room.
    // matrices: those the vertices use (bit n: matrix n of the palette).
    Place in(unsigned matrices)const{
        const unsigned each=singleRows(anyCone);
        if(count*each<=4)return {53,std::uint8_t(each)};
        std::bitset<96> free;
        const auto leave=[&](unsigned row,unsigned rows){while(rows--)free[row++]=true;};
        const bool normals=form==NormalForm::rows;
        for(unsigned m=0;m<paletteSize;++m)
            if(!(matrices>>m&1u)&&!(normals&&m>=separateNormals&&(matrices>>(m-separateNormals)&1u)))leave(3*m,3);
        leave(53,4);if(!anyCone)leave(curveRow,2);
        for(unsigned n=0;n<3;++n)if(!(units>>n&1u))leave(57+2*n,2);
        if(!projected)leave(64,3);
        auto starts=free&(free>>1);if(anyCone)starts&=free>>2;
        for(unsigned step=each;step<48;++step){
            auto at=starts;
            for(unsigned n=1;n<count;++n)at&=starts>>(n*step);
            // Where the other draws have theirs, or as far as can be from the
            // matrices of the next.
            if(at[53])return {53,std::uint8_t(step)};
            for(unsigned row=at.any()?at.size():0;row--;)if(at[row])return {std::uint8_t(row),std::uint8_t(step)};
        }
        return {};
    }
};
// The cone of a light one by one where the draw leaves no rows for it: once,
// at the mean of the matrices' origins.
inline float foldedCone(const Palette& p,const PointLight& l){
    std::array<float,3> to{};
    const float share=1.f/float(p.count);
    for(unsigned m=0;m<p.count;++m)for(unsigned k=0;k<3;++k)to[k]+=p.position[3*m+k][3]*share;
    for(unsigned k=0;k<3;++k)to[k]=l.position[k]-to[k];
    const float length=std::sqrt(to[0]*to[0]+to[1]*to[1]+to[2]*to[2]);
    const float cosine=length>0.f?std::max(0.f,(to[0]*l.direction[0]+to[1]*l.direction[1]+to[2]*l.direction[2])/length):0.f;
    return std::max(0.f,l.angle[0]+l.angle[1]*cosine+l.angle[2]*cosine*cosine);
}
// Triangles of a mesh that use few matrices: `indices` from `first`.
struct MatrixRange { std::uint16_t first,indices,matrices; };
// Cuts the triangles, in their order, into ranges whose matrices `fit`.
// matrixOf(index): the matrix of a vertex. False: one triangle's do not.
template<class Fit,class Matrix,class Each>
bool matrixRanges(std::span<const std::uint16_t> indices,Fit&& fit,Matrix&& matrixOf,Each&& each){
    MatrixRange range{};
    for(std::size_t n=0;n+2<indices.size();n+=3){
        unsigned bits=0;
        for(unsigned k=0;k<3;++k)bits|=1u<<matrixOf(indices[n+k]);
        if(const unsigned all=range.matrices|bits;all!=range.matrices&&!fit(all)){
            if(!fit(bits))return false;
            each(range);range={std::uint16_t(n),0,0};
        }
        range.indices+=3;range.matrices|=std::uint16_t(bits);
    }
    if(range.indices)each(range);
    return true;
}
}
