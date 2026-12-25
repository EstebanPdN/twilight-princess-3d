// Host test of the native build's GPU guard (runtime/gpu_canary_ctru.cpp with
// DUSK_PICA_GAME_DRAW), built by Tools/3ds/test_gpu_canary_late.py. That guard
// reads a picture's command words only when something asks for them and must
// then know what it knew when it read them draw by draw.
//
// Random pictures go through the real Citro3D 1.7.1 and libctru sources: the
// setters, C3Di_UpdateContext, C3D_DrawElements, C3Di_SplitFrame and
// shaderProgramConfigure. A reader of the test's own (gpu_canary_reference.hpp,
// the parse of Alpha 6) keeps the registers, uniform rows and signature of
// every draw from the words themselves, as they are sent. Compared with it,
// for the guard reading late, reading every draw as it is sent (the control of
// the A/B "guardparse") and changing between both:
//   - a stop in any list sent since the arena started, each in a process of
//     its own: the draws and signatures it names (SIGS), and the registers and
//     rows every draw had, replayed from the record as
//     Tools/3ds/gpu_hang_report.py does (PREG, PUNI, PLST, PICT);
//   - what a dump gets, between two pictures and inside one;
//   - what the stereo copy of a draw is made from;
//   - the signatures of a traced picture;
//   - three starts: a draw that stops while it runs alone is learned by its
//     signature, and the start after it leaves out that kind of draw and
//     nothing else.
// Pictures have reclaims of the arena, changes left waiting between two
// pictures, texture objects reused for other images, draws the SDK refuses and
// more lists than the guard's table holds.
//
// Files named after the number of sessions are gpu-hang-NN.bin records of a
// console: the draws of their last list are named from the recorded words.
#include <cstdint>
const void* testPointer(std::uint32_t address);
#define DUSK_GUARD_POINTER(address) testPointer(address)
#include DUSK_GUARD_SOURCE
#include "gpu_canary_reference.hpp"
#include <cstdarg>
#include <fstream>
#include <iterator>
#include <random>
#include <sstream>
#include <string>
#include <vector>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern "C" {
// The members of Citro3D's own C3D_Context, in order (gpu_canary_late_sdk.c):
// c3d_context.hpp describes the same structure.
extern const std::size_t sdkContextLayout[];
extern const unsigned sdkContextLayoutCount;
bool C3Di_SplitFrame(u32** list,u32* words);
}

namespace {
int failures=0;
#define CHECK(condition) do{if(!(condition)){if(++failures<=8)std::printf("FAIL %s:%d %s (%s)\n",__FILE__,__LINE__,#condition,context.c_str());}}while(0)
std::string context;
// Shared by every process of the test.
struct Totals {
    unsigned pictures,draws,lists,reclaims,stops,silentDraws,newKinds,dumps,insideDumps,copies,traces,refused,sideBySide,fullTables,learned,leftOut;
    unsigned records,recordLists,recordDraws,recordNamed,recordKinds;
    unsigned signatureCount;u32 signatures[1u<<16],stopped; // the starts of `learned`
};
Totals* totals=nullptr;

// ---- Stand-ins for the console ---------------------------------------------
u32* arena=nullptr;u32 arenaWords=0;
std::string report;
struct Restart {};
bool secondEye3d=false;
unsigned long long picture=0;
// The queue wait of a draw that runs alone.
void (*onCanary)()=nullptr;
void submitOpenList();
std::string sdPath(const char* path){return std::string("sdmc:")+path;}
std::string readFile(const std::string& path){std::ifstream in(path,std::ios::binary);std::stringstream s;s<<in.rdbuf();return s.str();}
}
const void* testPointer(std::uint32_t address){
    return reinterpret_cast<const void*>((reinterpret_cast<std::uintptr_t>(arena)&~std::uintptr_t(0xffffffffu))|address);
}
struct OSThread {int unused;};
namespace {OSThread owner{};}
extern "C" {
OSThread* OSGetCurrentThread(){return &owner;}
void OSReport(const char* format,...){
    static char text[4096];va_list args;va_start(args,format);std::vsnprintf(text,sizeof(text),format,args);va_end(args);
    // The console cuts a line at 255 characters (the hang record goes to the
    // card in full).
    if(std::strncmp(text,"Native GPU hang",15))CHECK(std::strlen(text)<255);
    report+=text;
}
unsigned duskGxJobRingCopy(u32*,unsigned,u32* total){if(total)*total=0;return 0;}
u64 svcGetSystemTick(void){return 0;}
void svcSleepThread(s64){}
void svcBreak(UserBreakType){std::printf("FAIL libctru panicked: no room for a command (%s)\n",context.c_str());std::fflush(stdout);std::_Exit(3);}
Result svcInvalidateProcessDataCache(Handle,u32,u32){return 0;}
Result svcQueryMemory(MemInfo*,PageInfo*,u32){return -1;}
void LightLock_Lock(LightLock* l){*l=0;}
int LightLock_TryLock(LightLock* l){if(*l==0)return 1;*l=0;return 0;}
void LightLock_Unlock(LightLock* l){*l=1;}
// Images, targets and buffers are addresses nobody reads: physical ones.
u32 osConvertVirtToPhys(const void* address){return u32(reinterpret_cast<std::uintptr_t>(address));}
// The command arena (C3D_Init), inside one 4 GiB block: GSP words hold 32 bits.
void* linearAlloc(size_t bytes){
    for(;;){
        void* p=mmap(nullptr,bytes,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANON,-1,0);
        if(p==MAP_FAILED)std::abort();
        const auto low=reinterpret_cast<std::uintptr_t>(p);
        if(low>>32==(low+bytes-1)>>32)return p;
    }
}
void linearFree(void*){}
void* vramAlloc(size_t){std::abort();}
void vramFree(void*){std::abort();}
void aptHook(aptHookCookie*,aptHookFn,void*){}
void aptUnhook(aptHookCookie*){}
void C3Di_RenderQueueInit(void){}
void C3Di_RenderQueueExit(void){}
void C3Di_RenderQueueWaitDone(void){}
void C3Di_RenderQueueEnableVBlank(void){}
void C3Di_RenderQueueDisableVBlank(void){}
void C3D_SyncTextureCopy(u32*,u32,u32*,u32,u32,u32){std::abort();}
Result GX_MemoryFill(u32*,u32,u32*,u16,u32*,u32,u32*,u16){std::abort();}
Result GX_DisplayTransfer(u32*,u32,u32*,u32,u32){std::abort();}
Result GSPGPU_FlushDataCache(const void*,u32){std::abort();}
u8* gfxGetFramebuffer(gfxScreen_t,gfx3dSide_t,u16*,u16*){std::abort();}
}
namespace dusk::native {
[[noreturn]] void restartAfterGpuHang(const char*,bool){throw Restart{};}
[[noreturn]] void transferTestStop(const std::uint32_t*){throw Restart{};}
std::uint64_t gxProfileTick(){return 0;}
OSThread* platformGpuOwner(){return &owner;}
bool platformGpuFailurePending(){return false;}
GpuCompletion platformQueryGpu(){return GpuCompletion::notReady;}
GpuCompletion platformCompleteGpuFor(GpuCompleteReason reason,std::uint64_t){
    submitOpenList();
    if(reason==GpuCompleteReason::canary&&canary.active&&onCanary)onCanary();
    return GpuCompletion::complete;
}
void flushNativeLog(){}
void kickNativeSdWriter(){}
bool durableReplace(const char* path,const void* data,std::size_t bytes){
    std::ofstream out(sdPath(path),std::ios::binary|std::ios::trunc);if(bytes)out.write(static_cast<const char*>(data),std::streamsize(bytes));return bool(out);}
bool durableAppend(const char* path,const void* data,std::size_t bytes){
    std::ofstream out(sdPath(path),std::ios::binary|std::ios::app);out.write(static_cast<const char*>(data),std::streamsize(bytes));return bool(out);}
bool durableReplaceText(const char* path,const char* text){return durableReplace(path,text,std::strlen(text));}
bool durableAppendText(const char* path,const char* text){return durableAppend(path,text,std::strlen(text));}
bool durableReadText(const char* path,char* out,std::size_t capacity){
    const auto text=readFile(sdPath(path));if(text.empty())return false;
    const auto n=std::min(text.size(),capacity-1);std::memcpy(out,text.data(),n);out[n]=0;return true;}
bool durableSlotOpen(DurableSlot& slot,const char* path,std::uint32_t bytes){slot={std::strstr(path,"journal")?1u:2u,bytes,true};return true;}
bool durableSlotWrite(DurableSlot& slot,const char* text){return slot.open&&durableReplaceText(slot.handle==1?journalPath:sessionPath,text);}
namespace stereo {
void checkRightEye();
bool frameActive(){return secondEye3d;}
bool secondEyeNow(){if(secondEye3d)checkRightEye();return secondEye3d;}
Eye eye(){return {.05f,700.f};}
Eye drawnEye(){return eye();}
bool clipSpace(float&,float&){return false;}
void count(Copy){}
void noteFlat(Copy,unsigned,int,float,float,float,float){}
std::uint64_t pictureNumber(){return picture;}
}
// No halfway picture in these sessions (runtime/frame_replay.hpp).
namespace presentation {
void cancelReplay(){}
void rememberUniforms(std::uint32_t*,const std::uint32_t*,unsigned){}
}
}

