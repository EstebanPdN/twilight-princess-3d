#!/usr/bin/env python3
"""Every load, save, format and attach the game asks for gets an answer, wherever the game thread
interrupts the card thread. Runs the original controller methods on a simulated single core."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from test_memcard_permission import ROOT, controller_methods

FIXTURE = ROOT / 'Source/platforms/3ds/tests/memcard_request_test.cpp'
METHODS = ('void mDoMemCd_Ctrl_c::restore()', 's32 mDoMemCd_Ctrl_c::LoadSync(',
           'void mDoMemCd_Ctrl_c::save(', 'void mDoMemCd_Ctrl_c::store()', 's32 mDoMemCd_Ctrl_c::SaveSync()',
           'void mDoMemCd_Ctrl_c::command_format()', 'void mDoMemCd_Ctrl_c::format()',
           's32 mDoMemCd_Ctrl_c::FormatSync()')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler', default=os.environ.get('CXX', 'clang++'))
    parser.add_argument('--source', type=Path, default=ROOT / 'Source', help='another Source tree to test')
    args = parser.parse_args()
    source = args.source.resolve()
    with tempfile.TemporaryDirectory(prefix='memcard-requests-') as tmp:
        work = Path(tmp)
        (work / 'memcard_methods.inc').write_text(
            controller_methods((source / 'src/m_Do/m_Do_MemCard.cpp').read_text(), METHODS))
        includes = [work, source / 'include', source / 'src', source / 'extern/aurora/include',
                    source / 'extern/aurora/include/dolphin']
        subprocess.run([shutil.which(args.compiler) or args.compiler, '-std=c++20', '-O1', '-g', '-pthread',
                        '-Wno-multichar', '-DTARGET_PC=1', '-DDUSK_TARGET_3DS=1', '-DVERSION=0',
                        *['-I' + str(path) for path in includes], str(FIXTURE), '-o', str(work / 'requests')],
                       check=True, timeout=180)
        return subprocess.run([str(work / 'requests')], timeout=120).returncode


if __name__ == '__main__':
    sys.exit(main())
