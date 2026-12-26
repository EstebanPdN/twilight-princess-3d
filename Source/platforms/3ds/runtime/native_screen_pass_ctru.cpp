// Full-target passes of the native build (native_framebuffer.hpp): the
// bloom / monochrome filter / heat haze (native_bloom.hpp), the depth of field
// (native_depth_of_field.hpp), the movie frame and the stereo reduced scene's
// composite. Ported from the translator's
// gx_pica.cpp with the same TEV stages, blends, coordinates and order, so the
// picture is the same; what changed is only the plumbing: one small vertex
// program of its own (native_screen_pass.v.pica) instead of the translator's
// colour program, a per-picture vertex arena instead of its geometry staging,
// and the native draw queue instead of the GX worker queue.
#include "native_framebuffer.hpp"
#include "native_bloom.hpp"
#include "native_frame_view.hpp"
#include "native_queue.hpp"
#include "native_queue_sync.hpp"
#include "movie_gpu.hpp"
#include "gpu_sync.hpp"
#include "gpu_canary.hpp"
#include "ctru_abi.hpp"
#include "stereo.hpp"
#include "stereo_math.hpp"
#include <3ds.h>
#include <citro3d.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <type_traits>
extern "C" void OSReport(const char*,...);
// native/game_draw_api.hpp: the native renderer forgets the state it applied.
namespace dusk::pica::game {void resumeQueued();}
// The embedded program (CMake: picasso, the shader gate, embed_shader.cmake).
extern const unsigned char native_screen_pass_shader[];
extern const unsigned int native_screen_pass_shader_size;
namespace dusk::native {
namespace {
bool ready{};
DVLB_s* shader{};
shaderProgram_s program{};
bool programCreated{};
C3D_Tex sceneScaleColor{};
// A full-target pass vertex: clip position and three texture coordinates
// (the program writes a white colour). 40 bytes: the stride is the sum of the
// attribute sizes (3dbrew, GPU pitfalls).
struct ScreenVertex {
    std::array<float,4> position;
    std::array<float,2> texcoord[3];
};
static_assert(sizeof(ScreenVertex)==40&&std::is_trivially_copyable_v<ScreenVertex>);
// Two halves of linear memory, one per picture in turn: the picture before
// the previous one completed before this one began (platformBeginGpuFrame),
// so a half is free again when its turn comes. 48 KiB fit a stereo heat-haze
// grid (221 vertices, 1152 indices) and every quad of a pass several times.
constexpr std::size_t arenaHalfBytes=48*1024;
std::byte* arena{};
unsigned arenaHalf{};
std::size_t arenaUsed{};
// The half's bytes up to `arenaWritten` are drawn, up to `arenaFlushed` they
// have left the cache (deferScreenPassFlush).
std::size_t arenaWritten{},arenaFlushed{};
bool oneFlush{};
std::uint64_t arenaPicture{},arenaFailures{};
struct QuadBatch {ScreenVertex* vertices{};std::uint16_t* indices{};unsigned vertexCount{},indexCount{};std::size_t bytes{};};
std::size_t align16(std::size_t n){return (n+15)&~std::size_t(15);}
bool reserveQuads(unsigned vertices,unsigned indices,QuadBatch& out){
    out={};
    const std::size_t bytes=align16(std::size_t(vertices)*sizeof(ScreenVertex))+align16(std::size_t(indices)*2);
    if(!arena||!vertices||!indices||vertices>0xffff||bytes>arenaHalfBytes-arenaUsed){
        if(arenaFailures++<4)OSReport("Native screen pass: vertex arena full (%u vertices, %u indices)\n",vertices,indices);
        return false;
    }
    auto* base=arena+arenaHalf*arenaHalfBytes+arenaUsed;
    out.vertices=reinterpret_cast<ScreenVertex*>(base);
    out.indices=reinterpret_cast<std::uint16_t*>(base+align16(std::size_t(vertices)*sizeof(ScreenVertex)));
    out.vertexCount=vertices;out.indexCount=indices;out.bytes=bytes;
    arenaUsed+=bytes;
    return true;
}
// The program, its vertex layout and the batch's buffer, then the draw. The
// native renderer's own state is forgotten by the caller afterwards
// (foreignGpuPassDone): it sets its target, program and buffers again.
bool drawQuads(const QuadBatch& batch){
    C3D_BindProgram(&program);
    auto* attributes=C3D_GetAttrInfo();AttrInfo_Init(attributes);
    AttrInfo_AddLoader(attributes,0,GPU_FLOAT,4);
    AttrInfo_AddLoader(attributes,1,GPU_FLOAT,2);
    AttrInfo_AddLoader(attributes,2,GPU_FLOAT,2);
    AttrInfo_AddLoader(attributes,3,GPU_FLOAT,2);
    auto* buffers=C3D_GetBufInfo();BufInfo_Init(buffers);
    if(BufInfo_Add(buffers,batch.vertices,sizeof(ScreenVertex),4,0x3210)<0)return false;
    C3D_DrawElements(GPU_TRIANGLES,int(batch.indexCount),C3D_UNSIGNED_SHORT,batch.indices);
    return true;
}
bool submitQuads(const QuadBatch& batch){
    arenaWritten=std::size_t(reinterpret_cast<std::byte*>(batch.vertices)-arena)-arenaHalf*arenaHalfBytes+batch.bytes;
    return (oneFlush||flushScreenPasses())&&drawQuads(batch);
}
// The quads of a pass that reads the frame where it stands (framePieces): the
// same for every picture, so written and flushed once, in memory of their own.
// `corner` places a piece's corner; x and y, 0 or 1, say which.
using FrameCorner=void(*)(ScreenVertex&,const FramePiece&,float x,float y,unsigned eyes);
bool keepQuads(QuadBatch& out,unsigned columns,unsigned rows,unsigned eyes,FrameCorner corner){
    unsigned pieces=0;
    framePieces(columns,rows,eyes,[&](const FramePiece&){++pieces;});
    const std::size_t vertexBytes=align16(pieces*4*sizeof(ScreenVertex));
    out={nullptr,nullptr,pieces*4,pieces*6,vertexBytes+pieces*6*2};
    auto* base=static_cast<std::byte*>(linearMemAlign(out.bytes,16));
    if(!base)return false;
    out.vertices=reinterpret_cast<ScreenVertex*>(base);
    out.indices=reinterpret_cast<std::uint16_t*>(base+vertexBytes);
    unsigned vertex=0,index=0;
    framePieces(columns,rows,eyes,[&](const FramePiece& piece){
        for(unsigned k:{0u,1u,3u,0u,3u,2u})out.indices[index++]=std::uint16_t(vertex+k);
        for(unsigned n=0;n<4;++n){
            auto& v=out.vertices[vertex++];v={};
            corner(v,piece,float(n&1),float(n>>1),eyes);
        }
    });
    return R_SUCCEEDED(GSPGPU_FlushDataCache(base,out.bytes));
}
void disableStencil(){
    C3D_StencilTest(false,GPU_ALWAYS,0,0xff,0);
    C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_KEEP);
}
unsigned pow2(unsigned v){unsigned r=8;while(r<v)r<<=1;return r;}
bool captureFail(int code){static unsigned reports;if(reports<6){++reports;OSReport("Native GPU capture fallback reason=%d\n",code);}return false;}
struct BloomSurfaces {
    C3D_Tex scratch{},bright{},blurred{},middle{},widest{},classic{};
    // The frame and its depth as textures where they stand, and the quads that
    // read them (native_frame_view.hpp).
    C3D_Tex frame{},depth{};
    QuadBatch focusReduce{},focusCover{},glowBright{};
    C3D_RenderTarget *brightTarget{},*blurredTarget{},*middleTarget{},*widestTarget{},*classicTarget{};
    bool failed{},classicUnavailable{};
    bool taken{}; // the glow and the filter's copy wait for the picture's finish (BloomPart)
#if defined(DUSK_GAME_DIAGNOSTICS)
    C3D_Tex levels[5]{};
    C3D_RenderTarget* targets[5]{};
    bool unavailable{};
#endif
};
// One eye, and both eyes of a stereo picture (800 rows: made the first time 3D is on).
BloomSurfaces bloomOne,bloomPair;
// Full-target quad; texture coordinates of each unit are given per corner in
// the order (-1,-1), (1,-1), (1,1), (-1,1).
bool screenQuad(const std::array<std::array<std::array<float,2>,4>,3>& coordinates){
    QuadBatch batch;
    if(!reserveQuads(4,6,batch))return false;
    const float corner[4][2]{{-1,-1},{1,-1},{1,1},{-1,1}};
    for(unsigned n=0;n<4;++n){
        auto& v=batch.vertices[n];v={};v.position={corner[n][0],corner[n][1],-0.5f,1};
        for(unsigned unit=0;unit<3;++unit)v.texcoord[unit]=coordinates[unit][n];
    }
    const std::uint16_t quad[6]{0,1,2,0,2,3};std::copy(quad,quad+6,batch.indices);
    return submitQuads(batch);
}
}
bool initializeScreenPasses(){
    if(ready)return true;
    if(!arena){
        arena=static_cast<std::byte*>(linearMemAlign(2*arenaHalfBytes,16));
        if(!arena){OSReport("Native screen passes: no linear memory for the vertex arena\n");return false;}
    }
    shader=DVLB_ParseFile(reinterpret_cast<u32*>(const_cast<unsigned char*>(native_screen_pass_shader)),native_screen_pass_shader_size);
    if(!shader||shaderProgramInit(&program)!=0||shaderProgramSetVsh(&program,&shader->DVLE[0])!=0){
        OSReport("Native screen passes: the vertex program did not load\n");
        if(shader){DVLB_Free(shader);shader=nullptr;}
        return false;
    }
    programCreated=true;ready=true;return true;
}
void releaseScreenPasses(){
    ready=false;
    freeMovieTexture();
    if(sceneScaleColor.data)C3D_TexDelete(&sceneScaleColor);
    sceneScaleColor={};
    if(programCreated){shaderProgramFree(&program);programCreated=false;}
    if(shader){DVLB_Free(shader);shader=nullptr;}
    if(arena){linearFree(arena);arena=nullptr;}
    arenaUsed=arenaWritten=arenaFlushed=0;
}
namespace {
FocusReach focusReach;     // the game thread's, both
DepthOfField focusAsked{}; // the last picture's, when its depth is to be looked at
}
// A new picture (beginFramebufferFrame, with the queue drained and the GPU
// idle): the other half of the arena, and a look at the last one's depth.
void screenPassesNewPicture(){
    arenaHalf^=1u;arenaUsed=arenaWritten=arenaFlushed=0;++arenaPicture;
    if(focusAsked.on())focusReach.look(platformFarthestDepth(mainFramebuffer(),focusReach.first,focusReach.step,focusAsked.top,focusAsked.bottom));
    else focusReach.forget();
    focusAsked={};
}
bool focusReaches(const DepthOfField& focus,const FocusReach::Point& eye,const FocusReach::Point& center){
    if(!focus.nearSide)focusAsked=focus;
    return focusReach.reaches(focus,eye,center);
}
void deferScreenPassFlush(bool on){oneFlush=on;}
bool flushScreenPasses(){
    if(arenaWritten<=arenaFlushed)return true;
    const auto from=arenaFlushed;arenaFlushed=arenaWritten;
    if(R_SUCCEEDED(GSPGPU_FlushDataCache(arena+arenaHalf*arenaHalfBytes+from,arenaWritten-from)))return true;
    static unsigned failures;
    if(failures++<4)OSReport("Native screen pass: a cache flush failed\n");
    return false;
}
void foreignGpuPassDone(){dusk::pica::game::resumeQueued();}
namespace { C3D_Tex movieTexture{}; }
// The display reader owns the slice until this copy returns. The PICA reads
// only the separate linear allocation. The previous picture's fence in
// platformBeginGpuFrame protects it from a later upload or retirement.
void freeMovieTexture(){
    if(movieTexture.data){C3D_TexDelete(&movieTexture);movieTexture={};}
}
bool drawMovieTexture(std::span<const std::uint32_t> pixels,bool upload){
    // Movie frames are submitted directly by the game thread. Reclaim both
    // render owners before looking up a framebuffer or touching PICA state.
    syncDrawQueue();
    auto* framebuffer=activeFramebuffer();
    if(!ready||!framebuffer||framebuffer!=mainFramebuffer())return false;
    const auto& fb=*abi::frameBuf(framebuffer);
    if(fb.width!=240||fb.height!=400||!platformPrepareGpuDraw())return false;
    constexpr unsigned pitch=512,rows=256,movieWidth=movie::displayWidth,movieHeight=movie::displayHeight;
    if(!movieTexture.data){
        if(!upload||!C3D_TexInitWithParams(&movieTexture,nullptr,{pitch,rows,0,GPU_RGBA8,GPU_TEX_2D,false}))
            return false;
        std::memset(movieTexture.data,0,pitch*rows*4);
        C3D_TexSetFilter(&movieTexture,GPU_NEAREST,GPU_NEAREST);
        C3D_TexSetWrap(&movieTexture,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
    }
    if(upload){
        if(pixels.size()!=movieWidth*movieHeight)return false;
        auto* dest=static_cast<std::uint32_t*>(movieTexture.data);
        for(unsigned row=0;row<movieHeight;row+=8)
            std::memcpy(dest+row*pitch,pixels.data()+row*movieWidth,8*movieWidth*4);
        if(R_FAILED(GSPGPU_FlushDataCache(movieTexture.data,pitch*movieHeight*4)))return false;
    }
    foreignGpuPassDone();
    disableStencil();
    C3D_FogGasMode(GPU_NO_FOG,GPU_PLAIN_DENSITY,false);
    C3D_SetScissor(GPU_SCISSOR_DISABLE,0,0,0,0);
    C3D_SetViewport(0,0,fb.width,fb.height);
    C3D_CullFace(GPU_CULL_NONE);C3D_DepthMap(true,-1,0);C3D_EarlyDepthTest(false,GPU_EARLYDEPTH_GREATER,0);
    C3D_DepthTest(false,GPU_ALWAYS,static_cast<GPU_WRITEMASK>(GPU_WRITE_RED|GPU_WRITE_GREEN|GPU_WRITE_BLUE));
    C3D_AlphaTest(false,GPU_ALWAYS,0);
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ZERO,GPU_ONE,GPU_ZERO);
    C3D_TexEnvBufUpdate(C3D_Both,0);
    C3D_TexBind(0,&movieTexture);
    for(int i=0;i<6;++i)C3D_TexEnvInit(C3D_GetTexEnv(i));
    auto* env=C3D_GetTexEnv(0);
    C3D_TexEnvSrc(env,C3D_Both,GPU_TEXTURE0,GPU_TEXTURE0,GPU_TEXTURE0);
    C3D_TexEnvFunc(env,C3D_Both,GPU_REPLACE);
    // The rotated display's upper left is (+1,+1). The old movie quad
    // is orthographic, so the stereo guard sends both eyes the same plane.
    constexpr float right=400.f/pitch,bottom=1.f-240.f/rows;
    std::array<std::array<std::array<float,2>,4>,3> uv{};
    uv[0]={{{right,bottom},{right,1},{0,1},{0,bottom}}};
    const bool ok=screenQuad(uv);
    C3D_TexBind(0,nullptr);
    foreignGpuPassDone();
    return ok;
}
bool prepareSceneScaleCopy(){
    if(!ready||gpuCanaryTransferLevel())return false;
    if(sceneScaleColor.data)return true;
    if(!C3D_TexInitWithParams(&sceneScaleColor,nullptr,{256,512,0,GPU_RGBA8,GPU_TEX_2D,true}))return false;
    C3D_TexSetFilter(&sceneScaleColor,GPU_LINEAR,GPU_LINEAR);
    C3D_TexSetWrap(&sceneScaleColor,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
    return true;
}
bool compositeSceneScale(void* source,void* destination){
    if(!sceneScaleColor.data||!source||!destination)return false;
    const auto& input=*abi::frameBuf(source);
    const auto& output=*abi::frameBuf(destination);
    if(input.width!=192||input.height!=320||output.width!=240||output.height!=400)return false;
    // The HUD and its item models get a fresh depth plane. The previous
    // world plane stays available for the next picture's queued depth peeks.
    if(!platformClearFramebuffer(destination,0,0)||platformReserveGpuEntries(2,500000000)!=GpuCompletion::complete)return false;
    const u32 bytesPerTileRow=input.width*8*4;
    const u32 gapBytes=(sceneScaleColor.width-input.width)*8*4;
    C3D_SyncTextureCopy(static_cast<u32*>(input.colorBuf),GX_BUFFER_DIM(bytesPerTileRow/16,0),
                        static_cast<u32*>(sceneScaleColor.data),GX_BUFFER_DIM(bytesPerTileRow/16,gapBytes/16),
                        std::size_t(input.width)*input.height*4,8);
    if(!platformBindFramebuffer(destination)||!platformPrepareGpuDraw())return false;
    disableStencil();
    C3D_FogGasMode(GPU_NO_FOG,GPU_PLAIN_DENSITY,false);
    C3D_SetViewport(0,0,output.width,output.height);
    C3D_SetScissor(GPU_SCISSOR_DISABLE,0,0,0,0);
    C3D_CullFace(GPU_CULL_NONE);
    C3D_DepthMap(true,-1,0);
    C3D_EarlyDepthTest(false,GPU_EARLYDEPTH_GREATER,0);
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    C3D_AlphaTest(false,GPU_ALWAYS,0);
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ZERO,GPU_ONE,GPU_ZERO);
    C3D_TexEnvBufUpdate(C3D_Both,0);
    C3D_TexBind(0,&sceneScaleColor);
    for(int stage=0;stage<6;++stage)C3D_TexEnvInit(C3D_GetTexEnv(stage));
    auto* env=C3D_GetTexEnv(0);
    C3D_TexEnvSrc(env,C3D_Both,GPU_TEXTURE0,GPU_PRIMARY_COLOR,GPU_PRIMARY_COLOR);
    C3D_TexEnvFunc(env,C3D_Both,GPU_REPLACE);
    // Stay inside the populated rectangle, including the bilinear footprint.
    const float left=0.5f/sceneScaleColor.width,right=(input.width-0.5f)/sceneScaleColor.width;
    const float top=1-0.5f/sceneScaleColor.height,bottom=1-(input.height-0.5f)/sceneScaleColor.height;
    std::array<std::array<std::array<float,2>,4>,3> coordinates{};
    coordinates[0]={{{left,bottom},{right,bottom},{right,top},{left,top}}};
    const bool composed=screenQuad(coordinates);
    foreignGpuPassDone();
    return composed;
}
namespace {
// Heat haze grid over the whole target: the frame copy with texture
// coordinates that sway inside the picture and stay put on its border.
// halves=2: a stereo picture's two eyes, each with its own fixed border, so no
// sample crosses from one eye's rows into the other's.
bool hazeGrid(float us,float vt,float amplitude,unsigned phase,unsigned halves){
    constexpr unsigned columns=12,eyeRowsOfCells=8;
    const unsigned rows=eyeRowsOfCells*halves;
    QuadBatch batch;
    if(!reserveQuads((columns+1)*(rows+1),columns*rows*6,batch))return false;
    const float time=float(phase%4096)*0.19f;
    for(unsigned j=0;j<=rows;++j)for(unsigned i=0;i<=columns;++i){
        const float a=float(i)/columns,b=float(j)/rows;
        // The sway follows the position inside the eye's picture, the same for
        // both eyes (a different sway per eye would fight in the viewer's eyes).
        const float e=float(j%eyeRowsOfCells)/eyeRowsOfCells;
        const bool border=!i||i==columns||j%eyeRowsOfCells==0;
        const float shiftS=border?0:amplitude*std::sin(time+e*19.0f+a*5.0f);
        const float shiftT=border?0:amplitude*std::cos(time*1.31f+a*23.0f-e*7.0f)/float(halves);
        auto& v=batch.vertices[j*(columns+1)+i];v={};
        v.position={a*2-1,b*2-1,-0.5f,1};
        v.texcoord[0]={(a+shiftS)*us,1-(1-(b+shiftT))*vt};
    }
    unsigned n=0;
    for(unsigned j=0;j<rows;++j)for(unsigned i=0;i<columns;++i){
        const std::uint16_t corner=std::uint16_t(j*(columns+1)+i);
        const std::uint16_t cell[6]{corner,std::uint16_t(corner+1),std::uint16_t(corner+columns+2),corner,std::uint16_t(corner+columns+2),std::uint16_t(corner+columns+1)};
        for(const auto index:cell)batch.indices[n++]=index;
    }
    return submitQuads(batch);
}
// The two eyes share a texture. Keep both in one draw, duplicating the
// vertices at the seam so bilinear filtering stays inside each eye. With
// `copy`, the frame's part of its copy, unit 0 reads that pixel for pixel.
bool bloomStereoQuad(const std::array<std::array<std::array<float,2>,4>,3>& uv,unsigned sourceRows,const float* copy=nullptr){
    const float offsets[3]{uv[0][0][1],uv[1][0][1],uv[2][0][1]};
    const stereo::BloomHalf halves[2]{{false,sourceRows,offsets},{true,sourceRows,offsets}};
    const unsigned rows=halves[0].count+halves[1].count;
    QuadBatch batch;
    if(!reserveQuads(rows*2,(rows-2)*6,batch))return false;
    unsigned vertex=0,index=0;
    for(const auto& half:halves)for(unsigned j=0;j<half.count;++j){
        const float t=half.knots[j];
        for(unsigned x=0;x<2;++x){
            auto& v=batch.vertices[vertex++];v={};
            v.position={x?1.f:-1.f,2*t-1,-.5f,1};
            for(unsigned unit=0;unit<3;++unit)
                v.texcoord[unit]={uv[unit][x][0],half.sample(t+offsets[unit])};
            if(copy)v.texcoord[0]={float(x)*copy[0],1-(1-t)*copy[1]};
        }
        if(j)for(unsigned k:{0u,1u,3u,0u,3u,2u})batch.indices[index++]=std::uint16_t(vertex-4+k);
    }
    return submitQuads(batch);
}
u32 gray(unsigned value){value=std::min(value,255u);return value|(value<<8)|(value<<16)|(value<<24);}
#if defined(DUSK_GAME_DIAGNOSTICS)
// Five blur levels, the largest in the existing blurred surface. The
// last two levels stay at the smallest 8x8 texture the PICA accepts.
// One small intermediate combines levels 4, 3 and 2. The final tint
// uses all three texture inputs, so no extra full-screen pass is needed.
bool prepareLevels(BloomSurfaces& b){
    if(b.unavailable)return false;
    if(b.targets[4])return true;
    constexpr u16 widths[]{16,8,8,8,8},heights[]{32,16,8,8,16};
    C3D_DEPTHTYPE none(-1);
    for(unsigned i=0;i<5;++i){
        auto& tex=b.levels[i];
        if(C3D_TexInitWithParams(&tex,nullptr,{widths[i],heights[i],0,GPU_RGBA8,GPU_TEX_2D,true})){
            C3D_TexSetFilter(&tex,GPU_LINEAR,GPU_LINEAR);
            C3D_TexSetWrap(&tex,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
            b.targets[i]=C3D_RenderTargetCreateFromTex(&tex,GPU_TEXFACE_2D,0,none);
            if(b.targets[i])continue;
            C3D_TexDelete(&tex);tex={};
        }
        for(unsigned j=0;j<i;++j){
            C3D_RenderTargetDelete(b.targets[j]);b.targets[j]=nullptr;
            C3D_TexDelete(&b.levels[j]);b.levels[j]={};
        }
        b.unavailable=true;
        return false;
    }
    return true;
}
using BloomUV=std::array<std::array<std::array<float,2>,4>,3>;
void mixLevels(C3D_Tex& base,C3D_Tex& next,C3D_Tex& last,unsigned offset,BloomUV& uv){
    C3D_TexBind(0,&base);C3D_TexBind(1,&next);C3D_TexBind(2,&last);
    for(unsigned unit=0;unit<3;++unit)for(unsigned n=0;n<4;++n)
        uv[unit][n]={float(n==1||n==2),float(n>=2)};
    for(unsigned i=0;i<6;++i){
        auto* env=C3D_GetTexEnv(i);C3D_TexEnvInit(env);
        if(i>=2)continue;
        C3D_TexEnvSrc(env,C3D_RGB,i?GPU_PREVIOUS:GPU_TEXTURE2,GPU_CONSTANT,i?GPU_TEXTURE0:GPU_TEXTURE1);
        C3D_TexEnvFunc(env,C3D_RGB,GPU_MULTIPLY_ADD);
        C3D_TexEnvColor(env,gray(bloomLevels[offset+i]));
        if(!i){
            C3D_TexEnvSrc(env,C3D_Alpha,GPU_CONSTANT,GPU_CONSTANT,GPU_CONSTANT);
            C3D_TexEnvFunc(env,C3D_Alpha,GPU_REPLACE);
        }
    }
}
bool filterLevels(BloomSurfaces& b,const BloomSettings& settings){
    constexpr GPU_TEVSRC units[]{GPU_TEXTURE0,GPU_TEXTURE1,GPU_TEXTURE2};
    const auto& weights=bloomWeights[std::min(settings.blurRatio,255u)];
    const float radius=float(settings.blurSize)*(448.f/240.f)/6400.f;
    constexpr float s[3]{0,.8660254f,-.8660254f},t[3]{1,-.5f,-.5f};
    BloomUV uv{};
    for(unsigned level=0;level<5;++level){
        auto* target=level?b.targets[level-1]:b.blurredTarget;
        auto* source=level==0?&b.bright:level==1?&b.blurred:&b.levels[level-2];
        if(!platformPrepareGpuDraw()||!C3D_FrameDrawOn(target))return false;
        C3D_SetViewport(0,0,target->frameBuf.width,target->frameBuf.height);
        for(unsigned i=0;i<6;++i){
            auto* env=C3D_GetTexEnv(i);C3D_TexEnvInit(env);
            if(i>=3)continue;
            C3D_TexBind(i,source);
            C3D_TexEnvSrc(env,C3D_RGB,units[i],GPU_CONSTANT,GPU_PREVIOUS);
            C3D_TexEnvFunc(env,C3D_RGB,i?GPU_MULTIPLY_ADD:GPU_MODULATE);
            C3D_TexEnvColor(env,gray(weights[i]));
            if(!i){
                C3D_TexEnvSrc(env,C3D_Alpha,GPU_CONSTANT,GPU_CONSTANT,GPU_CONSTANT);
                C3D_TexEnvFunc(env,C3D_Alpha,GPU_REPLACE);
            }
            // Rotate the three offsets to avoid repeating the same bias.
            const float sign=(level&1)?-1.f:1.f;
            for(unsigned n=0;n<4;++n)
                uv[i][n]={float(n==1||n==2)+s[i]*radius*sign,float(n>=2)+t[i]*radius*sign};
        }
        if(!screenQuad(uv))return false;
    }
    if(!platformPrepareGpuDraw()||!C3D_FrameDrawOn(b.targets[4]))return false;
    C3D_SetViewport(0,0,b.levels[4].width,b.levels[4].height);
    mixLevels(b.levels[1],b.levels[2],b.levels[3],0,uv);
    return screenQuad(uv);
}
#endif

// No target is sampled while it is being written. The centre and the
// seven offsets cover the original eight GX stages. PICA has three
// texture units, so accumulate three, three and two nonnegative terms.
// The destination's intermediate saturation is also a GX stage boundary.
bool bloomFilter(C3D_Tex& source,C3D_RenderTarget* target,bool pair,
                 const BloomSettings& settings,bool ring,bool blend){
    if(!platformPrepareGpuDraw()||!C3D_FrameDrawOn(target))return false;
    C3D_SetViewport(0,0,target->frameBuf.width,target->frameBuf.height);
    for(unsigned i=0;i<3;++i)C3D_TexBind(i,&source);
    const unsigned taps=ring?8u:1u;
    constexpr GPU_TEVSRC units[]{GPU_TEXTURE0,GPU_TEXTURE1,GPU_TEXTURE2};
    const unsigned gain=ring?settings.blurRatio:255u;
    for(unsigned first=0;first<taps;first+=3){
        if(first&&!platformPrepareGpuDraw())return false;
        if(blend)C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE_MINUS_SRC_ALPHA,GPU_ZERO,GPU_ONE);
        else C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,first?GPU_ONE:GPU_ZERO,GPU_ONE,GPU_ZERO);
        std::array<std::array<std::array<float,2>,4>,3> uv{};
        for(unsigned i=0;i<6;++i){
            auto* env=C3D_GetTexEnv(i);C3D_TexEnvInit(env);
            if(i>=3||first+i>=taps)continue;
            C3D_TexEnvSrc(env,C3D_RGB,units[i],GPU_CONSTANT,GPU_PREVIOUS);
            C3D_TexEnvFunc(env,C3D_RGB,i?GPU_MULTIPLY_ADD:GPU_MODULATE);
            C3D_TexEnvColor(env,(gray(gain)&0xffffffu)|(64u<<24));
            if(!i){
                C3D_TexEnvSrc(env,C3D_Alpha,GPU_CONSTANT,GPU_CONSTANT,GPU_CONSTANT);
                C3D_TexEnvFunc(env,C3D_Alpha,GPU_REPLACE);
            }
            const auto d=bloomUvOffset(settings.taps[first+i],pair);
            for(unsigned n=0;n<4;++n)uv[i][n]={float(n==1||n==2)+d[0],float(n>=2)+d[1]};
        }
        if(!(pair?bloomStereoQuad(uv,source.height):screenQuad(uv)))return false;
    }
    return true;
}

