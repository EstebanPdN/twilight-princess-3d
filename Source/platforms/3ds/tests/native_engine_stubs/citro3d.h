#pragma once
// Host test substitute only. ARM compilation uses the installed Citro3D.
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>
#if defined(DUSK_TEST_THREADS)
#include <mutex>
extern "C" {
void AnnotateIgnoreReadsBegin(const char*,int);void AnnotateIgnoreReadsEnd(const char*,int);
void AnnotateIgnoreWritesBegin(const char*,int);void AnnotateIgnoreWritesEnd(const char*,int);
void AnnotateIgnoreSyncBegin(const char*,int);void AnnotateIgnoreSyncEnd(const char*,int);
}
#endif
using u8=std::uint8_t;using u16=std::uint16_t;using u32=std::uint32_t;using Result=int;
#define BIT(n) (1u<<(n))
#define R_FAILED(r) ((r)<0)
#define R_SUCCEEDED(r) ((r)>=0)
#include <3ds/gpu/enums.h>
#include "native/pica_direct.hpp"
struct DVLE_s{unsigned type{};};struct DVLB_s{DVLE_s DVLE[1];};
struct shaderInstance_s{unsigned type{};};struct shaderProgram_s{shaderInstance_s* vertexShader{};};
struct C3D_Tex{void* data{};std::size_t size{};unsigned maxLevel{},width{},height{},param{},minLevel{},lodBias{};GPU_TEXCOLOR fmt{};};
struct C3D_TexInitParams{unsigned width,height,maxLevel;GPU_TEXCOLOR format;GPU_TEXTURE_MODE_PARAM type;bool onVram;};
struct C3D_FrameBuf{void* colorBuf{};unsigned width{},height{};void* depthBuf{};};
struct C3D_RenderTarget{C3D_FrameBuf frameBuf;};
struct C3D_FogLut{u32 data[128];};
// The library's words in its order (c3d/texenv.h): the renderer reads them as
// it reads the console's (citro::stageWords) and leaves its direct commands
// when they are not what it set.
struct C3D_TexEnv{u16 srcRgb{},srcAlpha{};u32 rgbOp:12=0,alphaOp:20=0;GPU_COMBINEFUNC rgb:16=GPU_REPLACE,alpha:16=GPU_REPLACE;u32 color{};u32 rgbScale:16=0,alphaScale:16=0;};
static_assert(sizeof(C3D_TexEnv)==20);
enum {C3D_RGB=1,C3D_Alpha=2,C3D_FRAME_NONBLOCK=2,C3D_UNSIGNED_SHORT=1,GX_CMDLIST_FLUSH=1};
enum C3D_ClearBits {C3D_CLEAR_COLOR=1,C3D_CLEAR_DEPTH=2};
struct C3D_AttrInfo{unsigned count{};std::array<unsigned,8> reg{},type{},size{};};
// motion: the second buffer of one 4-byte attribute (order 7: the skin
// motion stream; order 3: the billboard corners).
struct C3D_BufInfo{const void* data{};unsigned stride{};const void* motion{};unsigned motionOrder{};std::uint64_t order{};
    // A warp stream (renderer.cpp warpStream): float2 per warped unit; or a
    // deformed face's stream (Renderer::emit): its positions, and normals.
    const void* warp{};unsigned warpStride{},warpCount{};std::uint64_t warpOrder{};unsigned residentMask{},fields{};};
