#pragma once
// Direct PICA command words for the native renderer's draws (renderer.cpp
// directDraw).
//
// Citro3D stays the owner of every value. The renderer still calls its
// setters (C3D_GetBufInfo/BufInfo_Add, the effect setters, C3D_TexBind,
// C3D_SetTexEnv), so Citro3D's context always holds exactly what the GPU
// holds and anything that later makes Citro3D send a group again (its APT
// restore hook, another pass) sends the true values. Only the emission
// changes. Citro3D's C3Di_UpdateContext sends a whole group again when any
// value in it changed: the location and all 12 vertex buffers (40 words) when
// one buffer moved, all 18 fragment-operation registers (34 words) when the
// cull or the blend changed, a texture unit's 6 registers, a TEV stage's 5.
// These writers send only the registers whose value differs from what this
// renderer last sent, then the renderer clears the group's Citro3D flag. A
// group not sent since the shadow was forgotten (every pass start, see
// renderer.cpp forgetApplied) goes out in Citro3D's own full form, word for
// word. Uniform rows and the indexed draw go out in Citro3D's packet forms,
// which the GPU guard (runtime/gpu_canary_ctru.cpp) parses on its fast paths
// (readFloatRows, pica_indexed).
//
// Registers written, by 3dbrew "GPU/Internal Registers" name (libctru
// gpu/registers.h):
//   0x040 FACECULLING_CONFIG        0x04d/0x04e DEPTHMAP_SCALE/OFFSET
//   0x061 EARLYDEPTH_FUNC (mask 1)  0x062 EARLYDEPTH_TEST1 (mask 1)
//   0x06a EARLYDEPTH_DATA (mask 7)  0x06d DEPTHMAP_ENABLE
//   0x080 TEXUNIT_CONFIG (mask 0xB: unit enables; mask 0x4: bit 16 clears
//         the texture cache)        0x08b TEXUNIT0_SHADOW
//   0x081-0x085 TEXUNIT0_BORDER_COLOR, _DIM, _PARAM, _LOD, _ADDR1; 0x08e _TYPE
//   0x091-0x095, 0x096 and 0x099-0x09d, 0x09e: the same for units 1 and 2
//   0x0c0-0x0c4, 0x0c8, 0x0d0, 0x0d8, 0x0f0, 0x0f8: TEXENVn_SOURCE, _OPERAND,
//         _COMBINER, _COLOR, _SCALE (stages 4 and 5 sit 16 registers higher)
//   0x100 COLOR_OPERATION (mask 7)  0x101 BLEND_FUNC  0x102 LOGIC_OP
//   0x103 BLEND_COLOR  0x104 FRAGOP_ALPHA_TEST  0x105 STENCIL_TEST
//   0x106 STENCIL_OP  0x107 DEPTH_COLOR_MASK  0x118 EARLYDEPTH_TEST2
//   0x110 FRAMEBUFFER_INVALIDATE  0x111 FRAMEBUFFER_FLUSH  0x112-0x115
//         COLORBUFFER_READ, _WRITE, DEPTHBUFFER_READ, _WRITE (see access)
//   0x126 GAS_DELTAZ_DEPTH (mask 8: the depth function)  0x130 FRAGOP_SHADOW
//   0x200 ATTRIBBUFFERS_LOC  0x203-0x226 ATTRIBBUFFERi_OFFSET/_CONFIG1/_CONFIG2
//   0x2c0 VSH_FLOATUNIFORM_CONFIG  0x2c1 VSH_FLOATUNIFORM_DATA
//   0x2b0 VSH_BOOLUNIFORM, 0x2b1 VSH_INTUNIFORM_I0 (diagnostic A/B "fastworld":
//         the fast world program's b0-b14 and loop counter, Citro3D's words)
//   the indexed-triangle packet of runtime/pica_indexed_packet.hpp
//   0x2ba VSH_ENTRYPOINT, 0x2bf and 0x2cb-0x2cc VSH_CODETRANSFER, 0x2d5-0x2d6
//         VSH_OPDESCS: the straight world programs (fast_world.hpp)
// Nothing else: no vertex attribute format, output map, framebuffer
// address or format, viewport, scissor or fog table word (those stay with
// Citro3D).
//
// Hardware notes (3dbrew GPU/Pitfalls and the 2026-12-13 console stops):
// - Citro3D's vertex buffer copy is never left stale: the renderer fills it
//   through the SDK functions before every draw and never sets its BufInfo
//   flag by hand; the writers only compare against it.
// - A packet carries at most 256 parameters here (the guard reads the count
//   as 8 bits); uniform runs longer than 64 rows are split.
// - Only whole registers or Citro3D's own masks are written.
//
// Portable: the host tests (tests/pica_direct_test.cpp, and the native engine
// test run with and without direct commands) check the full forms against
// Citro3D 1.7.1's sequences and every delta against a full rewrite.
#include "../runtime/pica_indexed_packet.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <cstring>