// Up to three taps of `source` over the whole of `target`, their sum times
// weight/255. The hardware cuts the sum off at white, as each GX level did.
bool bloomBlur(C3D_Tex& source,C3D_RenderTarget* target,std::span<const std::array<float,2>> taps,unsigned weight,bool pair){
    if(!platformPrepareGpuDraw()||!C3D_FrameDrawOn(target))return false;
    C3D_SetViewport(0,0,target->frameBuf.width,target->frameBuf.height);
    constexpr GPU_TEVSRC units[]{GPU_TEXTURE0,GPU_TEXTURE1,GPU_TEXTURE2};
    std::array<std::array<std::array<float,2>,4>,3> uv{};
    for(unsigned i=0;i<6;++i){
        auto* env=C3D_GetTexEnv(i);C3D_TexEnvInit(env);
        if(i>=taps.size())continue;
        C3D_TexBind(i,&source);
        C3D_TexEnvSrc(env,C3D_RGB,units[i],GPU_CONSTANT,GPU_PREVIOUS);
        C3D_TexEnvFunc(env,C3D_RGB,i?GPU_MULTIPLY_ADD:GPU_MODULATE);
        C3D_TexEnvColor(env,gray(weight));
        if(!i){
            C3D_TexEnvSrc(env,C3D_Alpha,GPU_CONSTANT,GPU_CONSTANT,GPU_CONSTANT);
            C3D_TexEnvFunc(env,C3D_Alpha,GPU_REPLACE);
        }
        for(unsigned n=0;n<4;++n)uv[i][n]={float(n==1||n==2)+taps[i][0],float(n>=2)+taps[i][1]*(pair?.5f:1.f)};
    }
    return pair?bloomStereoQuad(uv,source.height):screenQuad(uv);
}