namespace nativeMock {
inline std::map<void*,std::size_t> allocations;
inline std::map<void*,std::size_t> published;
// The console's GX_ProcessCommandList wrapper runs gpu_sync's list hook
// (the native renderer's deferred publication) before a list reaches the
// GPU: the mock runs `listPublish` at every split, and checks there that
// what the list's draws read was published (recordDraw collects it).
inline void (*listPublish)()=nullptr;
inline std::vector<const void*> pendingVisible;
inline std::vector<const void*> held;
inline std::array<C3D_Tex*,3> textures{};
inline std::array<C3D_TexEnv,6> env{};
inline std::array<unsigned,2> bufferMasks{};
inline u32 bufferColor{};
inline std::array<std::array<float,4>,96> uniforms{};
inline std::array<u32,6> blendState{};
inline GPU_TESTFUNC depthFn{};inline unsigned writeMask{};
inline C3D_AttrInfo attributes;inline C3D_BufInfo buffer;
inline C3D_FogLut* fog{};
inline unsigned draws{},begins{},frees{},allocationCalls{},failAllocationAt{};
inline unsigned bufferCalls{},failBufferAt{},publicationCalls{},failPublicationAt{};
struct DrawRecord {unsigned count{};std::array<const void*,3> images{};std::array<u32,3> sampling{};u32 constant{};float projectionX{};
    const void* vertices{};const void* indices{};unsigned stride{},shader{},primitive{};};
inline std::array<DrawRecord,32> drawTrace{};inline unsigned traceSize{};inline bool traceDraws{};
inline unsigned pendingDraws{};
inline void (*seen)()=nullptr; // Runs at each draw, whose state is the one held here.
inline std::vector<unsigned> queueEvents; // 1=submitted draw list, 2=GSP fill.
inline unsigned selectedShader{};
inline std::array<unsigned,5> scissor{};
inline unsigned unsupportedUnitBindings{};
inline unsigned parseCalls{},failParseAt{},setShaderCalls{},failSetShaderAt{},liveBinaries{},liveShaders{};
inline bool inFrame{},inFlight{},failPublication{},failBuffer{},failTarget{},contextDestroyed{};
#if defined(DUSK_TEST_THREADS)
// test_first_use_threads.py: one thread makes textures while another draws.
// The books of the heap have a lock of their own, hidden from
// ThreadSanitizer: nothing under test may lean on the order it gives.
struct Books {
    static inline std::recursive_mutex lock;
    Books(){AnnotateIgnoreSyncBegin(__FILE__,__LINE__);lock.lock();AnnotateIgnoreReadsBegin(__FILE__,__LINE__);AnnotateIgnoreWritesBegin(__FILE__,__LINE__);}
    ~Books(){AnnotateIgnoreWritesEnd(__FILE__,__LINE__);AnnotateIgnoreReadsEnd(__FILE__,__LINE__);lock.unlock();AnnotateIgnoreSyncEnd(__FILE__,__LINE__);}
};
inline thread_local int tlsValue;inline thread_local void* tls=&tlsValue;
#else
struct Books {Books(){}};
inline int tlsValue;inline void* tls=&tlsValue;
#endif
// Citro3D 1.7.1's flags and the values its setters store, for the model of
// C3Di_UpdateContext in c3d_model.hpp (the direct command path is compared
// against it). Allocation order numbers stand in for addresses in command
// words, so two runs of the test write the same words.
namespace c3d {
using dusk::pica::direct::u32;
inline constexpr u32 flagActive=BIT(0),flagDrawUsed=BIT(1),flagAttrInfo=BIT(2),flagBufInfo=BIT(3),flagEffect=BIT(4),flagFrameBuf=BIT(5),
    flagScissor=BIT(7),flagProgram=BIT(8),flagTexEnvBuf=BIT(9),flagLightEnv=BIT(10),flagVshCode=BIT(11),flagTexStatus=BIT(14),
    flagFogLut=BIT(17),flagTexAll=7u<<23,flagTexEnvAll=0x3fu<<26;
constexpr u32 flagTex(unsigned n){return BIT(23+n);}
constexpr u32 flagTexEnv(unsigned n){return BIT(26+n);}
struct State {
    u32 flags=flagActive;
    dusk::pica::direct::Effect effect{};
    u32 texConfig{},texShadow{},texEnvBuf{},texEnvBufColor{},fogColor{};
    std::array<bool,96> rowDirty{};bool boolDirty{};
    // C3D_BoolUnifs and C3D_IVUnif[0][0] (i0) of the vertex shader, and i0's
    // dirty flag (only the diagnostic fast world program sets them).
    u16 bools{};u32 loop{};bool loopDirty{};
    std::array<std::array<float,4>,12> fixed{};u32 fixedDirty{};
    const void* program{};
};
inline State state;
inline void arenaStarts();void contextReplaced();void remember(unsigned unit); // c3d_model.hpp
inline std::map<const void*,u32> order;inline u32 nextOrder=1;
}
// Reuse the lowest simulated address of this size. Host pointer order can
// change between runs, even when the command words need the same addresses.
inline bool reuses{};inline std::map<std::pair<std::size_t,u32>,void*> kept;
inline void (*flushed)(const void*,std::size_t)=nullptr; // Runs at each cache flush.
inline bool contains(const void* p){
    const Books books;
    const auto x=reinterpret_cast<std::uintptr_t>(p);
    for(auto [a,n]:allocations){auto y=reinterpret_cast<std::uintptr_t>(a);if(x>=y&&x-y<n)return true;}return false;
}
inline bool visible(const void* p){
    const Books books;
    const auto x=reinterpret_cast<std::uintptr_t>(p);
    for(auto [a,n]:published){auto y=reinterpret_cast<std::uintptr_t>(a);if(x>=y&&x-y<n)return true;}return false;
}
inline void complete(){assert(!inFrame);inFlight=false;held.clear();}
// When the bytes at an address last changed for the PICA (a flush, a copy):
// c3d_model.hpp's model of its texture cache.
inline std::map<std::uintptr_t,std::pair<std::size_t,unsigned long long>> written;
inline unsigned long long writes{};
inline void wrote(const void* p,std::size_t n){written[reinterpret_cast<std::uintptr_t>(p)]={n,++writes};}
// A block given back takes its notes along: its next owner has written nothing yet.
inline void unwrite(const void* p,std::size_t n){const auto x=reinterpret_cast<std::uintptr_t>(p);written.erase(written.lower_bound(x),written.lower_bound(x+n));}
inline unsigned long long writtenAt(const void* p){
    const auto x=reinterpret_cast<std::uintptr_t>(p);auto at=written.upper_bound(x);
    return at!=written.begin()&&x-(--at)->first<at->second.first?at->second.second:0;
}
// Six megabytes of VRAM: only the transfer engine writes it, and what a list
// reads there was copied before the list was handed over.
inline std::map<void*,std::size_t> video;
inline std::size_t videoSpace=4827136;inline std::size_t videoPiece=~std::size_t(0); // The largest one in one piece.
inline unsigned videoCopies{},failCopyAt{};
inline struct CopyDraws {unsigned draws{},compact{},samples{},streams{},ownList{};} copyDraws;
inline bool inVideo(const void* p){
    const auto x=reinterpret_cast<std::uintptr_t>(p);
    for(auto [a,n]:video){auto y=reinterpret_cast<std::uintptr_t>(a);if(x>=y&&x-y<n)return true;}return false;
}
}
inline void* getThreadLocalStorage(){return nativeMock::tls;}
inline void* linearMemAlign(std::size_t n,std::size_t align){
    using namespace nativeMock;const Books books;++allocationCalls;if(allocationCalls==failAllocationAt)return nullptr;
    void* p=nullptr;u32 number=c3d::nextOrder;
    if(const auto k=reuses?kept.lower_bound({n,0}):kept.end();k!=kept.end()&&k->first.first==n&&reinterpret_cast<std::uintptr_t>(k->second)%align==0){
        p=k->second;number=k->first.second;kept.erase(k);
    }else{if(posix_memalign(&p,align,n))return nullptr;++c3d::nextOrder;}
    std::memset(p,0xcd,n);allocations[p]=n;c3d::order[p]=number;return p;
}
inline void linearFree(void* p){
    using namespace nativeMock;if(!p)return;const Books books;assert(allocations.count(p));
    for(auto heldPointer:held){const auto a=reinterpret_cast<std::uintptr_t>(p),h=reinterpret_cast<std::uintptr_t>(heldPointer);assert(!(h>=a&&h-a<allocations[p]));}
    ++frees;published.erase(p);unwrite(p,allocations[p]);
    if(reuses)kept[{allocations.at(p),c3d::order.at(p)}]=p;else std::free(p);
    allocations.erase(p);c3d::order.erase(p);
}
inline u32 vramSpaceFree(){return u32(nativeMock::videoSpace);}
inline void* vramMemAlign(std::size_t n,std::size_t align){
    using namespace nativeMock;if(n>videoSpace||n>videoPiece)return nullptr;
    // The first gap of one bank, as the console has them.
    static const auto bank=static_cast<std::byte*>(std::aligned_alloc(4096,8<<20));auto* at=bank;
    for(const auto& [q,m]:video){auto* const x=static_cast<std::byte*>(q);if(at+n<=x)break;at=x+(m+align-1)/align*align;}
    if(at+n>bank+(8<<20))return nullptr;
    void* p=at;std::memset(p,0xee,n);video[p]=n;videoSpace-=n;c3d::order[p]=c3d::nextOrder++;return p;
}
inline void vramFree(void* p){
    using namespace nativeMock;assert(video.count(p));
    for(auto heldPointer:held){const auto a=reinterpret_cast<std::uintptr_t>(p),h=reinterpret_cast<std::uintptr_t>(heldPointer);assert(!(h>=a&&h-a<video[p]));}
    videoSpace+=video[p];published.erase(p);unwrite(p,video[p]);video.erase(p);c3d::order.erase(p);
}
// A plain copy (no gaps), the only kind the renderer makes of an image.
inline Result GX_TextureCopy(u32* from,u32 fromGap,u32* to,u32 toGap,u32 bytes,u32 flags){
    using namespace nativeMock;assert(inFrame&&!fromGap&&!toGap&&flags==8&&bytes&&bytes%16==0);
    assert(contains(from)&&visible(from)&&inVideo(to)&&inVideo(reinterpret_cast<const std::byte*>(to)+bytes-1));
    ++videoCopies;if(videoCopies==failCopyAt)return -1;
    std::memcpy(to,from,bytes);published[to]=bytes;wrote(to,bytes);queueEvents.push_back(3);return 0;
}
inline Result GSPGPU_FlushDataCache(const void* p,std::size_t n){
    const nativeMock::Books books;++nativeMock::publicationCalls;if(nativeMock::failPublication||nativeMock::publicationCalls==nativeMock::failPublicationAt)return -1;assert(nativeMock::contains(p));nativeMock::published[const_cast<void*>(p)]=n;nativeMock::wrote(p,n);
    if(nativeMock::flushed)nativeMock::flushed(p,n);
    return 0;
}
inline DVLB_s* DVLB_ParseFile(u32* bytes,unsigned){++nativeMock::parseCalls;if(nativeMock::parseCalls==nativeMock::failParseAt)return nullptr;auto* b=new DVLB_s;b->DVLE[0].type=reinterpret_cast<u8*>(bytes)[0];++nativeMock::liveBinaries;return b;}
inline void DVLB_Free(DVLB_s* p){if(p)--nativeMock::liveBinaries;delete p;}
inline Result shaderProgramInit(shaderProgram_s* p){p->vertexShader=nullptr;return 0;}
inline Result shaderProgramSetVsh(shaderProgram_s* p,DVLE_s* v){++nativeMock::setShaderCalls;if(nativeMock::setShaderCalls==nativeMock::failSetShaderAt)return -1;p->vertexShader=new shaderInstance_s{v->type};++nativeMock::liveShaders;return 0;}
// The renderer frees its programs only after C3D_Fini (renderer.hpp): the
// context that held the bound one is gone, and its images with it.
inline Result shaderProgramFree(shaderProgram_s* p){if(p==nativeMock::c3d::state.program){nativeMock::textures={};nativeMock::fog=nullptr;nativeMock::c3d::contextReplaced();}
    if(p->vertexShader)--nativeMock::liveShaders;delete p->vertexShader;p->vertexShader=nullptr;return 0;}
