#include "player_options.hpp"
#include "gpu_canary.hpp"
#include "pad_mapping.hpp"
#include "practice.hpp"
#if defined(DUSK_GAME_DIAGNOSTICS)
#include "replay_pad.hpp"
#endif
#ifdef DUSK_GAME_STARTUP
#include "action_bindings.hpp"
#include "application_dump_ctru.hpp"
#include "benchmark_capture.hpp"
#include "benchmark_input.hpp"
#include <3ds.h>
#include "dev_console.hpp"
#endif
#include "developer_script.hpp"
#include "gyro_aim.hpp"
#include "touch_camera.hpp"
#include "fishing_stick.hpp"
#include <dolphin/os.h>
#include <3ds/types.h>
extern "C" {
#include <3ds/services/hid.h>
#include <3ds/services/irrst.h>
}

namespace {
using namespace dusk::native;
static_assert(nativeA == KEY_A && nativeB == KEY_B && nativeStart == KEY_START);
static_assert(nativeX == KEY_X && nativeY == KEY_Y);
static_assert(nativeSelect == KEY_SELECT);
static_assert(nativeRight == KEY_DRIGHT && nativeLeft == KEY_DLEFT);
static_assert(nativeUp == KEY_DUP && nativeDown == KEY_DDOWN);
static_assert(nativeL == KEY_L && nativeR == KEY_R);
static_assert(nativeZL == KEY_ZL && nativeZR == KEY_ZR);
bool initialized;
}

#ifdef DUSK_GAME_STARTUP
extern "C" void OSReport(const char*,...);
namespace dusk::native {
namespace {
LightLock inputGate;
LightEvent samplerWake;
bool inputInitialized{},samplerTried{},samplerStopping{};
Thread sampler{};
BenchmarkInputSite inputSite;
BenchmarkCaptureInput aLatch;
BenchmarkTriggerQueue<BenchmarkInputSite,32> inputEdges;
NativeInputFrame latest,frameInput;
unsigned lostEdges{};
BenchmarkInputSite lastLostEdge;

void reportInputOverflow(unsigned lost,const BenchmarkInputSite& last){
    if(lost)OSReport("Native benchmark input: %u edge(s) omitted (edge queue full); last request tick=%llu after frame=%llu zone=%u stage=%.8s room=%d\n",
        lost,static_cast<unsigned long long>(last.requestTick),static_cast<unsigned long long>(last.previousFrame),
        last.zone,last.stage,last.room);
}

void sampleHid(){
    hidScanInput();
    const u32 raw=hidKeysHeld();
    if(aLatch.sample(inputSite.zone!=0,raw,KEY_A)){
        auto edge=inputSite;
        edge.requestTick=svcGetSystemTick();
        if(!inputEdges.push(edge)){++lostEdges;lastLostEdge=edge;}
    }
    latest.held=inputSite.zone?raw&~KEY_A:aLatch.physical(raw,KEY_A);
    circlePosition circle{},cstick{};
    touchPosition touch{};
    hidCircleRead(&circle);irrstCstickRead(&cstick);hidTouchRead(&touch);
    latest.circleX=circle.dx;latest.circleY=circle.dy;
    latest.cstickX=cstick.dx;latest.cstickY=cstick.dy;
    latest.touchX=touch.px;latest.touchY=touch.py;
}

void inputSampler(void*){
    for(;;){
        LightLock_Lock(&inputGate);
        const bool stopping=samplerStopping, active=inputSite.zone!=0||aLatch.ownsHold();
        if(active&&!stopping)sampleHid();
        LightLock_Unlock(&inputGate);
        if(stopping)return;
        if(active)svcSleepThread(4000000);
        else LightEvent_Wait(&samplerWake);
    }
}
}

void setBenchmarkInputSite(const BenchmarkInputSite& site){
    if(!inputInitialized){
        LightLock_Init(&inputGate);
        LightEvent_Init(&samplerWake,RESET_ONESHOT);
        // Baseline a button already held before activating capture.
        const auto previous=hidKeysHeld();
        if(site.zone)sampleHid();
        else aLatch.sample(false,previous,KEY_A);
        frameInput=latest;
        frameInput.held=previous;
        inputInitialized=true;
    }
    LightLock_Lock(&inputGate);
    const bool wake=!inputSite.zone&&site.zone;
    inputSite=site;
    LightLock_Unlock(&inputGate);
    if(site.zone&&!samplerTried){
        samplerTried=true;
        s32 priority=0x30;
        svcGetThreadPriority(&priority,CUR_THREAD_HANDLE);
        // Wake even if the render core is busy. Only the scanner touches
        // libctru's input globals while an automated benchmark is active.
        sampler=threadCreate(inputSampler,nullptr,8*1024,priority>0x18?priority-1:priority,-2,false);
        OSReport(sampler?"Native benchmark input: sole HID sampler started (4 ms polling interval)\n":
            "Native benchmark input: sampler unavailable; capture uses render-tick HID sampling\n");
    }
    if(wake&&sampler)LightEvent_Signal(&samplerWake);
}

void scanNativeGameInput(){
    if(!inputInitialized)setBenchmarkInputSite({});
    LightLock_Lock(&inputGate);
    if(!sampler||(!inputSite.zone&&!aLatch.ownsHold()))sampleHid();
    const auto previous=frameInput.held;
    frameInput=latest;
    if(inputSite.zone)frameInput.held&=~KEY_A;
    frameInput.down=frameInput.held&~previous;
    const unsigned lost=lostEdges;
    const auto last=lastLostEdge;
    const bool benchmarkZone=inputSite.zone!=0;
    lostEdges=0;
    LightLock_Unlock(&inputGate);
    reportInputOverflow(lost,last);
    // Gyroscope aiming reads its own rings; test input keeps the aim exact.
    gyroAimScan(!benchmarkZone&&!devConsoleOwnsPad()&&!applicationDumpInputSuppressed());
}
const NativeInputFrame& nativeGameInput(){return frameInput;}
bool takeBenchmarkInputEdge(BenchmarkInputSite& edge){return inputEdges.pop(edge);}

std::int32_t stopBenchmarkInputSampler(){
    if(!sampler)return 0;
    // libctru hides the handle as soon as the worker starts threadExit.
    // The sampler cannot return until this owner publishes samplerStopping.
    const Handle kernel=threadGetHandle(sampler);
    LightLock_Lock(&inputGate);
    samplerStopping=true;
    LightLock_Unlock(&inputGate);
    LightEvent_Signal(&samplerWake);
    const Result joined=svcWaitSynchronization(kernel,1000000000LL);
    if(joined!=0)return joined;
    threadFree(sampler);
    sampler=nullptr;
    LightLock_Lock(&inputGate);
    const auto lost=lostEdges;
    const auto last=lastLostEdge;
    lostEdges=0;
    LightLock_Unlock(&inputGate);
    reportInputOverflow(lost,last);
    OSReport("Native shutdown phase=benchmark input sampler: joined\n");
    return 0;
}
}
#endif

