#include "snapshot_layout.hpp"
#include "fog_mode.hpp"
#include "renderer.hpp"
// Generated in every build (Tools/3ds/point_program.py).
extern const unsigned char native_points_projective_shader[],native_points_rigid_projective_shader[];
extern const unsigned int native_points_projective_shader_size,native_points_rigid_projective_shader_size;
// Generated in every build (Tools/3ds/compact_rigid.py).
extern const unsigned char native_short_rigid_shader[],native_short_rigid_uv_shader[],native_short_rigid_projective_shader[];
extern const unsigned int native_short_rigid_shader_size,native_short_rigid_uv_shader_size,native_short_rigid_projective_shader_size;
// The rigid world program with bool and loop uniforms (Tools/3ds/fast_world.py):
// regular slot 5, diagnostic slot 17. Every build.
extern const unsigned char native_fast_rigid_projective_shader[];
extern const unsigned int native_fast_rigid_projective_shader_size;
// Camera-facing quads built by the vertex unit (native/billboard.v.pica):
// regular slot 6, diagnostic slot 18.
extern const unsigned char native_billboard_shader[];
extern const unsigned int native_billboard_shader_size;
#include "fast_world.hpp"
// The emit laps (DUSK_EMIT_LAP) expand to nothing outside console diagnostic builds.
#include "model_profile.hpp"
#include "level_map.hpp"
#if defined(DUSK_GAME_DIAGNOSTICS)
#include "chain_draw.hpp"
extern const unsigned char native_distance_projective_shader[],native_distance_rigid_projective_shader[];
extern const unsigned int native_distance_projective_shader_size,native_distance_rigid_projective_shader_size;
extern const unsigned char native_mask_weighted_shader[],native_mask_rigid_shader[];
extern const unsigned int native_mask_weighted_shader_size,native_mask_rigid_shader_size;
extern const unsigned char native_paired_projective_shader[],native_paired_rigid_projective_shader[];
extern const unsigned int native_paired_projective_shader_size,native_paired_rigid_projective_shader_size;
extern const unsigned char native_fogtable_rigid_projective_shader[],native_eachlight_rigid_projective_shader[];
extern const unsigned int native_fogtable_rigid_projective_shader_size,native_eachlight_rigid_projective_shader_size;
#endif
#include "cooked_model.hpp"
#include "split_bounds.hpp"
#include "zero_uv.hpp"
#include "warp_run.hpp"
#include "light_bound.hpp"
#if defined(DUSK_GAME_DIAGNOSTICS)
#include "light_history.hpp"
#include "edge_planes.hpp"
#include "temporal_visibility.hpp"
#endif
#include "../runtime/stereo.hpp"
#include "../runtime/pose_frames.hpp"
#include <cstdlib>
#include "pack.hpp"
#if defined(__3DS__)
#include "../runtime/ctru_abi.hpp"
#include "../runtime/c3d_context.hpp"
#include "../runtime/guarded_draw_ctru.hpp"
extern "C" void OSReport(const char*,...);
#endif
#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>
namespace {
unsigned shaderIndex(bool rigid,bool uv,bool world){
#if defined(DUSK_GAME_DIAGNOSTICS)
    // The regular build has the point programs in slots 4 and 5.
    if(world && dusk::pica::profile::pointProgram.load(std::memory_order_relaxed)){
        if(dusk::pica::profile::pairedLights.load(std::memory_order_relaxed))return rigid?16u:15u;
        if(!rigid)return 9u;
        return dusk::pica::profile::compactRigid.load(std::memory_order_relaxed)?8u:10u;
    }
    if(!world && rigid && dusk::pica::profile::compactRigid.load(std::memory_order_relaxed))return uv?7u:6u;
#endif
    return (rigid?1u:0u)+(world?4u:uv?2u:0u);
}
bool inVram([[maybe_unused]] const void* p){
#if defined(__3DS__)
    const auto a=reinterpret_cast<std::uintptr_t>(p);
    return a>=0x1F000000u&&a<0x1F600000u;
#else
    return nativeMock::inVideo(p);
#endif
}
}