inline int shaderInstanceGetUniformLocation(shaderInstance_s*,const char*){return 0;}
inline unsigned C3D_TexCalcTotalSize(unsigned n,unsigned level){unsigned total=0;for(unsigned i=0;i<=level;++i){total+=n;n>>=2;}return total;}
inline bool C3D_TexInitWithParams(C3D_Tex* t,void*,C3D_TexInitParams p){
    assert(!p.onVram); // No CPU image may silently fall back to read-only VRAM.
    unsigned pixels=p.width*p.height;t->size=p.format==GPU_RGBA8?pixels*4:(p.format==GPU_RGB565||p.format==GPU_LA8||p.format==GPU_RGBA5551||p.format==GPU_RGBA4)?pixels*2:p.format==GPU_ETC1?pixels/2:pixels;
    t->fmt=p.format;t->param=GPU_TEXTURE_MODE(p.type)|(p.format==GPU_ETC1?GPU_TEXTURE_ETC1_PARAM:0);
    t->maxLevel=p.maxLevel;t->width=p.width;t->height=p.height;t->data=linearMemAlign(C3D_TexCalcTotalSize(t->size,t->maxLevel),16);return t->data;
}
inline bool C3D_TexInit(C3D_Tex* t,unsigned w,unsigned h,GPU_TEXCOLOR f){return C3D_TexInitWithParams(t,nullptr,{w,h,0,f,GPU_TEX_2D,false});}
inline void C3D_TexDelete(C3D_Tex* t){linearFree(t->data);t->data=nullptr;}
inline bool C3D_TexInitVRAM(C3D_Tex* t,unsigned w,unsigned h,GPU_TEXCOLOR f){return C3D_TexInit(t,w,h,f);}
#define C3D_DEPTHTYPE(x) (x)
inline C3D_RenderTarget* C3D_RenderTargetCreateFromTex(C3D_Tex* t,GPU_TEXFACE,int,int){
    static C3D_RenderTarget targets[16];static unsigned next=0;auto* r=&targets[next++%16];
    r->frameBuf={t->data,t->width,t->height,nullptr};return r;}