// native_bloom.hpp, bloomBlurs: every blur reads the one before. The wide light
// joins the first blur here, in 2,048 pixels, so that the last quad still
// reads one texture for each of the screen's 96,000.
bool wideBlur(BloomSurfaces& b,bool pair,const BloomSettings& settings){
    const auto weight=bloomBlurs[std::min(settings.blurRatio,255u)];
    if(!bloomBlur(b.bright,b.blurredTarget,bloomBlurTaps(0,settings.blurSize),weight.first,pair)||
       !bloomBlur(b.blurred,b.middleTarget,bloomBlurTaps(1,settings.blurSize),weight.wide,pair)||
       !bloomBlur(b.middle,b.widestTarget,bloomBlurTaps(2,settings.blurSize),weight.wide,pair))return false;
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ONE,GPU_ONE,GPU_ZERO);
    return bloomBlur(b.widest,b.blurredTarget,std::array<std::array<float,2>,1>{},bloomLevels[3],pair);
}

// The depth of field (native_depth_of_field.hpp). Its rectangles are first
// column and row, columns and rows, in texels of the target and of the source;
// row 0 is the first one in memory, which the PICA calls t = 1.
struct Cells {std::array<float,4> to,from;};
using Size=std::array<float,2>; // columns, rows
constexpr float focusTap=1.25f; // pixels from the middle one to each side tap
std::array<float,4> targetPlace(float column,float row,const Size& size,float depth=.5f){
    return {column/size[0]*2-1,1-row/size[1]*2,-depth,1};
}
bool drawCells(std::span<const Cells> cells,const Size& to,const Size& from,unsigned taps=1,float depth=.5f){
    QuadBatch batch;
    if(!reserveQuads(unsigned(cells.size())*4,unsigned(cells.size())*6,batch))return false;
    unsigned vertex=0,index=0;
    for(const auto& cell:cells){
        for(unsigned k:{0u,1u,3u,0u,3u,2u})batch.indices[index++]=std::uint16_t(vertex+k);
        for(unsigned n=0;n<4;++n){
            const float x=float(n&1),y=float(n>>1);
            auto& v=batch.vertices[vertex++];v={};
            v.position=targetPlace(cell.to[0]+x*cell.to[2],cell.to[1]+y*cell.to[3],to,depth);
            for(unsigned i=0;i<taps;++i){
                const float tap=taps>1?focusTap*(float(i)-1):0;
                v.texcoord[i]={(cell.from[0]+x*cell.from[2]+tap)/from[0],1-(cell.from[1]+y*cell.from[3]+tap)/from[1]};
            }
        }
    }
    return submitQuads(batch);
}
// The passes that read the frame or its depth where they stand. The bloom's
// bright picture has its 64 by 128 texels from the same places as from a copy,
// but for one in eight, whose two pixels have an edge between them: half a
// pixel aside at most.
std::array<float,2> framePlace(const FramePiece& p,float x,float y,unsigned eyes,float tap=0){
    return {(p.x+x*p.width+tap)/256,1-(p.y+y*p.height+tap)/(512*eyes)};
}
bool keepFrameQuads(BloomSurfaces& b,unsigned eyes){
    return keepQuads(b.focusReduce,60,100,eyes,[](ScreenVertex& v,const FramePiece& p,float x,float y,unsigned eyes){
               v.position=targetPlace(p.column+x*p.columns,p.row+y*p.rows,{64,128.f*eyes});
               for(unsigned i=0;i<3;++i)v.texcoord[i]=framePlace(p,x,y,eyes,focusTap*(float(i)-1));
           })&&
           keepQuads(b.focusCover,240,400,eyes,[](ScreenVertex& v,const FramePiece& p,float x,float y,unsigned eyes){
               const float column=p.column+x*p.columns,row=p.row+y*p.rows;
               v.position=targetPlace(column,row,{240,400.f*eyes});
               v.texcoord[0]={column/16/16,1-((row-400*p.eye)/16+32*p.eye)/(32*eyes)};
               v.texcoord[1]=framePlace(p,x,y,eyes);
           })&&
           keepQuads(b.glowBright,64,128,eyes,[](ScreenVertex& v,const FramePiece& p,float x,float y,unsigned eyes){
               v.position=targetPlace(p.column+x*p.columns,p.row+y*p.rows,{64,128.f*eyes});
               v.texcoord[0]=framePlace(p,x,y,eyes);
           });
}
// 16 by 16 pixels of the frame to a texel, over the bloom's small targets (it
// comes later in the picture and starts them again). Three diagonal taps count
// every column and every row of a 4 by 4 square the same. An eye's 15 by 25
// averages fill no texture: a copy of the last column, the last row and, for
// the second eye, the row before its first lets the linear filter read there.
bool blurBackground(BloomSurfaces& b,bool pair,[[maybe_unused]] bool copied){
    const float eyes=pair?2:1;
    static constexpr GPU_TEVSRC units[]{GPU_TEXTURE0,GPU_TEXTURE1,GPU_TEXTURE2};
    const auto begin=[](C3D_Tex& source,C3D_RenderTarget* target,unsigned taps,unsigned lift=0){
        if(!platformPrepareGpuDraw()||!C3D_FrameDrawOn(target))return false;
        C3D_SetViewport(0,0,target->frameBuf.width,target->frameBuf.height);
        for(unsigned i=0;i<6;++i){
            auto* env=C3D_GetTexEnv(i);C3D_TexEnvInit(env);
            if(i>=taps)continue;
            C3D_TexBind(i,&source);
            C3D_TexEnvSrc(env,C3D_RGB,units[i],GPU_CONSTANT,GPU_PREVIOUS);
            C3D_TexEnvFunc(env,C3D_RGB,taps==1?GPU_ADD:i?GPU_MULTIPLY_ADD:GPU_MODULATE);
            C3D_TexEnvColor(env,gray(taps==1?lift:focusWeights[i]));
        }
        return true;
    };
    std::array<Cells,10> cells;unsigned count=0;
    for(const auto [column,columns,from]:{std::array{0.f,15.f,0.f},std::array{15.f,1.f,28.f}})
        for(unsigned eye=0;eye<(pair?2u:1u);++eye){
            const float to=32.f*eye,first=50.f*eye;
            if(eye)cells[count++]={{column,to-1,columns,1},{from,first,columns*2,2}};
            cells[count++]={{column,to,columns,25},{from,first,columns*2,50}};
            cells[count++]={{column,to+25,columns,1},{from,first+48,columns*2,2}};
        }
    // Stereo colour is packed as 240x800. Read from a real 256x1024
    // texture for the reduction, keeping the two eyes in successive rows.
    const bool reduced=(pair||copied)?begin(b.scratch,b.brightTarget,3)&&
                              drawCells(std::array{Cells{{0,0,60,100*eyes},{0,0,240,400*eyes}}},{64,128*eyes},{256,512*eyes},3):
                              begin(b.frame,b.brightTarget,3)&&drawQuads(b.focusReduce);
    return reduced&&
           begin(b.bright,b.blurredTarget,1)&&
           drawCells(std::array{Cells{{0,0,30,50*eyes},{0,0,60,100*eyes}}},{32,64*eyes},{64,128*eyes})&&
           begin(b.blurred,b.middleTarget,1,focusLift)&&
           drawCells({cells.data(),count},{16,32*eyes},{32,64*eyes});
}
// The blurred picture over the frame, in each pixel as much of it as the
// original's combiner makes of the depth. That stands in memory as D24S8: as
// a colour its upper byte is green and the next one blue, both the other way
// round. Where nothing of the blurred picture is wanted the alpha test keeps
// the frame untouched.
bool coverBackground(BloomSurfaces& b,bool pair,const DepthOfField& focus){
    C3D_SetScissor(GPU_SCISSOR_NORMAL,240-focus.bottom,0,240-focus.top,pair?800:400);
    C3D_AlphaTest(true,GPU_GREATER,0);
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE_MINUS_SRC_ALPHA,GPU_ZERO,GPU_ONE);
    C3D_TexBind(0,&b.middle);C3D_TexBind(1,&b.depth);
    const auto stage=[](unsigned n,GPU_COMBINEFUNC function,GPU_TEVSRC first,GPU_TEVOP_A firstPart,GPU_TEVSRC second,GPU_TEVOP_A secondPart,
                        GPU_TEVSCALE scale,unsigned constant=0){
        auto* env=C3D_GetTexEnv(n);C3D_TexEnvInit(env);
        C3D_TexEnvSrc(env,C3D_Alpha,first,second,second);
        C3D_TexEnvOpAlpha(env,firstPart,secondPart,secondPart);
        C3D_TexEnvFunc(env,C3D_Alpha,function);
        C3D_TexEnvScale(env,C3D_Alpha,scale);
        C3D_TexEnvColor(env,constant<<24);
        return env;
    };
    constexpr auto itself=GPU_TEVOP_A_SRC_ALPHA,inverse=GPU_TEVOP_A_ONE_MINUS_SRC_ALPHA;
    // Eight times the upper byte, three times over: white, but for the farthest one.
    stage(0,GPU_ADD,GPU_TEXTURE1,GPU_TEVOP_A_SRC_G,GPU_TEXTURE1,GPU_TEVOP_A_SRC_G,GPU_TEVSCALE_4);
    stage(1,GPU_ADD,GPU_PREVIOUS,itself,GPU_PREVIOUS,itself,GPU_TEVSCALE_4);
    stage(2,GPU_ADD,GPU_PREVIOUS,itself,GPU_PREVIOUS,itself,GPU_TEVSCALE_4);
    // Only there the next byte counts, at 4*(255-byte+shift).
    stage(3,GPU_ADD,GPU_PREVIOUS,itself,GPU_TEXTURE1,GPU_TEVOP_A_SRC_B,GPU_TEVSCALE_1);
    if(focus.shift>0)stage(4,GPU_ADD,GPU_CONSTANT,itself,GPU_PREVIOUS,inverse,GPU_TEVSCALE_4,focus.shift);
    else stage(4,GPU_SUBTRACT,GPU_CONSTANT,itself,GPU_PREVIOUS,itself,GPU_TEVSCALE_4,255+focus.shift);
    auto* env=stage(5,GPU_REPLACE,GPU_PREVIOUS,focus.nearSide?inverse:itself,GPU_PREVIOUS,itself,GPU_TEVSCALE_1);
    C3D_TexEnvSrc(env,C3D_RGB,GPU_TEXTURE0,GPU_TEXTURE0,GPU_TEXTURE0);
    return drawQuads(b.focusCover);
}
#if defined(DUSK_GAME_DIAGNOSTICS)
// Side B of the A/B "inplace": screen quads in the depth buffer (focusPlanes).
bool coverPlanes(BloomSurfaces& b,bool pair,const DepthOfField& focus){
    const float eyes=pair?2:1,left=240.f-focus.bottom,columns=float(focus.bottom)-focus.top;
    const std::array<Cells,2> cells{{{{left,0,columns,400},{left/16,0,columns/16,25}},
                                     {{left,400,columns,400},{left/16,32,columns/16,25}}}};
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE_MINUS_SRC_ALPHA,GPU_ZERO,GPU_ONE);
    C3D_TexBind(0,&b.middle);
    for(int i=0;i<6;++i)C3D_TexEnvInit(C3D_GetTexEnv(i));
    const auto planes=focusPlanes(focus);
    for(unsigned n=0;n<planes.count;++n){
        const auto [depth,opacity]=planes.plane[n];
        C3D_DepthTest(depth>=0,focus.nearSide?GPU_LESS:GPU_GREATER,static_cast<GPU_WRITEMASK>(GPU_WRITE_RED|GPU_WRITE_GREEN|GPU_WRITE_BLUE));
        auto* env=C3D_GetTexEnv(0);
        C3D_TexEnvSrc(env,C3D_RGB,GPU_TEXTURE0,GPU_TEXTURE0,GPU_TEXTURE0);
        C3D_TexEnvSrc(env,C3D_Alpha,GPU_CONSTANT,GPU_CONSTANT,GPU_CONSTANT);
        C3D_TexEnvFunc(env,C3D_Both,GPU_REPLACE);
        C3D_TexEnvColor(env,opacity<<24);
        if(!platformPrepareGpuDraw()||!drawCells({cells.data(),pair?2u:1u},{240,400*eyes},{16,32*eyes},1,depth>=0?depth:.5f))return false;
    }
    return true;
}
#endif

