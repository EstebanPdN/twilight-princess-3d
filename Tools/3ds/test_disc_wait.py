#!/usr/bin/env python3
"""A load meets an SD card that does not answer for a while: the original loaders wait and end with the
right bytes, and the game stands still for whole pictures behind its message."""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from test_memcard_permission import ROOT, method

TEST = ROOT / 'Source/platforms/3ds/tests/disc_wait_test.cpp'
INCLUDES = ('include', 'libs/JSystem/include', 'extern/aurora/include', 'extern/aurora/include/dolphin', 'sdk/include', 'src')
RUNTIME = ('os_thread', 'os_sync', 'os_time', 'os_arena', 'bootstrap', 'aram', 'jas_critical_section', 'disc_wait')
JKERNEL = ('JKRHeap', 'JKRExpHeap', 'JKRSolidHeap', 'JKRDisposer', 'JKRThread', 'JKRFile', 'JKRFileLoader', 'JKRDvdFile',
           'JKRDvdRipper', 'JKRDvdAramRipper', 'JKRDecomp', 'JKRAram', 'JKRAramHeap', 'JKRAramBlock', 'JKRAramPiece',
           'JKRAramStream')


def between(text, first, last):
    begin = re.search(first, text)
    end = text.index(last, begin.start())
    return text[begin.start():end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler', default=os.environ.get('CXX', 'clang++'))
    parser.add_argument('--source', type=Path, default=ROOT / 'Source', help='another Source tree to test')
    args = parser.parse_args()
    source = args.source.resolve()
    runtime = source / 'platforms/3ds/runtime'
    with tempfile.TemporaryDirectory(prefix='disc-wait-') as tmp:
        work = Path(tmp)
        message = (source / 'src/d/d_error_msg.cpp').read_text()
        (work / 'error_message.inc').write_text(method(message, 'void dDvdErrorMsg_c::draw(s32 status)') + '\n' +
                                                method(message, 'bool dDvdErrorMsg_c::execute()') + '\n')
        (work / 'management.inc').write_text(
            between((source / 'src/f_pc/f_pc_manager.cpp').read_text(), r'static bool l_dvdError = false;', 'if (!dvdErrRet) {'))
        (work / 'admission.inc').write_text(
            between((source / 'src/m_Do/m_Do_dvd_thread.cpp').read_text(), r'(const )?OSTime started=OSGetTime\(\);', '#else'))
        units = [TEST, TEST.parent / 'host_primitives.cpp', TEST.parent / 'host_archive_boundaries.cpp',
                 *[runtime / (name + '.cpp') for name in RUNTIME],
                 *[source / 'libs/JSystem/src/JKernel' / (name + '.cpp') for name in JKERNEL],
                 source / 'libs/JSystem/src/JAudio2/JASAramStream.cpp', source / 'libs/JSystem/src/JSupport/JSUList.cpp',
                 source / 'libs/JSystem/src/JSupport/JSUInputStream.cpp', source / 'libs/JSystem/src/JSupport/JSUFileStream.cpp',
                 source / 'src/helpers/string.cpp', source / 'src/dusk/version.cpp']
        subprocess.run([shutil.which(args.compiler) or args.compiler, '-std=c++20', '-O1', '-g', '-pthread', '-w',
                        '-ffunction-sections', '-fdata-sections',
                        '-Wl,-dead_strip' if sys.platform == 'darwin' else '-Wl,--gc-sections',
                        *['-D' + name for name in ('TARGET_PC=1', 'DUSK_TARGET_3DS=1', 'DUSK_BUILDING_GAME=1', 'VERSION=0',
                                                   'PARTIAL_DEBUG=1', 'AVOID_UB=1', 'MTX_USE_PS=1', 'DUSK_TEST_KERNEL=1',
                                                   'DUSK_NATIVE_THREAD_RUNTIME=1')],
                        '-I' + str(work), *['-I' + str(source / path) for path in INCLUDES],
                        '-include', str(source / 'extern/aurora/include/dolphin/types.h'), '-include', str(source / 'include/global.h'),
                        *[str(unit) for unit in units if unit.is_file()], '-o', str(work / 'disc-wait')], check=True, timeout=300)
        return subprocess.run([str(work / 'disc-wait')], timeout=120).returncode


if __name__ == '__main__':
    sys.exit(main())
