#!/usr/bin/env python3
"""Exercise the on-device editor and GCI archive on the in-memory SD card."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from test_save_path import generate, method, ROOT

source = ROOT / 'Source'
runtime = source / 'platforms/3ds/runtime'
with tempfile.TemporaryDirectory(prefix='save-tools-') as tmp:
    work = Path(tmp)
    generate(source, work)
    save = (source / 'src/d/d_save.cpp').read_text()
    methods = ['void dSv_memBit_c::init()', 'void dSv_memory_c::init()', 'void dSv_memory2_c::init()',
               'u16 dSv_player_status_a_c::getRupeeMax()', 'void dSv_player_item_c::setLineUpItem()']
    options = [line for line in save.splitlines() if line.startswith('#include "helpers/options/')]
    (work / 'edit_methods.inc').write_text('\n'.join(options + [method(save, m) for m in methods]))
    includes = [work, source / 'include', source / 'src', source / 'libs/JSystem/include',
                source / 'extern/aurora/include', source / 'extern/aurora/include/dolphin', source / 'sdk/include']
    subprocess.run([os.environ.get('CXX', 'clang++'), '-std=gnu++20', '-O1', '-w', '-ffunction-sections',
                    '-DTARGET_PC=1', '-DDUSK_TARGET_3DS=1', '-DVERSION=0', '-DAVOID_UB=1',
                    *['-I' + str(p) for p in includes], str(runtime.parent / 'tests/save_tools_test.cpp'),
                    '-Wl,-dead_strip' if sys.platform == 'darwin' else '-Wl,--gc-sections', '-o', str(work / 'test')],
                   check=True)
    subprocess.run([str(work / 'test')], check=True, cwd=work)
