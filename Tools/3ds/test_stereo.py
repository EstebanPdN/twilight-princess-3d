#!/usr/bin/env python3
"""Host test of the stereo 3D arithmetic (left-eye rows, register words, settings, eased screen depth) and its wiring."""
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
NATIVE = ROOT / 'Source/platforms/3ds'
FLAGS = ['-std=c++20', '-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-Wall', '-Werror']
ENV = {**os.environ, 'ASAN_OPTIONS': 'halt_on_error=1:abort_on_error=1',
       'UBSAN_OPTIONS': 'halt_on_error=1:print_stacktrace=1'}


def wiring():
    """The tested arithmetic must be what the game uses, where the frame is built."""
    def text(path):
        return re.sub(r'\s+', '', (NATIVE / path).read_text())
    needed = [
        ('gx_pica.cpp', 'constboolraw=!stereoKick&&!parse&&!gpuCanaryWatchesDraws();', 'guard every prepared stereo draw'),
        ('gx_pica.cpp', 'c.end=c.prefix.finish(offset);', 'exclude left-eye commands from captures'),
        ('runtime/gpu_canary_ctru.cpp', 'gxBeforeLeftDraw(buffer,offset);', 'capture boundary'),
        ('runtime/game_startup.cpp', 'stereo::incompleteEye()?0x20:0', 'missing eye telemetry'),
        ('runtime/gpu_canary_ctru.cpp',
         'if(guardOneDraw(primitive,count,type,indices,emit)&&stereo::secondEyeNow())secondEye(primitive,count,type,indices,emit);',
         'left-eye copy after each guarded draw'),
        ('runtime/gpu_canary_ctru.cpp', 'stereo::rowToWords(stereo::leftRow(y,w,eye.separation,eye.convergence),words);',
         'view-space row'),
        ('runtime/gpu_canary_ctru.cpp',
         'stereo::rowToWords(stereo::leftClipRow(y,z,w,eye.separation,eye.convergence,a,b),words);', 'clip-space row'),
        ('runtime/gpu_canary_ctru.cpp', 'leftScissor[3]=stereo::leftViewport(viewport);', 'viewport'),
        ('runtime/gpu_canary_ctru.cpp', 'GPUCMD_AddIncrementalWrites(scissorModeReg,leftScissor,4);', 'left scissor and viewport'),
        ('runtime/gpu_canary_ctru.cpp', 'GPUCMD_AddIncrementalWrites(scissorModeReg,scissor,4);', 'scissor and viewport restored'),
        ('native/renderer.cpp', 'constautoeye=dusk::native::stereo::eye();constvisibility::EyePairboth(u,eye.separation,eye.convergence);',
         'visibility boxes read the eye the left copy is drawn with (tests/eye_boxes_test.cpp)'),
        ('runtime/gpu_sync_ctru.cpp', 'if(screen==GFX_TOP&&dusk::native::stereo::presentedStereo())stereo=true;',
         'swap with two eyes'),
        ('runtime/gpu_sync_ctru.cpp', 'stereo::beginFrame();', 'frame begin'),
        ('runtime/gpu_sync_ctru.cpp', 'stereo::endFrame();C3D_FrameEnd(flags);', 'frame end'),
        ('runtime/gx_framebuffer_ctru.cpp', 'stereo::clearTarget(handle)', 'clear of both eyes'),
        ('runtime/hud_tape_ctru.cpp', 'tape.stereoEpoch!=stereo::modeEpoch()', 'HUD tape mode'),
        ('runtime/screen_tape_ctru.cpp', 't.stereoEpoch==stereo::modeEpoch()', 'screen tape mode'),
        ('gx_command_draw.cpp', 'conststereo::ClipSpacestereoClip(transform.clipProjection().data());', 'CPU route note'),
        ('runtime/stereo_ctru.cpp', 'floatslider=configured?osGet3DSliderState():0.f;', 'no slider on New 2DS XL'),
        ('runtime/stereo_ctru.cpp', 'presentation::paired=presentation::requested&&(!want||presentation::bothEyes)&&linked&&mainTarget&&guard&&', 'mono replay without stereo buffers, two eyes by measured cost'),
        ('runtime/stereo_ctru.cpp', 'constboolwant=wantsStereo(slider,settings,linked,guard,reducedSceneRequested());', 'eye count'),
        ('runtime/stereo_ctru.cpp', 'frameStereo=want;', 'apply eye count'),
        ('runtime/stereo_ctru.cpp', 'returnframeStereo&&pairBound&&!holds;', 'skip second draw in mono'),
        ('runtime/stereo_ctru.cpp', 'parseSettings(text,settings);', 'settings file'),
        ('runtime/stereo_ctru.cpp', 'convergence.step(seen.distance,settings,nearestDepth,seen.behind?0.f:popShare());',
         'eased screen depth, bounded by the nearest thing seen'),
        ('runtime/game_startup.cpp', 'if(stereo::sliderUp())stereo::noteView(stereoView(opening));', 'what the camera looks at'),
        ('CMakeLists.txt', '"-Wl,--wrap=C3D_FrameDrawOn"', 'target bind wrap'),
    ]
    needed.extend([
        ('native/game_draw.cpp','snapshot::sourceX(lx,c.canvasWidth,scale.classic)', 'copy the active columns'),
        ('runtime/game_startup.cpp','constboolwantsPairs=prefs::current.unlocked||measurePlan.count,eyesUp=stereo::sliderUp();','title honours the selected frame rate'),
        ('runtime/stereo_ctru.cpp','if(recordNearest==skyAtInfinity)e.convergence=0.f;', 'stars use infinite depth'),
        ('runtime/stereo_ctru.cpp','returnseen.behind?0.f:settings.pop/settings.pixels;', 'keep effects behind dialogue'),
    ])
    for path, fragment, what in needed:
        if fragment not in text(path):
            raise SystemExit('the stereo 3D wiring changed (' + what + ' in ' + path + '); update the test')


def main():
    wiring()
    compiler = os.environ.get('CXX', 'clang++')
    with tempfile.TemporaryDirectory(prefix='stereo-') as work:
        binary = Path(work) / 'stereo-test'
        subprocess.run([compiler, *FLAGS, str(NATIVE / 'tests/stereo_test.cpp'), '-o', str(binary)], cwd=ROOT, check=True)
        result = subprocess.run([str(binary)], cwd=ROOT, env=ENV, capture_output=True, text=True)
    print(json.dumps({'status': 'pass' if result.returncode == 0 else 'fail', 'origin': 'host synthetic',
                      'output': (result.stdout + result.stderr).strip().splitlines()}, indent=2))
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
