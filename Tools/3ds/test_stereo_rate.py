#!/usr/bin/env python3
"""Host test of the picture rate and detail with two eyes (runtime/stereo_rate.hpp) and of its wiring."""
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
NATIVE = ROOT / 'Source/platforms/3ds'
FLAGS = ['-std=c++20', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined']


def wiring():
    def text(path):
        return ''.join((NATIVE / path).read_text().split())
    needed = [
        ('runtime/game_startup.cpp', 'presentation::bothEyes=eyesUp&&stereoPairs&&(stereoRate.pairs||measureForced);', 'the measured choice'),
        ('runtime/game_startup.cpp', 'presentation::unlocked=wantsPairs&&(!eyesUp||presentation::bothEyes);', 'one eye as before'),
        ('runtime/game_startup.cpp', 'dusk::pica::level_choice::coarser=eyesUp&&stereoDetail?stereoRate.detail:1.f;',
         'whole detail with one eye'),
        ('runtime/stereo_ctru.cpp', 'presentation::requested&&(!want||presentation::bothEyes)&&', 'pairs with two eyes'),
        ('native/renderer.cpp', '*level_choice::coarser,last)', 'the detail in the choice of a list'),
    ]
    for path, fragment, what in needed:
        if fragment not in text(path):
            raise SystemExit('the wiring changed (' + what + ' in ' + path + '); update the test')


def main():
    wiring()
    with tempfile.TemporaryDirectory(prefix='stereo-rate-') as work:
        binary = Path(work) / 'test'
        subprocess.run([os.environ.get('CXX', 'c++'), *FLAGS, str(NATIVE / 'tests/stereo_rate_test.cpp'), '-o', str(binary)],
                       cwd=ROOT, check=True)
        result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60)
    print(json.dumps({'status': 'pass' if result.returncode == 0 else 'fail', 'origin': 'host synthetic',
                      'output': (result.stdout + result.stderr).strip().splitlines()}, indent=2))
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
