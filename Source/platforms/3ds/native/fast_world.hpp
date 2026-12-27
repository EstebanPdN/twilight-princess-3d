#pragma once
// The bool and loop uniforms of the fast rigid world program
// (native_fast_rigid_projective, Tools/3ds/fast_world.py; diagnostic A/B
// "fastworld"). The program is the compact rigid world program (slot 8 of
// the diagnostic table) with its draw-constant compares replaced by
// `ifu bN`; flags() decides each bit from the uniform rows of the draw, as
// the replaced compare would: the same row and lane, the same comparison,
// against r15.x = 0 or r0.w = 1 (-r0.w = -1).
//
// It is also the only program that poses a normal without normal rows
// (contracts.hpp NormalForm): b13 and b15 replace b0 then, see flags(); and
// the only one that takes four lights at once (light_rows.hpp): b14.
//
// The rows are the float32 values the renderer writes; the GPU compares
// them as float24. They agree because every lane read here holds one of a
// few exact values (0, +-1, +-2, .5, k/255, 1 + k/255, 8, 0..3) or the fog
// scale (positive: at least .875 / 2^21 under the fog contract, far above
// float24's smallest normal 2^-62): none lies within a float24 step of 0 or
// +-1 without being equal to it.
//
// Tools/3ds/test_fast_world.py reads `lines` below, mirrors flags() and runs
// both programs on many draws: every mapped output is bit-identical, but for
// radial fog (fogSpread) and the last bits of a pair of lights (flags).
#include "contracts.hpp"
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace dusk::pica::fast_world {
enum Test : std::uint8_t { ne,gt,ge,lt };
// Bit `bit` holds when any of its lines holds; a line counts only when bit
// `gate` holds too (the program reads it only inside that block), so a bit
// the program cannot read stays 0 and an unchanged draw keeps the same word.
struct Line { std::uint8_t bit,row,lane; Test test; float reference; std::uint8_t gate; };
inline constexpr std::uint8_t always=0xff;
inline constexpr Line lines[]{
    // b0 cmp u[52].w, ne, ne, r15.x: pose the normal (lit or texgen).
    {0,52,3,ne,0.f,always},
    // b1 cmp u[52].w, gt, gt, r15.x: the vertex is lit.
    {1,52,3,gt,0.f,always},
    // b2 cmp u[81].x, ge, ge, r15.x: the material colour replaces RGB.
    {2,81,0,ge,0.f,always},
    // b3 cmp u[81].w, ge, ge, r15.x: the material alpha replaces alpha.
    {3,81,3,ge,0.f,always},
    // b4 cmp u[81].x, lt, lt, -r0.w: a nonuniform ambient.
    {4,81,0,lt,-1.f,1},
    // b5 cmp u[52].w, gt, gt, r0.w: lights 3 to 6.
    {5,52,3,gt,1.f,1},
    // b6 cmp u[68].w, gt, gt, r15.x: the alpha is lit too.
    {6,68,3,gt,0.f,1},
    // b7: the tail (texture generation from the normal or a UV set, the
    // projection, unit 0's warp offset, motion): any of its compares
    // cmp u[63].w/x/y/z, u[67].y, u[94].w, gt, gt, r15.x, or a motion
    // stream (flags' `motion`: v7.w > 0 is possible).
    {7,63,3,gt,0.f,always},{7,63,0,gt,0.f,always},{7,63,1,gt,0.f,always},{7,63,2,gt,0.f,always},
    {7,67,1,gt,0.f,always},{7,94,3,gt,0.f,always},
    // b8 cmp u[67].z, gt, gt, r15.x: fog factor in the vertex program.
    {8,67,2,gt,0.f,always},
    // b9 cmp u[70].w, gt, gt, r15.x: radial fog distance.
    {9,70,3,gt,0.f,8},
    // b10 cmp u[94].x, gt, gt, r15.x: a fog curve.
    {10,94,0,gt,0.f,8},
    // b11 cmp u[81].w, gt, gt, r0.w: the fog factor goes into the alpha.
    {11,81,3,gt,1.f,8},
};
// posedBit: pose the normal by the cofactors of the position rows (read when
// b0 is off); quadBit: the lights come as a quad (read inside b1);
// distanceBit: the first two lights as a pair, with a quad LightQuad::anyCone;
// turnedBit: a matrix of the draw may be mirrored, look at each vertex's
// determinant (read inside posedBit). Of posedBit and turnedBit the second is
// b15: the PICA sets that one itself after a geometry shader, and a mirrored
// matrix too many costs instructions, never the picture.
inline constexpr unsigned tailBit=7,distanceBit=12,posedBit=13,quadBit=14,turnedBit=15;
// The program reads all sixteen.
inline constexpr std::uint16_t mask=0xffff;
// The six lights' position rows (w: 0 directional or off, .5 unit, 1
// distance; more: spot, the number of its direction row, its coefficients in
// the next one); lights 3 to 6 are read only with b5.
inline constexpr std::uint8_t lightRows[6]{53,55,82,85,88,91};
// A draw whose lights come as a quad: how many are left over (b5 with the
// quad), the first one's row and how far on the next one's is; anyCone: see
// light_rows.hpp LightQuad.
struct Quad { bool on{}; std::uint8_t singles{},first{},step{}; bool anyCone{}; };
// GX's fog range moves a distance z to z sqrt(1 + (x/k)^2), x from the fog's
// centre in half screens, k from ten numbers: the first at the edge, halfway
// between the fifth and the sixth at half of it. The program takes z (1 + c x^2)
// with the c nearest to both. The game has one table (c = .0286).
inline float fogSpread(const std::array<float,10>& radius){
    const auto more=[](float x,float k){return std::sqrt(1.f+x*x/(k*k))-1.f;};
    return .8f*(more(1.f,radius[0])+more(.5f,.5f*(radius[4]+radius[5])));
}
struct Flags {
    std::uint16_t bools{};
    // GPUREG_VSH_INTUNIFORM_I0 as Citro3D packs it (IVec_Pack): x the loop
    // count - 1, y the first aL, z its step. Read only when loopRead.
    std::uint32_t loop{};
    bool loopRead{};
};
constexpr bool holds(float value,Test test,float reference){
    switch(test){
        case ne:return value!=reference;
        case gt:return value>reference;
        case ge:return value>=reference;
        case lt:return value<reference;
    }
    return false;
}
// rows[n]: u[n] of the program (the row at the uniform location + n).
// motion: v7 comes from a motion stream (otherwise a rigid mesh's weights
// 255, 0, 0, 0: v7.w = 0). form: where the draw's normal matrices are. pair:
// row 69 has k1 and k2 of the first two lights (k0 = 1), every light w = 1; the
// control of A/B "eachlight" has no pair, says true and takes b12 as all w = 1.
constexpr Flags flags(const Row* rows,bool motion,NormalForm form=NormalForm::rows,const Quad& quad={},bool pair=true){
    std::uint16_t bits=0;
    // Gates name lower bits only and lines come in bit order.
    for(const auto& l:lines){
        if(l.gate!=always&&!(bits>>l.gate&1u))continue;
        if(holds(rows[l.row][l.lane],l.test,l.reference))bits|=std::uint16_t(1u<<l.bit);
    }
    if(form!=NormalForm::rows&&(bits&1u))
        bits=std::uint16_t((bits&~1u)|(1u<<posedBit)|(form==NormalForm::mirrored?1u<<turnedBit:0u));
    if(motion)bits|=1u<<tailBit;
    Flags out{};
    // Row 68, b6's, may hold a light of the quad or another draw's word: such
    // a draw has no lit alpha.
    if((bits>>1&1u)&&quad.on){
        bits=std::uint16_t((bits&~(1u<<5|1u<<6))|(1u<<quadBit)|(quad.anyCone?1u<<distanceBit:0u));
        if(quad.singles){
            bits|=1u<<5;
            out.loop=std::uint32_t(quad.singles-1)|(std::uint32_t(quad.first)<<8)|(std::uint32_t(quad.step)<<16);
            out.loopRead=true;
        }
        out.bools=bits;
        return out;
    }
    // Lights 3 to 6 are a loop from aL = 0 in steps of 3 over the live ones of
    // rows 82, 85, 88 and 91 (w > 0), which the renderer writes first. b12: all
    // the live lights and the first two have w = 1 (w > 0 and w >= 1, not w > 1,
    // in the source's terms).
    if(bits>>1&1u){
        bool distance=pair&&rows[lightRows[0]][3]==1.f&&rows[lightRows[1]][3]==1.f;
        unsigned n=0;
        if(bits>>5&1u)for(;n<4&&rows[lightRows[2+n]][3]>0.f;++n)distance&=rows[lightRows[2+n]][3]==1.f;
        if(n){out.loop=std::uint32_t(n-1)|(0u<<8)|(3u<<16);out.loopRead=true;}
        else bits=std::uint16_t(bits&~(1u<<5));
        if(distance)bits|=1u<<distanceBit;
    }
    out.bools=bits;
    return out;
}
// The commonest draws have a program each without a branch, its instructions in
// an order without the waits (native/straight_N.v.pica, N the place here;
// Tools/3ds/world_cases.py): what the fast program does with these bools and,
// inside the block of b7, with these rows. Seven fill the PICA's code memory.
enum class Form : std::uint8_t {
    plain,  // b7 off
    shadow, // unit 0 projected from the vertex's own position, unit 1 made from the first coordinates
    mirror, // unit 1 made from the posed normal
};
struct Straight { std::uint16_t bools; Form form; };
inline constexpr Straight straightCases[]{{0x138b,Form::shadow},{0x1303,Form::plain},{0x430f,Form::plain},{0x4303,Form::plain},
    {0x630e,Form::plain},{0x1383,Form::shadow},{0x438f,Form::mirror}};
constexpr bool holds(const Row* u,Form form){
    if(form==Form::plain)return true;
    if(u[63][0]!=0.f||u[63][2]!=0.f||u[94][3]!=0.f)return false;
    return form==Form::shadow?u[63][1]==1.f&&u[63][3]==0.f&&u[59][3]==0.f&&u[67][1]==1.f&&u[67][0]==0.f:
                              u[63][1]==2.f&&u[63][3]==1.f&&u[67][1]==0.f;
}
// The place of a draw's program, or -1: the fast one draws it.
constexpr int straight(const Row* rows,std::uint16_t bools,bool motion){
    if(motion)return -1;
    for(int n=0;const auto& c:straightCases){if(c.bools==bools&&holds(rows,c.form))return n;++n;}
    return -1;
}
// Off for a comparison (measure_3d.hpp, way `general`).
inline std::atomic<bool> straightOn{true};
}
