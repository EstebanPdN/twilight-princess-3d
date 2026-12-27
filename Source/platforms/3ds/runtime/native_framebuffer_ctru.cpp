// Citro3D side of the picture's render targets (native_framebuffer.hpp):
// creation, binding, clears, read-backs, depth peeks, captures and the
// presentation. Carved from the translator's gx_framebuffer_ctru.cpp without
// its alpha-interval ledger, its texture cache and its geometry staging (the
// native renderer publishes its vertices itself).
#include "native_framebuffer.hpp"
#include "native_queue_sync.hpp"
#include "bootstrap.hpp"
#include "gpu_sync.hpp"
#include "video_mode.hpp"
#include "ctru_abi.hpp"
#include "stereo.hpp"
#include "stereo_math.hpp"
#include <3ds.h>
#include <citro3d.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
extern "C" OSThread* OSGetCurrentThread();
extern "C" void OSReport(const char*,...);
namespace dusk::native {
namespace {void* readback{};std::size_t readbackSize{};bool readbackLinear{};}
namespace {void* depthReadback{};std::size_t depthReadbackSize{};bool depthReadbackLinear{};}
namespace {void* retainedDepthB{};bool depthRetained{},retainedCopyComplete{},retainedCopyAttempted{};}
namespace {bool requestedBlack{},presentedBlack{};}
bool platformCommitVideoMode(unsigned width,unsigned height,bool black){
    if(!configureMainFramebuffer(width,height))return false;
    requestedBlack=black;return true;
}
void updateVideoPresentation(){
    if(requestedBlack==presentedBlack)return;
    auto* target=static_cast<C3D_RenderTarget*>(mainFramebuffer());if(!target)return;
    if(requestedBlack){
        // Not C3D_RenderTargetDetachOutput: that SDK inline reads target->screen
        // and ->side, whose offsets differ with -fno-short-enums (ctru_abi.hpp).
        // The main target is the only one linked, to the top screen's left eye.
        stereo::unlinkTop(); // also: the black picture is shown to both eyes
        platformSettleTopScreen(); // the picture before, kept or just asked for, keeps its buffer until then
        u16 width,height;auto* top=gfxGetFramebuffer(GFX_TOP,GFX_LEFT,&width,&height);
        // Top LCD remains RGB8; diagnostic lower LCD is unaffected.
        std::memset(top,0,std::size_t(width)*height*3);
        GSPGPU_FlushDataCache(top,std::size_t(width)*height*3);gfxScreenSwapBuffers(GFX_TOP,false);
    }else{
        constexpr u32 flags=GX_TRANSFER_FLIP_VERT(0)|GX_TRANSFER_OUT_TILED(0)|GX_TRANSFER_RAW_COPY(0)|
            GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8)|GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8)|GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO);
        stereo::linkTop(target,flags); // the stereo pair in a picture with two eyes
    }
    presentedBlack=requestedBlack;
}
FramebufferHandle platformCreateFramebuffer(unsigned width,unsigned height){
    if(!width||!height||width>1024||height>1024||(width&7)||(height&7))return nullptr;
    return C3D_RenderTargetCreate(height,width,GPU_RB_RGBA8,GPU_RB_DEPTH24_STENCIL8);
}
bool platformBindFramebuffer(FramebufferHandle handle){
    if(!handle||!C3D_FrameDrawOn(static_cast<C3D_RenderTarget*>(handle)))return false;
    // FrameDrawOn changes the framebuffer and sets its default viewport: the
    // native renderer sets its target and state again before its next draw.
    foreignGpuPassDone();
    return true;
}
bool platformClearFramebuffer(FramebufferHandle handle,std::uint32_t color,std::uint32_t depth){
    if(!handle)return false;
    // Memory fills share the GSP queue. Submit previous PICA draws first so
    // reusing a target cannot clear it ahead of draws still in the CPU list.
    if(platformReserveGpuEntries(2,500000000)!=GpuCompletion::complete)return false;
    C3D_FrameSplit(GX_CMDLIST_FLUSH);
    // In a stereo picture the main target's clear fills both eyes (stereo.hpp).
    C3D_RenderTargetClear(static_cast<C3D_RenderTarget*>(stereo::clearTarget(handle)),C3D_CLEAR_ALL,color,depth); platformStartGpuQueue(); // The fill runs while the first draws are prepared.
    return true;
}
namespace {
// Read-backs: the CPU reads the finished render target straight from VRAM
// (the process maps it read-only: RSF MemoryMapping 1f000000-1f5fffff:r).
// On a New 3DS the first transfer-engine job after the minimap's 216x216
// tiled-to-linear DisplayTransfer read-back never completed (Alpha 0 and
// Alpha 2); a read-back needs no transfer job at all. SD switches for A/B:
// readback-transfer.txt restores the transfer engine, readback-check.txt
// runs both and logs whether they agree.
int readbackMode=-1; // 0 CPU, 1 transfer engine, 2 both and compared
int readbackModeNow(){
    if(readbackMode<0){
        readbackMode=0;
        if(auto* f=std::fopen("sdmc:/3ds/zeldatp/readback-transfer.txt","rb")){std::fclose(f);readbackMode=1;}
        if(auto* f=std::fopen("sdmc:/3ds/zeldatp/readback-check.txt","rb")){std::fclose(f);readbackMode=2;}
        OSReport("Native framebuffer read-back: %s\n",readbackMode==0?"CPU reads VRAM (no transfer job)":
            readbackMode==1?"transfer engine (SD switch)":"CPU and transfer engine, compared (SD switch)");
    }
    return readbackMode;
}
bool inVram(const void* pointer,std::size_t bytes){
    const auto at=reinterpret_cast<std::uintptr_t>(pointer);
    return pointer&&bytes&&at>=OS_VRAM_VADDR&&at+bytes<=std::uintptr_t(OS_VRAM_VADDR)+OS_VRAM_SIZE;
}
// The GPU finished writing: drop any CPU cache lines of the range (the VRAM
// mapping is cacheable; libctru flushes VRAM framebuffers the same way).
void invalidateVram(const void* pointer,std::size_t bytes){
    static bool reported;
    if(R_FAILED(GSPGPU_InvalidateDataCache(const_cast<void*>(pointer),bytes))&&!reported){
        reported=true;OSReport("Native framebuffer read-back: VRAM cache invalidate refused\n");
    }
}
// A read-back buffer: linear memory when the transfer engine writes it, the
// ordinary heap when only the CPU does (CPU mode needs no linear heap; the
// translator's texture cache that used to be emptied for it is gone).
bool growBuffer(void*& buffer,std::size_t& size,bool& linear,std::size_t bytes,bool needLinear){
    if(buffer&&size>=bytes&&(linear||!needLinear))return true;
    if(buffer){if(linear)linearFree(buffer);else std::free(buffer);}
    buffer=nullptr;size=0;linear=needLinear;
    buffer=needLinear?linearAlloc(bytes):std::aligned_alloc(64,(bytes+63)&~std::size_t(63));
    if(!buffer)return false;
    size=bytes;return true;
}
void freeBuffer(void*& buffer,std::size_t& size,bool linear){
    if(buffer){if(linear)linearFree(buffer);else std::free(buffer);}
    buffer=nullptr;size=0;
}
// Tiled PICA RGBA8 to linear rows, exactly as the tiled-to-linear
// DisplayTransfer (no flip, no scaling) writes them: pixel (x,y) of an 8x8
// tile is word Morton(x,y) of the tile; tiles run along a row of the buffer.
void detileColor(const u32* tiled,u32* linear,unsigned width,unsigned height){
    static std::array<std::uint8_t,64> tileX{},tileY{};
    if(!tileX[1])for(unsigned i=0;i<64;++i){
        tileX[i]=std::uint8_t((i&1)|((i>>1)&2)|((i>>2)&4));tileY[i]=std::uint8_t(((i>>1)&1)|((i>>2)&2)|((i>>3)&4));
    }
    alignas(8) u32 tile[64];
    for(unsigned ty=0;ty<height/8;++ty)for(unsigned tx=0;tx<width/8;++tx){
        std::memcpy(tile,tiled+(std::size_t(ty)*(width/8)+tx)*64,sizeof(tile)); // sequential VRAM read
        u32* out=linear+std::size_t(ty)*8*width+std::size_t(tx)*8;
        for(unsigned i=0;i<64;++i)out[std::size_t(tileY[i])*width+tileX[i]]=tile[i];
    }
}
// The old path: tiled-to-linear DisplayTransfer into a linear buffer.
bool transferColor(const C3D_FrameBuf& fb,void* destination,std::size_t size){
    const u32 dim=GX_BUFFER_DIM(fb.width,fb.height);
    const u32 flags=GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8)|GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGBA8)|
                    GX_TRANSFER_OUT_TILED(0)|GX_TRANSFER_FLIP_VERT(0)|GX_TRANSFER_RAW_COPY(0)|GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO);
    if(platformReserveGpuEntries(2,500000000)!=GpuCompletion::complete)return false;
    C3D_SyncDisplayTransfer(static_cast<u32*>(fb.colorBuf),dim,static_cast<u32*>(destination),dim,flags);
    // In an open Citro3D frame, SyncDisplayTransfer only queues the copy.
    if(platformCompleteGpu(500000000)!=GpuCompletion::complete)return false; // read-back transfer fence
    return R_SUCCEEDED(GSPGPU_InvalidateDataCache(destination,size));
}
// The bound target's extent matches the handle's allocation (rotated).
bool extentMatches(const TargetExtent& extent,const C3D_FrameBuf& fb){
    return extent.valid()&&fb.width==extent.pixelHeight&&fb.height==extent.pixelWidth;
}
}
bool platformReadFramebufferColor(FramebufferHandle handle,std::span<const std::byte>& out){
    out={};if(!handle||platformCompleteGpu(500000000)!=GpuCompletion::complete)return false;
    const auto& fb=*abi::frameBuf(handle);
    if(abi::colorFormat(&fb)!=GPU_RB_RGBA8||abi::isBlock32(&fb)||(fb.width&7)||(fb.height&7))return false;
    const std::size_t size=std::size_t(fb.width)*fb.height*4;
    if(size>4*1024*1024)return false;
    const int mode=readbackModeNow();
    if(!growBuffer(readback,readbackSize,readbackLinear,size,mode==1))return false;
    if(mode==1){
        if(!transferColor(fb,readback,size))return false;
    }else{
        if(!inVram(fb.colorBuf,size))return false;
        invalidateVram(fb.colorBuf,size);
        detileColor(static_cast<const u32*>(fb.colorBuf),static_cast<u32*>(readback),fb.width,fb.height);
        if(mode==2){
            // Up to four comparisons per target size (the minimap is 216x216).
            static std::array<std::uint32_t,8> sizes{};static std::array<unsigned,8> counts{};static unsigned checks;
            unsigned slot=0;const std::uint32_t key=(std::uint32_t(fb.width)<<16)|fb.height;
            while(slot<sizes.size()&&sizes[slot]&&sizes[slot]!=key)++slot;
            if(slot<sizes.size()&&counts[slot]<4){
                sizes[slot]=key;++counts[slot];++checks;
                if(void* reference=linearAlloc(size)){
                    const bool copied=transferColor(fb,reference,size);
                    OSReport("Native framebuffer read-back check %u: %ux%u CPU and transfer %s\n",checks,unsigned(fb.width),unsigned(fb.height),
                        !copied?"(transfer failed)":std::memcmp(reference,readback,size)?"DIFFER":"match");
                    linearFree(reference);
                }
            }
        }
    }
    out={static_cast<const std::byte*>(readback),size};return true;
}
void configureFramebufferReadbackFromSd(){
    readbackModeNow();
}
bool platformReadFramebufferColorView(FramebufferHandle handle,std::span<const std::byte>& out){
    out={};
    if(readbackModeNow()!=0||!handle||platformCompleteGpu(500000000)!=GpuCompletion::complete)return false;
    const auto& fb=*abi::frameBuf(handle);
    if(abi::colorFormat(&fb)!=GPU_RB_RGBA8||abi::isBlock32(&fb)||(fb.width&7)||(fb.height&7)||!extentMatches(currentTargetExtent(),fb))return false;
    const std::size_t size=std::size_t(fb.width)*fb.height*4;
    if(size>4*1024*1024||!inVram(fb.colorBuf,size))return false;
    invalidateVram(fb.colorBuf,size);
    out={static_cast<const std::byte*>(fb.colorBuf),size};
    return true;
}
bool platformReadFramebufferDepthImage(FramebufferHandle handle,std::span<const std::byte>& out){
    out={};
    if(depthRetained)return false; // Never overwrite retained A, even for peeks.
    if(!handle||platformCompleteGpu(500000000)!=GpuCompletion::complete)return false;
    const auto& fb=*abi::frameBuf(handle);
    if(abi::isBlock32(&fb)||!fb.depthBuf||abi::depthFormat(&fb)!=GPU_RB_DEPTH24_STENCIL8||!extentMatches(currentTargetExtent(),fb))return false;
    const auto size=std::size_t(fb.width)*fb.height*4;
    if(size>4*1024*1024)return false;
    const bool transfer=readbackModeNow()==1;
    // The retained-depth probe below needs its A copy in linear memory.
    if(!growBuffer(depthReadback,depthReadbackSize,depthReadbackLinear,size,true))return false;
    if(transfer){
        if(platformReserveGpuEntries(2,500000000)!=GpuCompletion::complete)return false;
        C3D_SyncTextureCopy(static_cast<u32*>(fb.depthBuf),0,static_cast<u32*>(depthReadback),0,size,8);
        if(platformCompleteGpu(500000000)!=GpuCompletion::complete)return false; // read-back transfer fence
        if(R_FAILED(GSPGPU_InvalidateDataCache(depthReadback,size)))return false;
    }else{
        // Raw tiled words, as the TextureCopy produced them (see the colour read-back).
        if(!inVram(fb.depthBuf,size))return false;
        invalidateVram(fb.depthBuf,size);
        std::memcpy(depthReadback,fb.depthBuf,size);
    }
    out={static_cast<const std::byte*>(depthReadback),size};return true;
}
bool platformReadFramebufferDepthView(FramebufferHandle handle,std::span<const std::byte>& out){
    out={};
    if(readbackModeNow()==1)return platformReadFramebufferDepthImage(handle,out);
    if(!handle||platformCompleteGpu(500000000)!=GpuCompletion::complete)return false;
    const auto& fb=*abi::frameBuf(handle);
    if(abi::isBlock32(&fb)||!fb.depthBuf||abi::depthFormat(&fb)!=GPU_RB_DEPTH24_STENCIL8||!extentMatches(currentTargetExtent(),fb))return false;
    const auto size=std::size_t(fb.width)*fb.height*4;
    if(!inVram(fb.depthBuf,size))return false;
    invalidateVram(fb.depthBuf,size);
    out={static_cast<const std::byte*>(fb.depthBuf),size};return true;
}
float platformFarthestDepth(FramebufferHandle handle,unsigned first,unsigned step,unsigned top,unsigned bottom){
    if(!handle)return 0;
    const auto& fb=*abi::frameBuf(handle);
    const auto* depth=static_cast<const u32*>(fb.depthBuf);
    const std::size_t words=std::size_t(fb.width)*8,eights=fb.height/8; // eight columns of the screen lie together
    if(abi::isBlock32(&fb)||abi::depthFormat(&fb)!=GPU_RB_DEPTH24_STENCIL8||!inVram(depth,words*eights*4))return 0;
    if(step==1)invalidateVram(depth,words*eights*4); // one call for all of them
    u32 farthest=0xffffff;
    for(std::size_t n=first;n<eights;n+=step){
        const u32* columns=depth+n*words;
        if(step>1)invalidateVram(columns,words*4);
        for(unsigned tile=(fb.width-bottom)/8;tile*8<fb.width-top;++tile)
            for(const unsigned pixel:{12u,60u}) // (2,2) and (6,6) of the tile
                farthest=std::min(farthest,columns[tile*64+pixel]&0xffffff);
    }
    return farthest/float(0xffffff);
}
float platformNearestDepth(FramebufferHandle handle,unsigned half){
    if(!handle)return 0;
    const auto& fb=*abi::frameBuf(handle);
    const auto* depth=static_cast<const u32*>(fb.depthBuf);
    const unsigned across=fb.width/8,eights=fb.height/8;
    const std::size_t bytes=std::size_t(across)*eights*256;
    if(abi::isBlock32(&fb)||abi::depthFormat(&fb)!=GPU_RB_DEPTH24_STENCIL8||!inVram(depth,bytes))return 0;
    invalidateVram(depth,bytes);
    stereo::NearestDepths nearest;
    for(unsigned n=0;n<eights;++n)
        for(unsigned tile=(n+half)&1;tile<across;tile+=2) // pixel (2,2) of the tile, then (6,6)
            nearest.include((depth[(std::size_t(n)*across+tile)*64+(half?60:12)]&0xffffff)/float(0xffffff));
    return nearest.third;
}
DepthProbeState platformDepthProbeState(){
    DepthProbeState state;state.tick=svcGetSystemTick();
    u32* commands{};GPUCMD_GetBuffer(&commands,&state.commandWords,&state.commandOffset);
    state.commands=reinterpret_cast<std::uintptr_t>(commands);
    state.caller=reinterpret_cast<std::uintptr_t>(OSGetCurrentThread());
    state.owner=reinterpret_cast<std::uintptr_t>(platformGpuOwner());return state;
}
namespace {
DepthProbeRange probeRange(const void* pointer,std::size_t bytes,std::size_t capacity){
    return {reinterpret_cast<std::uintptr_t>(pointer),osConvertVirtToPhys(pointer),bytes,capacity};
}
bool probeDisjoint(const DepthProbeRange& a,const DepthProbeRange& b){
    const auto apart=[](std::uintptr_t x,std::size_t n,std::uintptr_t y,std::size_t m){
        return x<=y?n<=y-x:m<=x-y;
    };
    return a.address&&a.physical&&b.address&&b.physical&&
        apart(a.address,a.capacity,b.address,b.capacity)&&apart(a.physical,a.capacity,b.physical,b.capacity);
}
bool gpuOnThisThread(){return platformGpuOwner()&&platformGpuOwner()==OSGetCurrentThread();}
}
bool platformRetainDepthReadback(FramebufferHandle handle,std::span<const std::byte> image,RetainedDepthProbe& out){
    if(depthRetained)return false; // Preserve the active caller's record on reentry.
    out={};
    if(!handle||handle!=mainFramebuffer()||!gpuOnThisThread()||
       image.data()!=depthReadback||image.size()!=retainedDepthProbeBytes||depthReadbackSize!=retainedDepthProbeBytes)return false;
    const auto& fb=*abi::frameBuf(handle);
    if(fb.width!=240||fb.height!=400||abi::isBlock32(&fb)||!fb.depthBuf||!fb.colorBuf||
       abi::depthFormat(&fb)!=GPU_RB_DEPTH24_STENCIL8||abi::colorFormat(&fb)!=GPU_RB_RGBA8)return false;
    if(!retainedDepthB){retainedDepthB=linearAlloc(retainedDepthProbeBytes);if(!retainedDepthB)return false;}
    out.target=handle;out.a=probeRange(depthReadback,image.size(),depthReadbackSize);
    out.b=probeRange(retainedDepthB,image.size(),retainedDepthProbeBytes);
    out.depth=probeRange(fb.depthBuf,image.size(),image.size());out.color=probeRange(fb.colorBuf,image.size(),image.size());
    out.bottom=probeRange(gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,nullptr,nullptr),320*240*2,320*240*2);
    if(!probeDisjoint(out.a,out.b)||!probeDisjoint(out.a,out.depth)||!probeDisjoint(out.b,out.depth)||
       !probeDisjoint(out.a,out.color)||!probeDisjoint(out.b,out.color)||
       !probeDisjoint(out.a,out.bottom)||!probeDisjoint(out.b,out.bottom)){out={};return false;}
    out.imageA=image;depthRetained=true;retainedCopyComplete=retainedCopyAttempted=false;return true;
}
bool platformCaptureRetainedDepthB(RetainedDepthProbe& probe,DepthProbeCopy& copy){
    if(!depthRetained||retainedCopyAttempted||probe.imageA.data()!=depthReadback||
       probe.b.address!=reinterpret_cast<std::uintptr_t>(retainedDepthB)||
       probe.target!=mainFramebuffer()||!gpuOnThisThread())return false;
    if(probe.depth.address!=reinterpret_cast<std::uintptr_t>(abi::frameBuf(probe.target)->depthBuf))return false;
    copy={};
    retainedCopyAttempted=true;
    copy.beforePrior=platformDepthProbeState();
    const auto prior=platformCompleteGpu(500000000);copy.priorCompletion=int(prior);
    copy.beforeCopy=platformDepthProbeState();if(prior!=GpuCompletion::complete)return false;
    if(platformReserveGpuEntries(2,500000000)!=GpuCompletion::complete)return false;
    C3D_SyncTextureCopy(reinterpret_cast<u32*>(probe.depth.address),0,static_cast<u32*>(retainedDepthB),0,retainedDepthProbeBytes,8);
    copy.afterCopy=platformDepthProbeState();
    const auto complete=platformCompleteGpu(500000000);copy.copyCompletion=int(complete);
    copy.afterWait=platformDepthProbeState();if(complete!=GpuCompletion::complete)return false;
    copy.invalidateResult=GSPGPU_InvalidateDataCache(retainedDepthB,retainedDepthProbeBytes);
    if(R_FAILED(copy.invalidateResult))return false;
    retainedCopyComplete=true;probe.imageB={static_cast<const std::byte*>(retainedDepthB),retainedDepthProbeBytes};return true;
}
int platformInvalidateRetainedDepthA(){
    if(!depthRetained||!retainedCopyComplete||!gpuOnThisThread())return -1;
    return GSPGPU_InvalidateDataCache(depthReadback,retainedDepthProbeBytes);
}
bool platformReleaseRetainedDepth(){
    if(!depthRetained||!retainedCopyComplete||!gpuOnThisThread())return false;
    depthRetained=false;retainedCopyComplete=false;return true;
}
bool platformReadFramebufferDepth(FramebufferHandle handle,unsigned x,unsigned y,std::uint32_t& out){
    const auto extent=currentTargetExtent();
    if(!extent.valid()||x>=extent.logicalWidth||y>=extent.logicalHeight)return false;
    std::span<const std::byte> snapshot;
    if(!platformReadFramebufferDepthView(handle,snapshot))return false;
    return sampleFramebufferDepthImage(extent,snapshot,x,y,out);
}
bool captureMainFramebuffer(std::uint64_t frame){
    syncDrawQueue();
    auto* target=static_cast<C3D_RenderTarget*>(mainFramebuffer());
    std::span<const std::byte> pixels;
    if(!target||!platformReadFramebufferColor(target,pixels))return false;
    mkdir("sdmc:/3ds/zeldatp/captures",0777);
    char path[80];std::snprintf(path,sizeof(path),"sdmc:/3ds/zeldatp/captures/frame-%06llu.rgba",static_cast<unsigned long long>(frame));
    auto* file=std::fopen(path,"wb");if(!file)return false;
    const auto& fb=*abi::frameBuf(target);
    // Untiled GPU RGBA8 rows exactly as presented; the host rotates them to LCD orientation.
    const std::uint32_t header[4]={0x43534b44,0x31305041,fb.width,fb.height};
    bool okay=std::fwrite(header,1,sizeof(header),file)==sizeof(header)&&std::fwrite(pixels.data(),1,pixels.size(),file)==pixels.size();
    if(std::fclose(file)!=0)okay=false;
    // Stereo pictures: the left eye too (stereo.hpp: the pair's first rows,
    // the main target's size), into frame-NNNNNN-left.rgba. The read-back
    // above completed the GPU and its buffer is free again.
    const std::size_t eyeSize=std::size_t(fb.width)*fb.height*4;
    if(void* left=stereo::pairColor();okay&&left&&readback&&readbackSize>=eyeSize&&inVram(left,eyeSize)){
        invalidateVram(left,eyeSize);
        detileColor(static_cast<const u32*>(left),static_cast<u32*>(readback),fb.width,fb.height);
        std::snprintf(path,sizeof(path),"sdmc:/3ds/zeldatp/captures/frame-%06llu-left.rgba",static_cast<unsigned long long>(frame));
        if(auto* second=std::fopen(path,"wb")){
            okay=std::fwrite(header,1,sizeof(header),second)==sizeof(header)&&std::fwrite(readback,1,eyeSize,second)==eyeSize;
            if(std::fclose(second)!=0)okay=false;
        }else okay=false;
    }
    return okay;
}
void releaseFramebufferReadback(){
    freeBuffer(readback,readbackSize,readbackLinear);freeBuffer(depthReadback,depthReadbackSize,depthReadbackLinear);
    if(retainedDepthB)linearFree(retainedDepthB);
    retainedDepthB=nullptr;depthRetained=retainedCopyComplete=retainedCopyAttempted=false;
}
}