bool classicBlur(BloomSurfaces& b,bool pair,const BloomSettings& settings){
    // Hold the first blur while filtering its half-size copy. The original
    // filter blends the upsampled glow back at 64/255 opacity before tint.
    return bloomFilter(b.bright,b.classicTarget,pair,settings,true,false)&&
           bloomFilter(b.classic,b.blurredTarget,pair,settings,false,false)&&
           bloomFilter(b.blurred,b.brightTarget,pair,settings,true,false)&&
           bloomFilter(b.bright,b.classicTarget,pair,settings,false,true);
}
}
namespace {
// Bloom passes as queued records (drawqueue::Kind::bloom). The game is only
// told whether a pass was issued (a counter): once the surfaces exist a pass
// is queued behind the draws it copies, and the drawing thread runs it in its
// place. The surfaces are created by a pass run on the game thread after a
// sync (the first one), and `bloom` is written only there.
bool bloomJobs{true};
// A successful mono draw proves only mono's surfaces. A slider change must
// allocate the other set on the owner thread after a queue sync.
std::atomic<unsigned> bloomProven{};
unsigned bloomMode(const BloomSettings& settings){
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(bloomTrial.enabled&&settings.glow&&!settings.classic&&!settings.folded&&!settings.narrow&&!stereo::frameActive())return 16;
#endif
    return (stereo::frameActive()?2u:1u)<<(settings.classic?2u:0u);
}
std::uint64_t bloomQueued{};std::atomic<std::uint64_t> bloomJobFailures{};
bool runBloom(const BloomSettings& settings);
// The game thread's pass: every record issued so far is drawn first (a sync),
// then the pass runs here. Its own function: the shared-state audit takes it
// as a barrier (Tools/3ds/shared_state_roots.tsv).
[[gnu::noinline]] bool drawBloomNow(const BloomSettings& settings){
    syncDrawQueue();
    return runBloom(settings);
}
}
void setBloomJobs(bool on){bloomJobs=on;}
void bloomJobStatistics(std::uint64_t& queued,std::uint64_t& failed){queued=bloomQueued;failed=bloomJobFailures.load(std::memory_order_relaxed);}
bool runBloomJob(const void* arguments,std::size_t bytes){
    BloomSettings settings;
    if(bytes!=sizeof(settings))return false;
    std::memcpy(static_cast<void*>(&settings),arguments,sizeof(settings));
    if(runBloom(settings))return true;
    bloomProven.fetch_and(~bloomMode(settings),std::memory_order_relaxed);
    bloomJobFailures.fetch_add(1,std::memory_order_relaxed);
    return false;
}
bool drawBloom(const BloomSettings& settings){
    if(!settings.glow&&!settings.mono[3]&&!settings.haze&&!settings.focus.on())return false;
    // Queued after a pass on the game thread succeeded (its surfaces exist);
    // one that fails later puts the passes back on the game thread.
    static_assert(std::is_trivially_copyable_v<BloomSettings>);
    const unsigned mode=bloomMode(settings);
    if(bloomJobs&&(bloomProven.load(std::memory_order_relaxed)&mode)&&
       queueDrawJob(unsigned(drawqueue::Kind::bloom),&settings,sizeof(settings))){++bloomQueued;return true;}
    // The frame it copies holds every record issued so far.
    const bool drawn=drawBloomNow(settings);
    if(drawn)bloomProven.fetch_or(mode,std::memory_order_relaxed);
    else bloomProven.fetch_and(~mode,std::memory_order_relaxed);
    return drawn;
}
namespace {
// The drawing thread: every record issued before the pass has been drawn.
bool runBloom(const BloomSettings& settings){
    // The bloom copies the frame with the transfer engine: off on a console
    // where that engine stopped (GPU guard level 1).
    if(gpuCanaryTransferLevel())return false;
    auto* framebuffer=activeFramebuffer();
    if((!settings.glow&&!settings.mono[3]&&!settings.haze&&!settings.focus.on())||settings.top>=settings.bottom||
       !ready||!framebuffer||framebuffer!=mainFramebuffer())return false;
    const auto& fb=*abi::frameBuf(framebuffer);
    if(abi::colorFormat(&fb)!=GPU_RB_RGBA8||abi::isBlock32(&fb)||(fb.width&7)||(fb.height&7))return false;
    // A stereo picture (stereo.hpp): the copy and the passes cover both eyes'
    // 800 rows at once, so each eye's pixels read that eye's own picture. A
    // copy of one eye laid over both is a ghost at the wrong depth
    // (the twilight haze of an early 3D build was uncomfortable to look at).
    void* const pair=stereo::pairColor();
    stereo::SecondEyeHold bothEyesHere;
    auto& bloom=pair?bloomPair:bloomOne;
    if(bloom.failed)return false;
    const unsigned width=fb.width,height=pair?fb.height*2:fb.height;
    void* const source=pair?pair:fb.colorBuf;
    const unsigned sw=pow2(width),sh=pow2(height);
    if(sw>1024||sh>1024)return false;
    if(!bloom.scratch.data){
        // The targets keep the frame's memory orientation (portrait).
        C3D_DEPTHTYPE none(-1);
        // Scratch is overwritten by the same ordered transfer on every pass.
        // Once stereo has allocated 256x1024, mono can use the first 512
        // rows as a non-owning view. Keep the mono dimensions for its UVs.
        const bool borrow=!pair&&bloomPair.scratch.data&&bloomPair.scratch.width==sw&&bloomPair.scratch.height>=sh;
        if(borrow){
            bloom.scratch=bloomPair.scratch;
            bloom.scratch.height=u16(sh);
            bloom.scratch.size=sw*sh*4;
        }
        const auto blurTexture=[&](C3D_Tex& texture,unsigned blur){
            const auto [columns,rows]=bloomBlurSizes[blur];
            return C3D_TexInitWithParams(&texture,nullptr,{columns,u16(pair?rows*2:rows),0,GPU_RGBA8,GPU_TEX_2D,true});
        };
        const bool created=(borrow||C3D_TexInitWithParams(&bloom.scratch,nullptr,{u16(sw),u16(sh),0,GPU_RGBA8,GPU_TEX_2D,false}))&&
            C3D_TexInitWithParams(&bloom.bright,nullptr,{64,u16(pair?256:128),0,GPU_RGBA8,GPU_TEX_2D,true})&&
            blurTexture(bloom.blurred,0)&&blurTexture(bloom.middle,1)&&blurTexture(bloom.widest,2)&&
            (bloom.brightTarget=C3D_RenderTargetCreateFromTex(&bloom.bright,GPU_TEXFACE_2D,0,none))&&
            (bloom.blurredTarget=C3D_RenderTargetCreateFromTex(&bloom.blurred,GPU_TEXFACE_2D,0,none))&&
            (bloom.middleTarget=C3D_RenderTargetCreateFromTex(&bloom.middle,GPU_TEXFACE_2D,0,none))&&
            (bloom.widestTarget=C3D_RenderTargetCreateFromTex(&bloom.widest,GPU_TEXFACE_2D,0,none))&&
            keepFrameQuads(bloom,pair?2:1);
        if(!created){
            for(auto* target:{bloom.brightTarget,bloom.blurredTarget,bloom.middleTarget,bloom.widestTarget})
                if(target)C3D_RenderTargetDelete(target);
            if(!borrow&&bloom.scratch.data)C3D_TexDelete(&bloom.scratch);
            for(auto* texture:{&bloom.bright,&bloom.blurred,&bloom.middle,&bloom.widest})
                if(texture->data)C3D_TexDelete(texture);
            for(auto* quads:{&bloom.focusReduce,&bloom.focusCover,&bloom.glowBright})if(quads->vertices)linearFree(quads->vertices);
            bloom={};bloom.failed=true;return captureFail(30);
        }
        // If mono came first, release its 512 KiB only after the last use
        // has retired. On a failed fence keep the independent allocation.
        auto& mono=bloomOne.scratch;
        if(pair&&mono.data&&mono.width==sw&&mono.height<=sh&&
           platformCompleteGpu(500000000)==GpuCompletion::complete){
            auto view=mono;
            C3D_TexDelete(&mono);
            view.data=bloom.scratch.data;
            mono=view;
        }
        for(auto* texture:{&bloom.scratch,&bloom.bright,&bloom.blurred,&bloom.middle,&bloom.widest}){
            C3D_TexSetFilter(texture,GPU_LINEAR,GPU_LINEAR);C3D_TexSetWrap(texture,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
        }
        bloom.frame=bloom.depth=bloom.scratch;
        C3D_TexSetFilter(&bloom.depth,GPU_NEAREST,GPU_NEAREST);
    }
    if(settings.classic&&!bloom.classicTarget&&!bloom.classicUnavailable){
        C3D_DEPTHTYPE none(-1);
        if(C3D_TexInitWithParams(&bloom.classic,nullptr,{64,u16(pair?256:128),0,GPU_RGBA8,GPU_TEX_2D,true})){
            C3D_TexSetFilter(&bloom.classic,GPU_LINEAR,GPU_LINEAR);
            C3D_TexSetWrap(&bloom.classic,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
            bloom.classicTarget=C3D_RenderTargetCreateFromTex(&bloom.classic,GPU_TEXFACE_2D,0,none);
            if(!bloom.classicTarget){C3D_TexDelete(&bloom.classic);bloom.classic={};}
        }
        if(!bloom.classicTarget){
            bloom.classicUnavailable=true;
            OSReport("Native eight-tap bloom unavailable: target allocation failed, using three taps\n");
        }
    }
    const bool classic=settings.classic&&bloom.classicTarget;
    // A finish whose source part failed is the whole pass.
    const bool early=settings.part==BloomPart::source,late=settings.part==BloomPart::finish&&bloom.taken;
    bloom.taken=false;
#if defined(DUSK_GAME_DIAGNOSTICS)
    const bool eligible=settings.glow&&!settings.classic&&!settings.folded&&!settings.narrow&&!pair;
    if(bloomTrial.requested&&eligible&&!early)++bloomTrial.asked;
    const bool stack=bloomTrial.enabled&&eligible&&prepareLevels(bloom);
    if(bloomTrial.enabled&&eligible&&!stack&&!early)++bloomTrial.fallback;
    // The glow before the wide blurs: side B of "bloomwide" and of "folded".
    const bool narrow=(settings.narrow||settings.folded)&&!classic;
#else
    constexpr bool stack=false,narrow=false;
#endif
    // A stereo picture's colour and depth both begin with the other eye's half.
    bloom.frame.data=source;
    bloom.depth.data=static_cast<std::byte*>(fb.depthBuf)-(static_cast<std::byte*>(fb.colorBuf)-static_cast<std::byte*>(source));
#if defined(DUSK_GAME_DIAGNOSTICS)
    const bool copied=settings.copied; // side B of the A/B "inplace"
#else
    constexpr bool copied=false;
#endif
    // The haze and the filter draw the frame over itself.
    const bool copy=(pair && settings.focus.on()) || (!late&&(copied||settings.haze||settings.mono[3]));
    if(copy){
        // Earlier draws must reach the queue before the transfer reads the frame.
        if(platformReserveGpuEntries(2,500000000)!=GpuCompletion::complete)return captureFail(31);
        const u32 line=width*8*4/16,gap=(sw-width)*8*4/16;
        C3D_SyncTextureCopy(static_cast<u32*>(source),GX_BUFFER_DIM(line,0),static_cast<u32*>(bloom.scratch.data),
                            GX_BUFFER_DIM(line,gap),std::size_t(width)*height*4,8);
    }
    if(!platformPrepareGpuDraw())return captureFail(32);
    if(!late&&(settings.glow||settings.focus.on())&&!C3D_FrameDrawOn(bloom.brightTarget))return captureFail(32);
    foreignGpuPassDone();
    disableStencil();
    C3D_FogGasMode(GPU_NO_FOG,GPU_PLAIN_DENSITY,false);
    C3D_SetScissor(GPU_SCISSOR_DISABLE,0,0,0,0);
    C3D_CullFace(GPU_CULL_NONE);C3D_DepthMap(true,-1,0);C3D_EarlyDepthTest(false,GPU_EARLYDEPTH_GREATER,0);
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);C3D_AlphaTest(false,GPU_ALWAYS,0);
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ZERO,GPU_ONE,GPU_ZERO);
    C3D_TexEnvBufUpdate(C3D_Both,0);
    auto stage=[](int index){auto* env=C3D_GetTexEnv(index);C3D_TexEnvInit(env);return env;};
    // Frame memory: column = s, row counted from t = 1.
    const float us=float(width)/sw,vt=float(height)/sh;
    std::array<std::array<std::array<float,2>,4>,3> coordinates{};
    const float cornerS[4]{0,1,1,0},cornerT[4]{0,0,1,1};
    bool okay=!settings.focus.on()||blurBackground(bloom,pair,copied);
    if(settings.glow&&!late){
        // 1. Brightness above the threshold, times the colour:
        //    (R/4 + G/4 + B/2 - point) * colour, as the original's first filter.
        C3D_SetViewport(0,0,bloom.bright.width,bloom.bright.height);
        // Units 1 and 2 are never unbound: Citro3D reads the texture it is given
        // for those units. A unit no TEV stage names costs nothing.
        C3D_TexBind(0,copy?&bloom.scratch:&bloom.frame);
        {
            auto* env=stage(0);
            C3D_TexEnvSrc(env,C3D_RGB,GPU_TEXTURE0,GPU_TEXTURE0,GPU_CONSTANT);
            C3D_TexEnvOpRgb(env,GPU_TEVOP_RGB_SRC_R,GPU_TEVOP_RGB_SRC_G,GPU_TEVOP_RGB_SRC_COLOR);
            C3D_TexEnvFunc(env,C3D_RGB,GPU_INTERPOLATE);C3D_TexEnvColor(env,gray(128));
            C3D_TexEnvSrc(env,C3D_Alpha,GPU_CONSTANT,GPU_CONSTANT,GPU_CONSTANT);C3D_TexEnvFunc(env,C3D_Alpha,GPU_REPLACE);
            env=stage(1);
            C3D_TexEnvSrc(env,C3D_RGB,GPU_TEXTURE0,GPU_PREVIOUS,GPU_CONSTANT);
            C3D_TexEnvOpRgb(env,GPU_TEVOP_RGB_SRC_B,GPU_TEVOP_RGB_SRC_COLOR,GPU_TEVOP_RGB_SRC_COLOR);
            C3D_TexEnvFunc(env,C3D_RGB,GPU_INTERPOLATE);C3D_TexEnvColor(env,gray(128));
            env=stage(2);
            C3D_TexEnvSrc(env,C3D_RGB,GPU_PREVIOUS,GPU_CONSTANT,GPU_CONSTANT);
            C3D_TexEnvFunc(env,C3D_RGB,GPU_SUBTRACT);
            C3D_TexEnvColor(env,gray(narrow||classic||stack?settings.point:bloomPoint(settings.point)));
            env=stage(3);
            C3D_TexEnvSrc(env,C3D_RGB,GPU_TEXTURE0,GPU_PREVIOUS,GPU_PREVIOUS);
            C3D_TexEnvFunc(env,C3D_RGB,GPU_MODULATE);
            // The gain belongs to the blurs' taps. The single blur had it here,
            // which cut a bright lamp off at a quarter of its light.
            const auto gain=bloomGains[std::min(settings.blurRatio,255u)];
            env=stage(4);
            if(narrow){
                C3D_TexEnvSrc(env,C3D_RGB,GPU_PREVIOUS,GPU_CONSTANT,GPU_CONSTANT);
                C3D_TexEnvFunc(env,C3D_RGB,GPU_MODULATE);C3D_TexEnvScale(env,C3D_RGB,GPU_TEVSCALE_4);
                C3D_TexEnvColor(env,gray(settings.folded?unsigned(gain.multiplier):settings.blurRatio*2));
            }
            env=stage(5);
            if(narrow&&settings.folded&&gain.factor!=1){
                C3D_TexEnvSrc(env,C3D_RGB,GPU_PREVIOUS,GPU_CONSTANT,GPU_CONSTANT);
                C3D_TexEnvFunc(env,C3D_RGB,GPU_REPLACE);
                C3D_TexEnvScale(env,C3D_RGB,gain.factor==4?GPU_TEVSCALE_4:GPU_TEVSCALE_2);
            }
        }
        for(unsigned n=0;n<4;++n)coordinates[0][n]={cornerS[n]*us,1-(1-cornerT[n])*vt};
        okay=copy?screenQuad(coordinates):drawQuads(bloom.glowBright);
        // 2. Every blur path keeps the eye boundary intact.
#if defined(DUSK_GAME_DIAGNOSTICS)
        if(stack)okay=okay&&filterLevels(bloom,settings);
        else
#endif
        if(classic)okay=okay&&classicBlur(bloom,pair,settings);
        else if(!narrow)okay=okay&&wideBlur(bloom,pair,settings);
        else if(okay&&platformPrepareGpuDraw()&&C3D_FrameDrawOn(bloom.blurredTarget)){
            C3D_SetViewport(0,0,bloom.blurred.width,bloom.blurred.height);
            C3D_TexBind(0,&bloom.bright);C3D_TexBind(1,&bloom.bright);C3D_TexBind(2,&bloom.bright);
            auto* env=stage(0);
            C3D_TexEnvSrc(env,C3D_RGB,GPU_TEXTURE0,GPU_CONSTANT,GPU_CONSTANT);C3D_TexEnvFunc(env,C3D_RGB,GPU_MODULATE);C3D_TexEnvColor(env,gray(85));
            C3D_TexEnvSrc(env,C3D_Alpha,GPU_CONSTANT,GPU_CONSTANT,GPU_CONSTANT);C3D_TexEnvFunc(env,C3D_Alpha,GPU_REPLACE);
            env=stage(1);
            C3D_TexEnvSrc(env,C3D_RGB,GPU_TEXTURE1,GPU_CONSTANT,GPU_PREVIOUS);C3D_TexEnvFunc(env,C3D_RGB,GPU_MULTIPLY_ADD);C3D_TexEnvColor(env,gray(85));
            env=stage(2);
            C3D_TexEnvSrc(env,C3D_RGB,GPU_TEXTURE2,GPU_CONSTANT,GPU_PREVIOUS);C3D_TexEnvFunc(env,C3D_RGB,GPU_MULTIPLY_ADD);C3D_TexEnvColor(env,gray(86));
            stage(3);stage(4);stage(5);
            // Radius in frame pixels (the original offsets by size/6400 of a 640-wide image).
            const float radius=std::max(float(settings.blurSize)/16,2.0f)*float(fb.height)/640;
            const float tapS[3]{0,0.866f,-0.866f},tapT[3]{1,-0.5f,-0.5f};
            for(unsigned unit=0;unit<3;++unit)for(unsigned n=0;n<4;++n)
                coordinates[unit][n]={cornerS[n]+tapS[unit]*radius/width,cornerT[n]+tapT[unit]*radius/height};
            okay=pair?bloomStereoQuad(coordinates,bloom.bright.height):screenQuad(coordinates);
        }else okay=false;
    }
    // 3. Back on the frame: the monochrome filter, then the glow.
    if(!platformBindFramebuffer(framebuffer))return captureFail(33);
    if(okay&&platformPrepareGpuDraw()){
        disableStencil();
        C3D_FogGasMode(GPU_NO_FOG,GPU_PLAIN_DENSITY,false);
        C3D_SetViewport(0,0,width,height);
        C3D_SetScissor(GPU_SCISSOR_DISABLE,0,0,0,0);
        C3D_CullFace(GPU_CULL_NONE);C3D_DepthMap(true,-1,0);C3D_EarlyDepthTest(false,GPU_EARLYDEPTH_GREATER,0);
        C3D_DepthTest(false,GPU_ALWAYS,static_cast<GPU_WRITEMASK>(GPU_WRITE_RED|GPU_WRITE_GREEN|GPU_WRITE_BLUE));
        C3D_AlphaTest(false,GPU_ALWAYS,0);
        C3D_TexEnvBufUpdate(C3D_Both,0);
    }else okay=false;
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(okay&&settings.focus.on()&&copied)okay=coverPlanes(bloom,pair,settings.focus);
    else
#endif
    if(okay&&settings.focus.on())okay=coverBackground(bloom,pair,settings.focus);
    if(okay&&!copied&&!settings.focus.on())C3D_SetScissor(GPU_SCISSOR_NORMAL,240-settings.bottom,0,240-settings.top,height);
    if(okay&&settings.haze){
        // Heat haze first: the filters below still read the copy made before it.
        C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE_MINUS_SRC_ALPHA,GPU_ZERO,GPU_ONE);
        C3D_TexBind(0,&bloom.scratch);
        auto* env=stage(0);
        C3D_TexEnvSrc(env,C3D_RGB,GPU_TEXTURE0,GPU_TEXTURE0,GPU_TEXTURE0);C3D_TexEnvFunc(env,C3D_RGB,GPU_REPLACE);
        C3D_TexEnvSrc(env,C3D_Alpha,GPU_CONSTANT,GPU_CONSTANT,GPU_CONSTANT);C3D_TexEnvFunc(env,C3D_Alpha,GPU_REPLACE);
        C3D_TexEnvColor(env,u32(std::min(settings.haze,255u))<<24);
        for(int index=1;index<6;++index)stage(index);
        okay=hazeGrid(us,vt,settings.hazeAmplitude,settings.hazePhase,pair?2u:1u)&&platformPrepareGpuDraw();
    }
    auto& glow=classic?bloom.classic:bloom.blurred;
    // The filter and the glow in one draw: the copy holds the frame, so the
    // combiner does the work of the two blends and the frame is written once.
    // In a finish the copy is older than the frame, which the blender scales
    // instead. The screen mode's glow would have it scaled by a colour: there
    // the filter and the glow are two draws.
    const bool together=settings.glow&&settings.mono[3]&&!settings.haze&&!copied&&!stack&&!early&&(!late||settings.mode!=1);
    if(okay&&together){
        if(!late)C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
        C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,late?GPU_SRC_ALPHA:GPU_ZERO,late?GPU_ZERO:GPU_ONE,late?GPU_ONE:GPU_ZERO);
        // The nearest texel: here the frame itself comes out of the copy.
        C3D_TexSetFilter(&bloom.scratch,GPU_NEAREST,GPU_NEAREST);
        C3D_TexBind(0,&bloom.scratch);C3D_TexBind(1,&glow);
        const auto combine=[&](int index,GPU_COMBINEFUNC function,GPU_TEVSRC a,GPU_TEVSRC b,GPU_TEVSRC c,u32 constant){
            auto* env=stage(index);
            C3D_TexEnvSrc(env,C3D_RGB,a,b,c);C3D_TexEnvFunc(env,C3D_RGB,function);C3D_TexEnvColor(env,constant);
            return env;
        };
        const auto colour=[](const std::array<std::uint8_t,4>& c){return u32(c[0])|(u32(c[1])<<8)|(u32(c[2])<<16);};
        // The glow in its colour, which the last of these stages takes from the buffer.
        combine(0,GPU_MODULATE,GPU_TEXTURE1,GPU_CONSTANT,GPU_CONSTANT,colour(settings.blend));
        C3D_TexEnvBufUpdate(C3D_RGB,1);
        // The frame's red channel in the filter's colour, over the frame.
        auto* env=combine(1,GPU_MODULATE,GPU_TEXTURE0,GPU_CONSTANT,GPU_CONSTANT,colour(settings.mono));
        C3D_TexEnvOpRgb(env,GPU_TEVOP_RGB_SRC_R,GPU_TEVOP_RGB_SRC_COLOR,GPU_TEVOP_RGB_SRC_COLOR);
        if(late){
            const auto scaled=[&](unsigned part){return (part*settings.blend[3]+127)/255;};
            env=combine(2,GPU_MULTIPLY_ADD,GPU_PREVIOUS,GPU_CONSTANT,GPU_PREVIOUS_BUFFER,
                        (gray(scaled(settings.mono[3]))&0xffffff)|(scaled(255-settings.mono[3])<<24));
            C3D_TexEnvSrc(env,C3D_Alpha,GPU_CONSTANT,GPU_CONSTANT,GPU_CONSTANT);
            stage(3);
        }else{
            combine(2,GPU_INTERPOLATE,GPU_PREVIOUS,GPU_TEXTURE0,GPU_CONSTANT,gray(settings.mono[3]));
            // The glow over that: scale*frame + glow*(1-frame), or without the last factor.
            env=settings.mode==1?combine(3,GPU_INTERPOLATE,GPU_CONSTANT,GPU_PREVIOUS_BUFFER,GPU_PREVIOUS,gray(settings.blend[3])):
                                 combine(3,GPU_MULTIPLY_ADD,GPU_PREVIOUS,GPU_CONSTANT,GPU_PREVIOUS_BUFFER,gray(settings.blend[3]));
            C3D_TexEnvSrc(env,C3D_Alpha,GPU_TEXTURE0,GPU_TEXTURE0,GPU_TEXTURE0);
        }
        stage(4);stage(5);
        for(unsigned n=0;n<4;++n){
            coordinates[0][n]={cornerS[n]*us,1-(1-cornerT[n])*vt};
            coordinates[1][n]=coordinates[2][n]={cornerS[n],cornerT[n]};
        }
        const float part[2]{us,vt};
        okay=pair?bloomStereoQuad(coordinates,glow.height,part):screenQuad(coordinates);
        C3D_TexSetFilter(&bloom.scratch,GPU_LINEAR,GPU_LINEAR);
        C3D_TexEnvBufUpdate(C3D_RGB,0);
    }
    if(okay&&settings.mono[3]&&!together&&!early){
        C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE_MINUS_SRC_ALPHA,GPU_ZERO,GPU_ONE);
        C3D_TexBind(0,&bloom.scratch);
        auto* env=stage(0);
        C3D_TexEnvSrc(env,C3D_RGB,GPU_TEXTURE0,GPU_CONSTANT,GPU_CONSTANT);
        C3D_TexEnvOpRgb(env,GPU_TEVOP_RGB_SRC_R,GPU_TEVOP_RGB_SRC_COLOR,GPU_TEVOP_RGB_SRC_COLOR);
        C3D_TexEnvFunc(env,C3D_RGB,GPU_MODULATE);
        C3D_TexEnvSrc(env,C3D_Alpha,GPU_CONSTANT,GPU_CONSTANT,GPU_CONSTANT);C3D_TexEnvFunc(env,C3D_Alpha,GPU_REPLACE);
        C3D_TexEnvColor(env,u32(settings.mono[0])|(u32(settings.mono[1])<<8)|(u32(settings.mono[2])<<16)|(u32(settings.mono[3])<<24));
        for(int index=1;index<6;++index)stage(index);
        for(unsigned n=0;n<4;++n)coordinates[0][n]={cornerS[n]*us,1-(1-cornerT[n])*vt};
        okay=screenQuad(coordinates)&&platformPrepareGpuDraw();
    }
    if(okay&&settings.glow&&!together&&!early){
        // Without a scale for the frame under it the alpha is free to say where
        // the glow adds something: the rest of the frame is not written.
        const bool sparse=settings.blend[3]==255&&!copied&&!stack;
        C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,settings.mode==1?GPU_ONE_MINUS_DST_COLOR:GPU_ONE,sparse?GPU_ONE:GPU_SRC_ALPHA,GPU_ZERO,GPU_ONE);
