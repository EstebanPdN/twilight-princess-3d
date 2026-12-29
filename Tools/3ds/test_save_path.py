#!/usr/bin/env python3
"""Every save, copy, erase, create and format of the game's own menus while the SD card fails at each of
its calls, is full, is taken out or was left damaged: no log is lost, and the player is told the truth.
See save_path_test.cpp."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from test_file_warning_animation import method
from test_memcard_permission import ROOT, controller_methods

FIXTURE = ROOT / 'Source/platforms/3ds/tests/save_path_test.cpp'
CONTROLLER = ('void mDoMemCd_Ctrl_c::restore()', 's32 mDoMemCd_Ctrl_c::LoadSync(',
              'void mDoMemCd_Ctrl_c::save(', 'void mDoMemCd_Ctrl_c::store()', 's32 mDoMemCd_Ctrl_c::SaveSync()',
              'void mDoMemCd_Ctrl_c::command_format()', 'void mDoMemCd_Ctrl_c::format()',
              's32 mDoMemCd_Ctrl_c::FormatSync()', 'void mDoMemCd_Ctrl_c::command_retry()')
# They draw, load a layout or free one. The fixture has its own of those the rest calls.
DRAWN = {
    'dMenu_save_c': ('screenSet', '_delete', '_draw', '_draw2', 'selFileWakuAnm', 'bookIconAnm', 'restartInit'),
    'dFile_select_c': ('dFile_select_c', '~dFile_select_c', 'selFileWakuAnm', 'bookIconAnm', 'selCopyFileWakuAnm',
                       'copyBookIconAnm', 'dataDelEffAnm', 'dataCopyEffAnm', 'makeRecInfo', 'setSaveDataForCopySel',
                       'screenSet', 'screenSetCopySel', 'screenSet3Menu', 'screenSetYesNo', 'screenSetDetail',
                       'setWakuAnm', '_draw'),
}


def without(source, signature):
    return source.replace(method(source, signature), '')


def screen(source, header, name, first, last, *classes):
    """The classes and every method of a menu, as the game has them, but for what only draws."""
    code = source[source.index(first):source.index(last)]
    for signature in [rf'^[\w ]*\b{name}::{drawn}\(' for drawn in DRAWN[name]] + [r'^void dDlst_\w+::draw\(\)'] * 6:
        if found := re.search(signature, code, re.M):
            code = without(code, found.group())
    return '\n'.join(method(header, 'class ' + one) + ';' for one in (*classes, name)) + '\n' + code


def generate(source, work):
    menu, select = ((source / f'src/d/d_{name}.cpp').read_text() for name in ('menu_save', 'file_select'))
    headers = [(source / f'include/d/d_{name}.h').read_text() for name in ('menu_save', 'file_select')]
    (work / 'save_menu.inc').write_text(
        screen(menu, headers[0], 'dMenu_save_c', 'static int SelStartFrameTbl[3]', 'void dDlst_MenuSaveExplain_c::draw()',
               'dMs_HIO_c'))
    (work / 'file_select.inc').write_text(
        'typedef u8 SaveDataBuf[SAVEDATA_SIZE];\n' +
        screen(select, headers[1], 'dFile_select_c', 'static s32 SelStartFrameTbl[3]',
               'dFile_select3D_c::dFile_select3D_c()', 'dFs_HIO_c'))
    layout = (source / 'src/m_Do/m_Do_MemCardRWmng.cpp').read_text()
    layout = layout[layout.index('struct data_s {'):]
    (work / 'memcard_layout.inc').write_text(
        without(layout, 'static void mDoMemCdRWm_BuildHeader(mDoMemCdRWm_HeaderData* header)'))
    controller = (source / 'src/m_Do/m_Do_MemCard.cpp').read_text()
    (work / 'memcard_methods.inc').write_text(
        controller_methods(controller, [name for name in CONTROLLER if name in controller]))
    play = (source / 'src/d/d_s_play.cpp').read_text()
    (work / 'autosave.inc').write_text('\n'.join(
        method(play, 'void dusk::native::autosave::' + name + '()') for name in ('trigger', 'enterArea')))


def every_state(program):
    """The program once for each of its starting states, several at the same time. The first failure is printed."""
    count = int(subprocess.run([str(program), 'count'], check=True, capture_output=True, text=True).stdout)
    with ThreadPoolExecutor(max(1, (os.cpu_count() or 2) // 2)) as pool:
        runs = list(pool.map(lambda number: subprocess.run([str(program), str(number)], capture_output=True, text=True, timeout=600),
                             range(count)))
    for number, run in enumerate(runs):
        print(f'{number}: {(run.stdout.splitlines() or ["no answer"])[-1]}')
    failed = next((run for run in runs if run.returncode), None)
    if failed:
        print(failed.stdout[:6000] + failed.stderr[:2000])
    return 1 if failed else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler', default=os.environ.get('CXX', 'clang++'))
    parser.add_argument('--source', type=Path, default=ROOT / 'Source', help='another Source tree to test')
    parser.add_argument('--keep', type=Path, help='leave the generated sources and the program here')
    parser.add_argument('--autosave', action='store_true', help='only the opt-in background save cases')
    parser.add_argument('--program', type=Path, help='only run this program, once for each of its starting states (card_commit_test.cpp)')
    args = parser.parse_args()
    if args.program:
        return every_state(args.program)
    source = args.source.resolve()
    with tempfile.TemporaryDirectory(prefix='save-path-') as tmp:
        work = args.keep.resolve() if args.keep else Path(tmp)
        work.mkdir(parents=True, exist_ok=True)
        generate(source, work)
        card = source / 'platforms/3ds/runtime/card.cpp'
        includes = [work, source / 'include', source / 'src', source / 'extern/aurora/include',
                    source / 'extern/aurora/include/dolphin']
        subprocess.run([shutil.which(args.compiler) or args.compiler, '-std=gnu++20', '-O2', '-g', '-w',
                        '-DTARGET_PC=1', '-DDUSK_TARGET_3DS=1', '-DVERSION=0', f'-DCARD_SOURCE="{card}"',
                        *['-I' + str(path) for path in includes], str(FIXTURE), '-o', str(work / 'save-path')],
                       check=True, timeout=300)
        autosave = subprocess.run([str(work / 'save-path'), 'autosave'], timeout=30)
        if args.autosave or autosave.returncode:
            return autosave.returncode
        return every_state(work / 'save-path')


if __name__ == '__main__':
    sys.exit(main())