inline unsigned chainTargets{};
inline C3D_RenderTarget* C3D_RenderTargetCreate(int w,int h,int,int){
    // The intermediate colour buffer (renderer.cpp beginChain): 240x400, no depth of its own.
    static C3D_RenderTarget target;static std::array<u32,240*400> colour{};
    ++chainTargets;target.frameBuf={colour.data(),unsigned(w),unsigned(h),nullptr};return &target;}
inline void C3D_TexSetFilter(C3D_Tex* t,GPU_TEXTURE_FILTER_PARAM a,GPU_TEXTURE_FILTER_PARAM b){t->param&=~(GPU_TEXTURE_MAG_FILTER(GPU_LINEAR)|GPU_TEXTURE_MIN_FILTER(GPU_LINEAR));t->param|=GPU_TEXTURE_MAG_FILTER(a)|GPU_TEXTURE_MIN_FILTER(b);}
inline void C3D_TexSetFilterMipmap(C3D_Tex* t,GPU_TEXTURE_FILTER_PARAM a){t->param&=~GPU_TEXTURE_MIP_FILTER(GPU_LINEAR);t->param|=GPU_TEXTURE_MIP_FILTER(a);}
inline void C3D_TexSetWrap(C3D_Tex* t,GPU_TEXTURE_WRAP_PARAM a,GPU_TEXTURE_WRAP_PARAM b){t->param&=~(GPU_TEXTURE_WRAP_S(3)|GPU_TEXTURE_WRAP_T(3));t->param|=GPU_TEXTURE_WRAP_S(a)|GPU_TEXTURE_WRAP_T(b);}
inline bool C3D_FrameBegin(unsigned f){assert(f==C3D_FRAME_NONBLOCK);++nativeMock::begins;if(nativeMock::inFlight||nativeMock::inFrame)return false;nativeMock::inFrame=true;nativeMock::c3d::arenaStarts();return true;}
inline bool C3D_FrameDrawOn(C3D_RenderTarget*){if(nativeMock::failTarget||!nativeMock::inFrame)return false;nativeMock::c3d::state.flags|=nativeMock::c3d::flagFrameBuf;return true;}
inline void C3D_FrameSplit(unsigned flags){assert(nativeMock::inFrame&&flags==GX_CMDLIST_FLUSH);
    if(nativeMock::listPublish)nativeMock::listPublish();
    for(const void* p:nativeMock::pendingVisible)assert(nativeMock::visible(p));
    nativeMock::pendingVisible.clear();if(nativeMock::pendingDraws){nativeMock::queueEvents.push_back(1);nativeMock::pendingDraws=0;}}