// libctru application startup owns HID/IRRST initialization and shutdown.
// The native game loop publishes one stable input snapshot per picture.
// PADRead never scans HID and applies game scripts after physical filtering.
extern "C" BOOL PADInit() {
    initialized = hidSharedMem != nullptr && irrstSharedMem != nullptr;
    return initialized;
}
extern "C" u32 PADRead(PADStatus* status) {
    if (!status) return 0;
    for (unsigned port = 0; port < PAD_CHANMAX; ++port) {
        status[port] = {};
        status[port].err = PAD_ERR_NO_CONTROLLER;
    }
    if (!initialized || !hidSharedMem || !irrstSharedMem) return 0;
    circlePosition circle{}, cstick{};
#ifdef DUSK_GAME_STARTUP
    const auto& input=dusk::native::nativeGameInput();
    circle={input.circleX,input.circleY};
    cstick={input.cstickX,input.cstickY};
    u32 keys=input.held & ~practice::consumed;
    if (practice::flyActive) {
        keys=0; circle={}; cstick={};
    }
#else
    hidCircleRead(&circle);
    irrstCstickRead(&cstick);
    u32 keys=hidKeysHeld();
#endif
    // Physical C-Stick only: pushing right turns the camera right. Scripted
    // and test-console input below keeps the original sign.
    const auto& options = dusk::native::prefs::current;
    circlePosition rod=cstick;
    cstick.dx = s16(options.axis(-int(cstick.dx),1));
    cstick.dy = s16(options.axis(cstick.dy,2));
#ifdef DUSK_GAME_STARTUP
    // Inject before JUT computes edges and shoulder pressure, and before
    // scripts or the developer console can claim the pad. Keep the rod physical.
    const auto& touch = dusk::native::touchCamera;
    if (!practice::flyActive && !practice::moveActive && !practice::resetAt) {
        if (touch.target.held) keys |= KEY_L;
        if (touch.stickX || touch.stickY) {
            cstick.dx = s16(touch.stickX);
            cstick.dy = s16(touch.stickY);
        }
    }
#endif
    const circlePosition view=cstick;
#ifdef DUSK_GAME_STARTUP
    // Exclude developer scripts and any keys already taken by a shortcut.
    dusk::native::actions.keys = keys;
#endif
    dusk::native::applyScriptedInput(keys, circle.dx, circle.dy);
    dusk::native::applyScriptedCstick(cstick.dx, cstick.dy);
#ifdef DUSK_GAME_STARTUP
    // After a restart of the console GPU guard: pass the warnings and logos.
    if(dusk::native::gpuCanaryPressA())keys|=KEY_A;
#endif
#ifdef DUSK_GAME_STARTUP
    if(dusk::native::applicationDumpInputSuppressed()){
        dusk::native::actions.keys = 0;
        keys=0;circle={};cstick={};
    }
    // The developer console or its automatic test owns the pad: the game
    // receives only the test's scripted input.
    if(dusk::native::devConsoleOwnsPad()) {
        dusk::native::actions.keys = 0;
        dusk::native::devConsoleVirtualPad(keys,circle.dx,circle.dy,cstick.dx,cstick.dy);
    }
#endif
    // The rod takes the C-Stick itself, or what a script or a test put in its place.
    if(cstick.dx!=view.dx||cstick.dy!=view.dy)rod=cstick;
    dusk::native::fishing::physical={dusk::native::fishing::scale(rod.dx),dusk::native::fishing::scale(rod.dy)};
    status[0] = dusk::native::mapNativePad(
        {keys, circle.dx, circle.dy, cstick.dx, cstick.dy});
#if defined(DUSK_GAME_DIAGNOSTICS)
    const auto& mapped=status[0];
    dusk::native::replayPad={mapped.stickX,mapped.stickY,mapped.substickX,mapped.substickY,mapped.button};
#endif
    return 0; // No hardware rumble on New3DS.
}
extern "C" BOOL PADReset(u32) { return initialized; }
extern "C" BOOL PADRecalibrate(u32) { return initialized; }
extern "C" void PADSetSpec(u32) {}
extern "C" void PADSetAnalogMode(u32) {}
extern "C" void PADControlMotor(u32, u32) {} // Device has no rumble motor.
extern "C" void PADControlAllMotors(const u32*) {}
extern "C" BOOL OSGetResetSwitchState() { return false; } // No console reset switch.
