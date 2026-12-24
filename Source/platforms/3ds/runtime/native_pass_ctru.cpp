// The platform side of J3DNativePass (libs/JSystem/src/J3DGraphBase/
// J3DNativePass.h): a run of native model shapes either draws on the game
// thread (direct) or queues its records for the drawing thread (queued),
// in their place among the picture's other native draws.
#include "native_queue_ctru.hpp"
#include "native_queue.hpp"
#include "native_queue_sync.hpp"
#include "../native/game_draw_api.hpp"
#include <cstddef>

namespace dusk::native {
void* activeFramebuffer(); // the framebuffer module (FramebufferHandle is void*)
namespace {
bool nativeDrawQueueOn{};
bool painterOpen{true};
void* flatTarget(){return activeFramebuffer();}
}
void setDrawQueuePainterOpen(bool open){painterOpen=open;}
bool queueNativeDrawRecord(const void* record,std::size_t bytes){
    return drawqueue::queue().push(record,bytes);
}
// The push above claims nothing before it copies, so neither does a record
// written in place (game_draw.cpp queueShape).
void claimNativeDrawFront(){}
// Its own (external) function: the shared-state audit takes it as a barrier.
[[gnu::noinline]] void endNativeRunSynced(){
    syncDrawQueue();
}
void installNativeDrawQueue(){
    // The flat draws (2D, particles, effects) sync, then draw on the owner
    // thread when they are not queued; nothing else renders, so there is no
    // other renderer state to forget (drewHere null).
    dusk::pica::game::setFlatHooks(syncDrawQueue,nullptr,flatTarget);
    if(drawqueue::queue().mode()==drawqueue::Mode::off){nativeDrawQueueOn=false;return;}
    dusk::pica::game::setDrawQueue(queueNativeDrawRecord,syncDrawQueue,+[](const void* from,const void* to){drawqueue::queue().borrowed(from,to);});
    nativeDrawQueueOn=true;
}
}
// Around a run of native model shapes drawn on the game thread: everything
// queued is drawn first (the queue's handshake releases the worker's writes,
// acquired here), so the game thread owns the GPU and the renderer until it
// queues again. Their own functions: the shared-state audit takes them as
// barriers.
extern "C" [[gnu::noinline]] bool duskNativeGameDrawBegin(void** target){
    using namespace dusk::native;
    syncDrawQueue();
    *target=activeFramebuffer();
    return *target!=nullptr;
}
extern "C" [[gnu::noinline]] void duskNativeGameDrawEnd(void){
    dusk::native::syncDrawQueue();
}
// A queued run: true when its shapes may go to the queue (the painter
// paints, the queue accepts, a target); its records are drawn on the drawing
// side's target, the same one in queue order.
extern "C" [[gnu::noinline]] bool duskNativeQueuedPassBegin(void** target){
    using namespace dusk::native;
    if(!nativeDrawQueueOn||!painterOpen||!drawqueue::queue().accepting())return false;
    *target=activeFramebuffer();
    return *target!=nullptr;
}
// After the run's last queued record. Not queued: the game thread draws what
// is queued and ends the run itself.
extern "C" [[gnu::noinline]] void duskNativeQueuedPassEnd(void){
    using namespace dusk::native;
    const unsigned none=0;
    if(!drawqueue::queue().job(drawqueue::Kind::passEnd,&none,sizeof(none)))endNativeRunSynced();
}