namespace dusk::pica::direct {
using u32=std::uint32_t;
namespace pica_indexed=dusk::native::pica_indexed;
namespace reg {
inline constexpr unsigned faceCulling=0x040,depthMapScale=0x04d,depthMapOffset=0x04e,earlyDepthFunc=0x061,earlyDepthTest1=0x062,
    earlyDepthData=0x06a,depthMapEnable=0x06d,texUnitConfig=0x080,texUnit0Shadow=0x08b,colorOperation=0x100,blendFunc=0x101,
    logicOp=0x102,blendColor=0x103,alphaTest=0x104,frameBufferInvalidate=0x110,frameBufferFlush=0x111,colorBufferRead=0x112,
    earlyDepthTest2=0x118,gasDeltaZDepth=0x126,fragOpShadow=0x130,
    attribBuffersLoc=0x200,attribBuffer0Offset=0x203,floatUniformConfig=0x2c0,floatUniformData=0x2c1,
    boolUniform=0x2b0,intUniform0=0x2b1;
inline constexpr unsigned unitBorder[3]{0x081,0x091,0x099},unitType[3]{0x08e,0x096,0x09e};
inline constexpr unsigned stageSource[6]{0x0c0,0x0c8,0x0d0,0x0d8,0x0f0,0x0f8};
}
// libctru GPUCMD_HEADER, with the parameter count of GPUCMD_Add.
constexpr u32 header(unsigned reg,unsigned mask,unsigned extra,bool incremental){
    return (incremental?0x80000000u:0u)|(u32(extra)<<20)|(u32(mask&15u)<<16)|u32(reg&0x3ffu);
}
// The open part of a command list. A writer that does not fit writes nothing
// and sets `overflow` (the caller reserved room first; renderer.cpp emit).
struct Span {
    u32* words{};u32 size{},offset{};bool overflow{};
    u32 room()const{return offset<=size?size-offset:0;}
};
// libctru GPUCMD_Add: the first parameter, the header, the other parameters,
// and a zero word when the packet would end on an odd word.
inline bool add(Span& s,unsigned reg,const u32* values,unsigned count,unsigned mask=15,bool incremental=false){
    if(!count||count>256){s.overflow=true;return false;}
    const unsigned extra=count-1,words=extra+2+(extra&1);
    if(s.room()<words){s.overflow=true;return false;}
    u32* w=s.words+s.offset;
    w[0]=values[0];w[1]=header(reg,mask,extra,incremental);
    for(unsigned i=1;i<count;++i)w[1+i]=values[i];
    if(extra&1)w[1+count]=0;
    s.offset+=words;return true;
}
inline bool add(Span& s,unsigned reg,u32 value,unsigned mask=15){return add(s,reg,&value,1,mask);}
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
// A/B "drawwords": true (B) looks for what a draw changed as every build did
// before 2026-12-22: all 96 rows one by one, the whole table of buffers, the
// sources of all six stages, a new table for each mesh. The same words go out.
inline std::atomic<bool> everyWord{};
inline std::atomic<unsigned> movedBuffers{},directDraws{}; // DLWORDS
inline bool searchAll(){return everyWord.load(std::memory_order_relaxed);}
#else
constexpr bool searchAll(){return false;}
#endif

enum Group : unsigned {groupBuffer,groupEffect,groupTexture,groupStage,groupUniform,groupDraw,groups};
struct Statistics {
    std::array<std::uint64_t,groups> words{},full{},delta{};
    std::uint64_t draws{},flushes{},untouched{};
    // Kept by the renderer: palette rows sent (positions and normals), the
    // bytes of the queued records drawn, and the draws of more matrices than
    // have normal rows (contracts.hpp separateNormals).
    std::uint64_t matrixRows{},recordBytes{},largeDraws{};
    std::uint64_t accessChanges{}; // access() writes
};

// Citro3D 1.7.1 C3D_Effect (source/internal.h), as plain numbers.
struct Effect {
    u32 fragOpMode{},fragOpShadow{},zScale{},zOffset{},cullMode{};
    bool zBuffer{},earlyDepth{};
    u32 earlyDepthFunc{},earlyDepthRef{},alphaTest{},stencilMode{},stencilOp{},depthTest{},blendClr{},alphaBlend{},logicOp{};
};
// C3Di_EffectBind's writes, in its order: register and byte mask.
struct EffectRegister {std::uint16_t reg;std::uint8_t mask;};
inline constexpr unsigned effectCount=18;
inline constexpr EffectRegister effectRegisters[effectCount]{
    {reg::depthMapEnable,15},{reg::faceCulling,15},{reg::depthMapScale,15},{reg::depthMapOffset,15},
    {reg::alphaTest,15},{reg::alphaTest+1,15},{reg::alphaTest+2,15},{reg::alphaTest+3,15},{reg::gasDeltaZDepth,8},
    {reg::blendColor,15},{reg::blendFunc,15},{reg::logicOp,15},{reg::colorOperation,7},{reg::fragOpShadow,15},
    {reg::earlyDepthTest1,1},{reg::earlyDepthTest2,15},{reg::earlyDepthFunc,1},{reg::earlyDepthData,7}};
using EffectWords=std::array<u32,effectCount>;
// GPU_MAKEGASDEPTHFUNC (libctru gpu/enums.h).
constexpr u32 gasDepthFunction(u32 test){return (0xAF02u>>(test<<1))&3u;}
inline EffectWords effectWords(const Effect& e){
    return {e.zBuffer?1u:0u,e.cullMode&3u,e.zScale,e.zOffset,e.alphaTest,e.stencilMode,e.stencilOp,e.depthTest,
            gasDepthFunction((e.depthTest>>4)&7u)<<24,e.blendClr,e.alphaBlend,e.logicOp,e.fragOpMode,e.fragOpShadow,
            e.earlyDepth?1u:0u,e.earlyDepth?1u:0u,e.earlyDepthFunc,e.earlyDepthRef};
}
// What a draw reads and writes of the picture: COLORBUFFER_READ, _WRITE,
// DEPTHBUFFER_READ, _WRITE. Citro3D turns on all that the frame buffer has
// when it binds one and never changes them after, so an opaque surface reads
// the colour it is about to replace and a particle sends back a depth it did
// not change.
using AccessWords=std::array<u32,4>;
enum AccessLevel : unsigned {accessDepth=1,accessColor=2};
// Which of them the renderer may turn off (0: none, as Citro3D leaves them).
// Both in every build (New 3DS, 2026-12-21: 0.2 to 0.8 ms less
// GPU time a picture, 8,048 pictures of story step 30 as before).
inline std::atomic<unsigned> accessLevel{accessDepth|accessColor};
// Does this side of the blend need the picture's own value? A destination
// factor other than ZERO, a source factor made of it (DST_COLOR 4 and 5,
// DST_ALPHA 8 and 9, SRC_ALPHA_SATURATE 14), or MIN and MAX (3 and 4), which
// compare with it whatever the factors are.
constexpr bool blendReads(u32 equation,u32 source,u32 destination){
    return equation>=3||destination!=0||source==4||source==5||source==8||source==9||source==14;
}
// The least of `bound` (what the bind turned on) that gives the same picture
// for the draws of this Effect. Its depthTest holds the test's enable in bit
// 0, the function in bits 4-6 (1: always) and the write mask R, G, B, A, depth
// in bits 8-12; alphaBlend the equations in bits 0-2 and 8-10 and the factors
// in bits 16-31. A colour mask with a hole keeps the rest of each pixel, so it
// reads. The gas and shadow modes of the fragment unit are left alone.
constexpr AccessWords accessWords(const Effect& e,const AccessWords& bound,unsigned level){
    if(!level||(e.fragOpMode&3u))return bound;
    AccessWords v=bound;
    const u32 mask=e.depthTest>>8&15u,b=e.alphaBlend;
    if(level&accessDepth){
        const bool writes=e.depthTest>>12&1u,tests=(e.depthTest&1u)&&(e.depthTest>>4&7u)!=1u;
        if(!writes)v[3]=0;
        if(!writes&&!tests)v[2]=0;
    }
    if(level&accessColor){
        if(!mask)v[0]=v[1]=0;
        else if(mask==15u&&!blendReads(b&7u,b>>16&15u,b>>20&15u)&&!blendReads(b>>8&7u,b>>24&15u,b>>28&15u))v[0]=0;
    }
    return v;
}
// Location (base address / 8), then ATTRIBBUFFERi_OFFSET, _CONFIG1, _CONFIG2 for i 0-11.
using BufferWords=std::array<u32,37>;
// BORDER_COLOR, DIM, PARAM, LOD, ADDR (physical / 8), TYPE.
using UnitWords=std::array<u32,6>;
// C3D_TexEnv as sent: SOURCE, OPERAND, COMBINER, COLOR, SCALE.
using StageWords=std::array<u32,5>;

// What this renderer last sent of each group it sends itself.
struct Shadow {
    bool buffer{},effect{},status{};unsigned units{},stages{};
    BufferWords bufferWords{};unsigned bufferUsed{}; // Words of the table that may be other than zero.
    EffectWords effectWords{};
    std::array<UnitWords,3> unitWords{};std::array<StageWords,6> stageWords{};
    u32 texConfig{},texShadow{};
    // The access registers hold at least this: only access() takes anything
    // away, and every bind of a frame buffer turns all of it on again. So it
    // outlives forget().
    AccessWords access{15,15,3,3};
    void forget(){buffer=effect=status=false;units=stages=0;}
};

namespace detail {
// The words of `values` in [from,to) that differ from `kept`: from the first
// changed one to the last changed one in one packet (incremental when more
// than one; word `from` is register `firstReg`), or nothing.
template<std::size_t N>
inline bool changedRun(Span& s,unsigned firstReg,const std::array<u32,N>& values,const std::array<u32,N>& kept,unsigned from,unsigned to){
    unsigned first=to,last=from;
    for(unsigned i=from;i<to;++i)if(values[i]!=kept[i]){if(first==to)first=i;last=i;}
    if(first==to)return true;
    return add(s,firstReg+(first-from),values.data()+first,last-first+1,15,last>first);
}
}
// Citro3D: GPUREG_ATTRIBBUFFERS_LOC, then 36 incremental words (C3Di_BufInfoBind).
// `used`: the words of the table past it are zero, as Citro3D leaves those
// after its last buffer.
inline bool buffers(Span& s,Shadow& k,u32 location,const u32* table,unsigned used,Statistics& stats){
    const u32 before=s.offset;
    if(!k.buffer){
        if(!add(s,reg::attribBuffersLoc,location)||!add(s,reg::attribBuffer0Offset,table,36,15,true))return false;
        ++stats.full[groupBuffer];
        std::memcpy(k.bufferWords.data()+1,table,36*sizeof(u32));
    }else{
        if(location!=k.bufferWords[0]&&!add(s,reg::attribBuffersLoc,location))return false;
        const unsigned end=std::max(used,k.bufferUsed);
        unsigned first=end,last=0;
        for(unsigned i=0;i<end;++i)if(table[i]!=k.bufferWords[1+i]){if(first==end)first=i;last=i;k.bufferWords[1+i]=table[i];}
        if(first!=end&&!add(s,reg::attribBuffer0Offset+first,table+first,last-first+1,15,last>first))return false;
        ++stats.delta[groupBuffer];
    }
    k.bufferWords[0]=location;k.bufferUsed=used;k.buffer=true;stats.words[groupBuffer]+=s.offset-before;return true;
}
// C3Di_EffectBind: 14 packets in its order; afterwards each changed register alone.
inline bool effect(Span& s,Shadow& k,const EffectWords& v,Statistics& stats){
    const u32 before=s.offset;
    if(!k.effect){
        auto one=[&](unsigned i){return add(s,effectRegisters[i].reg,v[i],effectRegisters[i].mask);};
        if(!one(0)||!one(1)||!add(s,reg::depthMapScale,v.data()+2,2,15,true)||!add(s,reg::alphaTest,v.data()+4,4,15,true))return false;
        for(unsigned i=8;i<effectCount;++i)if(!one(i))return false;
        ++stats.full[groupEffect];
    }else{
        for(unsigned i=0;i<effectCount;++i)
            if(v[i]!=k.effectWords[i]&&!add(s,effectRegisters[i].reg,v[i],effectRegisters[i].mask))return false;
        ++stats.delta[groupEffect];
    }
    k.effectWords=v;k.effect=true;stats.words[groupEffect]+=s.offset-before;return true;
}
// The four access registers, when they change. The PICA's own caches of the
// picture are written out and emptied first, as C3Di_FrameBufBind does.
inline bool access(Span& s,Shadow& k,const AccessWords& v,Statistics& stats){
    if(v==k.access)return true;
    const u32 before=s.offset;
    if(!add(s,reg::frameBufferFlush,1)||!add(s,reg::frameBufferInvalidate,1)||!add(s,reg::colorBufferRead,v.data(),4,15,true))return false;
    k.access=v;++stats.accessChanges;stats.words[groupEffect]+=s.offset-before;return true;
}
// C3Di_SetTex for a 2D unit: BORDER_COLOR..ADDR incremental, then TYPE.
inline bool unit(Span& s,Shadow& k,unsigned n,const UnitWords& v,Statistics& stats){
    const u32 before=s.offset;
    if(!(k.units&(1u<<n))){
        if(!add(s,reg::unitBorder[n],v.data(),5,15,true)||!add(s,reg::unitType[n],v[5]))return false;
        ++stats.full[groupTexture];
    }else{
        if(!detail::changedRun(s,reg::unitBorder[n],v,k.unitWords[n],0,5))return false;
        if(v[5]!=k.unitWords[n][5]&&!add(s,reg::unitType[n],v[5]))return false;
        ++stats.delta[groupTexture];
    }
    k.unitWords[n]=v;k.units|=1u<<n;stats.words[groupTexture]+=s.offset-before;return true;
}
// Citro3D's texture status after any unit was bound (C3Di_UpdateContext,
// C3DiF_TexStatus): the unit enables (mask 0xB; `config` carries bit 16), the
// cache clear (mask 0x4) and TEXUNIT0_SHADOW. Afterwards the enables and the
// shadow word only when they changed; the cache clear always, as Citro3D
// does. Kept until an address gets other texels, that cache saved the PICA
// nothing in eight rooms (2026-12-22: -0.18 +-0.23 ms).
inline bool status(Span& s,Shadow& k,u32 config,u32 shadowWord,Statistics& stats){
    const u32 before=s.offset;
    if(!k.status||((config^k.texConfig)&0xff00ffffu))
        if(!add(s,reg::texUnitConfig,config,0xB))return false;
    if(!add(s,reg::texUnitConfig,1u<<16,0x4))return false;
    if((!k.status||shadowWord!=k.texShadow)&&!add(s,reg::texUnit0Shadow,shadowWord))return false;
    k.texConfig=config;k.texShadow=shadowWord;k.status=true;stats.words[groupTexture]+=s.offset-before;return true;
}
// C3Di_TexEnvBind: the stage's five registers incremental.
inline bool stage(Span& s,Shadow& k,unsigned n,const StageWords& v,Statistics& stats){
    const u32 before=s.offset;
    if(!(k.stages&(1u<<n))){
        if(!add(s,reg::stageSource[n],v.data(),5,15,true))return false;
        ++stats.full[groupStage];
    }else{
        if(!detail::changedRun(s,reg::stageSource[n],v,k.stageWords[n],0,5))return false;
        ++stats.delta[groupStage];
    }
    k.stageWords[n]=v;k.stages|=1u<<n;stats.words[groupStage]+=s.offset-before;return true;
}
// C3D_UpdateUniforms: for each run of rows, the float32 row index, then the
// rows' words, w z y x each (C3D_FVec order), on the data register. `rows`
// holds x y z w; bit n of mask[n/32] selects row n. Runs stop at 64 rows.
template<class Rows>
inline bool uniforms(Span& s,const Rows& rows,const std::array<u32,3>& mask,Statistics& stats){
    const u32 before=s.offset;
    // The first row from `from` on whose bit is set (`flip` ~0: clear), or 96.
    const bool all=searchAll();
    const auto next=[&](unsigned from,u32 flip){
        if(all){while(from<96&&!((mask[from>>5]^flip)>>(from&31)&1u))++from;return from;}
        for(unsigned n=from>>5;n<3;++n)if(const u32 left=(mask[n]^flip)&(n==from>>5?~0u<<(from&31):~0u))return 32*n+unsigned(std::countr_zero(left));
        return 96u;
    };
    for(unsigned i=next(0,0),j;i<96;i=next(j,0)){
        j=std::min(next(i,~0u),i+64);
        const unsigned count=4*(j-i),words=2+count+2;
        if(s.room()<words){s.overflow=true;return false;}
        u32* w=s.words+s.offset;
        w[0]=0x80000000u|i;w[1]=header(reg::floatUniformConfig,15,0,false);
        u32* d=w+2;
        auto bits=[](float f){u32 b;std::memcpy(&b,&f,4);return b;};
        const auto& first=rows[i];
        d[0]=bits(first[3]);d[1]=header(reg::floatUniformData,15,count-1,false);d[2]=bits(first[2]);d[3]=bits(first[1]);d[4]=bits(first[0]);
        u32* o=d+5;
        for(unsigned r=i+1;r<j;++r){const auto& x=rows[r];o[0]=bits(x[3]);o[1]=bits(x[2]);o[2]=bits(x[1]);o[3]=bits(x[0]);o+=4;}
        *o=0; // count-1 is odd: GPUCMD_Add's padding word
        s.offset+=words;
    }
    stats.words[groupUniform]+=s.offset-before;return true;
}
// C3D_UpdateUniforms after the rows: GPUREG_VSH_INTUNIFORM_I0 (C3D_IVUnif's
// packed x, y, z, w), then GPUREG_VSH_BOOLUNIFORM (0x7FFF0000 | the 16 bools),
// each one whole register, each only when asked for.
inline bool switches(Span& s,bool loop,u32 loopWord,bool bools,u32 boolWord,Statistics& stats){
    const u32 before=s.offset;
    if(loop&&!add(s,reg::intUniform0,loopWord))return false;
    if(bools&&!add(s,reg::boolUniform,boolWord))return false;
    stats.words[groupUniform]+=s.offset-before;return true;
}
// C3D_DrawElements after C3Di_UpdateContext, for GPU_TRIANGLES and 16-bit
// indices: the SDK packet with this draw's index buffer word and count.
inline bool drawPacket(Span& s,u32 indexWord,u32 count,bool strip=false){
    if(s.room()<pica_indexed::count){s.overflow=true;return false;}
    u32* w=s.words+s.offset;
    std::memcpy(w,pica_indexed::words,sizeof(pica_indexed::words));
    if(strip)w[0]=0x100; // GPU_TRIANGLE_STRIP, including primitive restart.
    w[pica_indexed::addressWord]=indexWord;w[pica_indexed::countWord]=count;
    s.offset+=pica_indexed::count;return true;
}
// Two sets of vertex programs that do not fit in the PICA's 512 instructions
// together: Citro3D's (`general`, at 0) and our cases (`cases`, against the
// end). Each has its place, so only what the other set wrote over goes out
// again. The operand descriptors are one table of both
// (Tools/3ds/share_descriptors.py): the first ones are the general program's.
struct SharedCode {
    static constexpr u32 memory=512,maxCases=8;
    const u32 *general{},*cases{},*operands{};
    u32 generalWords{},words{},generalOperands{},operandCount{},generalEntry{},count{};
    u32 starts[maxCases+1]{}; // Of each case in `cases`, then `words`.
    u32 base()const{return memory-words;}
};
// What the PICA has now: the case it runs (-1: the general program), the cases
// in its memory, and whether the last descriptors are there.
struct CodeState { int program{-1};u32 held{};bool operands{};bool operator==(const CodeState&)const=default; };
inline bool code(Span& s,const u32* from,u32 at,u32 words){
    if(!add(s,0x2cb,at))return false; // VSH_CODETRANSFER_CONFIG, _DATA, _END
    for(u32 n=0;n<words;n+=128)if(!add(s,0x2cc,from+n,std::min<u32>(words-n,128)))return false;
    return add(s,0x2bf,1u);
}
inline bool program(Span& s,const SharedCode& c,int wanted,CodeState& state){
    CodeState next=state;
    if(wanted>=0){
        if(!next.operands){
            const u32 n=c.operandCount-c.generalOperands;
            if(n&&(!add(s,0x2d5,c.generalOperands)||!add(s,0x2d6,c.operands+c.generalOperands,n)))return false; // VSH_OPDESCS_CONFIG, _DATA
            next.operands=true;
        }
        if(!(next.held>>wanted&1u)){
            const u32 start=c.starts[wanted];
            if(!code(s,c.cases+start,c.base()+start,c.starts[wanted+1]-start))return false;
            next.held|=1u<<wanted;
        }
    }else for(u32 n=0;n<c.count;++n)if(next.held>>n&1u){
        const u32 first=c.base()+c.starts[n];
        while(n+1<c.count&&(next.held>>(n+1)&1u))++n;
        const u32 end=std::min(c.base()+c.starts[n+1],c.generalWords);
        if(first<end&&!code(s,c.general+first,first,end-first))return false;
    }
    if(wanted<0)next.held=0;
    if(next.program!=wanted&&!add(s,0x2ba,0x7fff0000u|(wanted<0?c.generalEntry:c.base()+c.starts[wanted])))return false; // VSH_ENTRYPOINT
    next.program=wanted;state=next;return true;
}
}