inline void C3D_RenderTargetClear(C3D_RenderTarget*,C3D_ClearBits,u32,u32){assert(nativeMock::inFrame);nativeMock::queueEvents.push_back(2);}
inline void C3D_FrameEnd(unsigned){assert(nativeMock::inFrame);C3D_FrameSplit(GX_CMDLIST_FLUSH);nativeMock::inFrame=false;nativeMock::inFlight=true;}
inline float C3D_GetDrawingTime(){return 1;}
inline float C3D_GetProcessingTime(){return 2;}
// The model below leaves the viewport out, in C3D_FrameDrawOn too.
inline void C3D_SetViewport(unsigned,unsigned,unsigned,unsigned){}
inline void C3D_SetScissor(GPU_SCISSORMODE mode,unsigned left,unsigned top,unsigned right,unsigned bottom){nativeMock::scissor={unsigned(mode),left,top,right,bottom};nativeMock::c3d::state.flags|=nativeMock::c3d::flagScissor;}
inline C3D_AttrInfo* C3D_GetAttrInfo(){nativeMock::c3d::state.flags|=nativeMock::c3d::flagAttrInfo;return &nativeMock::attributes;}
inline void AttrInfo_Init(C3D_AttrInfo* a){*a={};}
inline void AttrInfo_AddLoader(C3D_AttrInfo* a,unsigned r,unsigned t,unsigned n){assert(a->count<8);auto i=a->count++;a->reg[i]=r;a->type[i]=t;a->size[i]=n;}
// A fixed attribute: type 15 stands for Citro3D's fixed flag (size 0).
inline int AttrInfo_AddFixed(C3D_AttrInfo* a,unsigned r){assert(a->count<8);auto i=a->count++;a->reg[i]=r;a->type[i]=15;a->size[i]=0;return int(i);}
inline void C3D_FixedAttribSet(int id,float x,float y,float z,float w){
    assert(id>=0&&id<12);auto& c=nativeMock::c3d::state;c.fixed[unsigned(id)]={x,y,z,w};c.fixedDirty|=1u<<unsigned(id);}