namespace {
// ---- What every draw ran with, from the words themselves -------------------
struct Truth {
    std::array<u32,registerCount> registers;
    std::array<std::array<u32,4>,96> uniforms;
    std::array<std::uint8_t,96> stored;
    u32 program,signature;const shaderProgram_s* bound;
};
struct List {const u32* words{};u32 count{},read{};std::vector<Truth> draws;};
std::vector<List> lists; // since the arena last started; the open one is last
std::vector<u32> pictureSignatures; // the right eye's draws of this picture
unsigned pictureDraws=0;
const shaderProgram_s* drawnWith=nullptr; // a bind reaches the PICA with a draw
Truth truthNow(){
    return {reference::shadow,reference::uniforms,reference::uniformWordsStored,reference::programHash,reference::signature(true),drawnWith};
}
void checkLeftCopy(const Truth& left,const Truth& right);
// A draw of the open list: in a stereo picture every second one is a copy.
void drawn(){
    drawnWith=c3d::context().program;
    auto& open=lists.back();open.draws.push_back(truthNow());
    if(secondEye3d&&(pictureDraws&1))checkLeftCopy(open.draws.back(),open.draws[open.draws.size()-2]);
    else pictureSignatures.push_back(open.draws.back().signature);
    ++pictureDraws;
}
template<class Draw> void readWords(const u32* words,u32 from,u32 end,Draw draw){
    for(u32 i=from;i+1<end;){
        const u32 reg=words[i+1]&0xffff,extra=(words[i+1]>>20)&0xff;
        i+=2+extra;i+=i&1;
        if(reg!=0x22e&&reg!=0x22f)continue;
        reference::parse(words,from,i);from=i;draw();
    }
    if(from<end)reference::parse(words,from,end);
}
// The open list up to the last word written, or up to `end`.
void follow(u32 end=~0u){
    u32* words{};u32 size{},offset{};GPUCMD_GetBuffer(&words,&size,&offset);
    auto& open=lists.back();
    if(!words)return;
    CHECK(words==open.words);
    end=std::min(end,offset);
    if(open.read<end)readWords(words,open.read,end,drawn);
    open.read=std::max(open.read,end);
}
unsigned drawsSinceStart(){unsigned n=0;for(const auto& l:lists)n+=unsigned(l.draws.size());return n;}

// ---- Programs, images and targets ------------------------------------------
struct Program {
    std::vector<DVLE_constEntry_s> constants;DVLE_s entry{};shaderProgram_s program{};
    bool declares(unsigned row)const{
        for(const auto& c:constants)if(c.type==DVLE_CONST_FLOAT24&&(c.id&0xff)==row)return true;
        return false;
    }
};
struct Blob {std::vector<u32> code,descriptors;DVLP_s dvlp{};};
std::array<Blob,3> blobs;std::array<Program,6> programs;
std::array<C3D_Tex,12> images;std::array<C3D_FrameBuf,3> targets;
C3D_FogLut fogTable;
void* address(u32 physical){return reinterpret_cast<void*>(std::uintptr_t(physical));}

struct Scene {
    std::mt19937 values,splits;
    unsigned changes=0; // setters since the last draw
    explicit Scene(unsigned seed):values(seed*2654435761u+1),splits(seed*2246822519u+7){}
    u32 r(u32 n){return u32(values()%n);}
    u32 any(){return u32(values());}
    void image(unsigned n){
        auto& t=images[n];const u32 pixels[]={8,16,32,64,128,256};
        t.fmt=GPU_TEXCOLOR(r(14));t.size=64<<r(8);t.width=u16(pixels[r(6)]);t.height=u16(pixels[r(6)]);
        t.param=(any()&0x00ffff06u)|GPU_TEXTURE_MODE(n?GPU_TEX_2D:GPU_TEX_SHADOW_2D);
        t.border=any();t.lodParam=any();t.data=address(0x20000000u+(r(1u<<20)<<7));
    }
    void assets(){
        for(auto& b:blobs){
            b.code.resize(b.code.empty()&&&b==&blobs[2]?600:20+r(400));for(auto& w:b.code)w=any();
            b.descriptors.resize(1+r(120));for(auto& w:b.descriptors)w=any();
            b.dvlp={u32(b.code.size()),b.code.data(),u32(b.descriptors.size()),b.descriptors.data()};
        }
        for(unsigned n=0;n<programs.size();++n){
            auto& p=programs[n];auto& e=p.entry;
            for(unsigned c=r(4);c--;)p.constants.push_back({DVLE_CONST_FLOAT24,u16(r(96)),{any()&0xffffff,any()&0xffffff,any()&0xffffff,any()&0xffffff}});
            if(r(2))p.constants.push_back({DVLE_CONST_BOOL,u16(r(15)),{r(2),0,0,0}});
            if(r(2))p.constants.push_back({DVLE_CONST_u8,u16(r(4)),{any(),0,0,0}});
            e.type=VERTEX_SHDR;e.dvlp=&blobs[n<3?0:n<5?1:2].dvlp;e.mainOffset=r(200);
            e.constTableSize=u32(p.constants.size());e.constTableData=p.constants.data();
            e.outmapMask=u8(any());e.outmapData[0]=1+r(7);for(unsigned k=1;k<8;++k)e.outmapData[k]=any();
            e.outmapMode=r(2);e.outmapClock=any();
            CHECK(!shaderProgramInit(&p.program)&&!shaderProgramSetVsh(&p.program,&e));
        }
        for(unsigned n=0;n<images.size();++n)image(n);
        for(auto& f:targets){
            C3D_FrameBufAttrib(&f,240,r(2)?400:800,r(2));
            C3D_FrameBufColor(&f,address(0x18000000u+(r(4096)<<8)),GPU_COLORBUF(r(5)));
            C3D_FrameBufDepth(&f,r(4)?address(0x18300000u+(r(4096)<<8)):nullptr,GPU_RB_DEPTH24_STENCIL8);
        }
        for(auto& w:fogTable.data)w=any();
    }
    void environment(C3D_TexEnv* e){
        C3D_TexEnvInit(e);
        C3D_TexEnvSrc(e,C3D_RGB,GPU_TEVSRC(r(16)),GPU_TEVSRC(r(16)),GPU_TEVSRC(r(16)));
        C3D_TexEnvSrc(e,C3D_Alpha,GPU_TEVSRC(r(16)),GPU_TEVSRC(r(16)),GPU_TEVSRC(r(16)));
        C3D_TexEnvFunc(e,C3D_Both,GPU_COMBINEFUNC(r(8)));C3D_TexEnvColor(e,any());C3D_TexEnvScale(e,C3D_RGB,GPU_TEVSCALE(r(3)));
    }
    void attributes(){
        auto* a=C3D_GetAttrInfo();AttrInfo_Init(a);
        for(unsigned n=1+r(8);n--;)AttrInfo_AddLoader(a,int(r(8)),GPU_FORMATS(r(4)),int(1+r(4)));
        if(!r(4))AttrInfo_AddFixed(a,int(r(8)));
    }
    void buffers(){
        auto* b=C3D_GetBufInfo();BufInfo_Init(b);
        for(unsigned n=1+r(3);n--;)BufInfo_Add(b,address(0x18000000u+(r(1u<<24)<<2)),4+4*r(16),int(1+r(8)),r(2)?0xc6543210u:any());
    }
    // The first of four rows no program has a constant in: the projection.
    int projection(){
        for(;;){
            const unsigned row=r(90);bool constant=false;
            for(const auto& p:programs)for(unsigned n=0;n<4;++n)constant|=p.declares(row+n);
            if(!constant)return int(row);
        }
    }
    // One change, through the setters the renderer uses.
    void change(){
        ++changes;
        switch(r(20)){
        case 0:C3D_BindProgram(&programs[r(unsigned(programs.size()))].program);break;
        case 1:case 2:case 3:{
            // Never the constants of the program that is bound.
            const Program* bound=nullptr;for(const auto& p:programs)if(&p.program==c3d::context().program)bound=&p;
            unsigned rows=1+r(12);const unsigned first=r(97-rows);
            for(unsigned n=0;n<rows;++n)if(bound->declares(first+n))rows=n;
            if(!rows)break;
            auto* row=C3D_FVUnifWritePtr(GPU_VERTEX_SHADER,int(first),int(rows));
            for(unsigned n=0;n<rows;++n)for(auto& c:row[n].c)c=r(6)?float(int(any()))/65536.f:0.f;
            break;}
        case 4:case 5:{const unsigned unit=r(3);const unsigned n=unit?1+r(unsigned(images.size())-1):r(unsigned(images.size()));
            // A unit no stage reads is turned off (native/renderer.cpp citro::unbind).
            if(!r(4)){c3d::context().tex[unit]=nullptr;c3d::context().flags|=c3d::flagTex(unit);break;}
            C3D_TexBind(int(unit),&images[n]);
            // The object holds another image: every unit that has it is bound
            // again (native/renderer.cpp compares the words of the object).
            if(!r(3)){image(n);for(int k=0;k<3;++k)if(c3d::context().tex[k]==&images[n])C3D_TexBind(k,&images[n]);}
            break;}
        case 6:case 7:{C3D_TexEnv e;environment(&e);C3D_SetTexEnv(int(r(6)),&e);break;}
        case 8:environment(C3D_GetTexEnv(int(r(6))));break;
        case 9:C3D_TexEnvBufUpdate(r(2)?C3D_RGB:C3D_Alpha,int(r(16)));C3D_TexEnvBufColor(any());break;
        case 10:C3D_FogGasMode(r(2)?GPU_FOG:GPU_NO_FOG,GPU_PLAIN_DENSITY,r(2));C3D_FogColor(any());C3D_FogLutBind(r(3)?&fogTable:nullptr);break;
        case 11:C3D_DepthTest(r(2),GPU_TESTFUNC(r(8)),GPU_WRITEMASK(r(32)));C3D_AlphaTest(r(2),GPU_TESTFUNC(r(8)),int(r(256)));break;
        case 12:if(r(4))C3D_AlphaBlend(GPU_BLENDEQUATION(r(5)),GPU_BLENDEQUATION(r(5)),GPU_BLENDFACTOR(r(15)),GPU_BLENDFACTOR(r(15)),GPU_BLENDFACTOR(r(15)),GPU_BLENDFACTOR(r(15)));
            else C3D_ColorLogicOp(GPU_LOGICOP(r(16)));
            C3D_BlendingColor(any());break;
        case 13:C3D_CullFace(GPU_CULLMODE(r(3)));C3D_DepthMap(r(2),-float(r(100))/50.f,float(r(100))/100.f);
            C3D_StencilTest(r(2),GPU_TESTFUNC(r(8)),int(r(256)),int(r(256)),int(r(256)));C3D_StencilOp(GPU_STENCILOP(r(8)),GPU_STENCILOP(r(8)),GPU_STENCILOP(r(8)));
            C3D_EarlyDepthTest(r(2),GPU_EARLYDEPTHFUNC(r(4)),r(1u<<24));C3D_FragOpMode(r(4)?GPU_FRAGOPMODE_GL:GPU_FRAGOPMODE_SHADOW);C3D_FragOpShadow(float(r(9)),float(r(9)));break;
        case 14:C3D_SetViewport(r(80),r(100),16+8*r(20),16+8*r(20));break;
        case 15:C3D_SetScissor(r(2)?GPU_SCISSOR_NORMAL:GPU_SCISSOR_DISABLE,r(100),r(100),120+r(100),200+r(200));break;
        case 16:C3D_SetFrameBuf(&targets[r(3)]);C3D_SetViewport(0,0,240,400);break;
        case 17:attributes();break;
        case 18:buffers();break;
        case 19:C3D_BoolUnifSet(GPU_VERTEX_SHADER,int(0x68+r(15)),r(2));C3D_IVUnifSet(GPU_VERTEX_SHADER,int(0x60+r(4)),int(r(256)),int(r(256)),int(r(256)),0);
            if(!r(3))C3D_FixedAttribSet(int(r(12)),1.f,2.f,3.f,4.f);
            if(!r(3))c3d::context().flags|=c3d::flagLightEnv;
            if(!r(3))C3D_TexShadowParams(r(2),float(r(100))/100.f);break;
        }
    }
};

// ---- Comparison ------------------------------------------------------------
// Registers whose last value says nothing about a draw or that Citro3D keeps
// no copy of (c3d_snapshot.hpp): the upload ports, the fixed attributes, the
// fog table, flushes, the end of a list and what a draw writes after itself.
constexpr bool compared(unsigned reg){
    if(reg>=0x2bf&&reg<=0x2dd)return false;
    if(reg>=0x232&&reg<=0x235)return false;
    return reg!=0x10&&reg!=0x63&&reg!=0x110&&reg!=0x111&&reg!=0xe6&&reg!=0xe8&&reg!=0x231;
}
// A texture unit that is off keeps the registers of its last image. Nothing
// reads them, and a signature has a fixed value in their place.
bool ofUnitOff(unsigned reg,u32 units){
    struct Unit {unsigned first,last,type;};
    static constexpr Unit all[]{{0x081,0x085,0x08e},{0x091,0x095,0x096},{0x099,0x09d,0x09e}};
    for(unsigned n=0;n<3;++n)if((reg>=all[n].first&&reg<=all[n].last)||reg==all[n].type)return !(units>>n&1);
    return false;
}
template<class Registers,class Rows>
void compare(const Truth& truth,const Registers& registers,const Rows& rows,const char* what){
    for(unsigned n=0;n<registerCount;++n)if(compared(n)&&!ofUnitOff(n,truth.registers[textureConfigReg])&&registers[n]!=truth.registers[n]){
        if(++failures<=8)std::printf("FAIL %s: register %03x is %08x, the draw ran with %08x (%s)\n",what,n,registers[n],truth.registers[n],context.c_str());
    }
    const Program* bound=nullptr;for(const auto& p:programs)if(&p.program==truth.bound)bound=&p;
    for(unsigned n=0;n<96;++n){
        // Three words: a program's constant, which stays on the PICA after a
        // program without it is bound. That program does not read it.
        if(truth.stored[n]==3&&!(bound&&bound->declares(n)))continue;
        if(!std::equal(truth.uniforms[n].begin(),truth.uniforms[n].begin()+(truth.stored[n]==3?3:4),std::begin(rows[n]))){
            if(++failures<=8)std::printf("FAIL %s: row %u differs (%u words stored, %s)\n",what,n,truth.stored[n],context.c_str());
        }
    }
}
// The left eye's copy ran with its own viewport, scissor and projection row and
// with everything else as the right eye's draw had it.
void checkLeftCopy(const Truth& left,const Truth& right){
    Truth wanted=right;
    stereo::leftScissor(right.registers.data()+scissorModeReg,wanted.registers.data()+scissorModeReg);
    wanted.registers[viewportXyReg]=stereo::leftViewport(right.registers[viewportXyReg]);
    const int row=gxStereoProjectionRow();
    if(row>=0){
        const auto y=stereo::rowFromWords(right.uniforms[std::size_t(row)+1].data()),w=stereo::rowFromWords(right.uniforms[std::size_t(row)+3].data());
        if(stereo::perspective(w)){
            stereo::rowToWords(stereo::leftRow(y,w,stereo::eye().separation,stereo::eye().convergence),wanted.uniforms[std::size_t(row)+1].data());
            wanted.stored[std::size_t(row)+1]=4;
        }
    }
    compare(wanted,left.registers,left.uniforms,"left copy");
}
// After the copy the right eye's values are back: only the draw packet's own
// registers may differ from those at the draw.
void checkRestored(const Truth& right){
    auto now=reference::shadow;
    for(const unsigned reg:{0x227u,0x228u,0x229u,0x22au,0x22eu,0x22fu,0x245u,0x253u,0x25eu,0x25fu})now[reg]=right.registers[reg];
    compare(right,now,reference::uniforms,"after the left copy");
}
std::string chunkOf(const std::string& record,const char* tag){
    for(std::size_t at=0;at+8<=record.size();){
        u32 bytes;std::memcpy(&bytes,record.data()+at+4,4);
        if(!record.compare(at,4,tag))return record.substr(at+8,bytes);
        at+=8+bytes;
    }
    return {};
}
template<class T> std::vector<T> as(const std::string& bytes){std::vector<T> out(bytes.size()/sizeof(T));std::memcpy(static_cast<void*>(out.data()),bytes.data(),out.size()*sizeof(T));return out;}
using Row=std::array<u32,4>;

// What SIGS holds when list `silent` stops: its draws in order, and whether a
// list before it drew the same kind.
std::vector<u32> namesOf(unsigned silent,unsigned& newKinds){
    std::vector<u32> known,names{u32(lists[silent].draws.size())};newKinds=0;
    for(unsigned n=0;n<silent;++n)for(const auto& d:lists[n].draws)known.push_back(d.signature);
    std::sort(known.begin(),known.end());
    for(const auto& d:lists[silent].draws){
        const bool seen=std::binary_search(known.begin(),known.end(),d.signature);newKinds+=!seen;
        if(names.size()<1+5*600u)for(const u32 v:{d.signature,d.registers[0x201],d.program,d.registers[0x228],u32(seen)})names.push_back(v);
    }
    return names;
}
// The words the guard has read of the open list (late: all of them).
void followGuard(bool late){if(late)follow();else if(parsedBuffer==lists.back().words)follow(parsedOffset);}
// Child process: the PICA stops in list `silent` of those sent.
void stopIn(unsigned silent){
    const bool late=!reading;followGuard(late);
    const auto state=truthNow();
    const auto& list=lists[silent];
    const u32 entry[8]{0x01000101,u32(reinterpret_cast<std::uintptr_t>(list.words)),list.count*4,0,0,0,0,1};
    bool restarted=false;
    try{gpuHang(entry,0,1,6000);}catch(const Restart&){restarted=true;}
    CHECK(restarted);
    const auto record=readFile("sdmc:/3ds/zeldatp/gpu-hang-01.bin");
    CHECK(readFile("sdmc:/3ds/zeldatp/gpu-skip.txt").find("hang 1 unattributed-list")!=std::string::npos);
    if(drawsSinceStart()){
        const auto registers=as<u32>(chunkOf(record,"REGS"));const auto rows=as<Row>(chunkOf(record,"UNIF"));
        CHECK(registers.size()==registerCount&&rows.size()==96);
        if(registers.size()==registerCount&&rows.size()==96)compare(state,registers,rows,"REGS");
    }
    const auto named=as<u32>(chunkOf(record,"SIGS")),table=as<u32>(chunkOf(record,"PLST"));
    // Past the guard's table of lists a record has no span: the list alone.
    if(silent>=spanLists.size()){CHECK(named.empty()&&table.empty()&&!chunkOf(record,"CMDS").empty());return;}
    // The draws the record names, in order.
    unsigned newKinds=0;
    CHECK(named==namesOf(silent,newKinds));
    CHECK(readFile("sdmc:/3ds/zeldatp/gpu-hangs.txt").find("Hang 1: "+std::to_string(list.draws.size())+" draws in the silent list")!=std::string::npos);
    // The computer replays the same record to every draw's registers and rows.
    CHECK(table.size()==2+2*(silent+1)&&table[0]==silent+1);
    const auto words=as<u32>(chunkOf(record,"PICT"));
    const auto first=as<u32>(chunkOf(record,"PREG"));const auto firstRows=as<Row>(chunkOf(record,"PUNI"));
    CHECK(first.size()==registerCount&&firstRows.size()==96&&!words.empty());
    if(failures)return;
    std::copy(first.begin(),first.end(),reference::shadow.begin());std::copy(firstRows.begin(),firstRows.end(),reference::uniforms.begin());
    reference::programHash=table[1];
    for(unsigned n=0;n<=silent;++n){
        unsigned draw=0;
        CHECK(table[2+2*n]==u32(reinterpret_cast<std::uintptr_t>(lists[n].words))&&table[3+2*n]==lists[n].count*4);
        readWords(words.data()+(table[2+2*n]-table[2])/4,0,table[3+2*n]/4,[&]{
            const auto& truth=lists[n].draws.at(draw++);
            CHECK(reference::signature(true)==truth.signature&&reference::programHash==truth.program);
            compare(truth,reference::shadow,reference::uniforms,"replayed record");
        });
        CHECK(draw==lists[n].draws.size());
    }
    totals->silentDraws+=unsigned(list.draws.size());totals->newKinds+=newKinds;
}
int inChild(const std::string& name,void (*run)(void*),void* argument){
    std::fflush(stdout);
    const pid_t child=fork();
    if(!child){
        mkdir(name.c_str(),0755);
        if(chdir(name.c_str()))std::_Exit(2);
        for(const char* folder:{"sdmc:","sdmc:/3ds","sdmc:/3ds/zeldatp"})mkdir(folder,0755);
        failures=0;run(argument);std::fflush(stdout);std::_Exit(failures?1:0);
    }
    int status=0;waitpid(child,&status,0);
    return WIFEXITED(status)?WEXITSTATUS(status):-1;
}
void removeTree(const std::string& name){
    for(const char* file:{"gpu-skip.txt","gpu-skip-old.txt","gpu-hangs.txt","gpu-hang-01.bin","gpu-hang-02.bin","gpu-session.txt","gpu-journal.txt","gpu-resume.txt","gpu-verified.bin","gpu-canary-on.txt"})
        unlink((name+"/sdmc:/3ds/zeldatp/"+file).c_str());
    for(const char* folder:{"/sdmc:/3ds/zeldatp","/sdmc:/3ds","/sdmc:",""})rmdir((name+folder).c_str());
}

// ---- Pictures, sent as gpu_sync_ctru.cpp and renderqueue.c send them --------
void openList(const u32* words){lists.emplace_back();lists.back().words=words;}
void submitOpenList(){
    follow();
    u32* words{};u32 count{};
    if(!C3Di_SplitFrame(&words,&count))return; // C3D_FrameSplit
    auto& open=lists.back();CHECK(words==open.words);
    readWords(words,open.read,count,drawn);open.read=open.count=count;
    gpuCanaryListSubmitted(words,count*4);++totals->lists;
    u32* next{};GPUCMD_GetBuffer(&next,nullptr,nullptr);openList(next);
}
void startArena(bool newPicture){
    auto& c=c3d::context();
    GPUCMD_SetBuffer(c.cmdBuf,u32(c.cmdBufSize),0);lists.clear();openList(c.cmdBuf);
    gpuCanaryArenaStarts(newPicture);
}
Scene* scene=nullptr;unsigned drawsAList=0,drawsInList=0;
}
namespace dusk::native {
bool platformPrepareGpuDraw(){
    u32 size{},offset{};GPUCMD_GetBuffer(nullptr,&size,&offset);
    if(drawsAList?drawsInList>=drawsAList:scene->splits()%12==0){submitOpenList();drawsInList=0;GPUCMD_GetBuffer(nullptr,&size,&offset);}
    ++drawsInList;
    if(size-offset>=8192)return true;
    submitOpenList();startArena(false);++totals->reclaims;
    return true;
}
namespace stereo {
// The guard is about to copy the draw just sent: the values it takes from
// Citro3D are those the words set.
void checkRightEye(){
    follow();
    const auto& truth=lists.back().draws.back();
    CHECK(drawnViewport()==truth.registers[viewportXyReg]);
    for(unsigned n=0;n<3;++n)CHECK(drawnScissor(n)==truth.registers[scissorModeReg+n]);
    for(unsigned unit=0;unit<3;++unit)CHECK(drawnTexture(unit)==(truth.registers[textureConfigReg]>>unit&1?truth.registers[textureAddressRegs[unit]]:0));
    for(int row=0;row<96;++row)if(truth.stored[std::size_t(row)]==4)CHECK(drawnRow(row)&&std::equal(truth.uniforms[std::size_t(row)].begin(),truth.uniforms[std::size_t(row)].end(),drawnRowWords(row)));
    ++totals->copies;
}
}
}
namespace {
enum class Mode {late,everyDraw,both};
struct Session {
    unsigned seed;Mode mode;unsigned pictures;
    bool plain{}; // a start of `learned`: 2D, no stop, dump or trace of its own
};
int stopChild(unsigned silent){
    static unsigned number=0;
    const std::string name="stop-"+std::to_string(++number);
    unsigned argument=silent;
    const int code=inChild(name,[](void* a){stopIn(*static_cast<unsigned*>(a));},&argument);
    removeTree(name);++totals->stops;
    return code;
}
void checkDump(){
    follow();
    const std::uint32_t *registers{},*rows{};std::size_t registerWords{},rowWords{};
    gpuCanaryShadowState(registers,registerWords,rows,rowWords);
    CHECK(registerWords==registerCount&&rowWords==96*4);
    if(drawsSinceStart())compare(truthNow(),registers,reinterpret_cast<const Row*>(rows),"dump");
    ++totals->dumps;
}
void play(const Session& session){
    Scene s(session.seed);scene=&s;
    // Small arenas are reclaimed inside a picture; every ninth session sends
    // one draw a list and more lists than the guard remembers.
    const bool manyLists=session.seed%9==0;
    CHECK(C3D_Init(4*(manyLists?1u<<20:8192u+(4096u<<s.r(4)))));
    auto& c=c3d::context();arena=c.cmdBuf;arenaWords=u32(c.cmdBufSize);
    drawsAList=manyLists?1:0;
    s.assets();
    // What the renderer always sets before its first draw. C3D_Init leaves the
    // lighting registers unsent, and draws without buffers are refused.
    C3D_SetFrameBuf(&targets[0]);C3D_SetViewport(0,0,240,400);C3D_BindProgram(&programs[0].program);
    c.flags|=c3d::flagLightEnv;s.attributes();s.buffers();
    initializeGpuCanary();
    CHECK(enabled);
    bool traceNext=false;
    const unsigned pictures=manyLists?3:session.pictures;
    for(unsigned number=0;number<pictures;++number){
        context="seed "+std::to_string(session.seed)+" mode "+std::to_string(int(session.mode))+" picture "+std::to_string(number);
        ++picture;++totals->pictures;
        // A part of the pictures begins with changes nothing has sent.
        if(s.r(2))for(unsigned n=s.r(6);n--;)s.change();
#if defined(DUSK_GAME_DIAGNOSTICS)
        const bool every=session.mode==Mode::everyDraw||(session.mode==Mode::both&&s.r(2));
        gpuCanaryReadEveryDraw(every);
#else
        const bool every=false;
#endif
        const bool wasReading=reading;report.clear();
        secondEye3d=!session.plain&&s.r(3)==0;dusk::pica::stereoProjectionRow=s.r(3)?s.projection():-1;
        pictureSignatures.clear();pictureDraws=0;
        startArena(true);
        const bool alone=traceNext||gpuCanaryWatchesDraws();
        CHECK(reading==(every||alone));
        if(const auto at=report.find("DLGUARD ");at!=std::string::npos){
            // Both ways side by side: the registers are equal unless something waits.
            CHECK(wasReading);++totals->sideBySide;
            if(!s.changes&&report.compare(at,20,"DLGUARD registers=0 ")){CHECK(!"equal registers");std::printf("%s",report.c_str()+at);}
        }
        const bool traced=traceNext;traceNext=false;
        const unsigned draws=manyLists?560:s.r(60);
        const auto counted=counters.draws;unsigned sent=0;
        for(unsigned d=0;d<draws;++d){
            for(unsigned n=s.r(6);n--;)s.change();
            // Indices below the buffer base: Citro3D sends nothing at all.
            const bool refused=s.r(40)==0;
            const auto mode=s.r(3)?GPU_TRIANGLES:GPU_TRIANGLE_STRIP;const int count=int(3+s.r(900));const u32 at=0x18000000u+(s.r(1u<<24)<<1);
            CHECK(platformPrepareGpuDraw()); // as the renderer does
            __wrap_C3D_DrawElements(mode,count,C3D_UNSIGNED_SHORT,address(refused?0x100u:at));
            follow();
            if(refused){++totals->refused;continue;}
            s.changes=0;++sent;
            if(secondEye3d)checkRestored(lists.back().draws.at(lists.back().draws.size()-2));
            if(session.plain)continue;
            if(s.r(150)==0){checkDump();++totals->insideDumps;}
            if(lists.size()>1&&s.r(manyLists?120:40)==0)CHECK(!stopChild(s.r(unsigned(lists.size()-1))));
        }
        CHECK(counters.draws-counted==sent);totals->draws+=sent;
        if(s.r(2))for(unsigned n=s.r(4);n--;)s.change(); // after the last draw
        submitOpenList();
        GPUCMD_SetBuffer(nullptr,0,0); // C3D_FrameEnd leaves no command buffer
        totals->fullTables+=lists.size()>spanLists.size();
        if(session.plain)for(const u32 value:pictureSignatures)totals->signatures[totals->signatureCount++]=value;
        if(traced){
            // One line a draw, the copies not among them.
            std::vector<u32> named;
            for(std::size_t at=0;(at=report.find("Native GPU trace ",at))!=std::string::npos;++at)named.push_back(u32(std::strtoul(report.c_str()+report.find("sig=",at)+4,nullptr,16)));
            CHECK(named==pictureSignatures);++totals->traces;
        }
        if(!session.plain){
            if(lists.size()>1&&s.r(3)==0)CHECK(!stopChild(s.r(unsigned(lists.size()-1))));
            if(s.r(3)==0)checkDump();
            if(s.r(6)==0){gpuCanaryTraceNextPicture();traceNext=true;}
        }
        gpuCanaryFrameEnd(number+1,"HOST");
        if(failures)return;
    }
}

// ---- Records of a console --------------------------------------------------
std::vector<std::string> records;
void readRecord(const std::string& record){
    const auto table=as<u32>(chunkOf(record,"PLST")),words=as<u32>(chunkOf(record,"PICT")),first=as<u32>(chunkOf(record,"PREG"));
    const auto rows=as<Row>(chunkOf(record,"PUNI"));const auto stored=as<std::uint8_t>(chunkOf(record,"PUNW"));
    CHECK(table.size()>=4&&!words.empty()&&first.size()==registerCount&&rows.size()==96&&stored.size()==96);
    if(failures)return;
    initializeGpuCanary();
    std::copy(first.begin(),first.end(),spanStart.registers.begin());std::copy(rows.begin(),rows.end(),spanStart.uniforms.begin());
    std::copy(stored.begin(),stored.end(),spanStart.stored.begin());spanStart.program=table[1];spanStart.valid=true;
    reference::shadow=spanStart.registers;reference::uniforms=spanStart.uniforms;reference::programHash=table[1];
    for(unsigned n=0;n<table[0];++n){
        const u32* list=words.data()+(table[2+2*n]-table[2])/4;const u32 bytes=table[3+2*n];
        CHECK(list+bytes/4<=words.data()+words.size());if(failures)return;
        spanLists[spanListCount++]={list,bytes};openList(list);readWords(list,0,bytes/4,drawn);
        totals->recordDraws+=unsigned(lists.back().draws.size());++totals->recordLists;
    }
    unsigned newKinds=0;const auto names=namesOf(table[0]-1,newKinds);
    static char text[1<<16];
    CHECK(readSilentList(1,table[0]-1,text,sizeof(text))==names[0]);
    CHECK(std::equal(names.begin(),names.end(),scratch.begin()));
    CHECK(shadow==reference::shadow&&uniforms==reference::uniforms&&programHash==reference::programHash);
    ++totals->records;totals->recordNamed+=names[0];totals->recordKinds+=newKinds;
}

// ---- Three starts of one console -------------------------------------------
unsigned stopAt=0;
void stopAlone(){
    if(counters.canaries!=stopAt)return;
    // The list the wait just queued holds the draw that runs alone.
    const auto& list=lists[lists.size()-2];
    CHECK(list.draws.size()==1&&canary.list==u32(reinterpret_cast<std::uintptr_t>(list.words)));
    const u32 entry[8]{0x01000101,canary.list,list.count*4,0,0,0,0,1};
    try{gpuHang(entry,0,1,6000);}catch(const Restart&){}
    char line[64];std::snprintf(line,sizeof(line),"hang 1 sig=%08x fmt=%08x",list.draws[0].signature,list.draws[0].registers[0x201]);
    CHECK(readFile("sdmc:/3ds/zeldatp/gpu-skip.txt").find(line)!=std::string::npos);
    CHECK(as<u32>(chunkOf(readFile("sdmc:/3ds/zeldatp/gpu-hang-01.bin"),"SIGS")).at(1)==list.draws[0].signature);
    totals->stopped=list.draws[0].signature;
    std::fflush(stdout);std::_Exit(failures?1:0);
}
bool learned(unsigned seed){
    const std::string name="console-"+std::to_string(seed);
    Session session{seed,Mode::late,3,true};
    const auto start=[&](void (*run)(void*)){totals->signatureCount=0;totals->stopped=0;return inChild(name,run,&session);};
    const auto normal=[](void* a){play(*static_cast<Session*>(a));};
    bool good=!start(normal);
    const std::vector<u32> all(totals->signatures,totals->signatures+totals->signatureCount);
    // The second start runs every new kind of draw alone; one of them stops.
    good&=!start([](void* a){
        std::ofstream("sdmc:/3ds/zeldatp/gpu-canary-on.txt")<<"1\n";
        stopAt=1+static_cast<Session*>(a)->seed%7;onCanary=stopAlone;
        play(*static_cast<Session*>(a));CHECK(!"a draw stopped");
    });
    unlink((name+"/sdmc:/3ds/zeldatp/gpu-canary-on.txt").c_str());
    const u32 stopped=totals->stopped;
    good&=!start(normal);
    const std::vector<u32> left(totals->signatures,totals->signatures+totals->signatureCount);
    auto expected=all;expected.erase(std::remove(expected.begin(),expected.end(),stopped),expected.end());
    good&=stopped&&expected.size()<all.size()&&left==expected;
    if(!good)std::printf("FAIL learned seed %u: signature %08x, %zu draws, %zu in the next start (%zu expected)\n",seed,stopped,all.size(),left.size(),expected.size());
    ++totals->learned;totals->leftOut+=unsigned(all.size()-left.size());removeTree(name);
    return good;
}
}