#if defined(DUSK_GAME_DIAGNOSTICS)
        if(stack)mixLevels(glow,bloom.levels[0],bloom.levels[4],2,coordinates);
        else
#endif
        C3D_TexBind(0,&glow);
        auto* env=stage(stack?2:0);
        C3D_TexEnvSrc(env,C3D_RGB,stack?GPU_PREVIOUS:GPU_TEXTURE0,GPU_CONSTANT,GPU_CONSTANT);C3D_TexEnvFunc(env,C3D_RGB,GPU_MODULATE);
        C3D_TexEnvSrc(env,C3D_Alpha,GPU_CONSTANT,GPU_CONSTANT,GPU_CONSTANT);C3D_TexEnvFunc(env,C3D_Alpha,GPU_REPLACE);
        C3D_TexEnvColor(env,u32(settings.blend[0])|(u32(settings.blend[1])<<8)|(u32(settings.blend[2])<<16)|(u32(settings.blend[3])<<24));
        for(int index=stack?3:1;index<6;++index)stage(index);
        if(sparse){
            // The three colours added up, 0 only where all of them are.
            for(int index:{1,2}){
                env=C3D_GetTexEnv(index);
                C3D_TexEnvSrc(env,C3D_Alpha,GPU_PREVIOUS,GPU_PREVIOUS,GPU_PREVIOUS);
                C3D_TexEnvOpAlpha(env,index==1?GPU_TEVOP_A_SRC_R:GPU_TEVOP_A_SRC_ALPHA,index==1?GPU_TEVOP_A_SRC_G:GPU_TEVOP_A_SRC_B,GPU_TEVOP_A_SRC_ALPHA);
                C3D_TexEnvFunc(env,C3D_Alpha,GPU_ADD);
            }
            C3D_AlphaTest(true,GPU_GREATER,0);
        }
        for(unsigned n=0;n<4;++n)coordinates[0][n]={cornerS[n],cornerT[n]};
        if(pair)coordinates[1]=coordinates[2]=coordinates[0];
        okay=pair?bloomStereoQuad(coordinates,glow.height):screenQuad(coordinates);
#if defined(DUSK_GAME_DIAGNOSTICS)
        if(okay&&stack)++bloomTrial.drawn;
#endif
    }
    // Later draws of a stereo picture keep the right eye's rows (the guard adds the left eye's).
    if(pair)C3D_SetViewport(0,0,fb.width,fb.height);
    C3D_SetScissor(GPU_SCISSOR_DISABLE,0,0,0,0);C3D_AlphaTest(false,GPU_ALWAYS,0);
    foreignGpuPassDone();
    bloom.taken=early&&okay;
    return okay;
}
}
}