inline C3D_BufInfo* C3D_GetBufInfo(){nativeMock::c3d::state.flags|=nativeMock::c3d::flagBufInfo;return &nativeMock::buffer;}
inline void BufInfo_Init(C3D_BufInfo* b){*b={};}
inline int BufInfo_Add(C3D_BufInfo* b,const void* p,unsigned stride,unsigned n,std::uint64_t order){
    assert((order&15)<12); // Padding first gives vertices the attributes of others on the console (Midna's face, demo21).
    if(!b->data)b->fields=n;
    if(b->data&&stride==4&&n==1&&order==7){assert(b->order==0xc6543210ULL);b->motion=p;b->motionOrder=7;}
    else if(b->data&&stride==4&&n==1&&order==3){
        // The billboard corners (renderer.cpp boardCorners): attribute 3, four unsigned bytes.
        const auto& attr=nativeMock::attributes;
        assert(b->stride==28&&b->order==0x210&&attr.count==4&&attr.reg[3]==3&&attr.type[3]==1u&&attr.size[3]==4);
        b->motion=p;b->motionOrder=3;
    }
    else if(b->data&&(b->order>>28)==0xe){
        // A deformed face: its position (and normal) take the place of the
        // vertex buffer's own. The element starts after them and ends with
        // the next vertex's, as 12 bytes of padding each.
        const unsigned inputs=b->order==0xee765432ULL?2:1;const auto& attr=nativeMock::attributes;
        assert(!b->warp&&!b->motion&&n==inputs&&stride==12*inputs&&order==(inputs==2?0x10u:0u)&&attr.count==8);
        for(unsigned k=0;k<inputs;++k)assert(attr.reg[k]==k&&attr.type[k]==3&&attr.size[k]==3);
        b->warp=p;b->warpStride=stride;b->warpCount=n;b->warpOrder=order;
    }
    else if(b->data){
        // Each stream element is one replaced UV input (2-4) the vertex
        // buffer pads with 8 bytes; no input twice.
        assert(!b->warp&&!b->motion&&n>=1&&n<=3&&stride==8*n);unsigned seen=0;
        for(unsigned j=0;j<n;++j){const unsigned input=(order>>(4*j))&15;assert(input>=2&&input<=4&&!(seen&(1u<<input)));seen|=1u<<input;
            if(b->stride!=48)assert(((b->order>>(4*input))&15)==0xd);}
        if(b->stride==48)assert((b->residentMask^seen)==255);
        b->warp=p;b->warpStride=stride;b->warpCount=n;b->warpOrder=order;
    }else if(stride==28&&n==3&&order==0x210){
        // A billboard record (billboards.hpp recordLoaders): centre and
        // size, skew and turn, colour, each attribute in its own register.
        const auto& attr=nativeMock::attributes;
        assert(attr.count==4);unsigned bytes=0;
        for(unsigned k=0;k<3;++k){assert(attr.reg[k]==k&&attr.type[k]>=1&&attr.type[k]<=3);bytes+=attr.size[k]*(1u<<(attr.type[k]-1));}
        assert(bytes==stride);
        b->data=p;b->stride=stride;b->order=order;
    }else if(stride==48){
        assert(n==7||n==8);
        const auto& attr=nativeMock::attributes;
        assert(attr.count==8);
        unsigned bytes=0;
        for(unsigned i=0;i<n;++i){
            const unsigned k=(order>>(4*i))&15;
            if(k==12||k==13){bytes+=4*(k-11);continue;}
            assert(k<8 && !(b->residentMask&(1u<<k)) && attr.reg[k]==k);
            b->residentMask|=1u<<k;
            if(k==5)assert(bytes==36);
            assert(attr.type[k]>=1 && attr.type[k]<=3);
            bytes+=attr.size[k]*(1u<<(attr.type[k]-1));
        }
        assert(bytes==stride);
        b->data=p;b->stride=stride;b->order=order;
    }else{
        bool padded=n==8;unsigned pads=0;
        for(unsigned i=0;padded&&i<8;++i){const unsigned e=(order>>(4*i))&15;if(e==0xd&&i>=2&&i<=4)++pads;else if(e!=i)padded=false;}
        const bool deformed=n==8&&stride==60&&(order==0xe7654321ULL||order==0xee765432ULL);
        assert((n==8&&order==0x76543210)||(n==8&&order==0xc6543210ULL&&stride==60)||deformed||(padded&&pads));b->data=p;b->stride=stride;b->order=order;
    }
    ++nativeMock::bufferCalls;return nativeMock::failBuffer||nativeMock::bufferCalls==nativeMock::failBufferAt?-1:0;}
inline void C3D_BindProgram(shaderProgram_s* p){assert(p&&p->vertexShader);nativeMock::selectedShader=p->vertexShader->type;
    auto& c=nativeMock::c3d::state;
    if(c.program!=p){c.program=p;c.flags|=nativeMock::c3d::flagProgram|nativeMock::c3d::flagAttrInfo|nativeMock::c3d::flagVshCode;}
    c.boolDirty=true;}