extern const unsigned char native_scene_shader[];
extern const unsigned int native_scene_shader_size;
extern const unsigned char native_scene_rigid_shader[];
extern const unsigned int native_scene_rigid_shader_size;
extern const unsigned char native_scene_uv_shader[];
extern const unsigned int native_scene_uv_shader_size;
extern const unsigned char native_scene_rigid_uv_shader[];
extern const unsigned int native_scene_rigid_uv_shader_size;
extern const unsigned char native_scene_projective_shader[];
extern const unsigned int native_scene_projective_shader_size;
extern const unsigned char native_scene_rigid_projective_shader[];
extern const unsigned int native_scene_rigid_projective_shader_size;
namespace dusk::pica {
namespace {
constexpr GPU_TEVSRC sources[]{GPU_PRIMARY_COLOR,GPU_TEXTURE0,GPU_TEXTURE1,GPU_TEXTURE2,GPU_CONSTANT,GPU_PREVIOUS,GPU_PREVIOUS_BUFFER};
constexpr GPU_COMBINEFUNC functions[]{GPU_REPLACE,GPU_MODULATE,GPU_ADD,GPU_ADD_SIGNED,GPU_INTERPOLATE,GPU_SUBTRACT,GPU_DOT3_RGB,GPU_MULTIPLY_ADD,GPU_ADD_MULTIPLY};
constexpr GPU_TEVOP_RGB rgbOps[]{GPU_TEVOP_RGB_SRC_COLOR,GPU_TEVOP_RGB_ONE_MINUS_SRC_COLOR,GPU_TEVOP_RGB_SRC_ALPHA,GPU_TEVOP_RGB_ONE_MINUS_SRC_ALPHA,GPU_TEVOP_RGB_SRC_R,GPU_TEVOP_RGB_ONE_MINUS_SRC_R,GPU_TEVOP_RGB_SRC_G,GPU_TEVOP_RGB_ONE_MINUS_SRC_G,GPU_TEVOP_RGB_SRC_B,GPU_TEVOP_RGB_ONE_MINUS_SRC_B};
constexpr GPU_TESTFUNC tests[]{GPU_NEVER,GPU_ALWAYS,GPU_EQUAL,GPU_NOTEQUAL,GPU_LESS,GPU_LEQUAL,GPU_GREATER,GPU_GEQUAL};
constexpr GPU_TEXTURE_WRAP_PARAM wraps[]{GPU_CLAMP_TO_EDGE,GPU_REPEAT,GPU_MIRRORED_REPEAT};
constexpr GPU_TEXTURE_FILTER_PARAM filters[]{GPU_NEAREST,GPU_LINEAR,GPU_LINEAR};
constexpr GPU_TEXCOLOR formats[]{GPU_RGBA8,GPU_RGB565,GPU_ETC1,GPU_ETC1A4,GPU_LA8,GPU_L8,GPU_RGBA5551,GPU_LA4};
void setSampling(C3D_Tex& tex,const TextureInfo& info){
    C3D_TexSetFilter(&tex,info.linear?GPU_LINEAR:GPU_NEAREST,info.linear?GPU_LINEAR:GPU_NEAREST);
    C3D_TexSetFilterMipmap(&tex,info.linear?GPU_LINEAR:GPU_NEAREST);
    C3D_TexSetWrap(&tex,wraps[unsigned(info.wrapS)],wraps[unsigned(info.wrapT)]);
}
// createTexture's result for texels already in their place: Citro3D 1.7.1's
// C3D_TexInitWithParams without its allocation.
C3D_Tex placedTexture(const TextureInfo& info,void* texels){
    auto level0=info;level0.mipLevels=1;
    C3D_Tex tex{};
    tex.data=texels;tex.size=textureBytes(level0);
    tex.width=info.width;tex.height=info.height;tex.maxLevel=u8(info.mipLevels-1);
    tex.fmt=formats[unsigned(info.format)];
    tex.param=GPU_TEXTURE_MODE(GPU_TEX_2D);
    if(tex.fmt==GPU_ETC1)tex.param|=GPU_TEXTURE_ETC1_PARAM;
    setSampling(tex,info);
    return tex;
}
constexpr GPU_BLENDEQUATION blendEquations[]{GPU_BLEND_ADD,GPU_BLEND_SUBTRACT,GPU_BLEND_REVERSE_SUBTRACT,GPU_BLEND_MIN,GPU_BLEND_MAX};
// Word-wise equality, inlined (a libc memcmp call per row or texture costs
// more than the Citro3D setter it would skip). The words stand for floats and
// pointers, and their type says so: through a plain std::uint32_t the compiler
// may take what was just stored in a row for not seen here and compare the
// values the row was made with. The build guided by the console's counts did:
// the plants kept the row of the draw before them and came out white
// (I-BUILD-13, Tools/3ds/test_row_words.py). `auto` drops the attribute.
using AnyWord=std::uint32_t __attribute__((__may_alias__));
template<class T> inline bool sameWords(const T& a,const T& b){
    static_assert(sizeof(T)%4==0);
    const AnyWord* x=reinterpret_cast<const AnyWord*>(&a);const AnyWord* y=reinterpret_cast<const AnyWord*>(&b);
    for(unsigned i=0;i<sizeof(T)/4;++i)if(x[i]!=y[i])return false;
    return true;
}
constexpr GPU_BLENDFACTOR blendFactors[]{GPU_ZERO,GPU_ONE,GPU_SRC_COLOR,GPU_ONE_MINUS_SRC_COLOR,GPU_DST_COLOR,GPU_ONE_MINUS_DST_COLOR,GPU_SRC_ALPHA,GPU_ONE_MINUS_SRC_ALPHA,GPU_DST_ALPHA,GPU_ONE_MINUS_DST_ALPHA};
}
// What the direct path (directDraw) needs from Citro3D: its flags and the
// values its setters stored, its flush, the command buffer, and the draw
// through the GPU guard. The console reads Citro3D 1.7.1's context
// (runtime/c3d_context.hpp); the host test reads its model of the same
// (tests/native_engine_stubs/c3d_model.hpp).
namespace citro {
using direct::u32;
#if defined(__3DS__)
using namespace dusk::native::c3d;
inline bool available(){return contextRecognised();}
inline unsigned refusal(){return contextRefusal();}
inline u32& flags(){return context().flags;}
// Anything C3Di_UpdateContext would send besides the groups directDraw
// sends itself: other groups (frame buffer, viewport, scissor, program,
// attributes, combiner buffer, fog table, lighting...), uniforms a setter
// left dirty, fixed attributes. A fog table bound while fog is off stays
// pending in Citro3D (it sends it only with fog on): not a reason.
inline bool othersPending(u32 f){
    const auto& c=context();
    u32 rest=f&~(flagActive|flagDrawUsed|flagBufInfo|flagEffect|flagTexAll|flagTexEnvAll);
    if((rest&flagFogLut)&&(c.texEnvBuf&7)==GPU_NO_FOG)rest&=~flagFogLut;
    if(rest||c.lightEnv||c.fixedAttribDirty||C3D_BoolUnifsDirty[0]||C3D_BoolUnifsDirty[1])return true;
    // 2 x 96 and 2 x 4 one-byte flags, read as words, eight at a time.
    static_assert(sizeof(C3D_IVUnifDirty)==8&&sizeof(C3D_FVUnifDirty)%32==0);
    const auto word=[](const void* p,unsigned n){u32 w;std::memcpy(&w,static_cast<const char*>(p)+4*n,4);return w;};
    u32 any=word(C3D_IVUnifDirty,0)|word(C3D_IVUnifDirty,1);
#pragma GCC unroll 1
    for(unsigned n=0;n<sizeof(C3D_FVUnifDirty)/4;n+=8)
        any|=word(C3D_FVUnifDirty,n)|word(C3D_FVUnifDirty,n+1)|word(C3D_FVUnifDirty,n+2)|word(C3D_FVUnifDirty,n+3)|
             word(C3D_FVUnifDirty,n+4)|word(C3D_FVUnifDirty,n+5)|word(C3D_FVUnifDirty,n+6)|word(C3D_FVUnifDirty,n+7);
    return any!=0;
}
inline void flush(){C3Di_UpdateContext();}
#if defined(DUSK_GAME_DIAGNOSTICS)
// The causes othersPending saw (EmitParts::why's order); cube
// maps are added by the caller.
inline unsigned pendingWhy(u32 f){
    const auto& c=context();
    u32 rest=f&~(flagActive|flagDrawUsed|flagBufInfo|flagEffect|flagTexAll|flagTexEnvAll);
    if((rest&flagFogLut)&&(c.texEnvBuf&7)==GPU_NO_FOG)rest&=~flagFogLut;
    unsigned why=0;
    if(rest&BIT(2))why|=1u<<0;
    if(rest&(BIT(5)|BIT(6)|BIT(7)))why|=1u<<1;
    if(rest&BIT(8))why|=1u<<2;
    if(rest&BIT(9))why|=1u<<3;
    if((rest&BIT(10))||c.lightEnv)why|=1u<<4;
    if(rest&flagVshCode)why|=1u<<5;
    if(rest&flagFogLut)why|=1u<<6;
    if(rest&~u32(BIT(2)|BIT(5)|BIT(6)|BIT(7)|BIT(8)|BIT(9)|BIT(10)|flagVshCode|flagFogLut))why|=1u<<7;
    if(c.fixedAttribDirty)why|=1u<<9;
    if(C3D_BoolUnifsDirty[0]||C3D_BoolUnifsDirty[1])why|=1u<<10;
    u32 rows[sizeof(C3D_FVUnifDirty)/4],ints[sizeof(C3D_IVUnifDirty)/4];
    std::memcpy(rows,C3D_FVUnifDirty,sizeof(rows));std::memcpy(ints,C3D_IVUnifDirty,sizeof(ints));
    u32 anyRow=0,anyInt=0;for(const u32 w:rows)anyRow|=w;for(const u32 w:ints)anyInt|=w;
    if(anyInt)why|=1u<<10;
    if(anyRow)why|=1u<<11;
    return why;
}
#endif
inline void markRowDirty(unsigned at){C3D_FVUnifDirty[GPU_VERTEX_SHADER][at]=true;}
// The fast world program's bools and loop counter i0 in Citro3D's
// copies (C3D_BoolUnifSet's and C3D_IVUnifSet's), which always hold what the
// GPU is to hold (the GX path compares with them, Citro3D's restore sends
// them). Their dirty flags are set only when Citro3D is to send the words.
inline std::uint16_t bools(){return std::uint16_t(C3D_BoolUnifs[GPU_VERTEX_SHADER]&fast_world::mask);}
inline void setBools(std::uint16_t bits){auto& b=C3D_BoolUnifs[GPU_VERTEX_SHADER];b=std::uint16_t((b&~fast_world::mask)|bits);}
inline u32 boolWord(){return 0x7FFF0000u|C3D_BoolUnifs[GPU_VERTEX_SHADER];}
inline void markBools(){C3D_BoolUnifsDirty[GPU_VERTEX_SHADER]=true;}
inline void setLoop(u32 word){C3D_IVUnif[GPU_VERTEX_SHADER][0]=word;}
inline u32 loopWord(){return C3D_IVUnif[GPU_VERTEX_SHADER][0];}
inline void markLoop(){C3D_IVUnifDirty[GPU_VERTEX_SHADER][0]=true;}
inline void syncRow(unsigned at,const Row& x){auto& r=C3D_FVUnif[GPU_VERTEX_SHADER][at];r.x=x[0];r.y=x[1];r.z=x[2];r.w=x[3];}
inline u32 bufferLocation(){return context().bufInfo.base_paddr>>3;}
inline const u32* bufferTable(){
    static_assert(sizeof(context().bufInfo.buffers)==36*sizeof(u32));
    return reinterpret_cast<const u32*>(context().bufInfo.buffers);
}
inline unsigned bufferUsed(){return 3*unsigned(context().bufInfo.bufCount);}
// The table's first buffer lies elsewhere now: BufInfo_Add's address alone.
inline bool moveBuffer(const void* p){
    auto& b=context().bufInfo;const u32 at=osConvertVirtToPhys(p);
    if(at<b.base_paddr)return false;
    b.buffers[0].offset=at-b.base_paddr;flags()|=flagBufInfo;return true;
}
inline direct::Effect effect(){
    const auto& e=context().effect;
    return {e.fragOpMode,e.fragOpShadow,e.zScale,e.zOffset,e.cullMode,e.zBuffer,e.earlyDepth,e.earlyDepthFunc,e.earlyDepthRef,
            e.alphaTest,e.stencilMode,e.stencilOp,e.depthTest,e.blendClr,e.alphaBlend,e.clrLogicOp};
}
inline const void* bound(unsigned n){return context().tex[n];}
// C3D_TexBind(n,nullptr) reads tex->param for n>0; Citro3D itself turns a
// unit off when its slot is empty (C3Di_UpdateContext).
inline void unbind(unsigned n){context().tex[n]=nullptr;flags()|=flagTex(n);}
// C3Di_SetTex's words for a 2D unit; false for a cube map (ten registers:
// Citro3D sends those).
inline bool unitWords(unsigned n,direct::UnitWords& w){
    const C3D_Tex* t=context().tex[n];
    const auto type=(t->param>>28)&7;
    if(type==GPU_TEX_CUBE_MAP||type==GPU_TEX_SHADOW_CUBE)return false;
    w={t->border,t->dim,t->param,t->lodParam,osConvertVirtToPhys(t->data)>>3,u32(t->fmt)};
    return true;
}
inline u32& texConfig(){return context().texConfig;}
inline u32 texShadow(){return context().texShadow;}
inline void stageWords(unsigned n,direct::StageWords& w){std::memcpy(w.data(),&context().texEnv[n],sizeof(w));}
inline direct::Span span(){return {gpuCmdBuf,gpuCmdBufSize,gpuCmdBufOffset};}
inline void commit(const direct::Span& s){GPUCMD_SetBufferOffset(s.offset);}
// C3D_DrawElements's words after its context update (pica_indexed), for this
// draw's index buffer; nothing when the indices lie below the buffer base
// (C3D_DrawElements returns there too). Issued by the guard, which may run
// it a second time (stereo left eye, an isolated canary).
#if defined(DUSK_GAME_DIAGNOSTICS)
// When the last packet began and ended (emit timers on).
inline std::uint64_t packetIn{},packetOut{};
#endif
void packetWords(GPU_Primitive_t primitive,int count,const void* indices){
    const u32 pa=osConvertVirtToPhys(indices),base=context().bufInfo.base_paddr;
    if(pa<base)return;
    auto s=span();
#if defined(DUSK_GAME_DIAGNOSTICS)
    const bool strip=primitive==GPU_TRIANGLE_STRIP;
#else
    (void)primitive;
    constexpr bool strip=false;
#endif
    if(!direct::drawPacket(s,(pa-base)|0x80000000u,u32(count),strip))return;
    commit(s);flags()|=flagDrawUsed;
}
void packet(GPU_Primitive_t primitive,int count,int,const void* indices){
#if defined(DUSK_GAME_DIAGNOSTICS)
    const bool timed=profile::emitTimers.load(std::memory_order_relaxed);
    if(timed)packetIn=dusk::native::gxProfileTick();
    packetWords(primitive,count,indices);
    if(timed)packetOut=dusk::native::gxProfileTick();
#else
    packetWords(primitive,count,indices);
#endif
}
inline void issue(unsigned count,const void* indices,GPU_Primitive_t mode){
    dusk::native::guardedDrawElements(mode,int(count),C3D_UNSIGNED_SHORT,indices,packet);
}
#else
using namespace nativeMock::c3d;
#endif
}
bool Renderer::owner(){
    if(!ready)return fail(Error::protocol);
    const void* self=getThreadLocalStorage();
    return self==ownerTls||self==borrowerTls.load(std::memory_order_relaxed)?true:fail(Error::wrongThread);
}
bool Renderer::writable(){if(!owner())return false;return !open||!emitted||admittingFreshAsset?true:fail(Error::protocol);}
void Renderer::discardShaders(){
    for(unsigned i=0;i<programCount;++i){
        if(programInitialized[i]){shaderProgramFree(&programs[i]);programInitialized[i]=false;}
        if(binaries[i]){DVLB_Free(binaries[i]);binaries[i]=nullptr;}
        uniformLocations[i]=-1;
    } if(straightBinary){DVLB_Free(straightBinary);straightBinary=nullptr;}
}
bool Renderer::initialize(const Limits& cfg){
    if(ready)return fail(Error::protocol);
    // Budgets include retired resources, until a real completed frame boundary.
    if(!cfg.meshBytes||cfg.textureBytes<256||cfg.transientBytes<256||cfg.meshBytes>64u<<20||cfg.textureBytes>64u<<20||cfg.transientBytes>4u<<20||
       !cfg.drawsPerFrame||cfg.drawsPerFrame>4096||cfg.commandBytes<(cfg.ensureWords?36864:32768+std::size_t(cfg.drawsPerFrame)*4096))return fail(Error::budget);
    // Slots 4 and 5 hold the world-lit programs. A regular build loads the
    // programs that compute the cone term only for spot lights (exact). The
    // diagnostic build keeps the general programs there as the A control and
    // the same point programs in slots 9 and 10 (shaderIndex). Slot 17 holds
    // the fast form of slot 8 (A/B "fastworld", emit), slots 19 and 20 the
    // controls of its fog and of its lights (A/B "fogtable" and "eachlight").
#if defined(DUSK_GAME_DIAGNOSTICS)
    const unsigned char* blobs[]{native_scene_shader,native_scene_rigid_shader,native_scene_uv_shader,native_scene_rigid_uv_shader,native_scene_projective_shader,native_scene_rigid_projective_shader
        ,native_short_rigid_shader,native_short_rigid_uv_shader,native_short_rigid_projective_shader
        ,native_points_projective_shader,native_points_rigid_projective_shader
        ,native_distance_projective_shader,native_distance_rigid_projective_shader
        ,native_mask_weighted_shader,native_mask_rigid_shader
        ,native_paired_projective_shader,native_paired_rigid_projective_shader
        ,native_fast_rigid_projective_shader
        ,native_billboard_shader
        ,native_fogtable_rigid_projective_shader,native_eachlight_rigid_projective_shader
    };
    const unsigned sizes[]{native_scene_shader_size,native_scene_rigid_shader_size,native_scene_uv_shader_size,native_scene_rigid_uv_shader_size,native_scene_projective_shader_size,native_scene_rigid_projective_shader_size
        ,native_short_rigid_shader_size,native_short_rigid_uv_shader_size,native_short_rigid_projective_shader_size
        ,native_points_projective_shader_size,native_points_rigid_projective_shader_size
        ,native_distance_projective_shader_size,native_distance_rigid_projective_shader_size
        ,native_mask_weighted_shader_size,native_mask_rigid_shader_size
        ,native_paired_projective_shader_size,native_paired_rigid_projective_shader_size
        ,native_fast_rigid_projective_shader_size
        ,native_billboard_shader_size
        ,native_fogtable_rigid_projective_shader_size,native_eachlight_rigid_projective_shader_size
    };
#else
    // Rigid slots 1, 3 and 5 hold the compact single-weight forms (exact);
    // slot 5 its fast form with bool and loop uniforms.
    const unsigned char* blobs[]{native_scene_shader,native_short_rigid_shader,native_scene_uv_shader,native_short_rigid_uv_shader,
        native_points_projective_shader,native_fast_rigid_projective_shader,native_billboard_shader};
    const unsigned sizes[]{native_scene_shader_size,native_short_rigid_shader_size,native_scene_uv_shader_size,native_short_rigid_uv_shader_size,
        native_points_projective_shader_size,native_fast_rigid_projective_shader_size,native_billboard_shader_size};
#endif
    static_assert(std::size(blobs)==programCount && std::size(sizes)==programCount);
    for(unsigned i=0;i<programCount;++i){
        binaries[i]=DVLB_ParseFile(reinterpret_cast<u32*>(const_cast<unsigned char*>(blobs[i])),sizes[i]);
        if(!binaries[i]){discardShaders();return fail(Error::allocation);}
        if(R_FAILED(shaderProgramInit(&programs[i]))){discardShaders();return fail(Error::backend);}
        programInitialized[i]=true;
        if(R_FAILED(shaderProgramSetVsh(&programs[i],&binaries[i]->DVLE[0]))){discardShaders();return fail(Error::backend);}
        uniformLocations[i]=shaderInstanceGetUniformLocation(programs[i].vertexShader,"u");
        const int rows=i==billboardSlot?52:i<2||i==6||i==13||i==14?57:i<4||i==7?64:95;
        if(uniformLocations[i]<0||uniformLocations[i]+rows>96){discardShaders();return fail(Error::backend);}
    }
    loadStraight(); // The billboard streams follow the transient budget in the same block.
    const std::size_t boardOffset=align16(cfg.transientBytes);
    transient=static_cast<std::byte*>(linearMemAlign(boardOffset+boardCornerBytes+boardIndexBytes,16));
    if(!transient){discardShaders();return fail(Error::allocation);}
    {
        auto* corners=transient+boardOffset;
        std::uint16_t indices[6];
        for(unsigned q=0;q<maxBillboards;++q){
            for(unsigned k=0;k<4;++k){const std::uint8_t c[4]{std::uint8_t(k),0,0,0};std::memcpy(corners+16*q+4*k,c,4);}
            const auto base=std::uint16_t(4*q);
            indices[0]=base;indices[1]=std::uint16_t(base+1);indices[2]=std::uint16_t(base+2);
            indices[3]=base;indices[4]=std::uint16_t(base+2);indices[5]=std::uint16_t(base+3);
            std::memcpy(corners+boardCornerBytes+12*q,indices,12);
        }
        boardCorners=corners;boardIndices=reinterpret_cast<const std::uint16_t*>(corners+boardCornerBytes);
        if(R_FAILED(GSPGPU_FlushDataCache(corners,boardCornerBytes+boardIndexBytes))){
            linearFree(transient);transient=nullptr;boardCorners=nullptr;boardIndices=nullptr;discardShaders();return fail(Error::publication);
        }
    }
    if(!C3D_TexInit(&unusedSampler,8,8,GPU_RGBA8)){
        linearFree(transient);transient=nullptr;boardCorners=nullptr;boardIndices=nullptr;discardShaders();return fail(Error::allocation);
    }
    // A horizontal grayscale ramp in the existing placeholder image.
    // Every row is identical. Alpha stays opaque. Only fog consumes it.
    for(unsigned i=0;i<64;++i){
        const unsigned x=(i&1)|((i>>1)&2)|((i>>2)&4);
        static_cast<u32*>(unusedSampler.data)[i]=((x*255+3)/7)*0x01010100u|255u;
    }
    if(R_FAILED(GSPGPU_FlushDataCache(unusedSampler.data,256))){
        C3D_TexDelete(&unusedSampler);linearFree(transient);transient=nullptr;boardCorners=nullptr;boardIndices=nullptr;discardShaders();return fail(Error::publication);
    }
    C3D_TexSetFilter(&unusedSampler,GPU_LINEAR,GPU_LINEAR);
    C3D_TexSetWrap(&unusedSampler,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
    limits=cfg;stats={};stats.textureBytes=256;ownerTls=getThreadLocalStorage();ready=true;failure=Error::none;
#if !defined(__3DS__)
    // The host tests run once with each mode (test_native_engine.py).
    if(const char* mode=std::getenv("DUSK_KEPT_DRAWS"))keptWanted.store(std::uint8_t(std::atoi(mode)),std::memory_order_relaxed);
#endif
    // Checked at the first draw (directDraw), inside a frame: at start-up
    // libctru may still write another command buffer.
    direct=cfg.directCommands;directRecognised=false;directChecks=0;directShadow.forget();directRows={};
    // The slot of the chains' image is taken now: the drawing side makes that
    // image in the middle of a picture (beginChain), when the owner may be
    // looking for a free one (admitTexture).
    textures[0].live=true;chainTexture={token(textures[0],0)};
    return true;
}
void Renderer::freeBounds(Mesh& mesh){
#if defined(DUSK_GAME_DIAGNOSTICS) || defined(DUSK_TEST_ORDERED_STRIP)
    if(mesh.alternate.strip){
        strips::trial.upload.current-=unsigned(align16(mesh.alternate.length*2));
        mesh.alternate={};
    }
#endif
    if(mesh.fine)extraBoundsBytes-=visibility::fineCount(mesh.info.indices)*sizeof(visibility::Box);
    mesh.fine=false;
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(mesh.spatial){
        spatialBytes-=visibility::Clusters::bytes(mesh.info.indices/3);
        std::free(mesh.spatial);
        mesh.spatial=nullptr;
    }
#endif
    std::free(mesh.bounds);
    mesh.bounds=nullptr;
}
// The intermediate chains' colour buffer (beginChain), in VRAM.
C3D_RenderTarget* Renderer::makeChainTarget(){return C3D_RenderTargetCreate(240,400,GPU_RB_RGBA8,C3D_DEPTHTYPE(-1));}
// VideoImages (renderer.hpp).
void* Renderer::linearBytes(const Texture& t){return t.other&&inVram(t.value.data)?t.other:t.value.data;}
void Renderer::giveCopy(void* p){if(loan.holds(p))loan.give(p);else vramFree(p);}
bool Renderer::copyAcross(const void* linear,void* video,std::size_t bytes){
    // The linear bytes were flushed when the image or the mesh was made.
    return (!limits.reserveCapture||limits.reserveCapture())&&
        !R_FAILED(GX_TextureCopy(static_cast<u32*>(const_cast<void*>(linear)),0,static_cast<u32*>(video),0,bytes,8));
}
bool Renderer::placeCopy(Texture& t){
    if(t.other||inVram(t.value.data)||!t.bytes||t.bytes%16)return false;
    void* copy=twoEyes?nullptr:loan.take(t.bytes);
    if(!copy&&videoFits(t.bytes,vramSpaceFree()))copy=vramMemAlign(t.bytes,0x80);
    if(!copy&&makeRoom(t)&&!(copy=vramMemAlign(t.bytes,0x80)))t.crowded=copyGaps=true; // Something else lies between them.
    if(!copy)return false;
    if(!copyAcross(t.value.data,copy,t.bytes)){giveCopy(copy);return false;}
    t.other=copy;t.copy=Copy::made;
    if(copiesRead)std::swap(t.value.data,t.other);
    ++stats.videoImages;stats.videoBytes+=t.bytes;return true;
}
void Renderer::dropCopy(Texture& t){
    if(!t.other)return;
    void* const linear=linearBytes(t);void* const copy=t.value.data==linear?t.other:t.value.data;
    t.value.data=linear;t.other=nullptr;t.copy=Copy::never;
    giveCopy(copy);copyFreed=true;--stats.videoImages;stats.videoBytes-=t.bytes;
}
bool Renderer::makeRoom(Texture& t){
    if(!copiesByNeed||t.crowded)return false;
    // The stretch of neighbours that costs the others least, in need times bytes
    // and nothing for those out of sight, and less than t brings. All of the
    // others going, as before, left the picture without images for one that
    // often found no piece large enough even so.
    const auto free=vramSpaceFree();const auto at=copiesByAddress();
    const auto cost=[&](const Texture& o){return resting(o)?0ull:std::uint64_t(o.need)*o.bytes;};
    const auto least=cheapestStretch(at.size(),t.bytes,free>videoReserve?free-videoReserve:0,std::uint64_t(t.need)*t.bytes,
        [&](std::size_t n){
            const auto& o=*at[n].second;return CopyPlace{at[n].first,o.bytes,cost(o),o.need<t.need||resting(o)};});
    if(!least.count){
        // Bytes enough in pieces: closeGaps() makes one of them.
        std::size_t room=free;
        for(const auto& [_,o]:at)if(o->need<t.need||resting(*o))room+=o->bytes;
        copyGaps|=videoFits(t.bytes,room);return false;
    }
    for(auto n=least.first;n<least.first+least.count;++n){
        auto& o=*at[n].second;const bool gone=resting(o);dropCopy(o);
        o.copy=gone?Copy::undrawn:Copy::refused;copyRefused|=!gone; // Gone: it asks again when it is drawn.
    }
    return true;
}
// The bytes of a part of a mesh and where they start, in linear memory. Motion
// samples stay there: a draw reads one frame of many.
static std::pair<std::size_t,std::size_t> partOf(const GeometryInfo& info,MeshPart part){
    const auto list=zero_uv::indexOffset(info);
    if(part==MeshPart::vertices)return {0,list};
    if(part==MeshPart::levels)return {zero_uv::levelOffset(info),info.levelBytes};
    return {list,align16(std::size_t(info.indices)*2)};
}
static constexpr std::uint32_t placedBytes(std::size_t bytes){return std::uint32_t((bytes+127)&~std::size_t(127));}
void Renderer::dropPart(unsigned slot,MeshPart part){
    auto& m=meshes[slot].payload;auto& copy=m.video[unsigned(part)];if(!copy)return;
    meshPlace.give(copy);copy=nullptr;--meshUse[slot].copies;
    --stats.videoMeshes;stats.videoMeshBytes-=partOf(m.info,part).second;
}
void Renderer::dropParts(unsigned slot){
    if(meshUse[slot].copies)for(unsigned k=0;k<meshParts;++k)dropPart(slot,MeshPart(k));
}
Renderer::DrawnMesh::DrawnMesh(Renderer& r,const Mesh& m,MeshHandle h):r(r){
    if(r.meshLevel==VideoMeshes::off)return;
    auto& d=r.drawnMesh;
    d.use=&r.meshUse[(h.value&slotMask)-1];d.from=reinterpret_cast<std::uintptr_t>(m.data);
    for(unsigned k=0;k<meshParts;++k){
        const auto [at,size]=partOf(m.info,MeshPart(k));d.end[k]=std::uint32_t(at+size);
        if(r.meshLevel>=(k?VideoMeshes::read:VideoMeshes::vertices))d.video[k]=static_cast<const std::byte*>(m.video[k]);
    }
}
void Renderer::chooseMeshes(){
    // A place full of gaps is filled again from its start, now and then.
    const bool again=meshGaps&&!(++meshChoices&7);
    if(again)meshGaps=false;
    meshPieces.clear();nextPiece=0;
    for(unsigned n=0;n<meshes.size();++n){
        auto& use=meshUse[n];if(use.idle())continue;
        if(again)dropParts(n);
        const auto& s=meshes[n];
        for(unsigned k=0;k<meshParts;++k){
            const auto part=MeshPart(k);const auto indices=use.settle(k);const bool placed=s.payload.video[k]!=nullptr;
            if(!indices&&!placed)continue;
            const auto bytes=placedBytes(partOf(s.payload.info,part).second);
            meshPieces.push_back({token(s,n),bytes,indices,worthOf(indices,bytes,placed),part,placed,false});
        }
    }
    choosePieces(meshPieces,meshRoom);lastPiece=meshPieces.size();
}
bool Renderer::dropPiece(){
    while(lastPiece){
        auto& p=meshPieces[--lastPiece];if(!p.placed||p.wanted)continue;
        p.placed=false;
        if(auto* s=lookup(meshes,p.mesh)){dropPart(unsigned(s-meshes.data()),p.part);return true;}
    }
    return false;
}
void Renderer::placeMeshes(){
    std::size_t bytes=0;unsigned made=0;
    for(;nextPiece<meshPieces.size()&&made<copiesAPicture&&bytes<copyBytesAPicture;++nextPiece){
        auto& p=meshPieces[nextPiece];if(!p.wanted||p.placed)continue;
        auto* s=lookup(meshes,p.mesh);if(!s)continue; // Released since.
        const auto [at,size]=partOf(s->payload.info,p.part);
        void* copy;while(!(copy=meshPlace.take(size))&&dropPiece()){}
        if(!copy){meshGaps=true;++stats.videoMeshRefused;continue;}
        if(!copyAcross(static_cast<std::byte*>(s->payload.data)+at,copy,size)){meshPlace.give(copy);return;} // Again in the next picture.
        s->payload.video[unsigned(p.part)]=copy;p.placed=true;++meshUse[unsigned(s-meshes.data())].copies;
        bytes+=size;++made;++stats.videoMeshes;stats.videoMeshBytes+=size;
    }
}
void Renderer::dropCopies(){for(auto& s:textures)if(auto& t=s.payload;t.other){dropCopy(t);t.copy=Copy::undrawn;}}
void Renderer::shareMeshes(){
    meshLevel=videoMeshes.load(std::memory_order_relaxed);
    if(meshLevel==VideoMeshes::off)return;
    const std::size_t room=videoMeshPlace.load(std::memory_order_relaxed)&~127u;
    if(meshPlaceAsked&&room!=meshAsked){
        // Another size (an A/B): everything out, and shared out again.
        for(unsigned n=0;n<meshes.size();++n)dropParts(n);
        dropCopies();
        if(meshMemory)vramFree(meshMemory);
        meshMemory=nullptr;meshPlace={};meshRoom=0;meshPlaceAsked=meshGaps=false;copyFreed=true;
        meshPieces.clear();nextPiece=lastPiece=0;
    }
    if(!meshPlaceAsked){
        meshPlaceAsked=true;meshAsked=room;
        if(videoFits(room,vramSpaceFree()))meshMemory=vramMemAlign(room,0x80);
        if(meshMemory){meshPlace.lend(meshMemory,room);meshRoom=room;}
    }
    if(!meshMemory)return;
    if(++meshPictures>=meshChoicePeriod){meshPictures=0;chooseMeshes();}
    placeMeshes();
}
void Renderer::makeCopies(){
    shareMeshes();closeGaps();
    const bool read=videoImages.load(std::memory_order_relaxed)==VideoImages::read;
    if(read!=copiesRead){
        copiesRead=read;
        for(auto& s:textures)if(s.payload.other)std::swap(s.payload.value.data,s.payload.other);
    }
    if(const bool need=imagesByNeed.load(std::memory_order_relaxed);need!=copiesByNeed){
        copiesByNeed=need; // Shared out again from nothing.
        for(auto& s:textures)if(auto& t=s.payload;t.other){dropCopy(t);t.copy=Copy::undrawn;}
    }
    if(const bool two=dusk::native::stereo::frameActive();two!=twoEyes){
        twoEyes=two;copyFreed=true;
        // The second eye takes its memory back. These images may get a copy
        // elsewhere, at their next draw as any other.
        if(two&&loan.usedBytes())for(auto& s:textures)if(auto& t=s.payload;t.other&&loan.holds(t.value.data==linearBytes(t)?t.other:t.value.data)){
            dropCopy(t);t.copy=Copy::undrawn;
        }
    }
    // Some image has no room: those nobody draws any more, of the rooms before
    // this one, give theirs up.
    if(!copyRefused)refusedPictures=0;
    else if(++refusedPictures>=copySearch){
        refusedPictures=0;
        for(auto& s:textures)if(auto& t=s.payload;t.other&&std::uint32_t(stats.frames)-t.drawn>=copyRest){dropCopy(t);t.copy=Copy::undrawn;}
    }
    if(copyFreed&&copyRefused){ // There may be room now.
        for(auto& s:textures)if(s.payload.copy==Copy::refused)s.payload.copy=Copy::undrawn;
        copyRefused=false;
    }
    copyFreed=false;
    if(!copiesQueued)return;
    // Its 384,000 bytes in one piece, before the images break up what is left.
    if(!chainTarget)chainTarget=makeChainTarget();
    std::size_t bytes=0;unsigned done=0,made=0;if(copiesByNeed)sortQueue();
    for(;done<copiesQueued&&made<copiesAPicture&&bytes<copyBytesAPicture;++done){
        auto* s=lookup(textures,copyQueue[done].value);
        if(!s||s->payload.copy!=Copy::queued)continue; // Released since.
        if(placeCopy(s->payload)){bytes+=s->payload.bytes;++made;}
        else{s->payload.copy=Copy::refused;copyRefused=true;++stats.videoRefused;}
    }
    std::copy(copyQueue.begin()+done,copyQueue.begin()+copiesQueued,copyQueue.begin());
    copiesQueued-=done;
}
void Renderer::collect(){
    // A picture begins here, whoever opens it (begin, GameDraw::beginExternalFrame).
    if(const unsigned mode=keptWanted.load(std::memory_order_relaxed);mode!=keptDraws){
        const bool set=setKeptDraws(mode);
        if(!set)keptWanted.store(keptDraws,std::memory_order_relaxed);
#if defined(__3DS__)
        OSReport("Native kept draws: mode %u, %u KB%s\n",unsigned(keptDraws),unsigned(states?keptStates*sizeof(KeptState)>>10:0),set?"":", no memory");
#endif
    }
    // Called only AFTER a successful NONBLOCK FrameBegin has drained the old
    // queue. Retired pointers are never freed on a busy/failed begin.
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(__3DS__)
    if(visibility::visibleLists.requested)visibility::visibleLists.fence();
#endif
    casterCount=casterRowCount=0;casterSlot=0;
    if(!toCollect)return;
    toCollect=false;
    bool freed=false;
    for(auto& s:meshes)if(s.retired){
        freed=true;
        const auto& m=s.payload.info;
        stats.meshBytes-=m.bytes;
        stats.meshBytesBeforePacking-=zero_uv::uncompressedBytes(m);
        const auto slot=unsigned(&s-meshes.data());dropParts(slot);meshUse[slot]={};
        if(!s.borrowed){freeBounds(s.payload);linearFree(s.payload.data);}
        recycle(s);
    }
    if(freed)cuts={}; // They know a mesh by its address.
    for(auto& s:textures)if(s.retired){stats.textureBytes-=s.payload.bytes;dropCopy(s.payload);if(!s.borrowed)C3D_TexDelete(&s.payload.value);recycle(s);}
    for(auto& s:materials)if(s.retired)recycle(s);
    for(auto& s:blocks)if(s.retired){linearFree(s.payload);recycle(s);}
}
bool Renderer::begin(C3D_RenderTarget* output){
    if(!owner())return false;
    if(open||!output||!output->frameBuf.colorBuf||!output->frameBuf.width||!output->frameBuf.height)return fail(Error::protocol);
    if(!C3D_FrameBegin(C3D_FRAME_NONBLOCK))return fail(Error::busy);
    collect();makeCopies();open=true;emitted=false;chainOpen=false;stats.frameDraws=0;stats.transientBytes=0;
    // The last picture's lists are all handed over (its end submitted them).
    pendingEnd.store(0,std::memory_order_relaxed);pendingBegin.store(~0u,std::memory_order_relaxed);
    stats.previousGpuMilliseconds=C3D_GetDrawingTime();stats.previousCpuMilliseconds=C3D_GetProcessingTime();
    if(!target(output)){C3D_FrameEnd(0);open=false;return false;}
    ++stats.frames;failure=Error::none;return true;
}
bool Renderer::target(C3D_RenderTarget* output){
    if(!owner())return false;
    if(!open||!output||!output->frameBuf.colorBuf||!output->frameBuf.width||!output->frameBuf.height)return fail(Error::protocol);
    if(!C3D_FrameDrawOn(output))return fail(Error::backend);
    width=output->frameBuf.width;height=output->frameBuf.height;activeTarget=output;passEmitted=false;
    hasDepth=output->frameBuf.depthBuf!=nullptr;forgetApplied();
#if defined(__3DS__)
    {const u32 color=dusk::native::abi::colorWriteMask(&output->frameBuf),depth=hasDepth?dusk::native::abi::depthWriteMask(&output->frameBuf):0;
     boundAccess={color,color,depth,depth};}
#endif
    if(fillProbe)C3D_SetScissor(GPU_SCISSOR_NORMAL,0,0,std::max(1u,width/fillProbe),std::max(1u,height/fillProbe));
    else C3D_SetScissor(GPU_SCISSOR_DISABLE,0,0,width,height);
    scissored=false;++stateSerial;return true;
}
bool Renderer::retarget(C3D_RenderTarget* output){
    const auto box=scissorBox;const bool had=scissored;
    if(!target(output))return false;
    if(had){C3D_SetScissor(GPU_SCISSOR_NORMAL,box[0],box[1],box[2],box[3]);scissorBox=box;scissored=true;}
    return true;
}
// An intermediate chain starts: its passes draw into the intermediate colour
// buffer with the main target's depth buffer (read-only: they never write
// depth), so every pass tests the authored comparison against the same depth.
bool Renderer::beginChain(){
    auto* main=activeTarget==chainTarget&&chainTarget?chainMain:activeTarget; // A chain left without its composite is dropped.
    chainOpen=false;
    if(!main||main->frameBuf.width!=240||main->frameBuf.height!=400||!main->frameBuf.depthBuf){++stats.intermediateRefused;return fail(Error::invalidAsset);}
#if defined(__3DS__)
    if(dusk::native::abi::colorFormat(&main->frameBuf)!=GPU_RB_RGBA8){++stats.intermediateRefused;return fail(Error::invalidAsset);}
#endif
    if(!chainTarget&&!(chainTarget=makeChainTarget())){++stats.intermediateRefused;return fail(Error::allocation);}
    if(auto* slot=lookup(textures,chainTexture.value);!slot->payload.value.data){
        // Not counted in the texture budget: a fixed engine resource, made
        // once (the linear 256x512 copy of the target's colour) in the slot
        // initialize kept for it.
        C3D_Tex tex{};
        if(!C3D_TexInit(&tex,256,512,GPU_RGBA8)){++stats.intermediateRefused;return fail(Error::allocation);}
        // Written only by the transfer engine: clean it once so no dirty CPU
        // line is ever evicted over a copy.
        std::memset(tex.data,0,tex.size);
        if(R_FAILED(GSPGPU_FlushDataCache(tex.data,tex.size))){C3D_TexDelete(&tex);++stats.intermediateRefused;return fail(Error::publication);}
        C3D_TexSetFilter(&tex,GPU_NEAREST,GPU_NEAREST);
        C3D_TexSetWrap(&tex,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
        slot->payload={tex,0};
    }
    // Borrowed for this chain only; the target never owns (or frees) it.
#if defined(__3DS__)
    dusk::native::abi::borrowDepth(&chainTarget->frameBuf,&main->frameBuf);
#else
    chainTarget->frameBuf.depthBuf=main->frameBuf.depthBuf;
#endif
    // The main target's colour and depth reach memory before the passes
    // read that depth through the other frame buffer.
    // A diagnostic frame may already have used every entry. Reserve a
    // split plus the following fill before issuing either command.
    if(limits.reserveCapture && !limits.reserveCapture())return fail(Error::budget);
    if(emitted)C3D_FrameSplit(GX_CMDLIST_FLUSH);
    if(!retarget(chainTarget))return false;
    chainMain=main;chainOpen=true;return true;
}
// The passes are done: copy the intermediate colour to the texture the
// composite samples (queued after the passes, like the clears), go back to
// the main target and give the composite its screen-position coordinates.
bool Renderer::composeChain(DrawUniforms& u,std::array<TextureHandle,3>& tx){
    if(!chainOpen||!chainTarget||!chainMain){++stats.intermediateRefused;return fail(Error::protocol);}
    chainOpen=false;
    auto* t=lookup(textures,chainTexture.value);if(!t)return fail(Error::invalidHandle);
    // The passes reach the colour buffer (the list ends with a frame-buffer
    // flush) before the transfer engine reads it; the composite's list comes
    // after the copy in the same GSP queue. Its texture units are bound anew
    // after retarget (forgetApplied), which clears the texture cache.
    if(limits.reserveCapture && !limits.reserveCapture())return fail(Error::budget);
    C3D_FrameSplit(GX_CMDLIST_FLUSH);
#if defined(__3DS__)
    GX_TextureCopy(static_cast<u32*>(chainTarget->frameBuf.colorBuf),GX_BUFFER_DIM(240*2,0),
                   static_cast<u32*>(t->payload.value.data),GX_BUFFER_DIM(240*2,16*2),240*400*4,8);
#endif
    if(!retarget(chainMain))return false;
    // Screen position -> intermediate texel. The 240x400 buffer's column c
    // and memory row r land at texel (c, r) of the 256x512 copy; t = 1 at
    // memory row 0, which is clip y = +1 (game_draw takeSnapshot, the shadow
    // image's v up): s = (x/w + 1) * 120/256, t = (312 + 200 y/w) / 512.
    const auto& vp=u.viewProjection;
    for(unsigned c=0;c<4;++c){
        u.projective.rows[0][c]=(vp[0][c]+vp[3][c])*(120.f/256.f);
        u.projective.rows[1][c]=vp[1][c]*(200.f/512.f)+vp[3][c]*(312.f/512.f);
        u.projective.rows[2][c]=vp[3][c];
    }
    u.projective.source=PositionSource::posed;u.projective.enabled=true;
    // Unit0's warps go with its coordinates; units 1-2 keep theirs.
    u.uvTransforms[0]=UvTransform::identity(0);
    unsigned kept=0;
    for(unsigned n=0;n<u.warpCount;++n)if(u.warps[n].unit!=0)u.warps[kept++]=u.warps[n];
    u.warpCount=std::uint8_t(kept);u.warpRefusals=0;
    tx[0]=chainTexture;++stats.intermediateChains;return true;
}
bool Renderer::clear(std::uint32_t color,std::uint32_t depth,bool colorBuffer,bool depthBuffer){
    if(!owner())return false;
    if(!open||passEmitted||(!colorBuffer&&!depthBuffer)||(depthBuffer&&!hasDepth))return fail(Error::protocol);
    // SDK clears enqueue a GSP fill immediately; prior draw commands otherwise
    // remain in the CPU command list until FrameEnd. Publish that list first
    // so a later pass clear cannot execute before the earlier pass's draws.
    // Native queue ordering only: no synchronous copy or blocking GPU wait.
    // A diagnostic frame may already have used every entry. Reserve a
    // split plus the following fill before issuing either command.
    if(limits.reserveCapture && !limits.reserveCapture())return fail(Error::budget);
    if(emitted)C3D_FrameSplit(GX_CMDLIST_FLUSH);
    C3D_RenderTargetClear(activeTarget,C3D_ClearBits((colorBuffer?C3D_CLEAR_COLOR:0)|(depthBuffer?C3D_CLEAR_DEPTH:0)),color,depth);
    ++stateSerial;
    return true;
}
bool Renderer::scissor(unsigned left,unsigned top,unsigned right,unsigned bottom){
    if(!owner())return false;
    if(!open||left>=right||top>=bottom||right>width||bottom>height)return fail(Error::invalidAsset);
    if(fillProbe){
        const unsigned w=std::max(1u,width/fillProbe),h=std::max(1u,height/fillProbe);
        const unsigned l=std::min(left,w-1),t=std::min(top,h-1);
        C3D_SetScissor(GPU_SCISSOR_NORMAL,l,t,std::max(l+1,std::min(right,w)),std::max(t+1,std::min(bottom,h)));
    }else C3D_SetScissor(GPU_SCISSOR_NORMAL,left,top,right,bottom);
    scissorBox={left,top,right,bottom};scissored=true;++stateSerial;return true;
}
bool Renderer::end(){
    if(!owner())return false;
    if(!open)return fail(Error::protocol);
    // This is the native 3DS queue flag, not a GameCube API. All vertex/texture
    // uploads were checked/flushed individually; flush only the command list.
    C3D_FrameEnd(GX_CMDLIST_FLUSH);open=false;failure=Error::none;return true;
}
MeshHandle Renderer::createMesh(std::span<const Vertex> v,std::span<const std::uint16_t> ix){
    if(!writable())return {};
    GeometryInfo info;if(!inspectGeometry(v,ix,info)){fail(Error::invalidAsset);return {};}
#if defined(DUSK_TEST_ZERO_UV)
    info.zeroUV=zero_uv::trial.enabled && zero_uv::eligible(std::as_bytes(v));
#endif
    return uploadMesh(std::as_bytes(v),std::as_bytes(ix),info);
}
MeshHandle Renderer::createMeshBytes(std::span<const std::byte> v,std::span<const std::byte> ix){
    if(!writable())return {};
    GeometryInfo info;if(!inspectPackedGeometry(v,ix,info)){fail(Error::invalidAsset);return {};}
    return uploadMesh(v,ix,info);
}
MeshHandle Renderer::uploadMesh(std::span<const std::byte> v,std::span<const std::byte> ix,const GeometryInfo& geometry,std::span<const std::byte> motion,std::span<const std::byte> levels){
    auto info=geometry;
    if(info.motionWidth&&!levels.empty()){fail(Error::invalidAsset);return {};}
    if(info.motionWidth){
        if(!info.rigidFirst||(info.motionWidth!=32&&info.motionWidth!=64&&info.motionWidth!=128&&info.motionWidth!=256)||
           motion.size()!=align16(info.vertices*4)*motionPhases(info.motionWidth)){fail(Error::invalidAsset);return {};}
        for(unsigned f=0;f<motionPhases(info.motionWidth);++f){
            const auto row=motion.subspan(f*align16(info.vertices*4));
            for(unsigned i=0;i<info.vertices;++i)
                if(row[i*4]!=std::byte{255}||row[i*4+3]!=std::byte{128}){fail(Error::invalidAsset);return {};}
        }
    }else if(!motion.empty()){fail(Error::invalidAsset);return {};}
    info.levelBytes=levels.size();
    info.bytes+=motion.size()+levels.size();
    if(info.zeroUV){
        if(!motion.empty()||v.size()!=std::size_t(info.vertices)*sizeof(Vertex)){
            fail(Error::invalidAsset);return {};
        }
        info.bytes=zero_uv::indexOffset(info)+align16(ix.size())+levels.size();
    }
    int i=vacant(meshes);if(i<0||info.bytes>limits.meshBytes-stats.meshBytes){exhausted=i<0?"Mesh handles":"Mesh bytes";fail(Error::budget);return {};}
    // CPU writes require linear memory. The application's VRAM mapping
    // is read-only. Let the caller reclaim caches on allocation pressure.
#if defined(DUSK_GAME_DIAGNOSTICS) || defined(DUSK_TEST_ORDERED_STRIP)
    strips::Staging extra;
    const auto originalBytes=info.bytes;
    unsigned append=0;
    if(!info.motionWidth&&strips::trial.requested){
        append=extra.build(ix,unsigned(limits.meshBytes-stats.meshBytes-info.bytes));
        info.bytes+=append;
    }
#endif
    void* data=linearMemAlign(info.bytes,16);
#if defined(DUSK_GAME_DIAGNOSTICS) || defined(DUSK_TEST_ORDERED_STRIP)
    if(!data&&append){
        append=0;info.bytes=originalBytes;++strips::trial.upload.limited;
        data=linearMemAlign(info.bytes,16);
    }
    if(append){
        auto* target=static_cast<std::byte*>(data)+originalBytes;
        std::memcpy(target,extra.data,extra.length*2);
        std::memset(target+extra.length*2,0,append-extra.length*2);
    }
#endif
    if(!data){fail(Error::allocation);return {};}
    if(info.zeroUV)zero_uv::store(static_cast<std::byte*>(data),v);
    else std::memcpy(data,v.data(),v.size());
    std::memcpy(static_cast<std::byte*>(data)+zero_uv::indexOffset(info),ix.data(),ix.size());
    if(!motion.empty())std::memcpy(static_cast<std::byte*>(data)+geometry.bytes,motion.data(),motion.size());
    if(!levels.empty())std::memcpy(static_cast<std::byte*>(data)+zero_uv::levelOffset(info),levels.data(),levels.size());
    if(R_FAILED(GSPGPU_FlushDataCache(data,info.bytes))){linearFree(data);fail(Error::publication);return {};}
    auto& s=meshes[i];s.payload={data,info};
#if defined(DUSK_GAME_DIAGNOSTICS) || defined(DUSK_TEST_ORDERED_STRIP)
    if(append){
        auto* base=static_cast<const std::byte*>(data);
        s.payload.alternate={reinterpret_cast<const std::uint16_t*>(base+zero_uv::indexOffset(info)),
                             reinterpret_cast<const std::uint16_t*>(base+originalBytes),info.indices,extra.length};
        auto& t=strips::trial.upload;
        ++t.selected;t.current+=append;t.peak=std::max(t.peak,t.current);
    }
#endif
    if(info.rigidFirst && !info.highestBone && !info.motionWidth && !info.deformed && info.indices>=96 &&
       visibility::count(info.indices)<=visibility::maxBlocks) {
        // Input spans have already passed index and vertex validation. A
        // failed optional allocation keeps the original resident draw.
        const auto bytes=visibility::count(info.indices)*sizeof(visibility::Box);
        // 24-index boxes follow the 96-index ones in the same allocation,
        // retired with their mesh. The total stays under 384 KiB; a mesh
        // over the limit keeps the 96-index boxes alone.
        const auto fineBytes=visibility::fineCount(info.indices)*sizeof(visibility::Box);
        if(info.indices>=384 && extraBoundsBytes+fineBytes<=(384u<<10)){
            s.payload.bounds=static_cast<visibility::Box*>(std::malloc(bytes+fineBytes));
            if(s.payload.bounds){
                s.payload.fine=true;
                extraBoundsBytes+=fineBytes;
#if defined(DUSK_GAME_DIAGNOSTICS)
                if(visibility::splitTrial.requested)++visibility::splitTrial.meshes;
                if(visibility::splitTrial.enabled){
                    visibility::splitBuild(s.payload.bounds+visibility::count(info.indices),v,ix);
                }else
#endif
                visibility::build<visibility::fineBlock>(s.payload.bounds+visibility::count(info.indices),v,ix);
            }
        }
        if(!s.payload.bounds)s.payload.bounds=static_cast<visibility::Box*>(std::malloc(bytes));
        if(s.payload.bounds){
            visibility::build(s.payload.bounds,v,ix);
            auto all=s.payload.bounds[0];
            for(unsigned n=1;n<visibility::count(info.indices);++n)for(unsigned k=0;k<3;++k){
                all.lo[k]=std::min(all.lo[k],s.payload.bounds[n].lo[k]);
                all.hi[k]=std::max(all.hi[k],s.payload.bounds[n].hi[k]);
            }
            float r2=0;
            for(unsigned k=0;k<3;++k){
                const float half=(all.hi[k]-all.lo[k])*.5f;
                s.payload.sphere[k]=all.lo[k]+half;r2+=half*half;
            }
            s.payload.sphere[3]=std::sqrt(r2)*(1+1.f/4096);
        }
#if defined(DUSK_GAME_DIAGNOSTICS)
        // The alternate query order is CPU data only. No second geometry
        // buffer and no work on the ordinary last-minute load path.
        using Spatial=visibility::Clusters;
        const unsigned triangles=info.indices/3;
        const auto spatialSize=Spatial::bytes(triangles);
        if(profile::buildSpatial && !orderPaused && s.payload.bounds &&
           Spatial::supported(info.indices) && spatialBytes+spatialSize<=(512u<<10)){
            auto* scratch=static_cast<Spatial::Center*>(std::malloc(triangles*sizeof(Spatial::Center)));
            if(scratch){
                if(auto* tree=std::malloc(spatialSize)){
                    Spatial::build(tree,scratch,v,ix);
                    s.payload.spatial=tree;
                    spatialBytes+=spatialSize;
                }
                std::free(scratch);
            }
        }
#endif
    }
    s.live=true;stats.meshBytes+=info.bytes;
    stats.meshBytesBeforePacking+=zero_uv::uncompressedBytes(info);
    failure=Error::none;return {token(s,unsigned(i))};
}
TextureHandle Renderer::createTexture(const TextureInfo& info,std::span<const std::byte> bytes,bool immutable){
    if(!writable())return {};
    const auto size=textureBytes(info);if(!size||size!=bytes.size()){fail(Error::invalidAsset);return {};}
    int i=vacant(textures);if(i<0||size>limits.textureBytes-stats.textureBytes){exhausted=i<0?"Texture handles":"Texture bytes";fail(Error::budget);return {};}
    C3D_Tex tex{};
    C3D_TexInitParams params{info.width,info.height,u8(info.mipLevels-1),formats[unsigned(info.format)],GPU_TEX_2D,false};
    // Always linear: the CPU may not write VRAM (VideoImages copies into it).
    if(!C3D_TexInitWithParams(&tex,nullptr,params)){fail(Error::allocation);return {};}
    const auto actual=C3D_TexCalcTotalSize(tex.size,tex.maxLevel);
    if(actual!=size || inVram(tex.data)){C3D_TexDelete(&tex);fail(Error::backend);return {};}
    std::memcpy(tex.data,bytes.data(),size);
    if(R_FAILED(GSPGPU_FlushDataCache(tex.data,size))){C3D_TexDelete(&tex);fail(Error::publication);return {};}
    setSampling(tex,info);
    auto& s=textures[i];s.payload={tex,size,nullptr,immutable?Copy::undrawn:Copy::never};s.live=true;
    stats.textureBytes+=size;failure=Error::none;return {token(s,unsigned(i))};
}
TextureHandle Renderer::admitTexture(const TextureInfo& info,bool (*fill)(void*,std::span<std::byte>),void* context){
    if(!ready||getThreadLocalStorage()!=ownerTls)return {};
    const auto size=textureBytes(info);const int i=vacant(textures);
    if(!size||i<0||size>limits.textureBytes-stats.textureBytes)return {};
    C3D_Tex tex{};
    if(!C3D_TexInitWithParams(&tex,nullptr,{info.width,info.height,u8(info.mipLevels-1),formats[unsigned(info.format)],GPU_TEX_2D,false}))return {};
    if(C3D_TexCalcTotalSize(tex.size,tex.maxLevel)!=size||!fill(context,{static_cast<std::byte*>(tex.data),size})||
       R_FAILED(GSPGPU_FlushDataCache(tex.data,size))){C3D_TexDelete(&tex);return {};}
    setSampling(tex,info);
    // Complete before the caller queues a draw that names it (Queue::publish).
    // An image made this way is never rewritten in its place (image_cache.cpp).
    auto& s=textures[i];s.payload={tex,size,nullptr,Copy::undrawn};s.live=true;stats.textureBytes+=size;
    return {token(s,unsigned(i))};
}
void* Renderer::textureStorage(TextureHandle h,std::size_t& bytes){
    bytes=0;
    if(!owner())return nullptr;
    auto* t=lookup(textures,h.value);if(!t)return nullptr;
    void* const linear=linearBytes(t->payload);if(inVram(linear))return nullptr;
    bytes=t->payload.bytes;return linear;
}
MaterialHandle Renderer::createMaterial(const Material& state){
    if(!writable())return {};
    if(!validateMaterial(state)){fail(Error::invalidAsset);return {};}
    int i=vacant(materials);if(i<0){exhausted="Material handles";fail(Error::budget);return {};}
    auto& slot=materials[i];compile(slot.payload,state);
    slot.live=true;failure=Error::none;return {token(slot,unsigned(i))};
}
MaterialHandle Renderer::admitMaterial(const Material& state,MaterialHandle old){
    if(!ready||getThreadLocalStorage()!=ownerTls||state.fog||!validateMaterial(state))return {};
    Slot<Prepared>* slot=nullptr;
    if(old){
        slot=lookup(materials,old.value);
        if(!slot||slot->payload.state.fog||slot->generation+1>=(0xffffffffu>>slotBits))return {};
        slot->live=false;recycle(*slot);
    }else{
        const int i=vacant(materials);if(i<0)return {};
        slot=&materials[i];
    }
    // Complete before the caller queues a draw that names it (Queue::publish).
    compile(slot->payload,state);slot->live=true;
    return {token(*slot,unsigned(slot-materials.data()))};
}
void Renderer::compile(Prepared& p,const Material& state){
    static std::uint32_t compiled{};
    p.serial=++compiled;
    p.state.prepare(state);p.fogRoute=fogRoute(state);
    p.parameterMask=p.parameterStages=0;
    for(unsigned n=0;n<6;++n){auto& env=p.env[n];C3D_TexEnvInit(&env);if(n>=state.stageCount)continue;
        const auto& s=state.stages[n];
        for(auto binding:s.constantBindings)if(binding){p.parameterMask|=1u<<parameterBit(binding);p.parameterStages|=1u<<n;}
        p.added[n]=signedStage(s);
        C3D_TexEnvSrc(&env,C3D_RGB,sources[unsigned(s.rgb[0])],sources[unsigned(s.rgb[1])],sources[unsigned(s.rgb[2])]);
        C3D_TexEnvSrc(&env,C3D_Alpha,sources[unsigned(s.alpha[0])],sources[unsigned(s.alpha[1])],sources[unsigned(s.alpha[2])]);
        C3D_TexEnvOpRgb(&env,rgbOps[unsigned(s.rgbOperand[0])],rgbOps[unsigned(s.rgbOperand[1])],rgbOps[unsigned(s.rgbOperand[2])]);
        C3D_TexEnvOpAlpha(&env,GPU_TEVOP_A(s.alphaOperand[0]),GPU_TEVOP_A(s.alphaOperand[1]),GPU_TEVOP_A(s.alphaOperand[2]));
        C3D_TexEnvFunc(&env,C3D_RGB,functions[unsigned(s.rgbFunction)]);C3D_TexEnvFunc(&env,C3D_Alpha,functions[unsigned(s.alphaFunction)]);
        C3D_TexEnvScale(&env,C3D_RGB,GPU_TEVSCALE(s.rgbScale));C3D_TexEnvScale(&env,C3D_Alpha,GPU_TEVSCALE(s.alphaScale));C3D_TexEnvColor(&env,s.constant);
    }
    if(state.fog)FogLut_FromArray(&p.fog,state.fogValues.data()); // Stable slot storage; never a local LUT pointer.
}
BlockHandle Renderer::adopt(const cooked::Ready& model,std::byte* gpu,bool published){
    if(!writable())return {};
    std::size_t meshBytes=0,imageBytes=0;
    for(const auto& m:model.meshes)meshBytes+=cooked::geometry(m).bytes;
    for(const auto& i:model.images)imageBytes+=textureBytes(cooked::texture(i));
    const auto fits=[](const auto& pool,std::size_t wanted){
        for(int at=-1;wanted;--wanted)if((at=vacant(pool,unsigned(at+1)))<0)return false;
        return true;
    };
    const char* full=!fits(blocks,1)?"Model blocks":
        !fits(meshes,model.meshes.size())?"Mesh handles":meshBytes>limits.meshBytes-stats.meshBytes?"Mesh bytes":
        !fits(textures,model.images.size())?"Texture handles":imageBytes>limits.textureBytes-stats.textureBytes?"Texture bytes":
        !fits(materials,model.materials.size())?"Material handles":nullptr;
    if(full){exhausted=full;fail(Error::budget);return {};}
    if(!published&&model.header().gpuBytes&&R_FAILED(GSPGPU_FlushDataCache(gpu,model.header().gpuBytes))){fail(Error::publication);return {};}
    // Nothing after this line fails.
    int at=-1;
    for(std::size_t n=0;n<model.meshes.size();++n){
        const auto& m=model.meshes[n];
        auto& s=meshes[at=vacant(meshes,unsigned(at+1))];
        s.payload.data=gpu+m.offset;s.payload.info=cooked::geometry(m);
        s.payload.fine=m.fine;s.payload.sphere=m.sphere; // The boxes stay with the model: Model::adopt points at them.
        s.live=s.borrowed=true;
        model.tables.meshes[n].handle={token(s,unsigned(at))};
    }
    at=-1;
    for(std::size_t n=0;n<model.images.size();++n){
        const auto& i=model.images[n];const auto info=cooked::texture(i);
        auto& s=textures[at=vacant(textures,unsigned(at+1))];
        s.payload={placedTexture(info,gpu+i.offset),textureBytes(info),nullptr,Copy::undrawn};
        s.live=s.borrowed=true;
        model.tables.images[n].handle={token(s,unsigned(at))};
    }
    at=-1;
    Material state;
    for(std::size_t n=0;n<model.materials.size();++n){
        cooked::restore(model.materials[n],state);
        auto& s=materials[at=vacant(materials,unsigned(at+1))];
        compile(s.payload,state);s.live=true;
        model.tables.materials[n].handle={token(s,unsigned(at))};
    }
    stats.meshBytes+=meshBytes;stats.meshBytesBeforePacking+=meshBytes;stats.textureBytes+=imageBytes;
    at=vacant(blocks);auto& s=blocks[at];s.payload=gpu;s.live=true;
    failure=Error::none;return {token(s,unsigned(at))};
}
bool Renderer::release(MeshHandle h){return retire(meshes,h.value);}
bool Renderer::release(TextureHandle h){return retire(textures,h.value);}
bool Renderer::release(MaterialHandle h){return retire(materials,h.value);}
bool Renderer::release(BlockHandle h){return retire(blocks,h.value);}
bool Renderer::draw(MeshHandle mh,MaterialHandle ph,const std::array<TextureHandle,3>& tx,const DrawUniforms& u){
    if(!owner())return false;
    return drawBound(mh,ph,tx,u,nullptr);
}
// Model validates its immutable sampler table at load and its uniforms in
// preflight, with no callbacks between that check and emission.
bool Renderer::drawBound(MeshHandle mh,MaterialHandle ph,const std::array<TextureHandle,3>& tx,
                         const DrawUniforms& u,const Samplers* prepared,const DeformStream* deformed){
    DUSK_EMIT_LAPS(boundLaps);
    auto* mesh=lookup(meshes,mh.value);auto* material=lookup(materials,ph.value);
    if(!mesh||!material)return fail(Error::invalidHandle);
    const auto& m=mesh->payload;
    const DrawnMesh drawn(*this,mesh->payload,mh);
    const auto* vertices=static_cast<const Vertex*>(m.data);
#if defined(DUSK_GAME_DIAGNOSTICS) || defined(DUSK_TEST_ORDERED_STRIP)
    strips::Scope stripScope(activeStrip,m.alternate);
#endif
    const auto* indices=reinterpret_cast<const std::uint16_t*>(static_cast<const std::byte*>(m.data)+zero_uv::indexOffset(m.info));
    const auto& s=material->payload.state;
    // A later pass of a split material: marked by the converter (direct
    // passes), or drawn at equal depth without updating it. It only adds
    // colour, so a depth-only pass (pixelOverride) draws nothing.
    const bool later=s.laterPass||(s.depth==Compare::equal&&!s.depthWrite);
    if(depthOnlyPixels(pixelOverride)&&s.route==Route::main&&later){failure=Error::none;return true;}
    if(casterSlot&shadowOnly){
        // No pass of it reaches the picture; its mesh is remembered once, on
        // the pass that would have drawn it (below).
        if(!later&&!u.motionWidth&&(s.route==Route::main||s.route==Route::intermediateFirst)){
            if(!validPalette(u.palette))return fail(Error::invalidAsset);
            rememberCaster(mh,u,deformed);
        }
        failure=Error::none;return true;
    }
    switch(s.route){
    case Route::main:break;
    case Route::intermediateFirst:if(!beginChain())return false;break;
    case Route::intermediate:
        if(!chainOpen){++stats.intermediateRefused;return fail(Error::protocol);}
        // A queued record boundary inside the chain sent the target back.
        if(activeTarget!=chainTarget&&!retarget(chainTarget))return false;
        break;
    case Route::composite:{
        DrawUniforms composite=u;std::array<TextureHandle,3> textures=tx;
        if(!composeChain(composite,textures))return false;
        if(!prepared){ // Model parts carry their sampler table; others sample the copy texel for texel.
            composite.samplerMask=1;composite.samplers[0]=Sampler{};
            composite.samplers[0].magnify=composite.samplers[0].minify=Filter::nearest;
        }
        return emit(vertices,indices,m.info,material->payload,textures,composite,prepared,deformed);
    }
    }
    auto geometry=m.info;
    // What is small in the picture has a list of fewer triangles.
    const auto* run=static_cast<const std::byte*>(m.data)+zero_uv::levelOffset(m.info);
    const auto* level=m.info.levelBytes&&modelInstance&&prepared&&s.route==Route::main&&width==240&&height==400?pictureLevel(mh,run,u):nullptr;
    // The part in view of a mesh that goes alone may be fewer still. One that
    // changes with its model follows it: they share their points.
    const auto fewer=[&](unsigned others){return level&&(level->indices<=others||LevelRun::of(run).together);};
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(prepared && !casterSlot && m.linkSource && s.route==Route::main && !u.warpCount &&
       !u.motionWidth && width==240 && height==400 && !dusk::native::stereo::frameActive() &&
       u.palette.count==chain::copies && m.info.indices==chain::indexCount*chain::copies){
        const auto* source=lookup(meshes,m.linkSource.value);
        if(source && source->payload.bounds && source->payload.info.indices==chain::indexCount){
            chain::Ranges spans;
            spans.select(u,source->payload.bounds);
            for(unsigned i=0;i<spans.count;++i){
                const auto& span=spans.runs[i];
                geometry.indices=span.end-span.start;
                if(!emit(vertices,indices+span.start,geometry,material->payload,tx,u,prepared))return false;
            }
            failure=Error::none;
            return true;
        }
    }
#endif
    // Use a finished selection. An empty one leaves nothing to draw.
    auto narrow=[&](const auto& selection){
#if defined(DUSK_GAME_DIAGNOSTICS)
        profile::cullParts.kept+=selection.size;
        if(!selection.size){++profile::cullParts.empty;profile::cullParts.emptyIndices+=m.info.indices;}
#endif
        if(!selection.size)return false;
        if(fewer(selection.size))return true;
        indices+=selection.begin;
        geometry.indices=selection.end-selection.begin;
        // Only copy internal gaps when enough indices are saved to pay for
        // the cache flush. Never consume the last half of transient storage.
        if(geometry.indices-selection.size>=384) {
            const auto at=align16(stats.transientBytes),size=align16(2*selection.size);
            if(at+size<=limits.transientBytes/2) {
                auto* compact=reinterpret_cast<std::uint16_t*>(transient+at);
                selection.copy(compact,indices-selection.begin);
                if(publish(compact,size)) {
                    stats.transientBytes=at+size;
                    indices=compact;
                    geometry.indices=selection.size;
                }
            }
        }
        return true;
    };
    const bool boxed=prepared && !casterSlot && m.bounds && s.route==Route::main && !u.warpCount &&
       !u.motionWidth && width==240 && height==400;
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(boxed){++profile::cullParts.draws;profile::cullParts.indices+=m.info.indices;}
#endif
    if(boxed && dusk::native::stereo::frameActive()){
        // One index list serves both eyes: leave out what neither can show.
#if defined(DUSK_GAME_DIAGNOSTICS)
        if(!profile::eyeBoxes.load(std::memory_order_relaxed))profile::cullParts.kept+=m.info.indices;
        else
#endif
        {
            const auto eye=dusk::native::stereo::eye();
            const visibility::EyePair both(u,eye.separation,eye.convergence);
            bool any;
            if(m.fine){
                visibility::FineSelection selection;
                selection.select(both,m.bounds,m.bounds+visibility::count(m.info.indices),m.info.indices);
                any=narrow(selection);
            }else{
                visibility::Selection selection;
                selection.select(both,m.bounds,m.info.indices);
                any=narrow(selection);
            }
            if(!any){failure=Error::none;return true;}
        }
    }else if(boxed){
#if defined(DUSK_GAME_DIAGNOSTICS)
        const bool eye=profile::eyePlane.load(std::memory_order_relaxed);
#else
        constexpr bool eye=false;
#endif
        const visibility::Frustum frustum(u,0,eye);
        auto apply=[&](const auto& selection){
#if defined(DUSK_GAME_DIAGNOSTICS)
            auto& history=visibility::visibleLists;
            if(selection.size&&history.requested&&!m.info.zeroUV&&!u.sceneSnapshot&&!u.depthSnapshot&&!u.projective.enabled){
                const unsigned span=selection.end-selection.begin;
                const unsigned ordinary=span-selection.size>=384?selection.size:span;
                unsigned kept=0;
                const auto* cached=history.select(mh.value,frustum,m.bounds,vertices,m.info.vertices,indices,
                    m.info.indices,ordinary,kept,clipSelection,[](void* p,std::size_t bytes){
                        return R_SUCCEEDED(GSPGPU_FlushDataCache(p,bytes));
                    });
                if(cached){indices=cached;geometry.indices=kept;return true;}
            }
#endif
            return narrow(selection);
        };
#if defined(DUSK_GAME_DIAGNOSTICS)
        bool selected=false;
        const bool detailOn=m.detailMap && detail::enabled.load(std::memory_order_relaxed) &&
            s.alpha==Compare::always && !u.sceneSnapshot && !u.depthSnapshot && !u.projective.enabled;
        if(!m.info.zeroUV && (detailOn||profile::vertexClip.load(std::memory_order_relaxed)) &&
           visibility::VertexVisibility::supported(m.info.vertices,m.info.indices)){
            const auto all=clipSelection.extent(m.bounds,m.info.indices);
            if(frustum.outside(all)){failure=Error::none;return true;}
            const auto at=align16(stats.transientBytes);
            const auto address=reinterpret_cast<std::uintptr_t>(vertices);
            if((address<0x1F000000u||address>=0x1F600000u) &&
               at+align16(2*m.info.indices)<=limits.transientBytes/2){
                auto* compact=reinterpret_cast<std::uint16_t*>(transient+at);
                const unsigned moved=detailOn?detailSelection.select(*m.detailMap,detail::View(u)):0;
                const bool clip=clipSelection.classify(frustum,all,vertices,m.info.vertices);
                const unsigned kept=moved?detailSelection.compact(compact,indices,m.info.indices,clip?clipSelection.codes:nullptr):
                    clip?clipSelection.compact(indices,m.info.indices,compact):m.info.indices;
                if(!kept){failure=Error::none;return true;}
                const auto size=align16(2*kept);
                if(m.info.indices-kept>=192 && publish(compact,size)){
                    stats.transientBytes=at+size;
                    indices=compact;
                    geometry.indices=kept;
                    selected=true;
                    if(moved){
                        ++profile::detailDraws;
                        profile::detailMoved+=moved;
                        profile::detailSaved+=(m.info.indices-kept)/3;
                    }
                }
            }
        }
        if(!selected && m.spatial && profile::spatial.load(std::memory_order_relaxed)){
            auto& query=spatialSelection;
            query.select(frustum,m.spatial,m.info.indices);
            if(!query.kept){failure=Error::none;return true;}
            if(query.triangles-query.kept>=128){
                const auto at=align16(stats.transientBytes),size=align16(6*query.kept);
                if(at+size<=limits.transientBytes/2){
                    auto* compact=reinterpret_cast<std::uint16_t*>(transient+at);
                    query.copy(compact,indices);
                    if(publish(compact,size)){
                        stats.transientBytes=at+size;
                        indices=compact;
                        geometry.indices=3*query.kept;
                        selected=true;
                    }
                }
            }
        }
        const bool fine=m.fine && profile::fineBounds.load(std::memory_order_relaxed);
        if(!selected)
#else
        const bool fine=m.fine;
#endif
        {
            // A 96-index box decides alone when it is outside or wholly
            // inside the view. Only a box across an edge tests its four
            // 24-index boxes (console A/B tests).
            if(fine){
#if defined(DUSK_GAME_DIAGNOSTICS)
                auto& trial=visibility::splitTrial;
                if(trial.requested){++trial.draws;trial.considered+=m.info.indices;}
                if(trial.enabled){
                    visibility::SplitSelection selection;
                    selection.select(frustum,m.bounds,m.bounds+visibility::count(m.info.indices),m.info.indices);
                    if(!apply(selection)){failure=Error::none;return true;}
                }else
#endif
                {
                visibility::FineSelection selection;
                const auto* fineBoxes=m.bounds+visibility::count(m.info.indices);
#if defined(DUSK_GAME_DIAGNOSTICS)
                auto& planes=visibility::planeTrial;
                if(planes.requested)++planes.calls;
                if(planes.mode==1){
                    visibility::edgeSelect(selection,frustum,m.bounds,fineBoxes,m.info.indices);
                }else
#endif
                {
                    selection.select(frustum,m.bounds,fineBoxes,m.info.indices);
#if defined(DUSK_GAME_DIAGNOSTICS)
                    if(planes.mode==2){
                        visibility::FineSelection other;
                        visibility::edgeSelect(other,frustum,m.bounds,fineBoxes,m.info.indices,&planes);
                        ++planes.verified;
                        if(!visibility::sameSelection(selection,other))++planes.wrong;
                    }
#endif
                }
                if(!apply(selection)){failure=Error::none;return true;}
                }
#if defined(DUSK_GAME_DIAGNOSTICS)
                if(trial.requested)trial.submitted+=geometry.indices;
#endif
            }else{
                visibility::Selection selection;
                selection.select(frustum,m.bounds,m.info.indices);
                if(!apply(selection)){failure=Error::none;return true;}
            }
        }
    }
    if(fewer(geometry.indices)){indices=reinterpret_cast<const std::uint16_t*>(run+level->first);geometry.indices=level->indices;}
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(level){++profile::levelParts;profile::levelDrawn+=geometry.indices;profile::levelWhole+=m.info.indices;}
#endif
    // A rigid mesh's sphere bounds its lights' attenuation (light_bound.hpp).
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(light_history::trial.requested&&s.route==Route::main&&!casterSlot&&!pixelOverride&&width==240&&height==400)
        light_history::trial.observe(mh.value,ph.value,stats.frames,geometry.indices,
                                      m.info.rigidFirst&&!m.info.highestBone&&!m.info.motionWidth,u);
#endif
    struct SphereScope{const std::array<float,4>*& at;~SphereScope(){at=nullptr;}} sphereScope{drawSphere};
    drawSphere=m.bounds&&m.info.rigidFirst&&!m.info.highestBone&&!m.info.motionWidth?&m.sphere:nullptr;
    DUSK_EMIT_LAP(boundLaps,visible);
    // Not with the alpha test off (l_invisibleMat, depthAlways), nor over a
    // material whose unit 0 is spoken for or whose stages are all taken: the
    // models that dissolve have none of these.
    const bool cut=dissolve&&prepared&&s.route==Route::main&&!later&&pixelOverride!=depthAlways&&s.stageCount<6&&!s.fog&&
        !u.projective.enabled&&!u.sceneSnapshot&&!u.motionWidth&&!u.warpCount;
    if(!geometry.indices){
        // Nothing is left of it at this size, but its shadow keeps its matrices.
        if(casterSlot&&!validPalette(u.palette))return fail(Error::invalidAsset);
        failure=Error::none;
    }else if(!(cut?emitDissolving(vertices,indices,geometry,material->payload,tx,u,*prepared,deformed)
                 :emit(vertices,indices,geometry,material->payload,tx,u,prepared,deformed)))return false;
    // A later pass repeats the first pass's silhouette: remember the mesh
    // once (an intermediate chain: its first pass).
    if(casterSlot&&!u.motionWidth&&s.route!=Route::intermediate&&!later)rememberCaster(mh,u,deformed);
    return true;
}
// d_resorce.cpp addWarpMaterial's stage after the material's own: TEXC x CPREV,
// TEXA x APREV, then the alpha test GX_GREATER 0x80. Only unit 0 can project,
// so the material's own image there moves to a free unit. With none free
// (Link's eyeballs use three) there are two draws: the image alone, with the
// test and the depth, then the material over it at equal depth, multiplied.
bool Renderer::emitDissolving(const Vertex* v,const std::uint16_t* ix,const GeometryInfo& info,const Prepared& material,const std::array<TextureHandle,3>& tx,
                              const DrawUniforms& u,const Samplers& samplers,const DeformStream* deformed){
    auto p=material;auto images=tx;auto sampling=samplers;auto parameters=u;
    auto& s=p.state;
    const unsigned spare=!(s.textureMask&2)?1:!(s.textureMask&4)?2:0;
    const bool twice=(s.textureMask&1)&&!spare;
    if(twice){
        for(auto& env:p.env)C3D_TexEnvInit(&env);
        s.stageCount=s.textureMask=s.bufferRgbMask=s.bufferAlphaMask=0;p.parameterMask=p.parameterStages=0;
        parameters.linearFog.enabled=false;
    }else if(s.textureMask&1){
        for(unsigned n=0;n<s.stageCount;++n){
            for(auto* read:{&p.env[n].srcRgb,&p.env[n].srcAlpha})
                for(unsigned k=0;k<3;++k)if(((*read>>(4*k))&15u)==GPU_TEXTURE0)*read=std::uint16_t(*read+(spare<<(4*k)));
            for(auto* lane:{&p.added[n].rgb,&p.added[n].alpha})
                if(Source(lane->other)==Source::texture0)lane->other=std::uint16_t(unsigned(Source::texture0)+spare);
        }
        images[spare]=tx[0];sampling[spare]=samplers[0];parameters.uvTransforms[spare]=u.uvTransforms[0];
        s.textureMask|=1u<<spare;
    }
    auto& env=p.env[s.stageCount++];
    C3D_TexEnvInit(&env);
    C3D_TexEnvSrc(&env,C3D_RGB,GPU_TEXTURE0,GPU_PREVIOUS,GPU_PREVIOUS);C3D_TexEnvSrc(&env,C3D_Alpha,GPU_TEXTURE0,GPU_PREVIOUS,GPU_PREVIOUS);
    C3D_TexEnvFunc(&env,C3D_RGB,twice?GPU_REPLACE:GPU_MODULATE);C3D_TexEnvFunc(&env,C3D_Alpha,twice?GPU_REPLACE:GPU_MODULATE);
    images[0]=dissolve->image;sampling[0]=Sampler{Wrap::repeat,Wrap::clamp};
    parameters.uvTransforms[0]=UvTransform::identity(0);parameters.projective={dissolve->rows,PositionSource::posed,true};
    s.textureMask|=1;s.alpha=Compare::greater;s.alphaReference=128;s.alphaTestDepthOnly=false;
    p.fogRoute=s.stageCount>5?FogRoute::none:s.textureMask&4?FogRoute::constant:FogRoute::stage;
    if(!emit(v,ix,info,p,images,parameters,&sampling,deformed))return false;
    if(!twice||depthOnlyPixels(pixelOverride))return true;
    p=material;
    s.depth=Compare::equal;s.depthWrite=s.alphaWrite=false;
    s.blend=Blend::custom;s.customBlend={BlendEquation::add,BlendEquation::add,BlendFactor::destinationColor,BlendFactor::zero,BlendFactor::zero,BlendFactor::one};
    return emit(v,ix,info,p,tx,u,&samplers,deformed);
}
void Renderer::rememberCaster(MeshHandle mh,const DrawUniforms& u,const DeformStream* deformed){
    const unsigned rows=u.palette.count*3;
    if(casterCount==casterParts.size()||rows>casterRows.size()-casterRowCount){casterStats.overflow.fetch_add(1,std::memory_order_relaxed);return;}
    casterParts[casterCount++]={mh,std::uint16_t(casterRowCount),std::uint8_t(u.palette.count),std::uint8_t(casterSlot&~shadowOnly),deformed?*deformed:DeformStream{}};
    // Shadow tiles are assigned anew every picture. Preserve the identity
    // of the original colour draw even if the order of the tiles changes.
    const auto& pose=dusk::native::presentation::poses;
    auto& part=casterParts[casterCount-1];
    part.poseInstance=pose.key?pose.key:modelInstance;
    part.poseShape=pose.key?pose.shape:0;
    std::copy_n(u.palette.position.begin(),rows,casterRows.begin()+casterRowCount);
    casterRowCount+=rows;casterStats.remembered.fetch_add(1,std::memory_order_relaxed);
}
TextureHandle Renderer::createRenderTexture(unsigned w,unsigned h,C3D_RenderTarget*& out,GPU_TEXCOLOR format){
    out=nullptr;
    if(!writable())return {};
    if(format!=GPU_RGBA8&&format!=GPU_RGBA4){fail(Error::invalidAsset);return {};}
    const std::size_t size=std::size_t(w)*h*(format==GPU_RGBA8?4:2);
    int i=vacant(textures);if(i<0){exhausted="Texture handles";fail(Error::budget);return {};}
    C3D_Tex tex{};
    // The formats by name: what lives in VRAM is checked by test_vram_textures.py.
    if(!(format==GPU_RGBA4?C3D_TexInitVRAM(&tex,u16(w),u16(h),GPU_RGBA4):C3D_TexInitVRAM(&tex,u16(w),u16(h),GPU_RGBA8))){fail(Error::allocation);return {};}
    C3D_TexSetFilter(&tex,GPU_LINEAR,GPU_LINEAR);
    C3D_TexSetWrap(&tex,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
    auto& s=textures[i];s.payload={tex,size};s.live=true;
    // The target names the slot's own copy of the image (stable storage).
    out=C3D_RenderTargetCreateFromTex(&s.payload.value,GPU_TEXFACE_2D,0,C3D_DEPTHTYPE(-1));
    if(!out){C3D_TexDelete(&s.payload.value);s.payload={};s.live=false;fail(Error::allocation);return {};}
    failure=Error::none;return {token(s,unsigned(i))};
}
namespace {
// The square of the longest column of a part's bones: how far one unit of its
// mesh can reach in the view.
float stretch(const Palette& palette){
    float most=0;
    for(unsigned n=0;n<palette.count;++n)for(unsigned c=0;c<3;++c){
        const auto* row=&palette.position[n*3];
        most=std::max(most,row[0][c]*row[0][c]+row[1][c]*row[1][c]+row[2][c]*row[2][c]);
    }
    return most;
}
// The coarsest caster level within `texels` where a unit takes `pixels`
// (squares, both); null: the whole mesh.
const Level* casterLevel(const std::byte* run,float pixels,float texels){
    const Level* coarsest=nullptr;
    for(const auto& level:casterLevels(run)){
        if(level.error*level.error*pixels>texels)break;
        coarsest=&level;
    }
    return coarsest;
}
}
const Level* Renderer::pictureLevel(MeshHandle mh,const std::byte* run,const DrawUniforms& u){
    const auto levels=pictureLevels(run);
    if(levels.empty()||!pictureLists)return nullptr;
    const auto head=LevelRun::of(run);
    const auto picture=std::uint32_t(stats.frames);
    auto& model=levelMemory.of(modelInstance,head.together?0:mh.value,picture);
    // The first mesh drawn of those that change together chooses for them all.
    if(model.picture!=picture){
        const int last=model.picture+1==picture?int(model.level):-1;
        const auto level=level_choice::settle(level_choice::next(levels,level_choice::pixel(u,boneBoxes(run),head.reach)*level_choice::coarser,last),last,model.hold);
#if defined(DUSK_GAME_DIAGNOSTICS)
        if(last>=0&&level!=model.level){
            ++profile::levelSteps;
            if(level+1<model.level)++profile::levelLeaps;
        }
#endif
        model.level=std::uint16_t(level);model.picture=picture;
    }
    const auto n=std::min<std::size_t>(model.level,levels.size());
    // A list that is the mesh's own (first 0) is drawn as every whole mesh.
    return n&&levels[n-1].first?&levels[n-1]:nullptr;
}
bool Renderer::drawCasters(C3D_RenderTarget* image,std::span<const ShadowTile> tiles,MaterialHandle white,bool fast){
#if defined(__3DS__)
    struct Timed{std::uint64_t start=svcGetSystemTick();Renderer& r;
        ~Timed(){r.casterStats.replayTicks.fetch_add(svcGetSystemTick()-start,std::memory_order_relaxed);
                 r.casterStats.replayCore.store(unsigned(svcGetProcessorID()),std::memory_order_relaxed);}} timed{.r=*this};
#endif
    const unsigned count=casterCount;
    casterCount=casterRowCount=0;casterSlot=0;
    if(!owner())return false;
    auto* material=lookup(materials,white.value);if(!material)return fail(Error::invalidHandle);
    if(!target(image))return false;
    // The fill runs in GPU order only after the lists before it.
    // A diagnostic frame may already have used every entry. Reserve a
    // split plus the following fill before issuing either command.
    if(limits.reserveCapture && !limits.reserveCapture())return fail(Error::budget);
    if(emitted)C3D_FrameSplit(GX_CMDLIST_FLUSH);
    C3D_RenderTargetClear(image,C3D_CLEAR_COLOR,0,0);
    ++stateSerial;
    const float fw=float(width),fh=float(height);
    unsigned scissorSlot=0;
    std::uint32_t lostTiles=0; // Bit n: tile n's rows are none the PICA takes.
    float unitPixels=0; // Squared: a view unit on the slot's tile.
    const float texels=casterTexels;
    bool primed=false;
    auto& u=casterUniforms;
    for(unsigned n=0;n<count;++n){
        const auto& part=casterParts[n];
        if(!part.slot||part.slot>tiles.size()||!tiles[part.slot-1].used)continue;
        auto* mesh=lookup(meshes,part.mesh.value);if(!mesh)continue; // Released this frame.
        const auto& t=tiles[part.slot-1];
        if(scissorSlot!=part.slot){
            if(t.x+t.size>width||t.y+t.size>height)continue;
            if(part.slot<=32&&(lostTiles>>(part.slot-1)&1))continue;
            // View space -> the tile's clip square; depth is not used. A camera
            // at rest along an axis leaves numbers here too small for the PICA.
            const float sx=2*t.size/fw,sy=-2*float(t.size)/fh,ox=2*t.x/fw-1,oy=1-2*t.y/fh;
            const auto& a=t.st[0];const auto& b=t.st[1];
            std::array<Row,2> rows{Row{sx*a[0],sx*a[1],sx*a[2],sx*a[3]+ox},Row{sy*b[0],sy*b[1],sy*b[2],sy*b[3]+oy}};
            for(auto& row:rows)for(float& x:row)x=settled(x);
            if(!validRow(rows[0])||!validRow(rows[1])){
                // A shadow without a place takes no other with it.
                if(part.slot<=32)lostTiles|=1u<<(part.slot-1);
                casterStats.lost.fetch_add(1,std::memory_order_relaxed);continue;
            }
            u.viewProjection={rows[0],rows[1],Row{0,0,0,-0.5f},Row{0,0,0,1}};
            C3D_SetScissor(GPU_SCISSOR_NORMAL,t.x,height-t.y-t.size,t.x+t.size,height-t.y);
            scissorSlot=part.slot;
            unitPixels=float(t.size)*t.size*(t.st[0][0]*t.st[0][0]+t.st[0][1]*t.st[0][1]+t.st[0][2]*t.st[0][2]);
        }
        u.palette.count=part.bones;u.palette.form=NormalForm::posed; // Unlit: no normals.
        std::copy_n(casterRows.begin()+part.firstRow,part.bones*3u,u.palette.position.begin());
        const auto& m=mesh->payload;
        const DrawnMesh drawn(*this,mesh->payload,part.mesh);
        const auto* vertices=static_cast<const Vertex*>(m.data);
        const auto* indices=reinterpret_cast<const std::uint16_t*>(static_cast<const std::byte*>(m.data)+zero_uv::indexOffset(m.info));
        auto info=m.info;
        if(info.levelBytes&&texels>0){
            const auto* run=static_cast<const std::byte*>(m.data)+zero_uv::levelOffset(m.info);
            const auto* level=casterLevel(run,unitPixels*stretch(u.palette),texels*texels);
            if(level&&level->first){indices=reinterpret_cast<const std::uint16_t*>(run+level->first);info.indices=level->indices;}
        }
        casterStats.indices.fetch_add(info.indices,std::memory_order_relaxed);
        casterStats.whole.fetch_add(m.info.indices,std::memory_order_relaxed);
#if defined(DUSK_GAME_DIAGNOSTICS)
        profile::casterParts.fetch_add(1,std::memory_order_relaxed);
        profile::casterDrawn.fetch_add(info.indices,std::memory_order_relaxed);
        profile::casterWhole.fetch_add(m.info.indices,std::memory_order_relaxed);
#endif
        if(!info.indices)continue;
#if defined(DUSK_GAME_DIAGNOSTICS) || defined(DUSK_TEST_ORDERED_STRIP)
        strips::Scope stripScope(activeStrip,m.alternate);
#endif
        // After the first full emit every caster shares the material, the
        // textures, the combiners and the fragment state; only the mesh, its
        // pose rows and the tile change. Same program variant only.
        int variant=int(shaderIndex(m.info.rigidFirst,false,false));
#if defined(DUSK_GAME_DIAGNOSTICS)
        if(!m.info.motionWidth&&profile::casterProgram.load(std::memory_order_relaxed))
            variant=m.info.rigidFirst?14:13;
#endif
        // A deformed part casts the shape its colour pass drew (the stream
        // lives as long as the picture's arena).
        const auto* deformed=part.deformed.data?&part.deformed:nullptr;
        const dusk::native::presentation::ModelPose owner(part.poseInstance,part.poseShape);
        const bool again=fast&&primed&&applied.variant==variant&&!m.info.motionWidth&&!deformed&&emitCaster(vertices,indices,info,u);
        if(!again){
            if(!emit(vertices,indices,info,material->payload,{},u,nullptr,deformed)){
                if(failure!=Error::invalidAsset)return false;
                casterStats.lost.fetch_add(1,std::memory_order_relaxed);primed=false;continue;
            }
            primed=applied.variant==variant;
        }
        casterStats.drawn.fetch_add(1,std::memory_order_relaxed);
    }
    failure=Error::none;
    return true;
}
TextureHandle Renderer::createScratchTexture(unsigned w,unsigned h){
    if(!writable())return {};
    int i=vacant(textures);if(i<0){exhausted="Texture handles";fail(Error::budget);return {};}
    C3D_Tex tex{};
    if(!C3D_TexInit(&tex,u16(w),u16(h),GPU_RGBA8)){fail(Error::allocation);return {};}
    C3D_TexSetFilter(&tex,GPU_NEAREST,GPU_NEAREST);
    C3D_TexSetWrap(&tex,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
    auto& slot=textures[i];slot.payload={tex,std::size_t(w)*h*4};slot.live=true;
    failure=Error::none;return {token(slot,unsigned(i))};
}
bool Renderer::drawSnapshot(C3D_RenderTarget* source,C3D_RenderTarget* image,TextureHandle scratch,MaterialHandle copy,
                            std::span<const Vertex> v,std::span<const std::uint16_t> ix,void* otherEye){
    if(!owner())return false;
    if(!open||!source||!image)return fail(Error::protocol);
    auto* t=lookup(textures,scratch.value);if(!t)return fail(Error::invalidHandle);
    auto& scratchTex=t->payload.value;
    const auto& fb=source->frameBuf;
#if defined(__3DS__)
    if(fb.width!=240||fb.height!=400||scratchTex.width!=256||scratchTex.height!=512||
       dusk::native::abi::colorFormat(&fb)!=GPU_RB_RGBA8)return fail(Error::invalidAsset);
    // Everything drawn so far reaches the colour buffer before the copy reads it.
    if(limits.reserveCapture && !limits.reserveCapture())return fail(Error::budget);
    C3D_FrameSplit(GX_CMDLIST_FLUSH);
    C3D_SyncTextureCopy(static_cast<u32*>(otherEye?otherEye:fb.colorBuf),GX_BUFFER_DIM(240*2,0),
                        static_cast<u32*>(scratchTex.data),GX_BUFFER_DIM(240*2,16*2),240*400*4,8);
    forgetApplied();
#else
    (void)scratchTex;(void)fb;(void)otherEye;
#endif
    if(!target(image))return false;
    ++stateSerial;
    DrawUniforms u;
    u.viewProjection={Row{1,0,0,0},Row{0,1,0,0},Row{0,0,1,0},Row{0,0,0,1}};
    u.samplers[0].magnify=u.samplers[0].minify=snapshot::drawn.x<snapshot::scaleX?Filter::linear:Filter::nearest;
    u.samplerMask=1;
    return drawTransient(v,ix,copy,{scratch,{},{}},u);
}
// Caster fast path (drawCasters): the state emit() applied for the previous
// caster stays valid; send the buffer, the pose rows and the tile rows that
// differ, then the draw. Same rows and same draw as emit() would send.
bool Renderer::emitCaster(const Vertex* v,const std::uint16_t* ix,const GeometryInfo& info,const DrawUniforms& u){
    // Reject a loader change before prepareDraw counts this draw towards
    // the next PICA list. The fallback emit() handles its own preparation.
    if(applied.attributes!=(info.zeroUV?2:0))return false;
    if(1>limits.drawsPerFrame-stats.frameDraws)return false;
#if defined(__3DS__)
    if(limits.prepareDraw&&!limits.prepareDraw())return false;
    u32* commands{};u32 words{},offset{};
    GPUCMD_GetBuffer(&commands,&words,&offset);
    if(!commands||offset>words||words-offset<8192)return false; // emit() reserves or fails.
#endif
    if(applied.buffer!=v||applied.samples){
        auto* buffers=C3D_GetBufInfo();BufInfo_Init(buffers);
        applied.buffer=nullptr;applied.samples=nullptr;
        if(info.zeroUV){
            const auto& layout=zero_uv::layouts[0];
            if(BufInfo_Add(buffers,seenByPica(v),zero_uv::stride,int(layout.count),layout.order)<0)return fail(Error::backend);
        }else if(BufInfo_Add(buffers,seenByPica(v),sizeof(Vertex),int(vertexLoaders.size()),0x76543210)<0)return fail(Error::backend);
        applied.buffer=v;
    }
    const unsigned location=unsigned(uniformLocations[unsigned(applied.variant)]);
    auto put=[&](unsigned row,const Row& x){
        const unsigned at=location+row;const std::uint32_t bit=1u<<(at&31);auto& valid=applied.rowValid[at>>5];
        if((valid&bit)&&sameWords(applied.rows[at],x))return false;
        setRow(at,x);applied.rows[at]=x;valid|=bit;return true;
    };
    for(unsigned n=0;n<u.palette.count*3;++n)directCounts.matrixRows+=put(n,u.palette.position[n]);
    for(unsigned n=0;n<4;++n)put(48+n,u.viewProjection[n]);
    put(52,{u.ambient[0],u.ambient[1],u.ambient[2],0.f});
    stereoProjectionRow=int(location)+48;
#if defined(__3DS__)
    const unsigned matrices=info.matrices?info.matrices:(1u<<u.palette.count)-1;
    dusk::native::presentation::Scope pose(location,matrices,u.palette.position.data(),
        reinterpret_cast<std::uintptr_t>(v),0,true);
#endif
    const bool drawn=drawIndexed(info.indices,ix);
    stereoProjectionRow=-1;
    if(!drawn)return fail(Error::backend);
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(applied.variant==13||applied.variant==14){
        profile::casterCalls.fetch_add(1,std::memory_order_relaxed);
        profile::casterIndices.fetch_add(info.indices,std::memory_order_relaxed);
    }
#endif
#if defined(DUSK_GAME_DIAGNOSTICS) || defined(DUSK_TEST_ZERO_UV)
    if(info.zeroUV){
        ++zero_uv::trial.draws;
        ++zero_uv::trial.casters;
        ++zero_uv::trial.fastCasters;
    }
#endif
    if(info.rigidFirst)++stats.rigidDraws;else ++stats.weightedDraws;
    emitted=passEmitted=true;++stats.draws;++stats.frameDraws;stats.triangles+=info.indices/3;failure=Error::none;return true;
}
void Renderer::setRow(unsigned at,const Row& x){
    ++rowSerial;
    if(!direct){C3D_FVUnifSet(GPU_VERTEX_SHADER,int(at),x[0],x[1],x[2],x[3]);return;}
    // Citro3D's array keeps the value (its restore path and other passes
    // read it); the row goes out with the next draw, not as a dirty row.
    citro::syncRow(at,x);directRows[at>>5]|=1u<<(at&31);
}
// Kept draws (renderer.hpp KeptState). The words of the records are compared
// as they lie in memory; padding that differs only costs the reuse.
namespace {
inline bool sameRun(const void* a,const void* b,std::size_t bytes){
    const AnyWord* x=static_cast<const AnyWord*>(a);const AnyWord* y=static_cast<const AnyWord*>(b);
    for(const AnyWord* end=x+bytes/4;x!=end;++x,++y)if(*x!=*y)return false;
    return true;
}
inline std::uint32_t lodWord(const C3D_Tex& t){return std::uint16_t(t.lodBias)|std::uint32_t(t.maxLevel)<<16|std::uint32_t(t.minLevel)<<24;}
constexpr std::uint32_t fogRgb=0x00ffffffu;
constexpr unsigned keptProjected=4; // KeptState::fog: unit 0 is read through a projection (its texture type).
}
bool Renderer::setKeptDraws(unsigned mode){
    if(open)return fail(Error::protocol);
    if(mode&&!states)states=static_cast<KeptState*>(std::calloc(keptStates+looseStates,sizeof(KeptState)));
    keptDraws=states?std::uint8_t(mode>2?2:mode):0;
    rest.id=0;keptRows={};
    return keptDraws==mode;
}
unsigned Renderer::refusalOf(const DrawUniforms& u,unsigned bone){
    if(!keptDraws)return uniformsRefusal(u,bone);
    if(restHint.first==&u&&restHint.second&&bone<u.palette.count&&validPalette(u.palette)){
        ++keptCounts.rests;++keptCounts.hints;
        if(restCount<restKnown.size())restKnown[restCount++]=restHint;
        return 0;
    }
    // What the check reads beside `rest` and the matrices is only read with
    // these on. A vertex's own ambient (channelMask 4) reads normal rows.
    const bool plain=!u.warpCount&&!u.motionWidth&&!u.sceneSnapshot&&!u.depthSnapshot&&u.channelMask!=4;
    if(!plain)return uniformsRefusal(u,bone);
    const auto* at=reinterpret_cast<const std::byte*>(&u);auto* kept=reinterpret_cast<std::byte*>(rest.words.data());
    const std::size_t points=u.pointCount<=maxLights?u.pointCount*sizeof(PointLight):0;
    const bool same=rest.id&&rest.form==u.palette.form&&rest.points==u.pointCount&&
        sameRun(at+restBegin,kept,restPoints-restBegin)&&sameRun(at+restPoints,kept+(restPoints-restBegin),points)&&
        sameRun(at+restAfter,kept+(restAfter-restBegin),restEnd-restAfter);
    if(!same||bone>=u.palette.count||!validPalette(u.palette)){
        if(const unsigned why=uniformsRefusal(u,bone))return why;
        if(!same){
            std::memcpy(kept,at+restBegin,restPoints-restBegin);std::memcpy(kept+(restPoints-restBegin),at+restPoints,points);
            std::memcpy(kept+(restAfter-restBegin),at+restAfter,restEnd-restAfter);
            rest.points=u.pointCount;rest.form=u.palette.form;
            if(!++restIds)++restIds;
            rest.id=restIds;
        }
    }else ++keptCounts.rests;
    if(restCount<restKnown.size())restKnown[restCount++]={&u,rest.id};
    return 0;
}
void Renderer::checkRest(const DrawUniforms& u,std::uint32_t checked){
    if(checked!=rest.id)return; // Its bytes are no longer here.
    const auto* at=reinterpret_cast<const std::byte*>(&u);const auto* kept=reinterpret_cast<const std::byte*>(rest.words.data());
    ++keptCounts.checks;
    keptCounts.wrong+=!(rest.points==u.pointCount&&rest.form==u.palette.form&&sameRun(at+restBegin,kept,restPoints-restBegin)&&
        sameRun(at+restPoints,kept+(restPoints-restBegin),u.pointCount*sizeof(PointLight))&&
        sameRun(at+restAfter,kept+(restAfter-restBegin),restEnd-restAfter));
}
const Renderer::Samplers* Renderer::looseSamplers(const Prepared& p,const std::array<TextureHandle,3>& tx,const DrawUniforms& u){
    if(!keptDraws||u.samplerMask!=p.state.textureMask||p.state.route!=Route::main)return nullptr;
    for(unsigned n=0;n<3;++n)if(u.samplerMask&(1u<<n)){
        const auto* t=lookup(textures,tx[n].value);
        if(!t||!validateSampler(u.samplers[n],t->payload.value.maxLevel+1))return nullptr;
    }
    return &u.samplers;
}
Renderer::KeptState* Renderer::keptState(const Prepared& p,const std::array<TextureHandle,3>& tx,const MaterialParameters* loose){
    const auto* first=reinterpret_cast<const std::byte*>(materials.data());const auto* at=reinterpret_cast<const std::byte*>(&p);
    if(at<first||at>=first+sizeof(materials))return nullptr; // A copy of one (emitDissolving).
    const unsigned slot=unsigned(std::size_t(at-first)/sizeof(materials[0]));
    const unsigned one=slot+(tx[0].value&slotMask)*7;
    if(!loose)return &states[one%keptStates];
    // One material and image in several colours a picture: a state for each.
    std::uint32_t colors=0;
    if(p.parameterStages)for(unsigned n=0;n<4;++n)colors=(colors^loose->colors[n])*0x9e3779b1u;
    return &states[keptStates+(one+(colors>>20))%looseStates];
}
bool Renderer::sameState(const KeptState& k,const Prepared& p,const std::array<TextureHandle,3>& tx,const std::array<C3D_Tex*,3>& bound,const void* other,
                         const Samplers& samplers,const DrawUniforms& u,unsigned fog)const{
    const unsigned units=p.state.textureMask;
    if(!k.valid||k.material!=&p||k.serial!=p.serial||k.fog!=fog||k.cull!=cullOverride||k.pixels!=pixelOverride)return false;
    if(k.other!=other)return false;
    for(unsigned n=0;n<3;++n)if(units&(1u<<n)){
        const auto& t=*bound[n];
        if(k.images[n]!=tx[n].value||k.data[n]!=t.data||k.param[n]!=t.param||k.lod[n]!=lodWord(t)||!(k.samplers[n]==samplers[n]))return false;
    }
    return !p.parameterStages||sameRun(&k.parameters,&u.material,sizeof(MaterialParameters));
}
void Renderer::keepState(KeptState& k,const Prepared& p,const std::array<TextureHandle,3>& tx,const std::array<C3D_Tex*,3>& bound,const void* other,
                         const Samplers& samplers,const DrawUniforms& u,unsigned fog,unsigned fogStage){
    const auto& now=directShadow;
    k.valid=false;
    if(!now.effect||!now.status||now.stages!=63||((now.texConfig&7u)&~now.units))return;
    k.material=&p;k.serial=p.serial;k.fog=std::uint8_t(fog);k.cull=cullOverride;k.pixels=pixelOverride;k.other=other;
    for(unsigned n=0;n<3;++n)if(p.state.textureMask&(1u<<n)){
        const auto& t=*bound[n];
        k.images[n]=tx[n].value;k.data[n]=t.data;k.param[n]=t.param;k.lod[n]=lodWord(t);k.samplers[n]=samplers[n];
    }
    if(p.parameterStages)std::memcpy(static_cast<void*>(&k.parameters),&u.material,sizeof(MaterialParameters));
    k.fogStage=std::uint8_t(fogStage);
    k.effect=now.effectWords;k.units=now.unitWords;k.stages=now.stageWords;k.texConfig=now.texConfig;k.texShadow=now.texShadow;
    k.valid=true;
}
// Compare only: the draw made whole left what a replay would have.
bool Renderer::leftSame(const KeptState& k)const{
    const auto& now=directShadow;
    if(!now.effect||!now.status||now.stages!=63)return true; // Citro3D sent it.
    // The constant blend colour (word 9) stays from the last thing that faded:
    // it only counts where a factor of the blend (word 10) reads it.
    auto effect=now.effectWords;
    const auto readsConstant=[](u32 blend){for(unsigned at=16;at<32;at+=4)if(const u32 f=blend>>at&15u;f>=10&&f<=13)return true;return false;};
    if(!readsConstant(effect[10])&&!readsConstant(k.effect[10]))effect[9]=k.effect[9];
    bool same=effect==k.effect&&!((now.texConfig^k.texConfig)&0xff00ffffu)&&now.texShadow==k.texShadow;
    for(unsigned n=0;n<3;++n)if(k.texConfig&(1u<<n))same&=now.unitWords[n]==k.units[n];
    for(unsigned n=0;n<6;++n){auto words=k.stages[n];if(n==k.fogStage)words[3]=replayFog;same&=now.stageWords[n]==words;}
    return same;
}
// The words of `replay` that differ from what the PICA holds (directShadow).
void Renderer::replayState(direct::Span& s){
    const auto& k=*replay;auto& now=directShadow;
    u32 before=s.offset;
    direct::effect(s,now,k.effect,directCounts);
    if(s.offset!=before)applied.fragmentValid=false;
    before=s.offset;
    for(unsigned n=0;n<3;++n)if(k.texConfig&(1u<<n))direct::unit(s,now,n,k.units[n],directCounts);
    if(s.offset!=before||!now.status||((k.texConfig^now.texConfig)&0xff00ffffu)||k.texShadow!=now.texShadow){
        direct::status(s,now,k.texConfig,k.texShadow,directCounts);
        applied.textureValid=0;
    }
    before=s.offset;
    for(unsigned n=0;n<6;++n){
        if(n!=k.fogStage){direct::stage(s,now,n,k.stages[n],directCounts);continue;}
        auto words=k.stages[n];words[3]=replayFog;direct::stage(s,now,n,words,directCounts);
    }
    if(s.offset!=before)applied.environmentValid=0;
#if !defined(__3DS__)
    citro::follow(k.effect,k.texConfig,k.units,k.stages,k.fogStage,replayFog); // For the tests alone.
#endif
}
// The fast world program's bools and i0 for the rows this draw set (every
// row a bit reads is written by each world draw: 52, 53, 55, 63, 67, 68,
// 81, 94 and, when read, 70 and 82-91). Set once after forgetApplied, then
// only when they differ from Citro3D's copies (which the GX path's b0, b1
// and i0 also change). After a program upload (a bind, or Citro3D's restore
// after the HOME menu, which looks the same) i0 goes out again: Citro3D
// 1.7.1 never sends it again itself (C3Di_DirtyUniforms), while it does
// send its bool copy again after both (C3D_BindProgram, the restore).
// Direct: they go out with the draw (directDraw); else Citro3D sends them.
void Renderer::setFastWorld(unsigned location,bool motion,NormalForm form,const fast_world::Quad& quad,bool pair){
    const auto f=fast_world::flags(applied.rows.data()+location,motion,form,quad,pair);straightWanted=straightBinary&&fast_world::straightOn.load(std::memory_order_relaxed)?fast_world::straight(applied.rows.data()+location,f.bools,motion):-1;
    if(!applied.boolsValid||citro::bools()!=f.bools){
        citro::setBools(f.bools);applied.boolsValid=true;
        if(direct)directBools=true;else citro::markBools();
    }
    if(f.loopRead&&(!applied.loopValid||(citro::flags()&citro::flagVshCode)||citro::loopWord()!=f.loop)){
        citro::setLoop(f.loop);applied.loopValid=true;
        if(direct)directLoop=true;else citro::markLoop();
    }
}
bool Renderer::drawIndexed(unsigned count,const std::uint16_t* indices){
#if defined(DUSK_GAME_DIAGNOSTICS) || defined(DUSK_TEST_ORDERED_STRIP)
    stripDrawing=strips::trial.use(activeStrip,indices,count);
    if(stripDrawing){indices=activeStrip.strip;count=activeStrip.length;}
#endif
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(auto& c=profile::meshCensus;c.on.load(std::memory_order_relaxed)){
        c.draws.fetch_add(1,std::memory_order_relaxed);c.indices.fetch_add(count,std::memory_order_relaxed);
        if(drawnMesh.video[0]){c.video.fetch_add(1,std::memory_order_relaxed);c.videoIndices.fetch_add(count,std::memory_order_relaxed);}
        if(seenByPica(indices)!=indices)c.videoLists.fetch_add(count,std::memory_order_relaxed);
    }
#endif
    if(auto* use=drawnMesh.use){ // What a copy of each part would have saved.
        use->drawn[0]+=count;
        if(const unsigned part=drawnPart(indices);part<meshParts)use->drawn[part]+=count;
    }
    if(program_census::wanted.load(std::memory_order_relaxed)){countProgram(count,indices);} indices=seenByPica(indices);
    if(!direct){C3D_DrawElements(primitiveMode(),int(count),C3D_UNSIGNED_SHORT,indices);return true;}
    return directDraw(count,indices);
}
// Citro3D sends this draw: the rows staged for the direct path become
// Citro3D dirty rows again, every flagged group goes out in its full form.
void Renderer::directFallback(unsigned count,const std::uint16_t* indices){
    ++rowSerial;
    for(unsigned at=0;at<96;++at)if(directRows[at>>5]>>(at&31)&1u)citro::markRowDirty(at);
    if(directBools)citro::markBools();
    if(directLoop)citro::markLoop();
    directBools=directLoop=false;
    leaveStraight(); // Citro3D draws with all the access its bind turns on.
    if(directShadow.access!=boundAccess){citro::flags()|=citro::flagFrameBuf;directShadow.access=boundAccess;}
    directRows={};directShadow.forget();++directFallbacks;
    C3D_DrawElements(primitiveMode(),int(count),C3D_UNSIGNED_SHORT,indices);
}
bool Renderer::directDraw(unsigned count,const std::uint16_t* indices){
    if(!directRecognised){
        directRecognised=true;
        if(!citro::available()){
            direct=false;
#if defined(__3DS__)
            OSReport("Native PICA direct commands: Citro3D context not recognised (refusal 0x%x); Citro3D sends every draw\n",citro::refusal());
#endif
            directFallback(count,indices);return true;
        }
    }
    DUSK_EMIT_LAPS(directLaps);
    u32& flags=citro::flags();
    const u32 before=flags;
    // Worst case of this draw: every group in full (40+34+3*8+6+6*6 words),
    // 95 rows in two runs and the draw: 812 words. emit() reserved 8192.
    auto s=citro::span();
    if(s.room()<2048){if(replay)return false;directFallback(count,indices);return true;}
    // The first draws compare the context fields read here with the values
    // this renderer handed to the setters (the layout of a library it was
    // not built against would differ): on a mismatch the direct path stops.
    if(directChecks<256){
        ++directChecks;
        bool same=true;
        if((before&citro::flagEffect)&&applied.fragmentValid){
            const auto& f=applied.fragment;const auto e=citro::effect();
            same=e.cullMode==(f.cull&3u)&&e.depthTest==((f.depthTest?1u:0u)|((f.depthFunc&7u)<<4)|(f.writeMask<<8))&&
                 e.alphaTest==((f.alphaTest?1u:0u)|((f.alphaFunc&7u)<<4)|(f.alphaReference<<8))&&
                 e.alphaBlend==(f.blend[0]|(f.blend[1]<<8)|(f.blend[2]<<16)|(f.blend[3]<<20)|(f.blend[4]<<24)|(f.blend[5]<<28));
        }
        for(unsigned n=0;same&&n<6;++n)if((before&citro::flagTexEnv(n))&&(applied.environmentValid>>n&1u)){
            direct::StageWords w;citro::stageWords(n,w);direct::StageWords want;std::memcpy(want.data(),&applied.environments[n],sizeof(want));
            same=w==want;
        }
        for(unsigned n=0;same&&n<3;++n)if((before&citro::flagTex(n))&&(applied.textureValid>>n&1u))same=citro::bound(n)==applied.texturePointers[n];
        if(!same){
            direct=false;
#if defined(__3DS__)
            OSReport("Native PICA direct commands: Citro3D context not as expected (draw %u); Citro3D sends every draw from now on\n",directChecks);
#endif
            directFallback(count,indices);return true;
        }
    }
    // A cube map in a flagged unit has ten registers: Citro3D sends it.
    bool cube=false;
    for(unsigned n=0;n<3;++n)if((before&citro::flagTex(n))&&citro::bound(n)){direct::UnitWords w;cube|=!citro::unitWords(n,w);}
    // A program upload, or Citro3D's restore after the HOME menu (which marks
    // the code too): the uniform file is not what the kept rows say. Every
    // row this renderer holds valid goes out again.
    if(before&citro::flagVshCode)for(unsigned i=0;i<3;++i)directRows[i]|=applied.rowValid[i];
    if(cube||citro::othersPending(before)){
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(__3DS__)
        DUSK_EMIT_WHY(citro::pendingWhy(before)|(cube?1u<<8:0u));
#endif
        // Citro3D sends the fast program's words with the rest.
        if(directBools)citro::markBools();
        if(directLoop)citro::markLoop();
        directBools=directLoop=false;
        // Citro3D sends everything pending in its own forms, including the
        // groups flagged for this draw; those are now what the shadow holds.
        citro::flush();++directCounts.flushes;
        if(before&citro::flagBufInfo){
            directShadow.bufferWords[0]=citro::bufferLocation();std::memcpy(directShadow.bufferWords.data()+1,citro::bufferTable(),36*sizeof(direct::u32));
            directShadow.bufferUsed=citro::bufferUsed();directShadow.buffer=true;
        }
        if(before&citro::flagEffect){directShadow.effectWords=direct::effectWords(citro::effect());directShadow.effect=true;}
        for(unsigned n=0;n<3;++n)if(before&citro::flagTex(n)){
            directShadow.units&=~(1u<<n);
            if(citro::bound(n)&&citro::unitWords(n,directShadow.unitWords[n]))directShadow.units|=1u<<n;
        }
        if(before&(citro::flagTexAll|citro::flagTexStatus)){directShadow.texConfig=citro::texConfig();directShadow.texShadow=citro::texShadow();directShadow.status=true;}
        for(unsigned n=0;n<6;++n)if(before&citro::flagTexEnv(n)){citro::stageWords(n,directShadow.stageWords[n]);directShadow.stages|=1u<<n;}
        if(before&citro::flagFrameBuf)directShadow.access=boundAccess; // C3Di_FrameBufBind
        s=citro::span();
        DUSK_EMIT_LAP(directLaps,flush);DUSK_EMIT_COUNT(flushes);
    }else{
        // C3Di_UpdateContext's order: buffers, effect, units and their
        // status, stages; each only what differs from the shadow.
        if(before&citro::flagBufInfo)direct::buffers(s,directShadow,citro::bufferLocation(),citro::bufferTable(),direct::searchAll()?36:citro::bufferUsed(),directCounts);
        if(before&citro::flagEffect)direct::effect(s,directShadow,direct::effectWords(citro::effect()),directCounts);
        if(before&citro::flagTexAll){
            u32 units=0;
            for(unsigned n=0;n<3;++n)if(citro::bound(n)){
                units|=1u<<n;
                if(before&citro::flagTex(n)){direct::UnitWords w;citro::unitWords(n,w);direct::unit(s,directShadow,n,w,directCounts);}
            }
            u32& config=citro::texConfig();
            config=(config&~7u)|units|(1u<<16);
            direct::status(s,directShadow,config,citro::texShadow(),directCounts);
            config&=~(1u<<16);
        }
        for(unsigned n=0;n<6;++n)if(before&citro::flagTexEnv(n)){direct::StageWords w;citro::stageWords(n,w);direct::stage(s,directShadow,n,w,directCounts);}
        flags=before&~(citro::flagBufInfo|citro::flagEffect|citro::flagTexAll|citro::flagTexEnvAll);
        ++directCounts.untouched;
        DUSK_EMIT_LAP(directLaps,groups);
    }
    if(replay)replayState(s);
    {
        auto effect=citro::effect();
        if(replay){ // What accessWords reads.
            effect.fragOpMode=replay->effect[12];effect.depthTest=replay->effect[7];effect.alphaBlend=replay->effect[10];
        }
        const auto wanted=direct::accessWords(effect,boundAccess,direct::accessLevel.load(std::memory_order_relaxed));
#if defined(DUSK_GAME_DIAGNOSTICS)
        profile::countAccess(wanted!=directShadow.access,direct::accessWords(effect,boundAccess,3),boundAccess,count);
#endif
        direct::access(s,directShadow,wanted,directCounts);
    }
    direct::uniforms(s,applied.rows,directRows,directCounts);directRows={};
    direct::switches(s,directLoop,citro::loopWord(),directBools,citro::boolWord(),directCounts);if(before&citro::flagVshCode)straightNow={};if(before&BIT(8))straightNow.program=-1;const auto straightSent=sendProgram(s);
    // Room was checked for the worst case; an overflow would mean a lost
    // command, so the shadow cannot be trusted and nothing is drawn.
    if(s.overflow){
        directShadow.forget();
        // The fast program's words were not sent: Citro3D sends them later.
        if(directBools)citro::markBools();
        if(directLoop)citro::markLoop();
        directBools=directLoop=false;
        return false;
    }
    directBools=directLoop=false;straightNow=straightSent;
    citro::commit(s);
    directCounts.words[direct::groupDraw]+=dusk::native::pica_indexed::count;++directCounts.draws;
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
    direct::directDraws.fetch_add(1,std::memory_order_relaxed);
#endif
    DUSK_EMIT_LAP(directLaps,send);
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(__3DS__)
    const std::uint64_t sent=directLaps.last;citro::packetIn=citro::packetOut=0;
#endif
    citro::issue(count,indices,primitiveMode());
    DUSK_EMIT_LAP(directLaps,issue);
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(__3DS__)
    // The second eye's packet (stereo) is the one recorded: none in tests.
    if(directLaps.on&&citro::packetIn>=sent&&citro::packetOut>=citro::packetIn&&directLaps.last>=citro::packetOut){
        auto& e=profile::emitParts;
        e.guardIn.fetch_add(citro::packetIn-sent,std::memory_order_relaxed);
        e.packet.fetch_add(citro::packetOut-citro::packetIn,std::memory_order_relaxed);
        e.guardOut.fetch_add(directLaps.last-citro::packetOut,std::memory_order_relaxed);
    }
#endif
    return true;
}
void Renderer::publishDirect(){
    auto& v=directPublished.values;
    for(unsigned g=0;g<direct::groups;++g){
        v[g].fetch_add(directCounts.words[g],std::memory_order_relaxed);
        v[direct::groups+g].fetch_add(directCounts.full[g],std::memory_order_relaxed);
        v[2*direct::groups+g].fetch_add(directCounts.delta[g],std::memory_order_relaxed);
    }
    v[3*direct::groups].fetch_add(directCounts.draws,std::memory_order_relaxed);
    v[3*direct::groups+1].fetch_add(directCounts.flushes,std::memory_order_relaxed);
    v[3*direct::groups+2].fetch_add(directFallbacks,std::memory_order_relaxed);
    v[3*direct::groups+3].fetch_add(directCounts.matrixRows,std::memory_order_relaxed);
    v[3*direct::groups+4].fetch_add(directCounts.recordBytes,std::memory_order_relaxed);
    v[3*direct::groups+5].fetch_add(directCounts.largeDraws,std::memory_order_relaxed);
    directCounts={};directFallbacks=0;
}
Renderer::DirectStatistics Renderer::takeDirectStatistics(){
    auto& v=directPublished.values;DirectStatistics out;
    for(unsigned g=0;g<direct::groups;++g){
        out.words[g]=v[g].exchange(0,std::memory_order_relaxed);
        out.full[g]=v[direct::groups+g].exchange(0,std::memory_order_relaxed);
        out.delta[g]=v[2*direct::groups+g].exchange(0,std::memory_order_relaxed);
    }
    out.draws=v[3*direct::groups].exchange(0,std::memory_order_relaxed);
    out.flushes=v[3*direct::groups+1].exchange(0,std::memory_order_relaxed);
    out.fallbacks=v[3*direct::groups+2].exchange(0,std::memory_order_relaxed);
    out.matrixRows=v[3*direct::groups+3].exchange(0,std::memory_order_relaxed);
    out.recordBytes=v[3*direct::groups+4].exchange(0,std::memory_order_relaxed);
    out.largeDraws=v[3*direct::groups+5].exchange(0,std::memory_order_relaxed);
    out.on=direct;return out;
}
// The vertices and, behind them, the indices where the GPU reads them; null: refused.
const std::byte* Renderer::placeTransient(std::span<const Vertex> v,std::span<const std::uint16_t> ix,const DrawUniforms& u,GeometryInfo& info){
    forgetRest();
    if(!inspectGeometry(v,ix,info)||refusalOf(u,info.highestBone)){fail(Error::invalidAsset);return nullptr;}
    if(info.bytes>limits.transientBytes-stats.transientBytes){exhausted="Transient bytes";fail(Error::budget);return nullptr;}
    auto* data=transient+stats.transientBytes;
    std::memcpy(data,v.data(),v.size_bytes());std::memcpy(data+align16(v.size_bytes()),ix.data(),ix.size_bytes());
    if(!publish(data,info.bytes)){fail(Error::publication);return nullptr;}
    // Keep copied bytes until the next completed begin, including failed emits.
    stats.transientBytes+=info.bytes;
    return data;
}
bool Renderer::drawTransient(std::span<const Vertex> v,std::span<const std::uint16_t> ix,MaterialHandle ph,const std::array<TextureHandle,3>& tx,const DrawUniforms& u){
    if(!owner())return false;
    if(!open)return fail(Error::protocol);
    auto* material=lookup(materials,ph.value);if(!material)return fail(Error::invalidHandle);
    GeometryInfo info;const auto* data=placeTransient(v,ix,u,info);
    return data&&emit(reinterpret_cast<const Vertex*>(data),reinterpret_cast<const std::uint16_t*>(data+align16(v.size_bytes())),info,material->payload,tx,u,
                      looseSamplers(material->payload,tx,u));
}
bool Renderer::drawTransient(std::span<const Vertex> v,std::span<const std::uint16_t> ix,MaterialHandle ph,const std::array<TextureHandle,3>& tx,DrawUniforms& u,std::span<const FlatPart> parts){
    if(parts.empty())return drawTransient(v,ix,ph,tx,u);
    if(!owner())return false;
    if(!open)return fail(Error::protocol);
    auto* material=lookup(materials,ph.value);if(!material)return fail(Error::invalidHandle);
    std::size_t all=0;
    for(const auto& part:parts){
        if(!part.indices||part.indices%3||part.indices>ix.size())return fail(Error::invalidAsset);
        all+=part.indices;
    }
    if(all!=ix.size())return fail(Error::invalidAsset);
    GeometryInfo info;const auto* data=placeTransient(v,ix,u,info);if(!data)return false;
    const auto* next=reinterpret_cast<const std::uint16_t*>(data+align16(v.size_bytes()));
    for(const auto& part:parts){
        u.material.colors[0]=part.color;info.indices=part.indices;
        if(!emit(reinterpret_cast<const Vertex*>(data),next,info,material->payload,tx,u))return false;
        next+=part.indices;
    }
    return true;
}
bool Renderer::publish(void* data,std::size_t bytes){
    const auto* p=static_cast<const std::byte*>(data);
    if(deferredPublish.load(std::memory_order_relaxed)&&transient&&p>=transient&&bytes<=limits.transientBytes&&
       std::size_t(p-transient)<=limits.transientBytes-bytes){
        const auto from=std::uint32_t(p-transient),to=std::uint32_t(from+bytes);
        if(to>pendingEnd.load(std::memory_order_relaxed))pendingEnd.store(to,std::memory_order_relaxed);
        if(from<pendingBegin.load(std::memory_order_relaxed))pendingBegin.store(from,std::memory_order_relaxed);
        return true;
    }
    publishFlushes.fetch_add(1,std::memory_order_relaxed);publishBytes.fetch_add(bytes,std::memory_order_relaxed);
    return R_SUCCEEDED(GSPGPU_FlushDataCache(data,bytes));
}
bool Renderer::publishPending(){
    const std::uint32_t end=pendingEnd.exchange(0,std::memory_order_relaxed);
    const std::uint32_t begin=pendingBegin.exchange(~0u,std::memory_order_relaxed);
    if(!transient||end<=begin)return true;
    publishFlushes.fetch_add(1,std::memory_order_relaxed);publishBytes.fetch_add(end-begin,std::memory_order_relaxed);
    return R_SUCCEEDED(GSPGPU_FlushDataCache(transient+begin,end-begin));
}
bool Renderer::billboardsPlain(MaterialHandle ph,const DrawUniforms& u){
    if(!boardCorners||pixelOverride)return false;
    const auto* material=lookup(materials,ph.value);if(!material)return false;
    const auto& p=material->payload;
    // What makes emit choose another program than the plain rigid one, or
    // the plain rigid program compute more than position, colour and the
    // vertex's own coordinates (billboard.v.pica computes no more).
    if(u.linearFog.enabled||u.projective.enabled||u.pointCount||u.motionWidth||u.channelMask||u.alphaLit||u.lit||
       u.warpCount||u.sceneSnapshot||u.depthSnapshot||u.palette.count!=1)return false;
    for(unsigned n=0;n<3;++n)if((p.state.textureMask&(1u<<n))&&!u.uvTransforms[n].passthrough(n))return false;
    // Bone 0 the identity: expand's corners are the view-space positions.
    static constexpr Palette identity=Palette::identity();
    for(unsigned r=0;r<3;++r)if(!sameWords(u.palette.position[r],identity.position[r]))return false;
    return true;
}
bool Renderer::drawBillboards(const BillboardFrame& f,const std::byte* quads,unsigned count,MaterialHandle ph,const std::array<TextureHandle,3>& tx,const DrawUniforms& u){
    if(!owner())return false;
    if(!open)return fail(Error::protocol);
    auto* material=lookup(materials,ph.value);if(!material)return fail(Error::invalidHandle);
    // The program draws what the plain rigid one would, nothing more.
    if(!billboardsPlain(ph,u)||!quads||!count||count>maxBillboards)return fail(Error::invalidAsset);
    const std::size_t bytes=align16(std::size_t(count)*4*sizeof(Billboard));
    if(bytes>limits.transientBytes-stats.transientBytes){exhausted="Transient bytes";return fail(Error::budget);}
    // The bound every corner keeps (what inspectGeometry checks of the
    // expanded corners).
    if(!billboards::allValid(f,quads,count))return fail(Error::invalidAsset);
    // Written past the bytes in use: a refusal below leaves them unused.
    auto* data=transient+stats.transientBytes;
    for(unsigned q=0;q<count;++q){
        Billboard b;std::memcpy(&b,quads+std::size_t(q)*sizeof b,sizeof b);
        auto* out=data+std::size_t(q)*4*sizeof b;
        std::memcpy(out,&b,sizeof b);std::memcpy(out+sizeof b,&b,sizeof b);
        std::memcpy(out+2*sizeof b,&b,sizeof b);std::memcpy(out+3*sizeof b,&b,sizeof b);
    }
    if(!publish(data,bytes))return fail(Error::publication);
    stats.transientBytes+=bytes;
    GeometryInfo info;info.vertices=4*count;info.indices=6*count;info.bytes=bytes;info.rigidFirst=true;info.billboard=true;
    boardFrame=&f;
    const bool drawn=emit(reinterpret_cast<const Vertex*>(data),boardIndices,info,material->payload,tx,u);
    boardFrame=nullptr;
    return drawn;
}
bool Renderer::drawTransientFilled(unsigned vertexCount,unsigned indexCount,MaterialHandle ph,const std::array<TextureHandle,3>& tx,const DrawUniforms& u,
                                   bool (*fill)(void*,Vertex*,std::uint16_t*),void* context){
    if(!owner())return false;
    if(!open)return fail(Error::protocol);
    auto* material=lookup(materials,ph.value);if(!material)return fail(Error::invalidHandle);
    if(!fill||!vertexCount||vertexCount>65536||!indexCount||indexCount%3||indexCount>65535)return fail(Error::invalidAsset);
    const std::size_t vertexBytes=std::size_t(vertexCount)*sizeof(Vertex),bytes=align16(vertexBytes)+align16(std::size_t(indexCount)*2);
    if(bytes>limits.transientBytes-stats.transientBytes){exhausted="Transient bytes";return fail(Error::budget);}
    // Written past the bytes in use: a refusal below leaves them unused.
    auto* data=transient+stats.transientBytes;
    auto* v=reinterpret_cast<Vertex*>(data);
    auto* ix=reinterpret_cast<std::uint16_t*>(data+align16(vertexBytes));
    if(!fill(context,v,ix))return fail(Error::invalidAsset);
    GeometryInfo info;
    if(!inspectGeometry({v,vertexCount},{ix,indexCount},info)||info.bytes!=bytes||(forgetRest(),refusalOf(u,info.highestBone)))return fail(Error::invalidAsset);
    if(!publish(data,info.bytes))return fail(Error::publication);
    stats.transientBytes+=info.bytes;
    return emit(v,ix,info,material->payload,tx,u,looseSamplers(material->payload,tx,u));
}
namespace {
// The stage of a draw whose live register is below zero (signed_sum.hpp).
void addBelowZero(const SignedStage& added,const std::array<std::uint8_t,4>& bindings,const MaterialParameters& m,
                  C3D_TexEnv& env,std::uint32_t& color,std::atomic<unsigned long long>& stages,std::atomic<unsigned long long>& left){
    bool turned=false,kept=(added.otherForms&m.belowZero)!=0;
    if(const auto& a=added.rgb;a.channels){
        const auto sum=signedSum(a,bindings,m,color);kept|=!sum.exact;
        if(sum.function!=Combine::replace){
            C3D_TexEnvSrc(&env,C3D_RGB,sources[a.other],GPU_CONSTANT,GPU_PRIMARY_COLOR);
            C3D_TexEnvOpRgb(&env,rgbOps[a.otherOperand],rgbOps[a.operand],GPU_TEVOP_RGB_SRC_COLOR);
            C3D_TexEnvFunc(&env,C3D_RGB,functions[unsigned(sum.function)]);color=sum.constant;turned=true;
        }
    }
    if(const auto& a=added.alpha;a.channels){
        const auto sum=signedSum(a,bindings,m,color);kept|=!sum.exact;
        if(sum.function!=Combine::replace){
            C3D_TexEnvSrc(&env,C3D_Alpha,sources[a.other],GPU_CONSTANT,GPU_PRIMARY_COLOR);
            C3D_TexEnvOpAlpha(&env,GPU_TEVOP_A(a.otherOperand),GPU_TEVOP_A(a.operand),GPU_TEVOP_A_SRC_ALPHA);
            C3D_TexEnvFunc(&env,C3D_Alpha,functions[unsigned(sum.function)]);color=sum.constant;turned=true;
        }
    }
    if(turned)stages.fetch_add(1,std::memory_order_relaxed);
    if(kept)left.fetch_add(1,std::memory_order_relaxed);
}
// One fog factor for the whole draw (fogPerDrawConstant): the vertex
// program's linear/curve fog evaluated at the view depth of bone 0.
std::uint32_t constantFogFactor(const DrawUniforms& u){
    const auto& fog=u.linearFog;
    const float depth=-u.palette.position[2][3];
    float f=fog.end>fog.start?(depth-fog.start)/(fog.end-fog.start):1.f;
    f=std::clamp(f,0.f,1.f);
    if(fog.curve!=FogCurve::linear){
        const bool reverse=fog.curve==FogCurve::reverseExponential||fog.curve==FogCurve::reverseSquared;
        const bool squared=fog.curve==FogCurve::squared||fog.curve==FogCurve::reverseSquared;
        if(reverse)f=1.f-f;
        if(squared)f*=f;
        f=std::exp2(-8.f*f);
        if(!reverse)f=1.f-f;
    }
    return std::uint32_t(std::lround(std::clamp(f,0.f,1.f)*255.f));
}
}
// Everything emit does for a draw that differs from the ones before it in its
// matrices, its mesh and a material met before: what of that material's words
// the PICA does not hold, the matrices, the buffer, the draw. The ordinary way
// goes through some 60 KB of code for each draw, and a core has 16 KB of
// instruction cache. Every value it leaves behind is the one emit leaves
// (Tools/3ds/test_native_engine.py compares the registers of both ways).
bool Renderer::quick(const Vertex* v,const std::uint16_t* ix,const GeometryInfo& info,Prepared& p,const std::array<TextureHandle,3>& tx,
                     const DrawUniforms& u,const Samplers& samplers){
    const auto& s=p.state;const auto& k=keptRows;
    // The uniform rows that hold: all but the matrices (emit's sameRows).
    const std::uint32_t restNow=restOf(u);
    const auto no=[](unsigned reason){++keptCounts.not_[reason];return false;};
    if(!restNow)return no(0);
    if(k.variant!=applied.variant||k.fog!=p.fogRoute||k.rigid!=info.rigidFirst||info.billboard||info.motionWidth)return no(1);
    if(k.textures!=s.textureMask||k.count!=u.palette.count||k.form!=u.palette.form||
       k.matrices!=(info.matrices?info.matrices:(1u<<u.palette.count)-1))return no(2);
    if(k.rest!=restNow)return no(3);
    if(k.serial!=rowSerial)return no(4);
    // What emit refuses, and what it does beside the kept state.
    const auto& fog=u.linearFog;
    if(((s.depthTest||s.depthWrite)&&!hasDepth)||(u.material.suppliedMask&p.parameterMask)!=p.parameterMask||(u.samplerMask&&&samplers!=&u.samplers)||s.perDrawFog!=fog.supplied||
       s.fog||opacity!=255||dissolve||(fog.enabled&&(p.fogRoute==FogRoute::overlay||p.fogRoute==FogRoute::none)))return no(5);
    if(!direct||!directRecognised||directChecks<256||!applied.fixed||direct::searchAll()||!directShadow.buffer||directBools||directLoop||
       (!applied.boolsValid&&fastWorldProgram(unsigned(applied.variant)))||applied.samples||!applied.buffer||applied.attributes!=(info.zeroUV?2:0)||
       !applied.combinerValid||!(applied.combiner==Applied::Combiner{s.bufferRgbMask,s.bufferAlphaMask,s.bufferColor,0u,s.fogDepthFlip?1u:0u,0u}))return no(6);
    auto& flags=citro::flags();
    if((flags&(citro::flagBufInfo|citro::flagEffect|citro::flagTexAll|citro::flagTexEnvAll|citro::flagVshCode))||citro::othersPending(flags))return no(7);
    std::array<C3D_Tex*,3> bound{&unusedSampler,&unusedSampler,&unusedSampler};std::array<Texture*,3> images{};
    void* linearOnly=nullptr;
    for(unsigned n=0;n<3;++n)if(s.textureMask&(1u<<n)){
        auto* t=lookup(textures,tx[n].value);
        if(!t||t->payload.copy==Copy::undrawn)return no(8);
        images[n]=&t->payload;bound[n]=&t->payload.value;
        if(n==1&&t->payload.other&&!unitReadsVideo(n,t->payload.value.fmt))linearOnly=linearBytes(t->payload);
    }
    const bool fogConstant=fog.enabled&&p.fogRoute==FogRoute::constant,projected=u.projective.enabled&&(s.textureMask&1);
    KeptState* const state=keptState(p,tx,&samplers==&u.samplers?&u.material:nullptr);
    if(!state||!state->valid||state->material!=&p||state->serial!=p.serial)return no(9);
    if(!sameState(*state,p,tx,bound,linearOnly,samplers,u,(!fog.enabled?0u:fogConstant?2u:1u)|(projected?keptProjected:0u)))return no(10);
    auto out=citro::span();
    if(out.room()<8192||(limits.countDraw?!limits.countDraw():limits.prepareDraw!=nullptr)||(applied.buffer!=v&&!citro::moveBuffer(seenByPica(v))))return no(11);
    // From here on it is drawn.
    for(auto* t:images)if(t)t->drawn=std::uint32_t(stats.frames);
    if(applied.buffer!=v){
        applied.buffer=v;
        direct::buffers(out,directShadow,citro::bufferLocation(),citro::bufferTable(),citro::bufferUsed(),directCounts);
        flags&=~citro::flagBufInfo;
    }
    if(state->fogStage<6){
        const auto fogColor=s.fogBlack?fog.color&0xff000000u:fog.color;
        replayFog=(fogColor&fogRgb)|(fogConstant?constantFogFactor(u)<<24:(state->fogStage<s.stageCount?state->stages[state->fogStage][3]:fogColor)&~fogRgb);
    }
    replay=state;replayState(out);replay=nullptr;
    {
        direct::Effect effect;effect.fragOpMode=state->effect[12];effect.depthTest=state->effect[7];effect.alphaBlend=state->effect[10];
        direct::access(out,directShadow,direct::accessWords(effect,boundAccess,direct::accessLevel.load(std::memory_order_relaxed)),directCounts);
    }
    const unsigned location=unsigned(uniformLocations[unsigned(applied.variant)]);
    const auto rows=[&](unsigned at,const Row* from){
        for(const unsigned end=at+3;at<end;++at,++from){
            auto& valid=applied.rowValid[at>>5];const std::uint32_t bit=1u<<(at&31);
            if((valid&bit)&&sameWords(applied.rows[at],*from))continue;
            citro::syncRow(at,*from);applied.rows[at]=*from;valid|=bit;directRows[at>>5]|=bit;++directCounts.matrixRows;
        }
    };
    for(unsigned left=k.matrices;left;left&=left-1){
        const unsigned first=3*unsigned(std::countr_zero(left));
        rows(location+first,&u.palette.position[first]);
        if(k.normals&&!k.posed)rows(location+24+first,&u.palette.normal[first]);
    }
    direct::uniforms(out,applied.rows,directRows,directCounts);directRows={};
    citro::commit(out); // At most 40+34+3*8+6+6*6+95 rows: there was room.
    directCounts.largeDraws+=u.palette.count>separateNormals;
    directCounts.words[direct::groupDraw]+=dusk::native::pica_indexed::count;++directCounts.draws;++directCounts.untouched;
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
    direct::directDraws.fetch_add(1,std::memory_order_relaxed);
#endif
    const auto issue=[&](unsigned count,const std::uint16_t* from){
        if(auto* use=drawnMesh.use){
            use->drawn[0]+=count;
            if(const unsigned part=drawnPart(from);part<meshParts)use->drawn[part]+=count;
        }
        if(program_census::wanted.load(std::memory_order_relaxed)){countProgram(count,from);} citro::issue(count,seenByPica(from),GPU_TRIANGLES);
    };
    stereoProjectionRow=int(location)+48;
#if defined(__3DS__)
    const bool scenePose=width==240 && height==400 &&
        (u.viewProjection[3][2]!=0.f || u.viewProjection[3][0]!=0.f || u.viewProjection[3][1]!=0.f);
    dusk::native::presentation::Scope pose(location,scenePose?k.matrices:0u,
        u.palette.position.data(),reinterpret_cast<std::uintptr_t>(v),modelInstance);
#endif
    issue(info.indices,ix);
    stereoProjectionRow=-1;
    ++keptCounts.draws;++keptCounts.states;++keptCounts.rows;++keptCounts.quick;
    if(info.rigidFirst)++stats.rigidDraws;else ++stats.weightedDraws;
    if(k.uv)++stats.uvDraws;
    if(projected)++stats.projectiveDraws;
    emitted=passEmitted=true;++stats.draws;++stats.frameDraws;stats.triangles+=info.indices/3;failure=Error::none;return true;
}
bool Renderer::emit(const Vertex* v,const std::uint16_t* ix,const GeometryInfo& info,Prepared& p,const std::array<TextureHandle,3>& tx,const DrawUniforms& u,const Samplers* prepared,
                    const DeformStream* deformed){
    DUSK_EMIT_LAPS(laps);
    if(!open)return fail(Error::protocol);
    if(keptDraws==1&&prepared&&!deformed&&stats.frameDraws<limits.drawsPerFrame
       &&quick(v,ix,info,p,tx,u,*prepared)){
        DUSK_EMIT_LAP(laps,draw);
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(__3DS__)
        if(laps.on)profile::emitParts.emits.fetch_add(1,std::memory_order_relaxed);
#endif
        return true;
    }
    const bool fogAlpha=u.linearFog.enabled&&p.fogRoute==FogRoute::vertexAlpha;
    const bool fogConstant=u.linearFog.enabled&&p.fogRoute==FogRoute::constant;
    // A depth-only pass draws into the main target only (an intermediate
    // chain's passes fill their own target as always; the composite takes it).
    const bool depthOnly=depthOnlyPixels(pixelOverride)&&p.state.route!=Route::intermediateFirst&&p.state.route!=Route::intermediate;
    const bool secondFog=!depthOnly&&u.linearFog.enabled&&p.fogRoute==FogRoute::overlay;
    const bool fogDropped=u.linearFog.enabled&&p.fogRoute==FogRoute::none;
    const unsigned draws=secondFog?2:1;
    if(draws>limits.drawsPerFrame-stats.frameDraws){exhausted="Draws per picture";return fail(Error::budget);}
#if defined(__3DS__)
    // Give the PICA completed batches during scene construction. The
    // callback may advance the command span, so read it only afterwards.
    if(limits.prepareDraw&&!limits.prepareDraw())return fail(Error::backend);
    // Other passes may already have consumed part of the shared arena.
    // Check the remaining words before touching state for this draw.
    u32* commands{};
    u32 words{},offset{};
    GPUCMD_GetBuffer(&commands,&words,&offset);
    const unsigned reserve=8192+(draws-1)*1024;
    if(!commands||offset>words)return fail(Error::protocol);
    if(words-offset<reserve){
        if(!limits.ensureWords||!limits.ensureWords(reserve)){exhausted="Command words";return fail(Error::budget);}
        GPUCMD_GetBuffer(&commands,&words,&offset);
        if(!commands||offset>words||words-offset<reserve)return fail(Error::budget);
    }
#endif
    DUSK_EMIT_LAP(laps,enter);
    if((p.state.depthTest||p.state.depthWrite)&&!hasDepth)return fail(Error::invalidAsset);
    if(!prepared&&!validateUniforms(u,info.highestBone))return fail(Error::invalidAsset);
    if((u.material.suppliedMask&p.parameterMask)!=p.parameterMask)return fail(Error::invalidAsset);
    if(u.samplerMask&~p.state.textureMask)return fail(Error::invalidAsset);
    if(p.state.perDrawFog!=u.linearFog.supplied)return fail(Error::invalidAsset);
    const unsigned samplerMask=prepared?p.state.textureMask:u.samplerMask;
    const auto& samplers=prepared?*prepared:u.samplers;
    const bool projected=u.projective.enabled&&(p.state.textureMask&1);
#if defined(DUSK_GAME_DIAGNOSTICS)
    // A/B "nobeams", "emptytest" (model_profile.hpp): what B does to this draw.
    auto beamProbe=profile::BeamProbe::none;
    if(auto& beams=profile::beamCensus;beams.on.load(std::memory_order_relaxed))
        for(unsigned n=0;n<3;++n)
            if((samplerMask&(1u<<n))&&samplers[n].mipmap==Filter::blended)beamProbe=beams.probe.load(std::memory_order_relaxed);
    if(beamProbe==profile::BeamProbe::left){
        profile::beamCensus.indices.fetch_add(info.indices,std::memory_order_relaxed);
        profile::beamCensus.changed.fetch_add(1,std::memory_order_relaxed);
        failure=Error::none;return true;
    }
#endif
    if(u.motionWidth!=info.motionWidth)return fail(Error::invalidAsset);
    // A lit alpha channel is lit in the world programs only (rows 54+.w, 68.w).
    // The world program keeps a homogeneous Q for unit 0, even when the
    // coordinate comes from a normal or from the vertex lighting (Q=1).
    const bool shaderOffset=projected||(u.warpCount&&u.uvTransforms[0].source>2);
    const bool needsWorld=shaderOffset||u.linearFog.enabled||u.pointCount||u.motionWidth||u.channelMask||u.alphaLit;
    if(u.channelMask==4&&!info.rigidFirst)return fail(Error::invalidAsset);
    // The complete projective matrix owns unit0 coordinates. Do not silently
    // ignore a conflicting independent unit0 affine/source transform.
    if(projected&&!u.uvTransforms[0].passthrough(0))return fail(Error::invalidAsset);
    // Four lights at a time where that costs a vertex less (packLights).
    const unsigned matrices=info.matrices?info.matrices:(1u<<u.palette.count)-1;
#if defined(DUSK_GAME_DIAGNOSTICS)
    const bool together=profile::lightQuad.load(std::memory_order_relaxed);
#else
    constexpr bool together=true;
#endif
    LightQuad lights;fast_world::Quad quad;
    // The rows of the draw before this one, but for the matrices (KeptRows).
    const std::uint32_t restNow=keptDraws&&prepared&&!info.billboard?restOf(u):0;
    const bool sameRows=restNow&&keptRows.rest==restNow&&keptRows.serial==rowSerial&&keptRows.matrices==matrices&&keptRows.variant==applied.variant&&
        keptRows.textures==p.state.textureMask&&keptRows.count==u.palette.count&&keptRows.fog==p.fogRoute&&keptRows.form==u.palette.form&&
        keptRows.rigid==info.rigidFirst&&!secondFog&&(applied.boolsValid||!fastWorldProgram(unsigned(applied.variant)))&&!(citro::flags()&citro::flagVshCode);
    const bool rowsKept=sameRows&&keptDraws==1;
    if(!rowsKept&&together&&info.rigidFirst&&!u.motionWidth&&packLights(u,lights)){
        // A warp may change which units make a coordinate (warpStream).
        unsigned units=u.warpCount?7:0;
        for(unsigned n=0;n<3;++n)if((p.state.textureMask&(1u<<n))&&!u.uvTransforms[n].passthrough(n))units|=1u<<n;
        const SingleRows rows{lights.singleCount,std::uint8_t(units),projected,lights.anyCone,u.palette.form};
        const auto place=rows.in(matrices);
        if(!place.step)return emitRanges(v,ix,info,p,tx,u,prepared,deformed,rows);
        quad={true,lights.singleCount,place.first,place.step,lights.anyCone};
#if defined(DUSK_GAME_DIAGNOSTICS)
        ++profile::quadDraws;profile::quadIndices+=info.indices;profile::quadSingles+=info.indices*lights.singleCount;
#endif
    }
    if(fogDropped)++stats.fogDropped;
    std::array<C3D_Tex*,3> bound{};
    void* linearOnly=nullptr; // Unit 1 keeps to these bytes (unitReadsVideo).
    for(unsigned n=0;n<3;++n){bound[n]=&unusedSampler;if(p.state.textureMask&(1u<<n)){
        auto* t=lookup(textures,tx[n].value);if(!t)return fail(Error::invalidHandle);bound[n]=&t->payload.value;
        t->payload.drawn=std::uint32_t(stats.frames);
        if(t->payload.copy==Copy::undrawn&&copiesQueued<copyQueue.size()&&videoImages.load(std::memory_order_relaxed)!=VideoImages::off){
            t->payload.copy=Copy::queued;copyQueue[copiesQueued++]=tx[n];
            const auto& image=t->payload.value;const bool own=samplerMask&(1u<<n);
            const int bias=own?samplers[n].lodBias:std::int16_t(std::uint16_t(image.lodBias)<<3)>>3;
            const bool oneLevel=own?samplers[n].firstLevel>=samplers[n].lastLevel:image.minLevel>=image.maxLevel;
            t->payload.need=std::uint8_t(std::max<unsigned>(t->payload.need,
                imageNeed(unsigned(halfBytes(image.fmt)),bias,oneLevel,!p.state.depthTest)));
        }
        if(n==1&&t->payload.other&&!unitReadsVideo(n,t->payload.value.fmt))linearOnly=linearBytes(t->payload);
        if(!prepared&&(u.samplerMask&(1u<<n))&&!validateSampler(u.samplers[n],bound[n]->maxLevel+1))return fail(Error::invalidAsset);
    }}
    if(u.depthSnapshot){
        // The colour-copy quad has finished with the portrait scratch buffer.
        // Reuse it as an independent depth image. Never bind the live target.
        if(!activeTarget||!u.sceneSnapshot||(p.state.textureMask&3)!=3||
           tx[1].value!=depthScratch.value||!depthScratch.value)return fail(Error::invalidAsset);
#if defined(__3DS__)
        const auto& fb=activeTarget->frameBuf;
        auto* dst=bound[1];
        if(fb.width!=240||fb.height!=400||!fb.depthBuf||dusk::native::abi::depthFormat(&fb)!=GPU_RB_DEPTH24_STENCIL8||
           dst->width!=256||dst->height!=512||dst->fmt!=GPU_RGBA8)return fail(Error::invalidAsset);
        if(!limits.reserveCapture||!limits.reserveCapture())return fail(Error::budget);
        C3D_FrameSplit(GX_CMDLIST_FLUSH);
        C3D_SyncTextureCopy(static_cast<u32*>(fb.depthBuf),GX_BUFFER_DIM(240*2,0),
                            static_cast<u32*>(dst->data),GX_BUFFER_DIM(240*2,16*2),240*400*4,8);
        forgetApplied();
        if(!limits.ensureWords||!limits.ensureWords(reserve))return fail(Error::budget);
        if(stats.frames%60==0) OSReport("Native heat haze: D24S8 copy on unit 1\n");
#endif
    }
    if(u.motionWidth==32&&!u.sceneSnapshot){
        // Sample a private tiled snapshot, never the live color target.
        // The frame completion contract prevents cross-frame slot reuse.
        auto* destination=bound[0];
        const auto& fb=activeTarget->frameBuf;
        if(fb.width!=240||fb.height!=400||destination->width!=256||destination->height!=512||
           !limits.reserveCapture||!limits.reserveCapture())return fail(Error::protocol);
#if defined(__3DS__)
        if(dusk::native::abi::colorFormat(&fb)!=GPU_RB_RGBA8||destination->fmt!=GPU_RGBA8)return fail(Error::invalidAsset);
        C3D_FrameSplit(GX_CMDLIST_FLUSH);
        C3D_SyncTextureCopy(static_cast<u32*>(fb.colorBuf),GX_BUFFER_DIM(240*2,0),
                            static_cast<u32*>(destination->data),GX_BUFFER_DIM(240*2,16*2),240*400*4,8);
        // Rows 400..511 of the snapshot hold no picture: a refraction read
        // past the screen's right edge took black there (D_MN01B, D_MN07
        // water), where GX reads its copy clamped at the edge (gx_pica.cpp
        // gpuCaptureCopy pads it). The last block of eight rows is repeated
        // over them, doubling each time (4 ordered transfers, no overlap).
        {
            constexpr std::size_t block=256*8*4;
            auto* bytes=static_cast<std::uint8_t*>(destination->data);
            for(std::size_t filled=50,source=1;filled<64;filled+=source,source*=2){
                // The room taken above is for the split and the first copy.
                // Without room for these the queue stops the program
                // (libctru gxCmdQueueAdd: svcBreak on a full queue).
                if(!limits.reserveCapture())return fail(Error::budget);
                const std::size_t count=std::min<std::size_t>(source,64-filled);
                C3D_SyncTextureCopy(reinterpret_cast<u32*>(bytes+49*block),GX_BUFFER_DIM(block/16,0),
                                    reinterpret_cast<u32*>(bytes+filled*block),GX_BUFFER_DIM(block/16,0),count*block,8);
            }
        }
        forgetApplied();
        if(!limits.ensureWords||!limits.ensureWords(reserve)){exhausted="Command words";return fail(Error::budget);}
#endif
    }
    float phaseFraction=0;
    const void* samples{};
    if(u.motionWidth){
        const unsigned count=motionPhases(info.motionWidth);
        const float phase=u.motionPhase*count;
        const unsigned frame=unsigned(phase);
        phaseFraction=phase-frame;
        const auto* base=reinterpret_cast<const std::byte*>(ix)+align16(info.indices*2);
        samples=base+(frame%count)*align16(info.vertices*4);
    }
    // Warped units read their per-vertex coordinates from a stream (a
    // deformed draw's second buffer is taken: no face is warped).
    std::optional<std::array<UvTransform,3>> moved;
    WarpStream warped;
    if(u.warpCount&&deformed)warpStats.refused[unsigned(WarpRefusal::motion)].fetch_add(1,std::memory_order_relaxed);
    else if(u.warpCount&&!warpStream(v,info,p.state.textureMask,shaderOffset,u,moved.emplace(u.uvTransforms),warped))warped={};
    const auto& transforms=moved?*moved:u.uvTransforms;
    // Unit 0's own coordinate goes the way of a warp's offset (u94.w).
    if(projected&&u.projective.ownUv)warped.projectedInput=1;
    // Billboards: the static corner numbers take the second stream's place.
    const void* stream=info.billboard?static_cast<const void*>(boardCorners):samples?samples:deformed?deformed->data:warped.data;
    const int attributes=info.billboard?-2:info.zeroUV?int(2+warped.mask):u.motionWidth?1:0;
    if(applied.attributes!=attributes){
        auto* attr=C3D_GetAttrInfo();AttrInfo_Init(attr);
        // contracts.hpp vertexLoaders: the stride below is their sum (asserted there).
        if(info.billboard){
            for(const auto& l:billboards::recordLoaders)AttrInfo_AddLoader(attr,l.input,GPU_FORMATS(l.format),l.components);
            const auto& c=billboards::cornerLoader;AttrInfo_AddLoader(attr,c.input,GPU_FORMATS(c.format),c.components);
        }else if(info.zeroUV){
            for(const auto& l:zero_uv::layouts[warped.mask].loaders)
                AttrInfo_AddLoader(attr,l.input,GPU_FORMATS(l.format),l.components);
        }else for(const auto& l:vertexLoaders)AttrInfo_AddLoader(attr,l.input,GPU_FORMATS(l.format),l.components);
        applied.attributes=attributes;
        applied.buffer=nullptr;
    }
    if(applied.buffer&&applied.buffer!=v&&!applied.samples&&!stream&&!direct::searchAll()){
        // The loaders and the one buffer of the draw before, elsewhere.
        if(!citro::moveBuffer(seenByPica(v)))return fail(Error::backend);
        applied.buffer=v;
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
        direct::movedBuffers.fetch_add(1,std::memory_order_relaxed);
#endif
    }else if(applied.buffer!=v||applied.samples!=stream){
        auto* buffers=C3D_GetBufInfo();BufInfo_Init(buffers);
        applied.buffer=nullptr;
        if(info.billboard){
            // Four copies of each 28-byte record (v0-v2), then the corner
            // numbers (v3) at four bytes a vertex.
            if(BufInfo_Add(buffers,v,sizeof(Billboard),3,0x210)<0||
               BufInfo_Add(buffers,boardCorners,4,1,3)<0)return fail(Error::backend);
        }else if(samples){
            // The independent motion stream supplies v7. The original
            // four weight bytes remain in each 60-byte vertex. PICA
            // requires a 4-byte padding component (0xc) in their place.
            // Without it the fetch consumes 56 bytes at stride 60 (Ordon).
            if(BufInfo_Add(buffers,seenByPica(v),sizeof(Vertex),8,0xc6543210ULL)<0||
               BufInfo_Add(buffers,seenByPica(static_cast<const std::byte*>(samples)),4,1,7)<0)return fail(Error::backend);
        }else if(deformed){
            // v0 (and v1) come from the stream. The element starts after the
            // baked position (and normal) and ends with the next vertex's, as
            // 12 bytes of padding each (0xe), so it still adds up to its
            // stride. The padding goes last (I-PICA-42): with it first the
            // console gave most vertices the normal and the coordinates of
            // others and Midna's face came out crumpled (story-020, -021).
            const bool normals=deformed->inputs==2;
            if(BufInfo_Add(buffers,reinterpret_cast<const std::byte*>(seenByPica(v))+(normals?24:12),sizeof(Vertex),int(vertexLoaders.size()),
                           normals?0xee765432ULL:0xe7654321ULL)<0||
               BufInfo_Add(buffers,deformed->data,normals?24:12,normals?2:1,normals?0x10:0)<0)return fail(Error::backend);
        }else if(info.zeroUV){
            const auto& layout=zero_uv::layouts[warped.mask];
            if(BufInfo_Add(buffers,seenByPica(v),zero_uv::stride,int(layout.count),layout.order)<0||
               (warped.data&&BufInfo_Add(buffers,warped.data,8*warped.count,int(warped.count),warped.streamOrder)<0))
                return fail(Error::backend);
        }else if(warped.data){
            // The replaced UV inputs stay in the vertex buffer as 8-byte
            // padding, so its elements still add up to its stride.
            if(BufInfo_Add(buffers,seenByPica(v),sizeof(Vertex),int(vertexLoaders.size()),warped.vertexOrder)<0||
               BufInfo_Add(buffers,warped.data,8*warped.count,int(warped.count),warped.streamOrder)<0)return fail(Error::backend);
        }else if(BufInfo_Add(buffers,seenByPica(v),sizeof(Vertex),int(vertexLoaders.size()),0x76543210)<0)return fail(Error::backend);
        applied.buffer=v;applied.samples=stream;
    }
    DUSK_EMIT_LAP(laps,check);
    Row uvEnabled{};bool uvNeeded=rowsKept&&keptRows.uv;
    bool normals=false;
    for(unsigned n=0;!rowsKept&&n<3;++n)if((p.state.textureMask&(1u<<n))&&!transforms[n].passthrough(n)){
        const unsigned source=transforms[n].source;
        // 2 selects the normal-generated coordinate; w which normal: 1 the
        // posed one, 2 the vertex's own (uniformsRefusal: never both).
        uvEnabled[n]=UvTransform::fromNormal(source)?2.f:1.f;uvNeeded=true;
        if(source==UvTransform::normalSource){uvEnabled[3]=1;normals=true;}
        else if(source==UvTransform::ownNormalSource)uvEnabled[3]=2;
    }
    // A projection from the normal (u67.x = 2) reads the same one.
    if(projected&&u.projective.source==PositionSource::normal){uvEnabled[3]=1;normals=true;}
    else if(projected&&u.projective.source==PositionSource::ownNormal)uvEnabled[3]=2;
    unsigned variant=shaderIndex(info.rigidFirst,uvNeeded,needsWorld);
    bool world=needsWorld,sendUV=uvNeeded;
    if(info.billboard){
        // billboardsPlain admitted only what the plain rigid program draws.
        if(world||sendUV||projected||!boardFrame)return fail(Error::invalidAsset);
        variant=billboardSlot;
    }
    // A palette without normal rows: only the fast world program makes a
    // normal from the position rows (Tools/3ds/fast_world.py), for vertices
    // of one matrix. An unlit draw that generates nothing from its normal
    // needs none, whatever its palette says. The same program alone takes
    // four lights at once.
    const bool needsNormals=rowsKept?keptRows.normals:u.lit||normals,posed=needsNormals&&u.palette.form!=NormalForm::rows,fast=posed||quad.on;
    if(rowsKept)variant=unsigned(applied.variant);
    else if(fast){
        if(!info.rigidFirst)return fail(Error::invalidAsset);
        variant=fastWorldSlot;world=sendUV=true;
    }
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(&u==&casterUniforms && !world && !sendUV && !info.motionWidth &&
       profile::casterProgram.load(std::memory_order_relaxed)){
        variant=info.rigidFirst?14u:13u;
        profile::casterCalls.fetch_add(1,std::memory_order_relaxed);
        profile::casterIndices.fetch_add(info.indices,std::memory_order_relaxed);
    }
    if(prepared && world && !fast && !rowsKept && profile::distanceProgram.load(std::memory_order_relaxed) &&
       !profile::skipLighting.load(std::memory_order_relaxed) && profile::distanceEligible(u)){
        variant=info.rigidFirst?12u:11u;
        ++profile::distanceDraws;
        profile::distanceIndices+=info.indices;
    }
    if(prepared && !fast && !rowsKept && profile::keepProgram.load(std::memory_order_relaxed)){
        const auto keep=profile::reuseProgram(variant,applied.variant,info.indices,
                                             u.motionWidth||u.warpCount||u.channelMask==4);
        if(keep!=variant){
            ++profile::avoidedBinds;
            variant=keep;
            world=keep>=4;
            sendUV=keep>=2;
        }
    }
    if(variant==8||variant==9||variant==10||variant==15||variant==16)++profile::pointDraws;
    if(variant==15||variant==16){
        ++profile::pairedCalls;
        if(u.lit&&u.pointCount)++profile::pairedLit;
    }
    if(variant>=6&&variant<=8){
        ++profile::shortCalls;
        if(variant==8)++profile::shortWorld;
        profile::shortIndices+=info.indices;
    }
    if(variant==1||variant==3||variant==10){++profile::longCalls;profile::longIndices+=info.indices;}
    // A/B "fastworld": the fast form of slot 8 (its bools and i0 are set
    // before each draw, setFastWorld).
    if(!rowsKept&&(fast||(variant==8&&profile::fastWorld.load(std::memory_order_relaxed)))){
        variant=fastWorldSlot;++profile::fastCalls;profile::fastIndices+=info.indices;
        // Without four at once every light goes as before all of this.
        if(profile::fogTable.load(std::memory_order_relaxed))variant=fogTableSlot;
        else if(!together||profile::eachLight.load(std::memory_order_relaxed))variant=eachLightSlot;
    }
    if(applied.variant!=int(variant)){
        ++profile::programBinds;
        // Two world programs, two plain ones, or one of each.
        const auto worldSlot=[](int v){return v==4||v==5||(v>=8&&v<=12)||(v>=15&&v!=int(billboardSlot));};
        if(applied.variant>=0){
            const bool was=worldSlot(applied.variant),is=worldSlot(int(variant));
            if(was&&is)DUSK_EMIT_COUNT(bindsWorld);else if(!was&&!is)DUSK_EMIT_COUNT(bindsPlain);else DUSK_EMIT_COUNT(bindsAcross);
        }
    }
#endif
    if(applied.variant!=int(variant)){
        // A program switch reloads that program's constants into the uniform
        // file; trust no remembered row afterwards.
        C3D_BindProgram(&programs[variant]);applied.variant=int(variant);applied.rowValid={};++rowSerial;
    }
    const unsigned location=unsigned(uniformLocations[variant]);
    unsigned rowsMoved=0; // Beside those of the matrices.
    auto put=[&](unsigned row,const Row& x){
        const unsigned at=location+row;const std::uint32_t bit=1u<<(at&31);auto& valid=applied.rowValid[at>>5];
        if((valid&bit)&&sameWords(applied.rows[at],x))return false;
        setRow(at,x);applied.rows[at]=x;valid|=bit;++rowsMoved;return true;
    };
    // Every row but those of the matrices comes from `rest` (KeptRows).
    bool rowsOwn=!u.motionWidth;
    Row effects{};
    bool pair=false; // The first two lights together (setFastWorld).
    if(info.billboard){
        // billboard.v.pica's rows: offsets, leans, turns and coordinates per
        // corner, then the projection where every scene program has it (u48).
        const auto rows=billboards::rows(*boardFrame);
        for(unsigned n=0;n<rows.rows.size();++n)put(n,rows.rows[n]);
        for(unsigned n=0;n<4;++n)put(48+n,u.viewProjection[n]);
    }else{
    // Only paletteCount rows are fetched by validated nonzero-weight vertices,
    // and normal rows only by a program that uses the normal.
    for(unsigned left=matrices;left;left&=left-1){
        const unsigned first=3*unsigned(std::countr_zero(left));
        for(unsigned n=first;n<first+3;++n)directCounts.matrixRows+=put(n,u.palette.position[n]);
        if(needsNormals&&!posed)for(unsigned n=first;n<first+3;++n)directCounts.matrixRows+=put(24+n,u.palette.normal[n]);
    }
    directCounts.largeDraws+=u.palette.count>separateNormals;
    rowsMoved=0;
    if(!rowsKept){
    for(unsigned n=0;n<4;++n)put(48+n,u.viewProjection[n]);
    // w>0 lights the vertex; any w!=0 poses the normal (-1: for texgen only).
    bool lightVertex=u.lit;
#if defined(DUSK_GAME_DIAGNOSTICS)
    // Cost probe only. Keep the same vertex program, texture coordinates,
    // normals needed by texgen, uniform traffic and fragment pipeline.
    if(profile::skipLighting.load(std::memory_order_relaxed))lightVertex=false;
#endif
    put(52,{u.ambient[0],u.ambient[1],u.ambient[2],lightVertex?(u.pointCount>2?2.f:1.f):normals?-1.f:0.f});
    if(u.motionWidth){
        const float delta=10.f/(1024*u.motionWidth);
        put(53,{1-phaseFraction,phaseFraction,-1,0});
        if(u.motionWidth==64)put(54,{1.f/2048,1.f/2048,0,0});
        // A snapshot is oriented like the game image. The two signed
        // offsets above are texels of the scene copy, with T inverted.
        else if(projected&&u.sceneSnapshot)put(54,{20.f/1024*snapshot::drawn.x/snapshot::storageW,-10.f/1024*snapshot::drawn.y/snapshot::storageH,0,0});
        else if(projected)put(54,{-10.f/1024/224*(240.f/256),-20.f/1024/304*(400.f/512),0,0});
        else put(54,{2*delta,delta,0,0});
    }
    if(quad.on){
        for(unsigned n=0;n<quadRows;++n)put(quadRow+n,lights.rows[n]);
        if(quad.anyCone)for(unsigned n=0;n<2;++n)put(curveRow+n,lights.curve[n]);
        for(unsigned n=0,each=singleRows(quad.anyCone);n<quad.singles;++n)
            for(unsigned k=0;k<each;++k)put(quad.first+n*quad.step+k,lights.singles[each*n+k]);
    }else{ // One by one.
    // A spot light: w > 1 asks the vertex program for its angular term, and
    // names the row of its direction; its coefficients are in the next row.
    // Palette rows while the draw leaves them free (spotRowsFree: 12+2n, the
    // only ones the other programs read, or 36+2n). Past twelve matrices
    // without normal rows, the colour and falloff rows of the lights this
    // draw has not, then the texture rows of a draw that reads none (tail,
    // b7 of the fast world program). With no pair left the term taken once
    // per draw scales the colour.
    const bool paletteSpots=spotRowsFree(u.palette.count,u.palette.form);
    std::array<std::uint8_t,8> spare{};unsigned spares=0,spareUsed=0;
    if(posed&&!paletteSpots){
        for(unsigned n=std::max(u.pointCount,2u);n<ordinaryLights;++n)spare[spares++]=std::uint8_t(83+3*(n-2));
        if(!uvNeeded&&!normals&&!projected&&!warped.projectedInput&&!u.motionWidth)
            for(const unsigned row:{57u,59u,61u,64u})spare[spares++]=std::uint8_t(row);
    }
    const auto spotAt=[&](unsigned n)->unsigned{
        if(paletteSpots)return (posed?posedSpotRow:spotRow)+2*n;
        return spareUsed<spares?spare[spareUsed++]:0u;
    };
#if defined(DUSK_GAME_DIAGNOSTICS)
    const bool fixedFalloff=drawSphere&&u.pointCount&&profile::fixedFalloff.load(std::memory_order_relaxed);
#else
    constexpr bool fixedFalloff=false;
#endif
    const auto sphere=fixedFalloff?lightBound::inView(*drawSphere,u.palette):lightBound::Sphere{};
    // One or two lights whose cones, if any, go into the colour: together
    // (fast_world.py pair). More of them only with a lit alpha, which four at
    // once have not. The game's falloffs all have k0 = 1.
    pair=pairedLights(variant)&&u.pointCount&&!fixedFalloff&&(u.pointCount<=2||u.alphaLit)&&
         (u.pointCount>1||u.lights[1].color==std::array<float,3>{});
    for(unsigned n=0;pair&&n<u.pointCount;++n){
        const auto& l=u.points[n];
        pair=(n>1||l.falloff[0]==1.f)&&!(l.spot()&&(paletteSpots||spares));
    }
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(pair){++profile::pairDraws;profile::pairIndices+=info.indices;}
#endif
    if(u.pointCount>ordinaryLights&&!stats.lightsDropped++){
#if defined(__3DS__)
        OSReport("Native lighting: a seventh light left out\n");
#endif
    }
    auto pointRow=[&](unsigned n,unsigned positionRow,unsigned colorRow){
        const auto& l=u.points[n];
        const bool spot=l.spot();
        const unsigned spotRows=spot?spotAt(n):0;
        const bool vertexSpot=spotRows!=0;
        float scale=spot&&!vertexSpot?foldedCone(u.palette,l):1.f;
        if((spot&&!vertexSpot)||fixedFalloff)rowsOwn=false;
        // Avoid evaluating distance and angular falloff when both are
        // identically one. Preserve w=0 for directional or disabled lights.
        bool unit=!pair&&!vertexSpot&&l.falloff[0]==1.f&&l.falloff[1]==0.f&&l.falloff[2]==0.f;
        // A factor the same within the bound at every vertex of a rigid
        // draw goes into the colour; the light then takes the unit path.
        if(fixedFalloff&&!unit&&!spot){
            const float factor=lightBound::fixed(l.falloff,l.position,sphere,
                std::max({l.color[0],l.color[1],l.color[2],u.alphaLit?l.alpha:0.f}));
#if defined(DUSK_GAME_DIAGNOSTICS)
            profile::falloffTerms+=info.indices;
            if(factor>=0)profile::falloffFixed+=info.indices;
#endif
            if(factor>=0){unit=true;scale=factor;}
        }
        put(positionRow,{l.position[0],l.position[1],l.position[2],vertexSpot?float(spotRows):unit?.5f:1.f});
        // w: the light's alpha, read when row 68.w lights the alpha channel.
        put(colorRow,{l.color[0]*scale,l.color[1]*scale,l.color[2]*scale,u.alphaLit?l.alpha*scale:0.f});
        if(vertexSpot){
            put(spotRows,{l.direction[0],l.direction[1],l.direction[2],0});
            put(spotRows+1,{l.angle[0],l.angle[1],l.angle[2],0});
        }
    };
    // Row 68.w lights the alpha channel (GX ALPHA0) when above zero: 1 plus
    // the ambient alpha; the programs read it in their lit branch only, so
    // every lit world draw writes it (no earlier draw's value survives).
    const float alphaRow=u.alphaLit?1.f+float(u.alphaAmbient)*(1.f/255):0.f;
    if(u.lit&&world&&!u.pointCount)put(68,{0,0,0,alphaRow});
    for(unsigned n=0;u.lit&&n<2;++n){
        if(n<u.pointCount){
            const auto& l=u.points[n];
            pointRow(n,53+2*n,54+2*n);
            if(!pair)put(68+n,{l.falloff[0],l.falloff[1],l.falloff[2],n==0&&world?alphaRow:0.f});
        }else{
            const auto& l=u.lights[n]; // Beside one light of a pair a black one.
            put(53+2*n,{l.toward[0],l.toward[1],l.toward[2],pair?1.f:0.f});
            put(54+2*n,{l.color[0],l.color[1],l.color[2],0});
        }
    }
    if(pair){
        const auto &a=u.points[0].falloff,&b=u.points[u.pointCount>1].falloff;
        put(68,{0,0,0,alphaRow});
        put(69,{a[1],b[1],a[2],b[2]});
    }
    if(u.pointCount>2)for(unsigned n=2;n<ordinaryLights;++n){
        const unsigned row=82+3*(n-2);
        if(n>=u.pointCount){put(row,{});continue;}
        const auto& l=u.points[n];
        pointRow(n,row,row+1);
        put(row+2,{l.falloff[0],l.falloff[1],l.falloff[2],0});
    }
    }
    if(sendUV||world){
        // The rows of a unit row 63 leaves off are never read (nor sent: a
        // spot light may be using them).
        for(unsigned n=0;n<3;++n)if(uvEnabled[n]>0){
            const auto& transform=transforms[n];
            const bool normal=UvTransform::fromNormal(transform.source);
            for(unsigned r=0;r<2;++r){const auto& x=transform.rows[r];
                put(57+2*n+r,{x[0],x[1],x[2],normal?transform.offset[r]:r==0?float(transform.source):0.f});}
        }
        put(63,uvEnabled);
    }
    if(world){
        Row channel{-1,-1,-1,-1};
        for(unsigned i=0;i<4;++i)if(u.channelMask&(i==3?2u:1u))
            channel[i]=float((u.channelColor>>(8*i))&255)*(1.f/255);
        if(u.channelMask==4)channel[0]=-2.f;
        // x below -1 selects a nonuniform ambient. With y also below -1,
        // the ambient is the vertex color rather than the instance palette.
        if(u.channelMask&8)channel[0]=channel[1]=-2.f;
        if(fogAlpha)channel[3]=2.f;
        put(81,channel);
        if(projected)for(unsigned n=0;n<3;++n)put(64+n,u.projective.rows[n]);
        const auto& fog=u.linearFog;
        const bool curve=fog.enabled&&fog.curve!=FogCurve::linear;
        const float span=fogAlpha?1.f:.875f,origin=fogAlpha?0.f:.0625f;
        if(fog.enabled){
            const bool reverse=fog.curve==FogCurve::reverseExponential||fog.curve==FogCurve::reverseSquared;
            const bool squared=fog.curve==FogCurve::squared||fog.curve==FogCurve::reverseSquared;
            put(94,{curve?8.f:0.f,reverse?1.f:0.f,squared?1.f:0.f,float(warped.projectedInput)});
            // The fast world program takes the fog range in closed form.
            const bool table=fog.radial&&!closedFog(variant);
            if(fog.radial){
                const float across=-fog.canvasWidth/fog.viewportWidth,centre=(fog.canvasWidth-2*fog.center)/fog.viewportWidth;
                if(table)put(70,{across,centre,9.f,1.f});
                else{
                    const float c=fast_world::fogSpread(fog.radius),root=std::sqrt(c);
                    put(70,{root*across,root*centre,0.f,c});
#if defined(DUSK_GAME_DIAGNOSTICS)
                    if(!fogConstant&&!fogDropped){++profile::closedFogDraws;profile::closedFogIndices+=info.indices;}
#endif
                }
            }else put(70,{});
            if(table)for(unsigned i=0;i<10;++i)
                put(71+i,{fog.radius[i],fog.radius[std::min(9u,i+1)]-fog.radius[i],span,origin});
            else if(curve)put(71,{0,0,span,origin});
        }
        // Without fog only u94.w is read: the projected unit's warp input.
        if(!fog.enabled)put(94,{0,0,0,float(warped.projectedInput)});
        const float scale=fog.enabled?(curve?1.f:span)/(fog.end-fog.start):0.f;
        effects={u.projective.source==PositionSource::posed?1.f:u.projective.source>=PositionSource::normal?2.f:0.f,projected?1.f:0.f,scale,
                 fog.enabled?(curve?0.f:origin)-fog.start*scale:0.f};
        put(67,secondFog||fogConstant||fogDropped?Row{effects[0],effects[1],0,0}:effects);
    }
    }
    if(restNow){
        if(rowsKept)++keptCounts.rows;
        else if(sameRows&&rowsOwn){++keptCounts.checks;if(rowsMoved)++keptCounts.wrong;}
        if(rowsOwn&&!secondFog)keptRows={restNow,rowSerial,matrices,int(variant),p.state.textureMask,u.palette.count,p.fogRoute,u.palette.form,info.rigidFirst,uvNeeded,needsNormals,posed};
        else keptRows.rest=0;
    }
    }
    DUSK_EMIT_LAP(laps,uniforms);
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(profile::textureCensus.on.load(std::memory_order_relaxed))
        for(unsigned n=0;n<3;++n)if(p.state.textureMask&(1u<<n)){
            const unsigned format=std::min(unsigned(bound[n]->fmt),13u);
            profile::textureCensus.indices[2*format+(bound[n]->maxLevel>0?1u:0u)].fetch_add(info.indices,std::memory_order_relaxed);
        }
    if(auto& c=profile::videoCensus;c.on.load(std::memory_order_relaxed))
        for(unsigned n=0;n<3;++n)if(p.state.textureMask&(1u<<n)){
            c.units.fetch_add(1,std::memory_order_relaxed);c.indices.fetch_add(info.indices,std::memory_order_relaxed);
            if(!inVram(n==1&&linearOnly?linearOnly:bound[n]->data))continue;
            c.video.fetch_add(1,std::memory_order_relaxed);c.videoIndices.fetch_add(info.indices,std::memory_order_relaxed);
        }
#endif
    // Fragment state, texture units and combiner stages as this material last
    // left them with these images (KeptState).
    const auto& s=p.state;
    const bool inStage=u.linearFog.enabled&&!secondFog&&!fogDropped;
    const unsigned fogStage=inStage?std::min(s.stageCount,5u):6u;
    // Fog mixes towards its colour once, in the first of several passes.
    const auto fogColor=s.fogBlack?u.linearFog.color&0xff000000u:u.linearFog.color;
    const unsigned fogKind=(!u.linearFog.enabled?0u:fogDropped?3u:fogConstant?2u:1u)|(projected?keptProjected:0u);
    KeptState* const state=keptDraws&&prepared&&direct&&directRecognised&&applied.fixed&&!s.fog&&opacity==255&&!secondFog&&
        !u.sceneSnapshot&&!u.depthSnapshot&&!u.motionWidth&&!u.warpCount&&!dissolve?keptState(p,tx,prepared==&u.samplers?&u.material:nullptr):nullptr;
    const bool stateSame=state&&!(citro::flags()&(citro::flagEffect|citro::flagTexAll|citro::flagTexEnvAll))&&sameState(*state,p,tx,bound,linearOnly,samplers,u,fogKind);
    const bool stateKept=stateSame&&keptDraws==1;
    if(stateSame&&fogStage<6)
        replayFog=(fogColor&fogRgb)|(fogConstant?constantFogFactor(u)<<24:(fogStage<s.stageCount?state->stages[fogStage][3]:fogColor)&~fogRgb);
    const auto combine=[&]{
        const Applied::Combiner combiner{s.bufferRgbMask,s.bufferAlphaMask,s.bufferColor,s.fog?1u:0u,s.fogDepthFlip?1u:0u,s.fog?s.fogColor:0u};
        if(!applied.combinerValid||!(applied.combiner==combiner)){
            C3D_TexEnvBufUpdate(C3D_RGB,s.bufferRgbMask);C3D_TexEnvBufUpdate(C3D_Alpha,s.bufferAlphaMask);C3D_TexEnvBufColor(s.bufferColor);
            C3D_FogGasMode(s.fog?GPU_FOG:GPU_NO_FOG,GPU_PLAIN_DENSITY,s.fogDepthFlip);
            if(s.fog)C3D_FogColor(s.fogColor);
            applied.combiner=combiner;applied.combinerValid=true;
        }
    };
    if(stateKept)combine();
    else{
    for(unsigned n=0;n<3;++n){
        // One image may be projected in unit0 and ordinary2D in unit1/2.
        // Citro3D rejects a non2D descriptor on those latter units. Retain
        // separate stable views without duplicating or mutating owned images.
        // A unit is rebound only when its descriptor or its storage differs.
        auto* sampler=bound[n];
        // One mip level a fragment: a main-pass unit (no projection, screen
        // copy or warp) whose image has levels is read with the mip filter
        // nearest where the material asks for a linear blend of two levels
        // (GX LIN_MIP_LIN, most of the game's images). On the PICA that
        // second level costs as much as all other filtering: an A/B on the console
        // saved 1.0 to 3.9 ms of GPU time a picture in six rooms, one-texel
        // filtering saved no more, and the pictures differ only in where
        // the level changes. That loss of texture detail is
        // accepted for the speed it gives. A few images are only there at
        // some distance and show it: they say blended (I-PICA-59).
        const bool singleLevel=(p.state.textureMask&(1u<<n)) && p.state.route==Route::main && !(n==0&&projected) &&
            !u.sceneSnapshot && !u.depthSnapshot && !u.warpCount &&
            ((samplerMask&(1u<<n))?samplers[n].firstLevel<samplers[n].lastLevel&&samplers[n].mipmap==Filter::linear:
                                   sampler->maxLevel>sampler->minLevel&&(sampler->param&GPU_TEXTURE_MIP_FILTER(GPU_LINEAR)));
        if((samplerMask&(1u<<n))||(n==0&&projected)||singleLevel||(n==1&&linearOnly)){
            C3D_Tex view=*sampler;
            if(n==1&&linearOnly)view.data=linearOnly;
            if(samplerMask&(1u<<n)){
                const auto& sampling=samplers[n];
                C3D_TexSetFilter(&view,filters[unsigned(sampling.magnify)],filters[unsigned(sampling.minify)]);
                C3D_TexSetFilterMipmap(&view,filters[unsigned(sampling.mipmap)]);
                C3D_TexSetWrap(&view,wraps[unsigned(sampling.wrapS)],wraps[unsigned(sampling.wrapT)]);
                view.lodBias=std::uint16_t(sampling.lodBias)&0x1fff;
                view.minLevel=sampling.firstLevel;view.maxLevel=sampling.lastLevel;
#if defined(DUSK_GAME_DIAGNOSTICS)
                // A/B "beamlevels": B reads one level of these too.
                if(auto& beams=profile::beamCensus;sampling.mipmap==Filter::blended&&beams.on.load(std::memory_order_relaxed)){
                    beams.indices.fetch_add(info.indices,std::memory_order_relaxed);
                    if(beamProbe==profile::BeamProbe::single){
                        beams.changed.fetch_add(1,std::memory_order_relaxed);C3D_TexSetFilterMipmap(&view,GPU_NEAREST);
                    }
                }
                // Leave cutouts, screen copies, projections, animation and
                // the 2D path alone. Change only this sampler descriptor.
                if(prepared && sampling.firstLevel<sampling.lastLevel &&
                   p.state.route==Route::main && p.state.depthTest && p.state.depthWrite &&
                   p.state.alpha==Compare::always && !projected && !u.sceneSnapshot &&
                   !u.depthSnapshot && !u.motionWidth && !u.warpCount){
                    const auto probe=profile::mipProbe.load(std::memory_order_relaxed);
                    const auto window=profile::mipWindow(sampling.lodBias,sampling.firstLevel,sampling.lastLevel,probe);
                    view.lodBias=std::uint16_t(window.bias)&0x1fff;
                    view.maxLevel=window.last;
                    if(probe==profile::MipProbe::soft&&window.bias!=sampling.lodBias)
                        profile::textureCensus.softened.fetch_add(1,std::memory_order_relaxed);
                }
#endif
            }
            if(n==0&&projected)view.param=(view.param&~GPU_TEXTURE_MODE(7))|GPU_TEXTURE_MODE(GPU_TEX_PROJECTION);
            if(singleLevel){
                const bool twoLevels=view.maxLevel>view.minLevel&&(view.param&GPU_TEXTURE_MIP_FILTER(GPU_LINEAR));
#if defined(DUSK_GAME_DIAGNOSTICS)
                // A/B "trilinear" keeps the material's blend of two levels
                // (the control), "point" reads one texel (a cost probe).
                auto& census=profile::filterCensus;
                const auto mode=census.mode.load(std::memory_order_relaxed);
                if(census.on.load(std::memory_order_relaxed)){
                    census.indices.fetch_add(info.indices,std::memory_order_relaxed);
                    if(twoLevels)census.trilinear.fetch_add(info.indices,std::memory_order_relaxed);
                    if(mode!=profile::FilterProbe::normal&&(twoLevels||mode==profile::FilterProbe::point))
                        census.changed.fetch_add(1,std::memory_order_relaxed);
                }
                if(mode==profile::FilterProbe::point){C3D_TexSetFilter(&view,GPU_NEAREST,GPU_NEAREST);C3D_TexSetFilterMipmap(&view,GPU_NEAREST);}
                else if(mode!=profile::FilterProbe::trilinear&&twoLevels)C3D_TexSetFilterMipmap(&view,GPU_NEAREST);
#else
                if(twoLevels)C3D_TexSetFilterMipmap(&view,GPU_NEAREST);
#endif
            }
            if((applied.textureValid&(1u<<n))&&applied.texturePointers[n]==&samplerViews[n]&&sameWords(applied.textures[n],view))continue;
            samplerViews[n]=view;sampler=&samplerViews[n];
        }else if((applied.textureValid&(1u<<n))&&applied.texturePointers[n]==sampler&&sameWords(applied.textures[n],*sampler))continue;
        applied.textures[n]=*sampler;applied.texturePointers[n]=sampler;applied.textureValid|=1u<<n;
        C3D_TexBind(n,sampler);
    }
    DUSK_EMIT_LAP(laps,textures);
    // The texture units a stage names; all three source slots count, used or
    // not, so a unit it reads is never turned off.
    const auto unitsOf=[](const C3D_TexEnv& env){
        unsigned read=0;
        for(const unsigned src:{unsigned(env.srcRgb),unsigned(env.srcAlpha)})
            for(unsigned k=0;k<3;++k){const unsigned x=(src>>(4*k))&15u;if(x>=GPU_TEXTURE0&&x<=GPU_TEXTURE2)read|=1u<<(x-GPU_TEXTURE0);}
        return read;
    };
    auto environment=[&](unsigned n,const C3D_TexEnv& env){
        if((applied.environmentValid&(1u<<n))&&sameWords(applied.environments[n],env))return;
        applied.environments[n]=env;C3D_SetTexEnv(int(n),&applied.environments[n]);applied.environmentValid|=1u<<n;
        applied.unitsRead[n]=std::uint8_t(unitsOf(env));
    };
    // Keep cutout masks intact. Opaque surfaces use the blend constant
    // below. For alpha-blended layers scale the final alpha after fog.
    const auto& blend=p.state.customBlend;
    // The later passes of a split material read the alpha its first pass
    // leaves in the target: a first pass that draws only the alpha fades too.
    const bool alphaOnly=!p.state.colorWrite && p.state.alphaWrite && !p.state.laterPass;
    const bool fade=opacity<255 && !depthOnly && (p.state.colorWrite || alphaOnly) &&
        (p.state.route==Route::main || p.state.route==Route::composite);
    const bool byAlpha=alphaOnly || p.state.blend==Blend::alpha || p.state.blend==Blend::additive ||
        (p.state.blend==Blend::custom && blend.color==BlendEquation::add &&
         blend.colorSource==BlendFactor::sourceAlpha &&
         (blend.colorDestination==BlendFactor::oneMinusSourceAlpha || blend.colorDestination==BlendFactor::one));
    const unsigned afterFog=p.state.stageCount+unsigned(inStage);
    for(unsigned n=0;n<6;++n){
        if(fade && byAlpha && n==afterFog){
            C3D_TexEnv env;C3D_TexEnvInit(&env);
            C3D_TexEnvSrc(&env,C3D_Alpha,GPU_PREVIOUS,GPU_CONSTANT,GPU_PREVIOUS);
            C3D_TexEnvFunc(&env,C3D_Alpha,GPU_MODULATE);
            C3D_TexEnvColor(&env,unsigned(opacity)<<24);
            environment(n,env);
            continue;
        }
        const bool fogs=n==fogStage;
        if(!fogs&&!(p.parameterStages&(1u<<n))){environment(n,p.env[n]);continue;}
        // Keep the immutable prepared template unchanged between instances.
        auto env=p.env[n];auto color=p.state.stages[n].constant;
        if(p.parameterStages&(1u<<n)){
            for(unsigned c=0;c<4;++c)if(auto binding=p.state.stages[n].constantBindings[c]){
                const auto value=parameterByte(u.material,binding);
                color=(color&~(255u<<(8*c)))|(value<<(8*c));
            }
            if(u.material.belowZero)addBelowZero(p.added[n],p.state.stages[n].constantBindings,u.material,env,color,signedStats.stages,signedStats.kept);
        }
        if(fogs){
            // Its own stage, or the colour half of the material's sixth
            // (fogStageFree): the alpha half reads its constant's alpha there.
            C3D_TexEnvSrc(&env,C3D_RGB,GPU_CONSTANT,GPU_PREVIOUS,fogConstant?GPU_CONSTANT:fogAlpha?GPU_PRIMARY_COLOR:GPU_TEXTURE2);
            C3D_TexEnvOpRgb(&env,GPU_TEVOP_RGB_SRC_COLOR,GPU_TEVOP_RGB_SRC_COLOR,fogConstant||fogAlpha?GPU_TEVOP_RGB_SRC_ALPHA:GPU_TEVOP_RGB_SRC_COLOR);
            C3D_TexEnvFunc(&env,C3D_RGB,GPU_INTERPOLATE);
            const auto alpha=fogConstant?constantFogFactor(u)<<24:n<p.state.stageCount?color&0xff000000u:fogColor&0xff000000u;
            color=(fogColor&0x00ffffffu)|alpha;
        }
        C3D_TexEnvColor(&env,color);environment(n,env);
    }
    {
        // Citro3D enables every unit that holds a texture, and the 8x8 ramp
        // fills the free ones, so all three units sampled every pixel (one
        // list in Ordon: 489 of 526 draws enabled a unit no stage reads). Turn
        // off each unit that no combiner source names (unitsOf).
        unsigned read=0;
        for(unsigned n=0;n<6;++n)read|=direct::searchAll()?unitsOf(applied.environments[n]):applied.unitsRead[n];
        for(unsigned n=0;n<3;++n)if(!(read&(1u<<n))&&citro::bound(n)){citro::unbind(n);applied.texturePointers[n]=nullptr;}
    }
    if(!applied.fixed){
        // The vertex shaders light the scene and no stage reads the PICA's
        // lighting unit. Citro3D ignores a bind of the environment it holds,
        // none since C3D_Init: until a return from the HOME menu the unit
        // stayed as the title before this one left it. Marked, its two
        // enable registers are sent.
        C3D_LightEnvBind(nullptr);citro::flags()|=citro::flagLightEnv;
        applied.fixed=true;
    }
    combine();
    if(s.fog&&applied.fogTable!=&p.fog){C3D_FogLutBind(&p.fog);applied.fogTable=&p.fog;}
    Applied::Fragment fragment{};
    const Cull cull=cullOverride?Cull(cullOverride-1):s.cull;
    fragment.cull=cull==Cull::none?GPU_CULL_NONE:cull==Cull::front?GPU_CULL_FRONT_CCW:GPU_CULL_BACK_CCW;
    fragment.depthTest=s.depthTest;fragment.depthFunc=tests[unsigned(s.depth)];
    // GX updates depth only with the compare enabled (GXSetZMode); the PICA
    // write mask writes without the test. A sky dome with compare off and
    // update on would otherwise write its finite radius and hide every
    // farther surface (vrbox_sora: the distant Ordon cliffs).
    fragment.writeMask=GPU_WRITEMASK((s.colorWrite?7:0)|(s.alphaWrite?8:0)|(s.depthWrite&&s.depthTest?16:0));
    fragment.alphaTest=s.alpha!=Compare::always&&(depthOnly||!s.alphaTestDepthOnly);
    fragment.alphaFunc=tests[unsigned(s.alpha)];fragment.alphaReference=s.alphaReference;
    if(s.blend==Blend::custom){const auto& b=s.customBlend;
        fragment.blend[0]=blendEquations[unsigned(b.color)];fragment.blend[1]=blendEquations[unsigned(b.alpha)];
        fragment.blend[2]=blendFactors[unsigned(b.colorSource)];fragment.blend[3]=blendFactors[unsigned(b.colorDestination)];
        fragment.blend[4]=blendFactors[unsigned(b.alphaSource)];fragment.blend[5]=blendFactors[unsigned(b.alphaDestination)];
    }else if(s.blend==Blend::opaque){
        fragment.blend[0]=fragment.blend[1]=GPU_BLEND_ADD;fragment.blend[2]=fragment.blend[4]=GPU_ONE;fragment.blend[3]=fragment.blend[5]=GPU_ZERO;
    }else{
        const bool alpha=s.blend==Blend::alpha;
        fragment.blend[0]=fragment.blend[1]=GPU_BLEND_ADD;fragment.blend[2]=GPU_SRC_ALPHA;fragment.blend[4]=GPU_ONE;
        fragment.blend[3]=fragment.blend[5]=alpha?GPU_ONE_MINUS_SRC_ALPHA:GPU_ONE;
    }
    if(depthOnly){
        // mDoExt_invJntPacket: GFSetZMode(1, GX_LEQUAL, 1) and
        // GFSetBlendModeEtc(GX_BM_NONE, .., colour 0, alpha 0) after the
        // material; l_invisibleMat (2) also sets the alpha compare to ALWAYS
        // and GX_CULL_BACK (Cull::front natively, source_material.cpp). The
        // native clip depth is reversed: GX_LEQUAL is Compare::greaterEqual.
        fragment.depthTest=true;fragment.depthFunc=tests[unsigned(Compare::greaterEqual)];fragment.writeMask=GPU_WRITEMASK(16);
        fragment.blend[0]=fragment.blend[1]=GPU_BLEND_ADD;fragment.blend[2]=fragment.blend[4]=GPU_ONE;fragment.blend[3]=fragment.blend[5]=GPU_ZERO;
        if(pixelOverride==depthAlways){fragment.alphaTest=false;fragment.alphaFunc=GPU_ALWAYS;fragment.alphaReference=0;fragment.cull=GPU_CULL_FRONT_CCW;}
    }
    // Every fragment has alpha 1 (Model::solidAlpha proved the blend): the
    // colour replaces the picture's, and its depth hides the later surfaces
    // that a depth-only pass before it would have hidden.
    // A later pass, which adds to the first one, keeps its own operations.
    // The other values: what an actor wrote into the material.
    if(pixelOverride>=solidPixels&&(p.state.route==Route::main||p.state.route==Route::composite)&&!p.state.laterPass&&p.state.depth==Compare::greaterEqual){
        const auto written=writtenBlend(pixelOverride);
        fragment.writeMask=(fragment.writeMask&~16u)|(writtenDepth(pixelOverride)?16u:0u);
        fragment.blend[0]=GPU_BLEND_ADD;fragment.blend[2]=written==PixelBlend::replace?GPU_ONE:GPU_SRC_ALPHA;
        fragment.blend[3]=written==PixelBlend::replace?GPU_ZERO:written==PixelBlend::add?GPU_ONE:GPU_ONE_MINUS_SRC_ALPHA;
    }
#if defined(DUSK_GAME_DIAGNOSTICS)
    // A/B "early" (model_profile.hpp): only a draw whose every fragment that
    // passes the real tests also writes its depth may use the early test.
    // The clear value is 0, the depth clear (reversed depth: far is 0);
    // Citro3D clears the early data at every target change and list split.
    if(!depthOnly && !secondFog && p.state.route==Route::main && fragment.depthTest && (fragment.writeMask&16u) &&
       !fragment.alphaTest && (fragment.depthFunc==GPU_GEQUAL||fragment.depthFunc==GPU_GREATER) &&
       fragment.blend[0]==GPU_BLEND_ADD && fragment.blend[2]==GPU_ONE && fragment.blend[3]==GPU_ZERO){
        profile::earlyDepth.candidates.fetch_add(1,std::memory_order_relaxed);
        if(profile::earlyDepth.on.load(std::memory_order_relaxed)){
            fragment.earlyDepth=1u+unsigned(fragment.depthFunc==GPU_GEQUAL?GPU_EARLYDEPTH_GEQUAL:GPU_EARLYDEPTH_GREATER);
            profile::earlyDepth.enabled.fetch_add(1,std::memory_order_relaxed);
        }
    }
#endif
    if(fade && fragment.blend[0]==GPU_BLEND_ADD && fragment.blend[2]==GPU_ONE && fragment.blend[3]==GPU_ZERO){
        fragment.blend[2]=GPU_CONSTANT_ALPHA;fragment.blend[3]=GPU_ONE_MINUS_CONSTANT_ALPHA;
        if(s.alphaWrite && fragment.blend[4]==GPU_ONE && fragment.blend[5]==GPU_ZERO){
            fragment.blend[4]=GPU_CONSTANT_ALPHA;fragment.blend[5]=GPU_ONE_MINUS_CONSTANT_ALPHA;
        }
        fragment.blendColor=unsigned(opacity)<<24;
    }
#if defined(DUSK_GAME_DIAGNOSTICS)
    // Light added by its alpha, no depth write: a pixel of alpha 0 changes nothing.
    if(beamProbe==profile::BeamProbe::tested&&!secondFog&&!fragment.alphaTest&&!(fragment.writeMask&16u)&&
       fragment.blend[0]==GPU_BLEND_ADD&&fragment.blend[1]==GPU_BLEND_ADD&&
       fragment.blend[2]==GPU_SRC_ALPHA&&fragment.blend[3]==GPU_ONE&&fragment.blend[5]==GPU_ONE){
        fragment.alphaTest=true;fragment.alphaFunc=GPU_GREATER;fragment.alphaReference=0;
        profile::beamCensus.changed.fetch_add(1,std::memory_order_relaxed);
    }
#endif
    if(!applied.fragmentValid||!(applied.fragment==fragment)){
        const auto& f=fragment;
        C3D_FragOpMode(GPU_FRAGOPMODE_GL);
        C3D_EarlyDepthTest(f.earlyDepth!=0,f.earlyDepth?GPU_EARLYDEPTHFUNC(f.earlyDepth-1):GPU_EARLYDEPTH_GREATER,0);
        C3D_DepthMap(true,-1,0);
        C3D_CullFace(GPU_CULLMODE(f.cull));
        C3D_StencilTest(false,GPU_ALWAYS,0,255,0);C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_KEEP);
        C3D_DepthTest(f.depthTest,GPU_TESTFUNC(f.depthFunc),GPU_WRITEMASK(f.writeMask));
        if(f.blendColor)C3D_BlendingColor(f.blendColor);
        C3D_AlphaTest(f.alphaTest,GPU_TESTFUNC(f.alphaFunc),int(f.alphaReference));
        C3D_AlphaBlend(GPU_BLENDEQUATION(f.blend[0]),GPU_BLENDEQUATION(f.blend[1]),GPU_BLENDFACTOR(f.blend[2]),GPU_BLENDFACTOR(f.blend[3]),
                       GPU_BLENDFACTOR(f.blend[4]),GPU_BLENDFACTOR(f.blend[5]));
        applied.fragment=fragment;applied.fragmentValid=true;
    }
    }
    DUSK_EMIT_LAP(laps,combiner);
    // The control of A/B "eachlight" has no pair and says true (flags).
    const bool plain=pair||!pairedLights(variant);
    if(!rowsKept&&fastWorldProgram(variant))setFastWorld(location,u.motionWidth!=0,u.palette.form,quad,plain);
    stereoProjectionRow=int(location)+48;
#if defined(__3DS__)
    snapshot::projectedCopy=projected && u.sceneSnapshot && u.projective.source==PositionSource::posed;
#endif
#if defined(__3DS__)
    const bool scenePose=!info.billboard && width==240 && height==400 &&
        (u.viewProjection[3][2]!=0.f || u.viewProjection[3][0]!=0.f || u.viewProjection[3][1]!=0.f);
    const bool casting=&u==&casterUniforms;
    dusk::native::presentation::Scope pose(location,(scenePose||casting)?matrices:0u,
        u.palette.position.data(),reinterpret_cast<std::uintptr_t>(v),modelInstance,casting);
#endif
    replay=stateKept?state:nullptr;
    const bool drawn=drawIndexed(info.indices,ix);
    replay=nullptr;
#if defined(__3DS__)
    snapshot::projectedCopy=false;
#endif
    stereoProjectionRow=-1;
    if(!drawn)return fail(Error::backend);
    if(keptDraws){
        ++keptCounts.draws;
        if(stateKept)++keptCounts.states;
        else if(state){
            if(stateSame){++keptCounts.checks;keptCounts.wrong+=!leftSame(*state);}
            keepState(*state,p,tx,bound,linearOnly,samplers,u,fogKind,fogStage);
        }
    }
    if(secondFog){
        // Reuse the exact geometry, program, projection and cull state. The
        // overlay must not cover foreground pixels or modify alpha/depth.
        put(52,{0,0,0,0});
        put(63,{});
        put(67,{0,0,effects[2],effects[3]});
        C3D_TexBind(2,&unusedSampler);
        C3D_TexEnv env;C3D_TexEnvInit(&env);
        C3D_TexEnvSrc(&env,C3D_RGB,GPU_CONSTANT,GPU_PREVIOUS,GPU_PREVIOUS);
        C3D_TexEnvSrc(&env,C3D_Alpha,GPU_TEXTURE2,GPU_PREVIOUS,GPU_PREVIOUS);
        C3D_TexEnvOpAlpha(&env,GPU_TEVOP_A_SRC_R,GPU_TEVOP_A_SRC_ALPHA,GPU_TEVOP_A_SRC_ALPHA);
        C3D_TexEnvColor(&env,u.linearFog.color);
        C3D_SetTexEnv(0,&env);
        C3D_TexEnvInit(&env);
        for(unsigned i=1;i<6;++i)C3D_SetTexEnv(i,&env);
        C3D_TexEnvBufUpdate(C3D_RGB,0);C3D_TexEnvBufUpdate(C3D_Alpha,0);
        C3D_DepthTest(true,GPU_EQUAL,GPU_WRITEMASK(7));
        C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE_MINUS_SRC_ALPHA,GPU_ZERO,GPU_ONE);
        // What the renderer remembers no longer describes this pass's state.
        applied.textureValid&=~4u;applied.environmentValid=0;applied.combinerValid=applied.fragmentValid=false;
        // Rows 52, 63 and 67 changed: the bools follow.
        if(fastWorldProgram(variant))setFastWorld(location,u.motionWidth!=0,u.palette.form,quad,plain);
        stereoProjectionRow=int(location)+48;
        const bool second=drawIndexed(info.indices,ix);
        stereoProjectionRow=-1;
        if(!second)return fail(Error::backend);
        ++stats.fogPasses;stats.fogTriangles+=info.indices/3;
    }
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(info.zeroUV){
        zero_uv::trial.draws+=draws;
        if(warped.data)zero_uv::trial.warped+=draws;
        if(&u==&casterUniforms)zero_uv::trial.casters+=draws;
    }
#endif
    if(info.rigidFirst)stats.rigidDraws+=draws;else stats.weightedDraws+=draws;
    if(uvNeeded)++stats.uvDraws;
    if(projected)++stats.projectiveDraws;
    if(warped.data){warpStats.draws.fetch_add(1,std::memory_order_relaxed);warpStats.vertices.fetch_add(info.vertices,std::memory_order_relaxed);}
    if(deformed){deformStats.draws.fetch_add(1,std::memory_order_relaxed);deformStats.vertices.fetch_add(info.vertices,std::memory_order_relaxed);}
    for(unsigned n=0;u.warpRefusals>>n;++n)if((u.warpRefusals>>n)&1u)warpStats.refused[n].fetch_add(1,std::memory_order_relaxed);
    DUSK_EMIT_LAP(laps,draw);
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(__3DS__)
    if(laps.on)profile::emitParts.emits.fetch_add(1,std::memory_order_relaxed);
#endif
    emitted=passEmitted=true;stats.draws+=draws;stats.frameDraws+=draws;stats.triangles+=draws*(info.indices/3);failure=Error::none;return true;
}
// The mesh in ranges whose matrices leave rows for all its lights. An uploaded
// mesh's cut is kept.
bool Renderer::emitRanges(const Vertex* v,const std::uint16_t* ix,const GeometryInfo& info,Prepared& p,const std::array<TextureHandle,3>& tx,
                          const DrawUniforms& u,const Samplers* prepared,const DeformStream* deformed,const SingleRows& rows){
    if(!info.rigidFirst||info.matrices)return fail(Error::invalidAsset);
#if defined(DUSK_GAME_DIAGNOSTICS)
    ++profile::quadCuts;
#endif
    bool drawn=true;
    const auto draw=[&](const MatrixRange& r){
        auto part=info;part.indices=r.indices;part.matrices=r.matrices;
        drawn=drawn&&emit(v,ix+r.first,part,p,tx,u,prepared,deformed);
    };
    const auto at=reinterpret_cast<std::uintptr_t>(ix)-reinterpret_cast<std::uintptr_t>(transient);
    bool kept=at>=limits.transientBytes;
    if(kept)for(const auto& cut:cuts)if(cut.indices==ix&&cut.length==info.indices&&cut.rows==rows){
        for(unsigned n=0;n<cut.count;++n)draw(cut.ranges[n]);
        return drawn;
    }
    const auto* bones=reinterpret_cast<const std::uint8_t*>(v)+(info.zeroUV?zero_uv::boneRows:offsetof(Vertex,boneRows));
    const unsigned stride=info.zeroUV?zero_uv::stride:sizeof(Vertex);
    Cut made{ix,info.indices,rows};
    if(!matrixRanges({ix,info.indices},[&](unsigned matrices){return rows.in(matrices).step!=0;},
                     [&](unsigned i){return bones[i*stride]/3u;},[&](const MatrixRange& r){
        if(made.count<made.ranges.size())made.ranges[made.count++]=r;else kept=false;
        draw(r);
    }))return fail(Error::invalidAsset);
    if(kept)cuts[nextCut++%cuts.size()]=made;
    return drawn;
}
bool Renderer::warpStream(const Vertex* v,const GeometryInfo& info,unsigned textureMask,bool projected,const DrawUniforms& u,
                          std::array<UvTransform,3>& transforms,WarpStream& out){
    out={};
    // The record's warps on enabled units (the producer gives distinct units).
    std::array<std::uint8_t,3> order{},channel{};std::array<warp::Image,3> images{};
    unsigned count=0,units=0;bool posed=false;
    for(unsigned j=0;j<u.warpCount&&j<u.warps.size();++j){
        const unsigned n=u.warps[j].unit;
        if(n<3&&(textureMask&(1u<<n))&&!(units&(1u<<n))){units|=1u<<n;order[count++]=std::uint8_t(j);}
    }
    if(!count)return false;
    auto refuse=[&](WarpRefusal why){warpStats.refused[unsigned(why)].fetch_add(1,std::memory_order_relaxed);return false;};
    if(u.motionWidth)return refuse(WarpRefusal::motion);
    // UV channels the other units read from the vertex buffer stay there.
    unsigned taken=0;
    // A shader-generated unit 0 does not read an input UV channel.
    for(unsigned n=0;n<3;++n)
        if((textureMask&(1u<<n))&&!(units&(1u<<n))&&transforms[n].source<3&&!(n==0&&projected))taken|=1u<<transforms[n].source;
    for(unsigned j=0;j<count;++j){
        const auto& w=u.warps[order[j]];const unsigned n=w.unit;images[j]=w.image();
        const bool offset=n==0&&projected;
        if((!offset&&transforms[n].source>2)||(w.source>2&&w.source!=UnitWarp::posedSource))return refuse(WarpRefusal::source);
        if(!warp::valid(images[j])||!w.width||!w.height)return refuse(WarpRefusal::image);
        posed|=w.source==UnitWarp::posedSource;
        // The unit's own channel when no other unit reads it, else a free one.
        unsigned k=offset?0:transforms[n].source;
        if(taken&(1u<<k))for(k=0;k<3&&(taken&(1u<<k));++k){}
        if(k==3)return refuse(WarpRefusal::channels);
        taken|=1u<<k;channel[j]=std::uint8_t(k);
    }
    const std::size_t start=align16(stats.transientBytes),bytes=align16(std::size_t(info.vertices)*8*count);
    if(start>limits.transientBytes||bytes>limits.transientBytes-start)return refuse(WarpRefusal::budget);
    auto* data=reinterpret_cast<float*>(transient+start);
    // All the vertices of a warp in one run; the few it hands back go one by
    // one, and there it shows whether the draw keeps its warp.
    unsigned left=0;
    for(unsigned j=0;j<count;++j){
        const auto& w=u.warps[order[j]];
#if defined(DUSK_GAME_DIAGNOSTICS)
        if(!profile::warpRun.load(std::memory_order_relaxed)){left|=1u<<j;continue;}
#endif
        const bool run=warp_run::draw(w,images[j],w.unit==0&&projected?nullptr:&transforms[w.unit],u.palette,v,info,data+2*j,2*count);
        if(!run)left|=1u<<j;
#if defined(DUSK_GAME_DIAGNOSTICS)
        if(run){++profile::warpRunDraws;profile::warpRunVertices+=info.vertices;}else ++profile::warpRunBack;
#endif
    }
    std::array<float,3> at{};
    if(left)for(unsigned i=0;i<info.vertices;++i){
        Vertex unpacked;
        if(info.zeroUV)unpacked=zero_uv::unpack(v,i);
        const Vertex& vertex=info.zeroUV?unpacked:v[i];
        if(posed&&!posedPosition(u.palette,vertex,at))return refuse(WarpRefusal::sample);
        for(unsigned j=0;j<count;++j){
            if(!(left>>j&1u))continue;
            const auto& w=u.warps[order[j]];float* st=data+2*(std::size_t(i)*count+j);
            const bool written=w.unit==0&&projected?warpOffset(w,images[j],vertex,at,st[0],st[1]):
                                                    warpCoordinate(w,images[j],transforms[w.unit],vertex,at,st[0],st[1]);
            if(!written)return refuse(WarpRefusal::sample);
        }
    }
    if(!publish(data,bytes))return refuse(WarpRefusal::flush);
    // Kept until the next completed begin, like drawTransient's copies.
    stats.transientBytes=start+bytes;
    std::uint64_t vertexOrder=0,streamOrder=0;unsigned replaced=0,projectedInput=0;
    for(unsigned j=0;j<count;++j){
        const unsigned n=u.warps[order[j]].unit,input=2+channel[j];
        replaced|=1u<<input;streamOrder|=std::uint64_t(input)<<(4*j);
        // The projection keeps unit 0's coordinates; the program adds the offset.
        if(n==0&&projected)projectedInput=1+channel[j];
        else transforms[n]=UvTransform::identity(channel[j]);
    }
    for(unsigned i=0;i<8;++i)vertexOrder|=std::uint64_t((replaced>>i)&1u?0xdu:i)<<(4*i);
    out={data,count,projectedInput,vertexOrder,streamOrder,replaced>>2};
    return true;
}
const DeformStream* Renderer::deformStream(DeformedMesh* mesh,const DeformedArrays& arrays){
    const auto atRest=[&]()->const DeformStream*{deformStats.atRest.fetch_add(1,std::memory_order_relaxed);return nullptr;};
    if(!mesh||!arrays.positions)return atRest();
    // The game's arrays stand from its last logic tick until this picture is
    // drawn (J3DModel::calc syncs the queue before it writes the one in use).
    if(mesh->picture==stats.frames&&mesh->source==arrays.positions)return mesh->stream.data?&mesh->stream:atRest();
    mesh->picture=stats.frames;mesh->source=arrays.positions;mesh->stream={};
    const auto& map=mesh->map;
    const unsigned inputs=map.normals?2:1;
    if(arrays.positionCount<map.positionCount||(map.normals&&(!arrays.normals||arrays.normalCount<map.normalCount)))return atRest();
    // A plain draw that finds the arena full stops the game; this one has a
    // shape to fall back on, so it leaves the last quarter to the others.
    const std::size_t start=align16(stats.transientBytes),bytes=align16(std::size_t(map.vertices)*12*inputs);
    if(start+bytes>limits.transientBytes/4*3)return atRest();
    // The vertex contract (contracts.cpp bounded), checked while copying: a
    // magnitude under 2^-62 is zero, a position past 2^20 or not a number
    // (weights that add up to nothing) leaves the mesh at rest, a normal past
    // 2 (none made from opposite ones) lights nothing.
    constexpr std::uint32_t sign=0x80000000u,smallest=0x20800000u,farthest=0x49800000u,longest=0x40000000u;
    auto* out=reinterpret_cast<std::uint32_t*>(transient+start);
    std::uint32_t largest=0;
    for(unsigned i=0;i<map.vertices;++i){
        std::array<std::uint32_t,3> x;
        std::memcpy(x.data(),arrays.positions+3*std::size_t(map.positions[i]),sizeof x);
        for(const auto value:x){
            const auto size=value&~sign;largest=std::max(largest,size);
            *out++=size<smallest?value&sign:value;
        }
        if(inputs==1)continue;
        std::memcpy(x.data(),arrays.normals+3*std::size_t(map.normals[i]),sizeof x);
        for(const auto value:x){const auto size=value&~sign;*out++=size<smallest||size>longest?value&sign:value;}
    }
    if(largest>farthest||!publish(transient+start,bytes))return atRest();
    // Kept until the next completed begin, like drawTransient's copies.
    stats.transientBytes=start+bytes;
    mesh->stream={reinterpret_cast<const float*>(transient+start),inputs};
    return &mesh->stream;
}
bool Renderer::releaseAfterContextDestroyed(){
    // Citro3D retains program/LUT/texture pointers. The caller must have
    // destroyed its exclusive C3D context (and completed its queue) FIRST.
    if(!owner())return false;
    if(open)return fail(Error::protocol);
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(__3DS__)
    if(auto& cache=visibility::visibleLists;cache.memory){
        linearFree(cache.memory);cache.memory=nullptr;
        cache.records.reset(0);
    }
#endif
    for(auto& s:meshes)if(s.live||s.retired){
        dropParts(unsigned(&s-meshes.data()));
        if(!s.borrowed){freeBounds(s.payload);linearFree(s.payload.data);}
        s.live=false;s.retired=true;recycle(s);
    }
    if(meshMemory)vramFree(meshMemory);
    meshMemory=nullptr;meshPlace={};meshRoom=0;meshPlaceAsked=meshGaps=false;meshPictures=meshChoices=0;
    meshUse={};meshPieces.clear();nextPiece=lastPiece=0;meshLevel={};
    // (The chains' slot is empty while no chain has been drawn.)
    for(auto& s:textures)if(s.live||s.retired){dropCopy(s.payload);if(!s.borrowed&&s.payload.value.data)C3D_TexDelete(&s.payload.value);s.live=false;s.retired=true;recycle(s);}
    copiesQueued=0;copyRefused=copyFreed=false;refusedPictures=0;
    for(auto& s:materials)if(s.live||s.retired){s.live=false;s.retired=true;recycle(s);}
    for(auto& s:blocks)if(s.live||s.retired){linearFree(s.payload);s.live=false;s.retired=true;recycle(s);}
    // C3D_Fini deleted the chain's render target with the others; the
    // borrowed depth buffer was never its own.
    chainTarget=chainMain=nullptr;chainTexture={};chainOpen=false;cuts={};
    C3D_TexDelete(&unusedSampler);linearFree(transient);discardShaders();
    samplerViews={};transient=nullptr;boardCorners=nullptr;boardIndices=nullptr;ready=false;ownerTls=nullptr;stats={};failure=Error::none;return true;
}
}
#include <bit>
namespace dusk::pica {
// An image found free bytes enough for it, in pieces too small. Everything out,
// once in ten seconds at most, and back in with those that need it most first
// and of these the largest: the pieces are one again.
void Renderer::closeGaps(){
    if(gapsClosed)--gapsClosed;
    if(!copyGaps||gapsClosed)return;
    copyGaps=false;gapsClosed=300;
    for(auto& s:textures)if(auto& t=s.payload;t.crowded=false,t.other){dropCopy(t);t.copy=Copy::undrawn;}
    copyRefused=copyFreed=true; // Those left out ask again too.
}
void Renderer::countProgram(unsigned count,const std::uint16_t* indices)const{
    const auto slot=unsigned(applied.variant);const bool fast=fastWorldProgram(slot);const unsigned bits=fast?citro::bools():0;
    program_census::count(program_census::keyOf(slot,bits,bits>>5&1u?(citro::loopWord()&255u)+1:0u),bits>>fast_world::tailBit&1u?program_census::tailOf(applied.rows.data()+uniformLocations[slot]):0u,count,indices);
}
// The copies in VRAM of its own, by address: a loaned one is no neighbour.
std::vector<std::pair<std::uintptr_t,Renderer::Texture*>> Renderer::copiesByAddress(){
    std::vector<std::pair<std::uintptr_t,Texture*>> out;out.reserve(stats.videoImages);
    for(auto& s:textures)if(auto& o=s.payload;o.other){
        void* const copy=o.value.data==linearBytes(o)?o.other:o.value.data;
        if(!loan.holds(copy))out.emplace_back(reinterpret_cast<std::uintptr_t>(copy),&o);
    }
    std::sort(out.begin(),out.end());return out;
}
void Renderer::sortQueue(){
    const auto rank=[&](TextureHandle h){
        auto* s=lookup(textures,h.value);
        return s?std::pair{unsigned(s->payload.need),s->payload.bytes}:std::pair{0u,std::size_t(0)};
    };
    std::stable_sort(copyQueue.begin(),copyQueue.begin()+copiesQueued,[&](TextureHandle a,TextureHandle b){return rank(a)>rank(b);});
}
Renderer::ImageShare Renderer::imageShare()const{
    ImageShare out;
    for(const auto& s:textures)if(const auto& t=s.payload;s.live&&t.bytes&&t.copy!=Copy::never){
        const auto k=std::min(8u,t.need<2?0u:unsigned(std::bit_width(unsigned(t.need)))-1);
        if(resting(t)){if(t.other)out.away[k]+=t.bytes;}
        else if(t.other)out.placed[k]+=t.bytes;
        else{out.left[k]+=t.bytes;out.largestLeft=std::max(out.largestLeft,t.bytes);out.crowded+=t.crowded;}
    }
    return out;
}
#if defined(__3DS__)
}
#include "../runtime/ctru_shader_abi.hpp"
extern const unsigned char native_straight_world_shader[];
extern const unsigned int native_straight_world_shader_size;
namespace dusk::pica {
// The host's Citro3D has no code to send: its draws stay with the fast program.
bool Renderer::loadStraight(){
    straightBinary=DVLB_ParseFile(reinterpret_cast<u32*>(const_cast<unsigned char*>(native_straight_world_shader)),native_straight_world_shader_size);
    if(!straightBinary)return false;
    using namespace dusk::native;
    const auto &general=binaries[fastWorldSlot]->DVLP,&cases=straightBinary->DVLP;
    auto& c=straightCode;c={general.codeData,cases.codeData,cases.opcdescData,general.codeSize,cases.codeSize,general.opdescSize,cases.opdescSize,abi::start(binaries[fastWorldSlot],0),straightBinary->numDVLE,{}};
    bool fits=c.count==std::size(fast_world::straightCases)&&c.count<=c.maxCases&&c.words<=c.memory&&c.operandCount>=c.generalOperands&&c.operandCount<=128&&
              !std::memcmp(general.opcdescData,c.operands,c.generalOperands*sizeof(u32));
    for(u32 n=0;fits&&n<c.count;++n){
        c.starts[n]=abi::start(straightBinary,n);
        fits=(n?c.starts[n]>c.starts[n-1]:!c.starts[n])&&c.starts[n]<c.words&&abi::sameInterface(abi::dvle(straightBinary,n),abi::dvle(binaries[fastWorldSlot],0));
    }
    c.starts[c.count]=c.words;
    if(!fits){DVLB_Free(straightBinary);straightBinary=nullptr;}
    OSReport("Native PICA straight programs: %s (%u and %u instructions, %u descriptors)\n",fits?"on":"not as expected, off",unsigned(c.generalWords),unsigned(c.words),unsigned(c.operandCount));
    return fits;
}
// The program of the next draw, before it: what the PICA holds then.
direct::CodeState Renderer::sendProgram(direct::Span& s){
    auto next=straightNow;
    if(straightBinary&&unsigned(applied.variant)==fastWorldSlot)direct::program(s,straightCode,straightWanted,next);
    return next;
}
#else
bool Renderer::loadStraight(){return false;}
direct::CodeState Renderer::sendProgram(direct::Span&){return {};}
#endif
// Citro3D draws next: with its own program, whose code it sends again.
void Renderer::leaveStraight(){
    if(straightNow.held||straightNow.program>=0)citro::flags()|=BIT(8)|citro::flagVshCode;
    straightNow={};
}
}
