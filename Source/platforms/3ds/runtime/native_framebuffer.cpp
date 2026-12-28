// The picture's render targets (native_framebuffer.hpp). Carved from the
// translator's gx_framebuffer.cpp: the same surfaces and the same order of
// binds and clears, without the GX target extent, the alpha-interval ledger
// or the second painter.
#include "native_framebuffer.hpp"
#include "native_queue.hpp"
#include "native_queue_sync.hpp"
#include "bootstrap.hpp"
#if defined(__3DS__)
#include "gpu_sync.hpp"
#endif
#include <cstdio>
#include <array>
#include <cstring>
namespace dusk::native {
bool prepareSceneScaleCopy();                         // native_screen_pass_ctru.cpp
bool compositeSceneScale(void* source,void* destination);
void screenPassesNewPicture();                       // its vertex arena's next half
// developer_script.cpp (depth diagnostics); optional.
[[gnu::weak]] void captureDeveloperDepthQueries(const TargetExtent&,std::span<const std::byte>,
                                                std::span<const FramebufferDepthQuery>);
namespace {
struct Surface {FramebufferHandle handle{};TargetExtent extent{};};
Surface mainSurface{},*active{};
Surface* sceneSurface=&mainSurface;
Surface* previousDepth=&mainSurface;
// The bound target's extent, per thread: the drawing thread binds its own.
thread_local TargetExtent boundExtent{};
#if defined(__3DS__)
Surface reducedSurface{};
// The producer needs the final HUD extent as soon as the composite is
// queued. The GPU owner keeps the world binding through the earlier records.
Surface* renderedScene=&mainSurface;
Surface* renderedActive{};
bool reduceScene{},reducedUnavailable{},sceneSelected{};
unsigned sceneCompositesQueued{};
#endif
std::array<Surface,8> surfaces{};
std::size_t usedBytes{};
bool inFrame{};
bool pendingClear{};
std::uint32_t clearColor{},clearDepth{};
// The game clears every picture before it draws, nearly always as the last one.
// So the fill is queued as the picture begins and runs while the game gets to
// its first draw; the game's own clear is then already done, if it is the same
// and nothing was drawn before it. Not while the game still has to read the
// last picture (keepLastPicture): its depth peeks and its screen captures.
bool gameCleared{},clearedEarly{},lastPictureRead{true};
constexpr std::size_t budget=4*1024*1024;
// Every function below that changes or clears the target starts with this:
// the records queued for the drawing thread were issued for the target as it
// is. The shared-state audit takes the functions that call it first as
// barriers.
void settle(){syncDrawQueue();}
bool bind(Surface& s){
    settle();
    if(!s.handle||!s.extent.valid()||!platformBindFramebuffer(s.handle))return false;
    active=&s;boundExtent=s.extent;
#if defined(__3DS__)
    renderedActive=&s;
#endif
    return true;
}
bool beginOffscreen(Surface& s){
    // Clear takes an explicit handle and flushes prior commands before its
    // fill. Keep the previous active target/extent on either failure.
    return platformClearFramebuffer(s.handle,0,0)&&bind(s);
}
}
TargetExtent currentTargetExtent(){return boundExtent;}
bool initializeFramebuffers(FramebufferHandle main,unsigned width,unsigned height){
    if(mainSurface.handle||!main)return false;
    TargetExtent extent{width,height,width,height};
    if(!extent.valid())return false;
    mainSurface={main,extent};return true;
}
namespace {
// The size really changes (or the main surface is not bound): with the GPU on
// this thread. The shared-state audit takes it as a barrier (settle() first).
[[gnu::noinline]] bool configureMainFramebufferSynced(unsigned width,unsigned height){
    settle();
    auto extent=sceneSurface->extent;extent.logicalWidth=width;extent.logicalHeight=height;
    if(!sceneSurface->handle||!extent.valid()||(active&&active!=sceneSurface))return false;
    sceneSurface->extent=extent;if(active==sceneSurface)boundExtent=extent;
    mainSurface.extent.logicalWidth=width;mainSurface.extent.logicalHeight=height;
    return true;
}
}
bool configureMainFramebuffer(unsigned width,unsigned height){
    // JUTVideo::setRenderMode commits the same mode again at the end of every
    // draw phase (mDoGph_AfterOfDraw -> VIFlush). The same size on the bound
    // main surface changes nothing, so it needs no sync (as one it
    // handed the worker's unfinished picture back to the game thread).
    if(sceneSurface->handle&&sceneSurface->extent.logicalWidth==width&&sceneSurface->extent.logicalHeight==height&&
       (!active||(active==sceneSurface&&!std::memcmp(&boundExtent,&sceneSurface->extent,sizeof(sceneSurface->extent)))))
        return true;
    return configureMainFramebufferSynced(width,height);
}
bool beginFramebufferFrame(){
    if(inFrame||!bind(*previousDepth))return false;
    screenPassesNewPicture(); // after bind's sync: nothing queued reads the arena
    sceneSurface=previousDepth;
#if defined(__3DS__)
    renderedScene=previousDepth;
    sceneSelected=false;
#endif
    inFrame=true;clearedEarly=false;
#if defined(__3DS__)
    if(gameCleared&&!lastPictureRead&&sceneSurface==&mainSurface){
        if(!platformClearFramebuffer(sceneSurface->handle,clearColor,clearDepth))return false;
        clearedEarly=true;
    }
#endif
    gameCleared=false;return true;
}
#if defined(__3DS__)
void requestReducedScene(bool enabled){reduceScene=enabled;}
bool reducedSceneRequested(){return reduceScene&&!reducedUnavailable;}
namespace {
[[gnu::noinline]] bool selectFramebufferSceneSynced(bool eligible){
    settle();
    auto* selected=&mainSurface;
    if(reduceScene&&eligible&&!reducedUnavailable){
        if(!reducedSurface.handle){
            if(prepareSceneScaleCopy())reducedSurface.handle=platformCreateFramebuffer(320,192);
            reducedUnavailable=!reducedSurface.handle;
        }
        if(reducedSurface.handle){
            reducedSurface.extent={mainSurface.extent.logicalWidth,mainSurface.extent.logicalHeight,320,192};
            selected=&reducedSurface;
        }
    }
    if(selected!=sceneSurface){
        if(!bind(*selected))return false;
        sceneSurface=selected;
    }
    previousDepth=selected;
    renderedScene=selected;
    sceneSelected=true;
    return true;
}
}
bool selectFramebufferScene(bool eligible){
    if(!eligible&&sceneSurface==&mainSurface){sceneSelected=true;return true;}
    return selectFramebufferSceneSynced(eligible);
}
namespace {
bool compositeOnRenderOwner(){
    if(renderedScene!=&reducedSurface||renderedActive!=renderedScene||
       !compositeSceneScale(renderedScene->handle,mainSurface.handle))return false;
    renderedActive=renderedScene=&mainSurface;
    boundExtent=mainSurface.extent;
    return true;
}
[[gnu::noinline]] bool compositeSynchronously(){
    settle();
    return compositeOnRenderOwner();
}
void queuedComposite(const void*,std::size_t){runFramebufferSceneComposite();}
}
void runFramebufferSceneComposite(){
    if(!compositeOnRenderOwner())fatal("Native queued scene composition failed");
}
bool composeFramebufferScene(){
    if(sceneSurface==&mainSurface)return true;
    if(!inFrame||active!=sceneSurface)return false;
    const unsigned boundary=0;
    auto& queue=drawqueue::queue();
    if(queue.accepting()&&queue.call(queuedComposite,&boundary,sizeof(boundary)))++sceneCompositesQueued;
    else if(!compositeSynchronously())return false;
    active=sceneSurface=&mainSurface;
    boundExtent=mainSurface.extent;
    return true;
}
bool lastSceneWasReduced(){return sceneSelected&&previousDepth==&reducedSurface;}
unsigned sceneScaleQueuedPictures(){return sceneCompositesQueued;}
#endif
bool beginFramebufferRender(){
    settle();
    if(!inFrame||active!=sceneSurface)return false;
    if(pendingClear){
        if(!platformClearFramebuffer(sceneSurface->handle,clearColor,clearDepth))return false;
        pendingClear=false;
    }
    return true;
}
bool clearFramebufferForRender(std::uint32_t color,std::uint32_t depth){
    settle();
    if(!inFrame||active!=sceneSurface)return false;
    // JFW explicitly clears the entire main EFB before new drawing. Its latest
    // clear replaces an earlier display-copy clear; submitting both is redundant.
    gameCleared=true;
#if defined(__3DS__)
    if(clearedEarly&&sceneSurface==&mainSurface&&color==clearColor&&depth==clearDepth&&platformPictureUntouched()){pendingClear=false;return true;}
#endif
    pendingClear=true;clearColor=color;clearDepth=depth;
    return beginFramebufferRender();
}
bool endFramebufferFrame(){
    settle();
#if defined(__3DS__)
    if(inFrame&&!sceneSelected&&active==&reducedSurface){
        if(!bind(mainSurface))return false;
        renderedScene=sceneSurface=&mainSurface;
    }
#endif
    if(!inFrame||active!=&mainSurface)return false;
    inFrame=false;active=nullptr;
#if defined(__3DS__)
    renderedActive=nullptr;
#endif
    return true;
}
bool beginOffscreenFramebuffer(unsigned width,unsigned height){
    settle();
    if(!inFrame||!active||!width||!height||width>1024||height>1024)return false;
    for(auto& s:surfaces)if(s.handle&&s.extent.logicalWidth==width&&s.extent.logicalHeight==height)
        return beginOffscreen(s);
    auto extent=TargetExtent{width,height,(width+7)&~7u,(height+7)&~7u};
    const std::size_t bytes=std::size_t(extent.pixelWidth)*extent.pixelHeight*8;
    if(bytes>budget-usedBytes)return false;
    for(auto& s:surfaces)if(!s.handle){
        auto handle=platformCreateFramebuffer(extent.pixelWidth,extent.pixelHeight);
        if(!handle)return false;
        s={handle,extent};usedBytes+=bytes;
        return beginOffscreen(s);
    }
    return false;
}
bool restoreMainFramebuffer(){settle();return inFrame&&active&&active!=sceneSurface&&bind(*sceneSurface);}
FramebufferHandle activeFramebuffer(){
#if defined(__3DS__)
    if(drawingQueuedRecord())return renderedActive?renderedActive->handle:nullptr;
#endif
    return inFrame&&active?active->handle:nullptr;
}
FramebufferHandle mainFramebuffer(){
#if defined(__3DS__)
    if(drawingQueuedRecord())return renderedScene->handle;
#endif
    return sceneSurface->handle;
}
void keepLastPicture(bool wanted){lastPictureRead=wanted;}
bool deferMainFramebufferClear(std::uint32_t color,std::uint32_t depth){
    settle();
    if(!inFrame||active!=sceneSurface)return false;
    pendingClear=true;clearedEarly=clearedEarly&&color==clearColor&&depth==clearDepth;clearColor=color;clearDepth=depth;return true;
}
std::size_t offscreenFramebufferBytes(){return usedBytes;}
void releaseFramebufferRecords(){
    mainSurface={};surfaces={};active=nullptr;inFrame=false;pendingClear=gameCleared=clearedEarly=false;usedBytes=0;boundExtent={};
    sceneSurface=previousDepth=&mainSurface;
#if defined(__3DS__)
    renderedActive=nullptr;renderedScene=&mainSurface;
    reducedSurface={};reduceScene=false;reducedUnavailable=false;
    sceneCompositesQueued=0;
#endif
}
bool sampleFramebufferDepthImage(const TargetExtent& extent,std::span<const std::byte> snapshot,
                                 unsigned x,unsigned y,std::uint32_t& out){
    if(!extent.valid()||(extent.pixelWidth&7)||(extent.pixelHeight&7)||
       x>=extent.logicalWidth||y>=extent.logicalHeight||
       snapshot.size()<std::size_t(extent.pixelWidth)*extent.pixelHeight*4)return false;
    const unsigned px=extent.pixelHeight-1-std::uint64_t(y)*extent.pixelHeight/extent.logicalHeight;
    const unsigned py=std::uint64_t(x)*extent.pixelWidth/extent.logicalWidth;
    unsigned morton{};for(unsigned bit=0;bit<3;++bit){morton|=((px>>bit)&1)<<(2*bit);morton|=((py>>bit)&1)<<(2*bit+1);}
    const auto at=(std::size_t(py/8)*(extent.pixelHeight/8)+px/8)*64+morton;
    std::uint32_t value;std::memcpy(&value,snapshot.data()+at*4,4);
    out=0xffffff-(value&0xffffff);return true;
}
namespace {
void check(bool okay,const char* name){
    if(okay)return;
    char text[96];std::snprintf(text,sizeof(text),"Native framebuffer: %s",name);fatal(text);
}
}
// The game's depth peeks of a picture (GXPeekZ batches: the lens flare and
// the sun's occlusion), all from one read of the depth buffer.
void peekFramebufferDepthBatch(std::span<const FramebufferDepthQuery> queries){
    check(queries.size()<=maxFramebufferDepthQueries,"depth batch count");
    syncDrawQueue();
    const auto extent=boundExtent;
    bool needed=false;
    for(const auto& query:queries)if(query.output){
        check(extent.valid()&&query.x<extent.logicalWidth&&query.y<extent.logicalHeight,"depth batch coordinates");
        needed=true;
    }
    if(!needed)return; // Preserve the original null-output and empty-queue behaviour.
    std::span<const std::byte> snapshot;
    check(platformReadFramebufferDepthView(activeFramebuffer(),snapshot),"depth batch read");
    std::array<std::uint32_t,maxFramebufferDepthQueries> values{};
    for(std::size_t i=0;i<queries.size();++i)if(queries[i].output)
        check(sampleFramebufferDepthImage(extent,snapshot,queries[i].x,queries[i].y,values[i]),"depth batch sample");
    // Publish only after every sample succeeds; no caller code runs while the
    // borrowed read-back is live.
    for(std::size_t i=0;i<queries.size();++i)if(queries[i].output)*queries[i].output=values[i];
    if(captureDeveloperDepthQueries)captureDeveloperDepthQueries(extent,snapshot,queries);
}
}
