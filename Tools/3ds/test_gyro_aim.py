#!/usr/bin/env python3
"""Host test of the gyroscope aim tracker (one to one turning, player-space yaw, rest bias, tightening)."""
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
RUNTIME = ROOT / 'Source/platforms/3ds/runtime'
FLAGS = ['-std=c++20', '-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-Wall', '-Werror']
ENV = {**os.environ, 'ASAN_OPTIONS': 'halt_on_error=1:abort_on_error=1',
       'UBSAN_OPTIONS': 'halt_on_error=1:print_stacktrace=1'}


def wiring():
    """The game must feed and read the tested tracker where the aim is built."""
    pad = re.sub(r'\s+', '', (RUNTIME / 'pad_native.cpp').read_text())
    ctru = re.sub(r'\s+', '', (RUNTIME / 'gyro_aim_ctru.cpp').read_text())
    link = re.sub(r'\s+', '', (ROOT / 'Source/src/d/actor/d_a_alink_link.inc').read_text())
    needed = [(pad, 'gyroAimScan(!benchmarkZone&&!devConsoleOwnsPad()&&!applicationDumpInputSuppressed());', 'picture scan'),
              (ctru, 'tracker.addBatch(rates,count,float(seconds),accel);', 'ring batch'),
              (ctru, 'tracker.beginPicture();', 'picture start'),
              (link, 'if(dusk::native::gyroAimTake(gyro_yaw,gyro_pitch)){', 'aim helper'),
              (link, 'shape_angle.y=shape_angle.y+cM_rad2s(gyro_yaw*gyro_scale);', 'yaw'),
              (link, 'sp8=sp8+cM_rad2s(gyro_pitch*gyro_scale);', 'pitch'),
              (link, 'sp8=mBodyAngle.x-(var_f31*cM_scos(mStickAngle));', 'Circle Pad up and down inverted')]
    for text, fragment, what in needed:
        if fragment not in text:
            raise SystemExit('the gyroscope aim wiring changed (' + what + '); update the test')


def main():
    wiring()
    compiler = os.environ.get('CXX', 'clang++')
    with tempfile.TemporaryDirectory(prefix='gyro-aim-') as work:
        binary = Path(work) / 'gyro-aim-test'
        subprocess.run([compiler, *FLAGS, str(ROOT / 'Source/platforms/3ds/tests/gyro_aim_test.cpp'), '-o', str(binary)],
                       cwd=ROOT, check=True)
        result = subprocess.run([str(binary)], cwd=ROOT, env=ENV, capture_output=True, text=True)
    print(json.dumps({'status': 'pass' if result.returncode == 0 else 'fail', 'origin': 'host synthetic',
                      'output': (result.stdout + result.stderr).strip().splitlines()}, indent=2))
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