inline void C3D_FVUnifSet(GPU_SHADER_TYPE,unsigned r,float x,float y,float z,float w){assert(r<96);nativeMock::uniforms[r]={x,y,z,w};nativeMock::c3d::state.rowDirty[r]=true;}
inline void C3D_TexBind(unsigned n,C3D_Tex* p){assert(n<3&&p&&p->data);if(n>0&&((p->param>>28)&7)!=GPU_TEX_2D){++nativeMock::unsupportedUnitBindings;return;}nativeMock::textures[n]=p;nativeMock::c3d::state.flags|=nativeMock::c3d::flagTex(n);nativeMock::c3d::remember(n);}
inline void C3D_TexEnvInit(C3D_TexEnv* e){*e={};e->srcRgb=e->srcAlpha=GPU_PREVIOUS;e->color=0xffffffff;}
inline void C3D_TexEnvSrc(C3D_TexEnv* e,unsigned mode,GPU_TEVSRC a,GPU_TEVSRC b,GPU_TEVSRC c){(mode==C3D_RGB?e->srcRgb:e->srcAlpha)=u16(GPU_TEVSOURCES(a,b,c));}
inline void C3D_TexEnvOpRgb(C3D_TexEnv* e,GPU_TEVOP_RGB a,GPU_TEVOP_RGB b,GPU_TEVOP_RGB c){e->rgbOp=GPU_TEVOPERANDS(a,b,c);}
inline void C3D_TexEnvOpAlpha(C3D_TexEnv* e,GPU_TEVOP_A a,GPU_TEVOP_A b,GPU_TEVOP_A c){e->alphaOp=GPU_TEVOPERANDS(a,b,c);}
inline void C3D_TexEnvFunc(C3D_TexEnv* e,unsigned mode,GPU_COMBINEFUNC f){if(mode==C3D_RGB)e->rgb=f;else e->alpha=f;}
inline void C3D_TexEnvScale(C3D_TexEnv* e,unsigned mode,GPU_TEVSCALE f){if(mode==C3D_RGB)e->rgbScale=u32(f);else e->alphaScale=u32(f);}
inline void C3D_TexEnvColor(C3D_TexEnv* e,u32 c){e->color=c;}
inline void C3D_SetTexEnv(unsigned n,C3D_TexEnv* e){assert(n<6);nativeMock::env[n]=*e;nativeMock::c3d::state.flags|=nativeMock::c3d::flagTexEnv(n);}
// The setters below store what Citro3D 1.7.1's store (texenv.c, fog.c,
// effect.c; floats as their bits) and mark the same groups.
inline nativeMock::c3d::State& c3dState(){return nativeMock::c3d::state;}
inline void C3D_TexEnvBufUpdate(unsigned mode,unsigned mask){if(mode&C3D_RGB)nativeMock::bufferMasks[0]=mask;if(mode&C3D_Alpha)nativeMock::bufferMasks[1]=mask;
    auto& c=c3dState();mask&=0xf;if(mode&C3D_RGB)c.texEnvBuf=(c.texEnvBuf&~(0xfu<<8))|(mask<<8);if(mode&C3D_Alpha)c.texEnvBuf=(c.texEnvBuf&~(0xfu<<12))|(mask<<12);
    c.flags|=nativeMock::c3d::flagTexEnvBuf;}
inline void C3D_TexEnvBufColor(u32 color){nativeMock::bufferColor=color;c3dState().texEnvBufColor=color;c3dState().flags|=nativeMock::c3d::flagTexEnvBuf;}
// Citro3D returns early for the environment it holds: none since C3D_Init.
inline void C3D_LightEnvBind(void* environment){assert(!environment);}
inline u32 c3dFloatBits(float f){u32 b;std::memcpy(&b,&f,4);return b;}
inline void C3D_FragOpMode(GPU_FRAGOPMODE m){auto& e=c3dState().effect;e.fragOpMode=(e.fragOpMode&~0xFF00FFu)|0xE40000u|u32(m);c3dState().flags|=nativeMock::c3d::flagEffect;}
inline void C3D_EarlyDepthTest(bool on,GPU_EARLYDEPTHFUNC f,u32 ref){auto& e=c3dState().effect;e.earlyDepth=on;e.earlyDepthFunc=u32(f);e.earlyDepthRef=ref;c3dState().flags|=nativeMock::c3d::flagEffect;}
inline void C3D_DepthMap(bool z,float scale,float offset){auto& e=c3dState().effect;e.zBuffer=z;e.zScale=c3dFloatBits(scale);e.zOffset=c3dFloatBits(offset);c3dState().flags|=nativeMock::c3d::flagEffect;}
inline void C3D_CullFace(GPU_CULLMODE m){c3dState().effect.cullMode=u32(m);c3dState().flags|=nativeMock::c3d::flagEffect;}
inline void C3D_StencilTest(bool on,GPU_TESTFUNC f,int ref,int in,int write){c3dState().effect.stencilMode=u32(on?1:0)|((u32(f)&7)<<4)|(u32(write)<<8)|(u32(ref)<<16)|(u32(in)<<24);c3dState().flags|=nativeMock::c3d::flagEffect;}
inline void C3D_StencilOp(GPU_STENCILOP a,GPU_STENCILOP b,GPU_STENCILOP c){c3dState().effect.stencilOp=u32(a)|(u32(b)<<4)|(u32(c)<<8);c3dState().flags|=nativeMock::c3d::flagEffect;}
inline void C3D_DepthTest(bool on,GPU_TESTFUNC fn,GPU_WRITEMASK mask){nativeMock::depthFn=fn;nativeMock::writeMask=mask;
    c3dState().effect.depthTest=u32(on?1:0)|((u32(fn)&7)<<4)|(u32(mask)<<8);c3dState().flags|=nativeMock::c3d::flagEffect;}
