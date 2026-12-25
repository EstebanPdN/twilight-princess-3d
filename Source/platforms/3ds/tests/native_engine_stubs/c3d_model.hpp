#pragma once
// Host test substitute only (included by citro3d.h). A model of Citro3D
// 1.7.1's C3Di_UpdateContext for the groups the native renderer uses, writing
// real PICA command words into a host command list, the same functions the
// renderer's direct path (native/pica_direct.hpp, renderer.cpp directDraw)
// reads on the console, and a reader that applies every word to a register
// file. At each draw it records a hash of all registers and uniform rows;
// DUSK_DIRECT_LOG=<file> writes them with the words per register group, so a
// run with DUSK_DIRECT=1 can be compared draw by draw with a run without
// (Tools/3ds/test_native_engine.py).
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "native/fast_world.hpp"

namespace nativeMock::c3d {
namespace direct=dusk::pica::direct;
inline bool directCommands=[]{const char* e=std::getenv("DUSK_DIRECT");return e&&e[0]=='1';}();
// DUSK_ACCESS=<level>: what the renderer may turn off of the picture's reads
// and writes (pica_direct.hpp accessWords).
inline const bool accessAsked=[]{const char* e=std::getenv("DUSK_ACCESS");if(e)direct::accessLevel=unsigned(std::atoi(e));return e&&direct::accessLevel!=0;}();
// DUSK_EVERY_WORD=1: the former search for what a draw changed (everyWord).
inline const bool everyWordAsked=[]{const char* e=std::getenv("DUSK_EVERY_WORD");direct::everyWord=e&&e[0]=='1';return direct::searchAll();}();
// Draws that ran with the colour unread, the colour off, the depth kept, the
// depth off; then the draws that could have.
inline unsigned long long accessDraws[4]{},accessChances[4]{};
inline std::vector<u32> commandWords=std::vector<u32>(1u<<18);
inline u32 commandOffset{},parsedOffset{};
// An address as its allocation's order number and offset (stable across runs).
inline u32 address(const void* p){
    const Books books;const auto x=reinterpret_cast<std::uintptr_t>(p);
    for(auto [a,n]:allocations){const auto y=reinterpret_cast<std::uintptr_t>(a);if(x>=y&&x-y<n)return (order[a]<<16)+u32(x-y);}
    for(auto [a,n]:video){const auto y=reinterpret_cast<std::uintptr_t>(a);if(x>=y&&x-y<n)return (order[a]<<16)+u32(x-y);}
    return 0xdead0000u;
}
inline bool available(){return directCommands;}
inline unsigned refusal(){return directCommands?0u:1u;}
inline u32& flags(){return state.flags;}
inline direct::Span span(){return {commandWords.data(),u32(commandWords.size()),commandOffset};}
inline void commit(const direct::Span& s){commandOffset=s.offset;}
inline u32 bufferLocation(){return 0x18000000u>>3;}
// The table's words now: the vertex buffer's, then those of a second stream.
inline const u32* bufferTable(){
    static std::array<u32,36> w;w={};
    const auto& b=buffer;
    if(b.data){w[0]=address(b.data);w[1]=u32(b.order);w[2]=u32(b.order>>32)|(b.stride<<16)|(b.fields<<28);}
    if(b.motion){w[3]=address(b.motion);w[4]=b.motionOrder;w[5]=(4u<<16)|(1u<<28);}
    if(b.warp){w[3]=address(b.warp);w[4]=u32(b.warpOrder);w[5]=(b.warpStride<<16)|(b.warpCount<<28);}
    return w.data();
}
inline unsigned bufferUsed(){return buffer.motion||buffer.warp?6:buffer.data?3:0;}
inline bool moveBuffer(const void* p){
    if(++bufferCalls==failBufferAt||failBuffer)return false;
    buffer.data=p;state.flags|=flagBufInfo;return true;
}
inline direct::Effect effect(){return state.effect;}
inline const void* bound(unsigned n){return textures[n];}
inline void unbind(unsigned n){textures[n]=nullptr;state.flags|=flagTex(n);}
inline bool unitWords(unsigned n,direct::UnitWords& w){
    const C3D_Tex* t=textures[n];
    const auto type=(t->param>>28)&7;
    if(type==GPU_TEX_CUBE_MAP||type==GPU_TEX_SHADOW_CUBE)return false;
    w={0,(t->width<<16)|t->height,t->param,(t->lodBias&0xffff)|(t->maxLevel<<16)|(t->minLevel<<24),address(t->data),0};
    return true;
}
inline u32& texConfig(){return state.texConfig;}
inline u32 texShadow(){return state.texShadow;}
inline void stageWords(unsigned n,direct::StageWords& w){
    const auto& e=env[n];
    w={u32(e.srcRgb)|(u32(e.srcAlpha)<<16),u32(e.rgbOp)|(u32(e.alphaOp)<<12),u32(e.rgb)|(u32(e.alpha)<<16),e.color,u32(e.rgbScale)|(u32(e.alphaScale)<<16)};
}
// A kept draw (Renderer::replayState) sends its fragment state, units and
// stages without Citro3D, whose older copies go out whole before the next draw
// made from them. The console's stay behind; only the guard's report reads
// them. Here they follow, for the tests that look at them, except while one
// has set `keptBehind` to see that nothing relies on it.
inline bool keptBehind{};
inline std::map<direct::UnitWords,C3D_Tex> bindings;
inline void remember(unsigned n){direct::UnitWords w;if(unitWords(n,w))bindings.insert_or_assign(w,*textures[n]);}
inline void follow(const direct::EffectWords& e,u32 config,const std::array<direct::UnitWords,3>& units,const std::array<direct::StageWords,6>& stages,unsigned fogStage,u32 fogColor){
    if(keptBehind)return;
    auto& x=state.effect;
    x.zBuffer=e[0]!=0;x.cullMode=e[1];x.zScale=e[2];x.zOffset=e[3];x.alphaTest=e[4];x.stencilMode=e[5];x.stencilOp=e[6];x.depthTest=e[7];
    x.blendClr=e[9];x.alphaBlend=e[10];x.logicOp=e[11];x.fragOpMode=e[12];x.fragOpShadow=e[13];x.earlyDepth=e[14]!=0;x.earlyDepthFunc=e[16];x.earlyDepthRef=e[17];
    depthFn=GPU_TESTFUNC(e[7]>>4&7);writeMask=e[7]>>8;
    blendState={e[10]&255,e[10]>>8&255,e[10]>>16&15,e[10]>>20&15,e[10]>>24&15,e[10]>>28};
    for(unsigned n=0;n<3;++n)textures[n]=config>>n&1?&bindings.at(units[n]):nullptr;
    state.texConfig=config&~(1u<<16);
    for(unsigned n=0;n<6;++n){
        const auto& w=stages[n];auto& s=env[n];
        s.srcRgb=u16(w[0]);s.srcAlpha=u16(w[0]>>16);s.rgbOp=w[1]&0xfff;s.alphaOp=w[1]>>12;s.rgb=GPU_COMBINEFUNC(w[2]&0xffff);s.alpha=GPU_COMBINEFUNC(w[2]>>16);
        s.color=n==fogStage?fogColor:w[3];s.rgbScale=w[4]&0xffff;s.alphaScale=w[4]>>16;
    }
}
inline void markRowDirty(unsigned at){state.rowDirty[at]=true;}
// The fast world program's bools and i0 (renderer.cpp's citro helpers).
inline std::uint16_t bools(){return std::uint16_t(state.bools&dusk::pica::fast_world::mask);}
inline void setBools(std::uint16_t bits){state.bools=std::uint16_t((state.bools&~dusk::pica::fast_world::mask)|bits);}
inline u32 boolWord(){return 0x7fff0000u|state.bools;}
inline void markBools(){state.boolDirty=true;}
inline void setLoop(u32 word){state.loop=word;}
inline u32 loopWord(){return state.loop;}
inline void markLoop(){state.loopDirty=true;}
inline void syncRow(unsigned at,const std::array<float,4>& x){uniforms[at]=x;}
inline bool othersPending(u32 f){
    u32 rest=f&~(flagActive|flagDrawUsed|flagBufInfo|flagEffect|flagTexAll|flagTexEnvAll);
    if((rest&flagFogLut)&&(state.texEnvBuf&7)==0)rest&=~flagFogLut;
    if(rest||state.boolDirty||state.loopDirty||state.fixedDirty)return true;
    for(const bool d:state.rowDirty)if(d)return true;
    return false;
}
// Citro3D's uniform form without the 64-row split: one run per dirty span.
inline void citroRows(direct::Span& s){
    for(unsigned i=0;i<96;){
        if(!state.rowDirty[i]){++i;continue;}
        unsigned j=i;while(j<96&&state.rowDirty[j])++j;
        direct::add(s,direct::reg::floatUniformConfig,0x80000000u|i);
        const unsigned count=4*(j-i);u32* w=s.words+s.offset;
        auto bits=[](float f){u32 b;std::memcpy(&b,&f,4);return b;};
        std::vector<u32> data;for(unsigned r=i;r<j;++r){const auto& x=uniforms[r];data.insert(data.end(),{bits(x[3]),bits(x[2]),bits(x[1]),bits(x[0])});}
        w[0]=data[0];w[1]=direct::header(direct::reg::floatUniformData,15,count-1,false);
        for(unsigned k=1;k<count;++k)w[1+k]=data[k];
        w[1+count]=0;s.offset+=count+2;
        for(unsigned r=i;r<j;++r)state.rowDirty[r]=false;
        i=j;
    }
}
// C3Di_UpdateContext for the modelled groups, in its order.
inline void updateContext(){
    auto s=span();direct::Statistics ignored;direct::Shadow fresh;
    auto& f=state.flags;
    if(f&flagFrameBuf){
        if(f&flagDrawUsed){f&=~flagDrawUsed;direct::add(s,0x111,1);direct::add(s,0x063,1);}
        direct::add(s,0x11c,1);
        const u32 all[4]{15,15,3,3};direct::add(s,0x112,all,4,15,true); // C3Di_FrameBufBind: every access on
    }
    if(f&flagScissor){const u32 v[3]{scissor[0],(scissor[2]<<16)|scissor[1],((scissor[4]-1)<<16)|(scissor[3]-1)};direct::add(s,0x065,v,3,15,true);}
    if(f&flagProgram)direct::add(s,0x2ba,selectedShader);
    if(f&flagAttrInfo){u32 h=attributes.count;for(unsigned i=0;i<attributes.count;++i)h=h*131+attributes.reg[i]*17+attributes.type[i]*5+attributes.size[i];direct::add(s,0x201,h);}
    if(f&flagBufInfo)direct::buffers(s,fresh,bufferLocation(),bufferTable(),bufferUsed(),ignored);
    if(f&flagEffect)direct::effect(s,fresh,direct::effectWords(state.effect),ignored);
    if(f&flagTexAll){
        u32 units=0;
        for(unsigned n=0;n<3;++n)if(textures[n]){units|=1u<<n;direct::UnitWords w;if((f&flagTex(n))&&unitWords(n,w))direct::unit(s,fresh,n,w,ignored);}
        state.texConfig=(state.texConfig&~7u)|units|(1u<<16);
        direct::status(s,fresh,state.texConfig,state.texShadow,ignored);
        state.texConfig&=~(1u<<16);
    }
    if(f&flagTexEnvBuf){direct::add(s,0x0e0,state.texEnvBuf,0x7);direct::add(s,0x0fd,state.texEnvBufColor);direct::add(s,0x0e1,state.fogColor);}
    bool fogPending=false;
    if(f&flagFogLut){
        if((state.texEnvBuf&7)!=0){if(fog){direct::add(s,0x0e6,0);direct::add(s,0x0e8,fog->data,128);}}
        else fogPending=true;
    }
    for(unsigned n=0;n<6;++n)if(f&flagTexEnv(n)){direct::StageWords w;stageWords(n,w);direct::stage(s,fresh,n,w,ignored);}
    if(f&flagLightEnv){direct::add(s,0x08f,0);direct::add(s,0x1c6,1);}
    citroRows(s);
    // C3D_UpdateUniforms: rows, i0, then the bools.
    if(state.loopDirty){direct::add(s,0x2b1,state.loop);state.loopDirty=false;}
    if(state.boolDirty){direct::add(s,0x2b0,boolWord());state.boolDirty=false;}
    // Fixed attributes: GPUREG_FIXEDATTRIB_INDEX then three data words (the
    // model packs each value as its float bits, not float24).
    for(unsigned i=0;i<12;++i)if(state.fixedDirty&(1u<<i)){
        u32 v[4];std::memcpy(v,state.fixed[i].data(),16);
        direct::add(s,0x232,i);direct::add(s,0x233,v,3,15,true);(void)v[3];
    }
    state.fixedDirty=0;
    f=(f&(flagActive|flagDrawUsed))|(fogPending?flagFogLut:0u);
    assert(!s.overflow);commit(s);
}
inline void flush(){updateContext();}
// The command reader: a register file, the uniform rows, words per group.
struct Reader {
    bool logs{}; // the global reader writes DUSK_DIRECT_LOG
    explicit Reader(bool writesLog=false):logs(writesLog){}
    std::array<u32,0x400> registers{};std::array<std::array<u32,4>,96> rows{};
    unsigned rowIndex{},fill{};std::array<u32,4> pending{};
    std::array<unsigned long long,9> groupWords{};unsigned long long draws{};
    std::array<unsigned long long,0x400> writes{}; // values written per register
    std::array<u32,0x400> written{};               // the bits those writes set
    std::array<bool,96> rowWritten{};
    unsigned long long textureClears{}; // the PICA's texture cache emptied (0x080, bit 16)
    std::vector<unsigned long long> hashes;
    static unsigned group(unsigned r){
        if(r==0x2b0||r==0x2b1||r==0x2c0||r==0x2c1)return 0;                         // uniforms
        if(r>=0x0c0&&r<=0x0fc&&r!=0x0e0&&r!=0x0e1&&r!=0x0e6&&!(r>=0x0e8&&r<=0x0ef))return 1; // TEV stages
        if(r>=0x080&&r<=0x09f)return 2;                                              // texture units
        if(r==0x040||r==0x04d||r==0x04e||r==0x061||r==0x062||r==0x06a||r==0x06d||(r>=0x100&&r<=0x107)||r==0x118||r==0x126||r==0x130)return 3; // fragment ops
        if(r==0x200||(r>=0x203&&r<=0x226))return 4;                                  // vertex buffers
        if(r==0x0e0||r==0x0e1||r==0x0e6||r==0x0e8||r==0x0fd)return 5;                // combiner buffer, fog
        if(r==0x227||r==0x228||r==0x229||r==0x22a||r==0x22f||r==0x231||r==0x245||r==0x253||r==0x25e||r==0x25f)return 6; // draw packet
        if(r==0x201||r==0x202||r==0x2ba)return 7;                                    // attributes, program
        return 8;
    }
    void apply(unsigned r,u32 v,unsigned mask){
        ++writes[r];if(r==0x080&&(mask&4)&&(v>>16&1))++textureClears;
        if(r==0x2c0){rowIndex=v&0xff;fill=0;return;}
        if(r==0x2c1){pending[fill++]=v;if(fill==4){if(rowIndex<96){rows[rowIndex]=pending;rowWritten[rowIndex]=true;}++rowIndex;fill=0;}return;}
        u32 bits=0;for(unsigned b=0;b<4;++b)if(mask>>b&1)bits|=0xffu<<(8*b);
        registers[r]=(registers[r]&~bits)|(v&bits);written[r]|=bits;
        if(r==0x22f){
            ++draws;unsigned long long h=1469598103934665603ull;
            auto mix=[&](u32 x){h=(h^x)*1099511628211ull;};
            // The access registers are not in the hash: accessEnough judges them.
            for(unsigned i=0;i<registers.size();++i)if(i!=0x2c0&&i!=0x2c1&&(i<0x110||i>0x115))mix(registers[i]);
            for(const auto& row:rows)for(const u32 x:row)mix(x);
            hashes.push_back(h);
        }
    }
    void read(const u32* w,u32 begin,u32 end){
        for(u32 i=begin;i+1<end;){
            const u32 header=w[i+1];const unsigned r=header&0x3ff,mask=(header>>16)&15,extra=(header>>20)&0x7ff;
            const bool incremental=header>>31;
            const unsigned words=2+extra+(extra&1);
            groupWords[group(r)]+=words;
            apply(r,w[i],mask);
            for(unsigned k=0;k<extra;++k)apply(incremental?r+1+k:r,w[i+2+k],mask);
            i+=words;
        }
    }
    ~Reader(){
        const char* path=std::getenv("DUSK_DIRECT_LOG");if(!logs||!path)return;
        if(auto* out=std::fopen(path,"w")){
            if(accessAsked)std::fprintf(out,"access color-unread %llu color-off %llu depth-kept %llu depth-off %llu could-color-unread %llu could-color-off %llu could-depth-kept %llu could-depth-off %llu cache-emptied %llu\n",
                accessDraws[0],accessDraws[1],accessDraws[2],accessDraws[3],accessChances[0],accessChances[1],accessChances[2],accessChances[3],textureClears);
            std::fprintf(out,"draws %llu\nwords uniforms %llu stages %llu textures %llu fragment %llu buffers %llu combiner %llu draw %llu program %llu other %llu\n",
                draws,groupWords[0],groupWords[1],groupWords[2],groupWords[3],groupWords[4],groupWords[5],groupWords[6],groupWords[7],groupWords[8]);
            for(const auto h:hashes)std::fprintf(out,"%016llx\n",h);
            std::fclose(out);
        }
    }
};
inline Reader reader{true};
// The GPU guard reads a picture's words only after a stop, from Citro3D's
// state as the command arena began (runtime/c3d_snapshot.hpp): with the
// picture, or before any draw that found it full. `late` knows nothing but
// that state and the words sent since, and must agree with `reader` at every
// draw: the renderer never leaves Citro3D's context behind.
inline Reader late;
inline void observe(){
    reader.read(commandWords.data(),parsedOffset,commandOffset);late.read(commandWords.data(),parsedOffset,commandOffset);
    parsedOffset=commandOffset;
    if(commandOffset>commandWords.size()/2)commandOffset=parsedOffset=0;
}
// Another context holds the values from here on: its renderer is gone, or a
// test swapped two renderers' states. What was sent before says nothing of it.
inline void contextReplaced(){observe();reader.written.fill(0);reader.rowWritten.fill(false);}
inline void arenaStarts(){
    observe();
    const State kept=state;const u32 offset=commandOffset;
    state.flags|=~flagDrawUsed;state.rowDirty.fill(true);state.boolDirty=state.loopDirty=true;
    late.registers.fill(0x5eed5eed);for(auto& row:late.rows)row.fill(0x5eed5eed);
    updateContext();late.read(commandWords.data(),offset,commandOffset);
    state=kept;commandOffset=offset;
}
inline bool lateAgrees(){
    for(unsigned r=0;r<reader.registers.size();++r){
        if(!((reader.registers[r]^late.registers[r])&reader.written[r]))continue;
        // Triggers and what Citro3D keeps no copy of: the fog table's port
        // and fixed attributes. A unit that is off keeps its last image.
        // The access registers: Citro3D holds only what its bind turned on.
        if(r==0x063||(r>=0x110&&r<=0x115)||r==0x11c||r==0x0e6||r==0x0e8||(r>=0x232&&r<=0x235)||r==0x2c0||r==0x2c1)continue;
        if(keptBehind&&((r>=0x080&&r<=0x0e0)||(r>=0x0f0&&r<=0x0fc)||(r>=0x100&&r<=0x107)||r==0x040||r==0x04d||r==0x04e||r==0x061||r==0x06d))continue;
        const unsigned unit=(r>=0x081&&r<=0x085)||r==0x08e?0:r>=0x091&&r<=0x096?1:r>=0x099&&r<=0x09e?2:3;
        if(unit<3&&!(reader.registers[0x080]>>unit&1))continue;
        // Off as the arena began and on again with the image the PICA still
        // holds: nothing was sent since, and only the guard's report lacks it.
        if(unit<3&&late.registers[r]==0x5eed5eed)continue;
        std::fprintf(stderr,"late reader: register %03x is %08x, the draw ran with %08x\n",r,late.registers[r],reader.registers[r]);return false;
    }
    for(unsigned n=0;n<reader.rows.size();++n)if(reader.rowWritten[n]&&reader.rows[n]!=late.rows[n]){
        std::fprintf(stderr,"late reader: row %u differs\n",n);return false;
    }
    return true;
}
// Every access this draw's fragments need is on, worked out from the registers
// it runs with and not from the renderer's own rule. What is off, and what
// could be, is counted: a draw Citro3D sends keeps all of it on.
inline bool accessEnough(){
    const auto& r=reader.registers;
    const u32 blend=r[0x101],depth=r[0x107],mask=depth>>8&15;
    const auto usesPicture=[](u32 equation,u32 source,u32 destination){
        bool uses=equation==3||equation==4;           // MIN, MAX
        if(destination!=0)uses=true;                  // anything but ZERO
        for(const u32 factor:{4u,5u,8u,9u,14u})uses|=source==factor;
        return uses;
    };
    const bool wantsColor=mask!=0&&(mask!=15||usesPicture(blend&7,blend>>16&15,blend>>20&15)||usesPicture(blend>>8&7,blend>>24&15,blend>>28&15));
    const bool writesDepth=depth>>12&1,testsDepth=(depth&1)&&(depth>>4&7)!=1;
    const bool good=(!wantsColor||r[0x112]==15)&&(!mask||r[0x113]==15)&&(!(testsDepth||writesDepth)||r[0x114]==3)&&(!writesDepth||r[0x115]==3);
    accessDraws[0]+=r[0x112]==0;accessDraws[1]+=r[0x113]==0;accessDraws[2]+=r[0x115]==0;accessDraws[3]+=r[0x114]==0;
    accessChances[0]+=!wantsColor;accessChances[1]+=!mask;accessChances[2]+=!writesDepth;accessChances[3]+=!writesDepth&&!testsDepth;
    if(!good)std::fprintf(stderr,"access %x %x %x %x with mask %x blend %08x depth %08x\n",r[0x112],r[0x113],r[0x114],r[0x115],mask,blend,depth);
    return good;
}
// The PICA's texture cache keeps a line until it is emptied (0x080 bit 16):
// every address a unit reads must hold what was there when its line came in.
inline std::map<const void*,unsigned long long> lines;inline unsigned long long linesSince{};
inline bool texelsFresh(){
    const Books books;
    if(linesSince!=reader.textureClears){lines.clear();linesSince=reader.textureClears;}
    for(unsigned n=0;n<3;++n)if(textures[n]&&(reader.registers[0x080]>>n&1)){
        const auto now=writtenAt(textures[n]->data);const auto [line,first]=lines.emplace(textures[n]->data,now);
        if(!first&&line->second!=now){std::fprintf(stderr,"texture cache: unit %u reads an address written since its lines came in\n",n);return false;}
    }
    return true;
}
// C3D_DrawElements's packet after the update (and the direct path's).
inline void packet(const void* indices,unsigned count,GPU_Primitive_t mode=GPU_TRIANGLES){
    auto s=span();
    direct::drawPacket(s,address(indices)|0x80000000u,count,mode==GPU_TRIANGLE_STRIP);
    assert(!s.overflow);commit(s);state.flags|=flagDrawUsed;observe();
    assert(reader.registers[0x08f]==0&&reader.registers[0x1c6]==1); // no draw runs with the lighting unit on
    assert(lateAgrees());
    assert(!directCommands||accessEnough());
    assert(texelsFresh());
    if(reader.draws%3==0)arenaStarts();
}
inline void issue(unsigned count,const void* indices,GPU_Primitive_t mode=GPU_TRIANGLES){
    recordDraw(mode,int(count),C3D_UNSIGNED_SHORT,indices);
    packet(indices,count,mode);
}
}