int main(int argc,char** argv){
    const unsigned sessions=argc>1?unsigned(std::atoi(argv[1])):60;
    for(int n=2;n<argc;++n)records.push_back(readFile(argv[n]));
    totals=static_cast<Totals*>(mmap(nullptr,sizeof(Totals),PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANON,-1,0));
    unsigned bad=0;
    // c3d_context.hpp names Citro3D's own structure member by member.
    using C=c3d::Context;
    const std::size_t layout[]{sizeof(C),offsetof(C,gxQueue),offsetof(C,cmdBuf),offsetof(C,cmdBufSize),offsetof(C,cmdBufUsage),offsetof(C,flags),offsetof(C,program),
        offsetof(C,attrInfo),offsetof(C,bufInfo),offsetof(C,effect),offsetof(C,lightEnv),offsetof(C,texConfig),offsetof(C,texShadow),offsetof(C,tex),offsetof(C,texEnv),
        offsetof(C,texEnvBuf),offsetof(C,texEnvBufClr),offsetof(C,fogClr),offsetof(C,fogLut),offsetof(C,frameBuf),offsetof(C,viewport),offsetof(C,scissor),offsetof(C,fixedAttribDirty)};
    bad+=sdkContextLayoutCount!=std::size(layout)||!std::equal(std::begin(layout),std::end(layout),sdkContextLayout);
    if(bad)std::puts("FAIL c3d_context.hpp does not describe Citro3D's context");
    std::vector<Mode> modes{Mode::late};
#if defined(DUSK_GAME_DIAGNOSTICS)
    modes={Mode::late,Mode::everyDraw,Mode::both};
#endif
    for(unsigned seed=1;seed<=sessions;++seed)for(const Mode mode:modes){
        Session session{seed,mode,8};
        const std::string name="session-"+std::to_string(seed)+"-"+std::to_string(int(mode));
        const int code=inChild(name,[](void* a){play(*static_cast<Session*>(a));},&session);
        removeTree(name);
        if(code&&++bad<=5)std::printf("FAIL session seed %u mode %d: exit %d\n",seed,int(mode),code);
    }
    for(unsigned seed=1;seed<=sessions/3+1;++seed)if(seed%9)bad+=!learned(seed*131);
    for(unsigned n=0;n<records.size();++n){
        context="record "+std::to_string(n+1);const std::string name="record-"+std::to_string(n+1);
        bad+=inChild(name,[](void* a){readRecord(*static_cast<std::string*>(a));},&records[n])!=0;removeTree(name);
    }
    const auto& t=*totals;
    if(!records.empty())std::printf("%u of %zu console records: %u lists, %u draws; %u named in their last lists, %u of a kind no list before drew\n",
        t.records,records.size(),t.recordLists,t.recordDraws,t.recordNamed,t.recordKinds);
    std::printf("late guard: %u pictures, %u draws in %u lists, %u reclaims, %u refused draws, %u pictures with more lists than the table; "
        "%u stops (%u draws named, %u of a kind no earlier list drew), %u dumps (%u inside a picture), %u stereo copies, %u traced pictures, "
        "%u starts of a picture compared side by side; %u consoles learned a draw (%u draws left out); %u failed\n",
        t.pictures,t.draws,t.lists,t.reclaims,t.refused,t.fullTables,t.stops,t.silentDraws,t.newKinds,t.dumps,t.insideDumps,t.copies,t.traces,t.sideBySide,t.learned,t.leftOut,bad);
    // Every situation the test names happened.
    const bool all=t.reclaims&&t.refused&&t.fullTables&&t.stops&&t.newKinds&&t.insideDumps&&t.copies&&t.traces&&t.leftOut&&(modes.size()==1||t.sideBySide);
    if(!all)std::puts("FAIL a situation never happened");
    std::puts(bad||!all?"FAIL":"PASS");
    return bad||!all;
}