inline void C3D_AlphaTest(bool on,GPU_TESTFUNC f,int ref){c3dState().effect.alphaTest=u32(on?1:0)|((u32(f)&7)<<4)|(u32(ref)<<8);c3dState().flags|=nativeMock::c3d::flagEffect;}
inline void C3D_BlendingColor(u32 color){c3dState().effect.blendClr=color;c3dState().flags|=nativeMock::c3d::flagEffect;}
inline void C3D_AlphaBlend(GPU_BLENDEQUATION c,GPU_BLENDEQUATION a,GPU_BLENDFACTOR cs,GPU_BLENDFACTOR cd,GPU_BLENDFACTOR as,GPU_BLENDFACTOR ad){nativeMock::blendState={u32(c),u32(a),u32(cs),u32(cd),u32(as),u32(ad)};
    auto& e=c3dState().effect;e.alphaBlend=u32(c)|(u32(a)<<8)|(u32(cs)<<16)|(u32(cd)<<20)|(u32(as)<<24)|(u32(ad)<<28);
    e.fragOpMode=(e.fragOpMode&~0xFF00u)|0x0100u;c3dState().flags|=nativeMock::c3d::flagEffect;}
inline void C3D_FogGasMode(GPU_FOGMODE fog,GPU_GASMODE gas,bool flip){auto& c=c3dState();c.texEnvBuf=(c.texEnvBuf&~0x100FFu)|(u32(fog)&7)|((u32(gas)&1)<<3)|(flip?BIT(16):0u);c.flags|=nativeMock::c3d::flagTexEnvBuf;}
inline void C3D_FogColor(u32 color){c3dState().fogColor=color;c3dState().flags|=nativeMock::c3d::flagTexEnvBuf;}
inline void C3D_FogLutBind(C3D_FogLut* p){nativeMock::fog=p;if(p)c3dState().flags|=nativeMock::c3d::flagFogLut;else c3dState().flags&=~nativeMock::c3d::flagFogLut;}
inline void FogLut_FromArray(C3D_FogLut* p,const float*){std::memset(p,0xa5,sizeof(*p));}
namespace nativeMock {
// What the SDK draw holds and records (C3D_DrawElements and the direct path).
inline void recordDraw(GPU_Primitive_t mode,int count,int type,const void* ix){
    if(buffer.stride==48&&!buffer.warp)assert(buffer.residentMask==255);
    assert(inFrame&&(mode==GPU_TRIANGLES||mode==GPU_TRIANGLE_STRIP)&&count>0&&type==C3D_UNSIGNED_SHORT);
    assert(unsupportedUnitBindings==0&&"Citro3D rejected a non2D sampler outside unit0");
    if(const auto* v=static_cast<const std::byte*>(buffer.data);inVideo(v)){ // What of a mesh's copy the tests drew.
        auto& k=copyDraws;++k.draws;k.compact+=buffer.stride==48;k.samples+=buffer.motion!=nullptr;assert(!buffer.motion||!inVideo(buffer.motion));k.streams+=buffer.warp!=nullptr;
        k.ownList+=!inVideo(ix);
    }
    // Linear memory, or VRAM the transfer engine has filled.
    const auto reads=[](const void* p){assert(contains(p)||inVideo(p));pendingVisible.push_back(p);held.push_back(p);};
    reads(buffer.data);reads(ix);
    for(const void* second:{buffer.motion,buffer.warp})if(second)reads(second);
    assert((buffer.order>>28)!=0xe||buffer.warp); // A deformed face's positions are in its stream only.
    for(unsigned n=0;n<3;++n){
        const auto* t=textures[n];if(!t)continue;
        const bool video=inVideo(t->data);assert((video||contains(t->data))&&visible(t->data));held.push_back(t->data);
        assert(!video||n!=1||(t->fmt!=GPU_ETC1&&t->fmt!=GPU_L4&&t->fmt!=GPU_A4)); // 3dbrew's pitfall (I-MEM-13).
    }
    if(traceDraws){
        assert(traceSize<drawTrace.size());auto& row=drawTrace[traceSize++];
        row.count=unsigned(count);row.constant=env[0].color;row.projectionX=uniforms[48][0];
        row.vertices=buffer.data;row.indices=ix;row.stride=buffer.stride;row.shader=selectedShader;
        row.primitive=unsigned(mode);
        for(unsigned n=0;n<3;++n){row.images[n]=textures[n]?textures[n]->data:nullptr;row.sampling[n]=textures[n]?textures[n]->param:0;}
    }
    ++draws;++pendingDraws;if(seen)seen();
}
}
#include "c3d_model.hpp"
inline void C3D_DrawElements(GPU_Primitive_t mode,int count,int type,const void* ix){
    nativeMock::recordDraw(mode,count,type,ix);
    nativeMock::c3d::updateContext();nativeMock::c3d::packet(ix,unsigned(count),mode);
}
