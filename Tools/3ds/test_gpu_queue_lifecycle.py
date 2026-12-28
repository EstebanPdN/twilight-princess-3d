#!/usr/bin/env python3
"""Compile unchanged wrapper and pinned gxqueue.c against bounded host events."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[2]
NATIVE = ROOT / 'Source/platforms/3ds/runtime'
PINNED = ROOT / 'Upstream/extracted/libctru-2.7.0/libctru'
# The pinned SDK copy left the repository with the desktop tree (2026-12-03).
# Only gx.h is read from it; the installed devkitPro header stands in.
CTRU = PINNED if PINNED.is_dir() else Path(os.environ.get('DEVKITPRO') or Path.home() / 'devkitpro') / 'libctru'


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output',required=True,type=Path)
    out=parser.parse_args().output.resolve()
    out.mkdir(exist_ok=False)
    stubs = {
        '3ds/types.h': '''#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32;
typedef uint64_t u64; typedef int64_t s64; typedef int32_t Result;
#define U64_MAX UINT64_MAX
#define BIT(n) (1u << (n))
''',
        '3ds/svc.h': '''#pragma once
#include <3ds/types.h>
enum { USERBREAK_PANIC = 0 };
u64 svcGetSystemTick(void); void svcSleepThread(s64); void svcBreak(int);
''',
        '3ds/synchronization.h': '''#pragma once
typedef int LightLock;
void LightLock_Lock(LightLock*); int LightLock_TryLock(LightLock*); void LightLock_Unlock(LightLock*);
typedef struct { int state; } LightEvent; typedef enum { RESET_ONESHOT } ResetType;
void LightEvent_Init(LightEvent*, ResetType); void LightEvent_Signal(LightEvent*);
int LightEvent_WaitTimeout(LightEvent*, s64);
''',
        '3ds/services/gspgpu.h': '''#pragma once
#include <3ds/types.h>
typedef enum {GSPGPU_EVENT_PSC0, GSPGPU_EVENT_PSC1, GSPGPU_EVENT_VBlank0,
GSPGPU_EVENT_VBlank1, GSPGPU_EVENT_PPF, GSPGPU_EVENT_P3D, GSPGPU_EVENT_DMA} GSPGPU_Event;
Result gspSubmitGxCommand(const u32*); void gspWaitForAnyEvent(void); void gspWaitForVBlank0(void);
Result GSPGPU_FlushDataCache(const void*, u32); Result GSPGPU_ReadHWRegs(u32, u32*, u8);
bool gspIsPresentPending(unsigned);
''',
        '3ds.h': '''#pragma once
#ifdef __cplusplus
extern "C" {
#endif
#include <3ds/types.h>
#include <3ds/svc.h>
#include <3ds/synchronization.h>
#include <3ds/gpu/gx.h>
#include <3ds/services/gspgpu.h>
typedef enum {GFX_TOP, GFX_BOTTOM} gfxScreen_t;
void GPUCMD_GetBuffer(u32**,u32*,u32*); void GPUCMD_SetBuffer(u32*,u32,u32);
void GPUCMD_Add(u32,const u32*,u32);
// The viewport diagnostic emits just these two libctru constants.
static inline u32 f32tof24(float x){if(x!=0.5f)__builtin_trap();return 62u<<16;}
static inline u32 f32tof31(float x){if(x!=2.0f)__builtin_trap();return 64u<<23;}
static inline void GPUCMD_AddWrite(u32 reg,u32 value){GPUCMD_Add(0xf0000|reg,&value,1);}
void* linearAlloc(size_t); u32 osConvertVirtToPhys(const void*);
typedef struct Thread_tag* Thread; typedef void (*ThreadFunc)(void*);
Thread threadCreate(ThreadFunc, void*, size_t, int, int, bool);
#ifdef __cplusplus
}
#endif
''',
        'citro3d.h': '''#pragma once
#include <3ds.h>
enum { C3D_FRAME_SYNCDRAW=1, C3D_FRAME_NONBLOCK=2 };
typedef enum { GPU_VERTEX_SHADER, GPU_GEOMETRY_SHADER } GPU_SHADER_TYPE;
extern "C" void C3D_FrameSplit(u8);
extern "C" void C3D_FrameSync();
extern "C" bool C3D_FrameBegin(u8);
extern "C" void C3D_FrameEnd(u8);
extern "C" u32 C3D_FrameCounter(int);
''',
    }
    for name, content in stubs.items():
        path = out / 'include' / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content)
    # The game's own applet hook, for the case that closes the lid.
    startup = NATIVE / 'game_startup.cpp'
    hook = startup.read_text()
    hook = hook[hook.index('bool gameSuspended{}'):]
    (out / 'include/game_apt_hook.inc').write_text(hook[:hook.index('\n}\n') + 3])
    sources = [NATIVE / 'gpu_sync_ctru.cpp', NATIVE / 'ctru_gxqueue.c', NATIVE.parent / 'tests/gpu_queue_lifecycle_test.cpp']
    capture = NATIVE / 'gpu_list_capture_ctru.cpp'
    inputs = [*sources, startup, capture, NATIVE / 'gpu_list_capture.hpp', NATIVE / 'refresh_lock.hpp', Path(__file__).resolve(), NATIVE / 'gpu_sync.hpp', NATIVE / 'tape_context.hpp', NATIVE / 'shadow_gpu_tags.h', NATIVE / 'clock.hpp',
              CTRU / 'include/3ds/gpu/gx.h']
    shown = lambda p: str(p.relative_to(ROOT)) if p.is_relative_to(ROOT) else str(p)
    hashes = {shown(p): hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs}
    common = ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
              '-I' + str(out / 'include'), '-I' + str(CTRU / 'include'), '-I' + str(NATIVE)]
    commands = [
        ['clang', '-std=c11','-DgxCmdQueueInterrupt=duskOriginalGxCmdQueueInterrupt', *common, '-c', str(sources[1]), '-o', str(out / 'gxqueue.o')],
        ['clang++', '-std=c++20', *common, '-Wall', '-Wextra', '-Werror',
         str(sources[0]), str(sources[2]), str(capture), str(out / 'gxqueue.o'), '-o', str(out / 'probe')],
    ]
    receipt = {'schema': 1, 'status': 'running', 'commands': commands, 'input_sha256': hashes,
               'origin': 'Actual native lifecycle gate + unchanged pinned queue body, host SDK/device fixtures',
               'limits': ['Host event-driven device fixture, not GPU/emulator/hardware acceptance',
                          'Host mutex-backed LightLock including a concurrent held callback; native scheduler/ARM behavior unproved',
                          'C3D_FrameSplit and GSP/device timing are modeled; real Citro3D splitting is source-audited separately',
                          'Transfer readback fixtures model completion, busy, stale registers and late PPF delivery']}
    try:
        with (out / 'build.log').open('w') as log:
            for command in commands:
                subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=45)
        receipt['cases'] = []
        # Lost-event scenarios exercise the optional probe on the simulated SD.
        probe_switch = out / 'sdmc:/3ds/zeldatp/gpu-probe-on.txt'
        probe_switch.parent.mkdir(parents=True, exist_ok=True)
        probe_switch.touch()
        for name in ('delayed', 'postcopy', 'timeout', 'flushfailure', 'foreign',
                     'stoppedfull', 'stoppedquery', 'await', 'await-wanted', 'await-refused', 'unrelatedirq', 'headroom', 'tail', 'reserve-timeout', 'bad-reserve', 'callback', 'frame-tail', 'close-behind', 'begin', 'lid', 'frame-timeout',
                     'submit', 'submit-backlog', 'stopped-start', 'present-guard', 'present-paced', 'refresh-lock', 'refresh-black', 'refresh-lost', 'chunk-draws',
                     'poll-step', 'wake-on-idle', 'last-part', 'idle-kinds', 'complete-reasons', 'gpu-time', 'shadow-gpu-time', 'gpu-list-capture',
                     'raw-present', 'raw-short', 'raw-split', 'lost-list', 'stopped-list', 'lost-present', 'lost-copy', 'late-transfer', 'wrong-transfer'):
            result = subprocess.run([str(out / 'probe'), name], cwd=out, capture_output=True, text=True,
                                    timeout=5, env={**os.environ, 'ASAN_OPTIONS': 'halt_on_error=1',
                                                    'UBSAN_OPTIONS': 'halt_on_error=1'})
            receipt['cases'].append({'name': name, 'returncode': result.returncode,
                                     'output': result.stdout + result.stderr,
                                     'kind': 'contract check'})
            print(result.stdout + result.stderr, end='')
            result.check_returncode()
        assert hashes == {shown(p): hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs}
        receipt.update(status='pass', input_unchanged=True)
    except (OSError, subprocess.SubprocessError, AssertionError) as error:
        receipt.update(status='fail', error=str(error))
        print((out / 'build.log').read_text())
    (out / 'results.json').write_text(json.dumps(receipt, indent=2) + '\n')
    return int(receipt['status'] != 'pass')


if __name__ == '__main__':
    raise SystemExit(main())
