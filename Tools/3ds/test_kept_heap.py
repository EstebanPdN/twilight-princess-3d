#!/usr/bin/env python3
"""Objects made once and put back as new (dKeptHeap_c): the button prompt (I-HUD-20) and the message windows (I-HUD-22).

Runs Source/platforms/3ds/tests/kept_heap_test.cpp under ASan and UBSan with the real JKR heaps and archive code, then
with one mistake planted in a copy of d_kept_heap.cpp: each of those must fail. Last, the source of what is kept: what
makes it must not read the state of the game (that belongs to what runs at every use), and every user of the message
font that it takes is given back, because every use takes it again.
"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / 'Source'
FLAGS = ['-std=c++20', '-O1', '-g', '-w', '-fsanitize=address,undefined', '-fno-sanitize-recover=undefined', '-fno-omit-frame-pointer',
         '-ffunction-sections', '-fno-access-control', '-DTARGET_PC=1', '-DDUSK_TARGET_3DS=1', '-DDUSK_BUILDING_GAME=1', '-DVERSION=0',
         '-DPARTIAL_DEBUG=1', '-DAVOID_UB=1', '-DMTX_USE_PS=1', '-DDUSK_TEST_KERNEL=1',
         *(f'-I{SOURCE / folder}' for folder in ('include', 'libs/JSystem/include', 'extern/aurora/include', 'extern/aurora/include/dolphin', 'sdk/include', 'src')),
         '-include', str(SOURCE / 'extern/aurora/include/dolphin/types.h'), '-include', str(SOURCE / 'include/global.h')]
KEPT = SOURCE / 'src/d/d_kept_heap.cpp'
UNITS = [SOURCE / unit for unit in (
    'libs/JSystem/src/JKernel/JKRHeap.cpp', 'libs/JSystem/src/JKernel/JKRExpHeap.cpp', 'libs/JSystem/src/JKernel/JKRSolidHeap.cpp',
    'libs/JSystem/src/JKernel/JKRDisposer.cpp', 'libs/JSystem/src/JKernel/JKRArchivePub.cpp', 'libs/JSystem/src/JKernel/JKRArchivePri.cpp',
    'libs/JSystem/src/JKernel/JKRFileLoader.cpp', 'libs/JSystem/src/JKernel/JKRFileFinder.cpp', 'libs/JSystem/src/JSupport/JSUList.cpp', 'src/helpers/string.cpp',
    'platforms/3ds/tests/host_archive_boundaries.cpp', 'platforms/3ds/tests/kept_heap_test.cpp')] + [KEPT]
RENEW = 'memcpy(part.mpObjects, part.mpCopy, part.mSize);'
MISTAKES = {
    'the last word is not put back': (RENEW, 'memcpy(part.mpObjects, part.mpCopy, part.mSize - 4);'),
    'the first word is not put back': (RENEW, 'memcpy(part.mpObjects + 0x24, part.mpCopy + 0x24, part.mSize - 0x24);'),
    'another part is put back': ('const Part& part = mPart[i_part];', 'const Part& part = mPart[mPartNum - 1 - i_part];'),
    'every part is put back': (RENEW, 'for (int i = 0; i < mPartNum; i++) memcpy(mPart[i].mpObjects, mPart[i].mpCopy, mPart[i].mSize);'),
    'the archive goes on reading into this heap': ('    i_archive->mHeap = heap;\n', ''),
    'a file in use counts as read here': ('all &= holds(i_archive->getIdxResource(i));', 'i_archive->getIdxResource(i);'),
    'the layouts are read here too': (': strcmp(type, ".blo") != 0;', ': true;'),
    'a file with a short name is left out': ('length < 4 ? "" : name', 'length < 4 ? ".blo" : name'),
    'a file of somebody else is forgotten': ('if (holds(file)) {', 'if (file != NULL) {'),
    'the archive keeps the files of this heap': ('                i_archive->detachResource(file);\n', ''),
    'the rest of the heap is not given back': ('    mDoExt_adjustSolidHeap(mpHeap);\n', ''),
    'no room for the copy is not noticed': ('    if (part.mpCopy == NULL) {\n        return false;\n    }\n', ''),
    'a part without a copy counts': ('    part.mpCopy = (u8*)mpHeap->alloc(part.mSize, 0x20);\n', '    part.mpCopy = (u8*)mpHeap->alloc(part.mSize, 0x20);\n    mPartNum += part.mpCopy == NULL;\n'),
    'the reserve of the game heap is not kept': ('i_size + dusk::pica::freeReserve(game->getSize()) + 0x1000', 'i_size + 0x1000'),
    'the sum counts the objects': ('if (part < mPartNum && word == (u32*)mPart[part].mpObjects) {', 'if (word == NULL) {'),
    'the sum leaves out the objects of the first part only': ('if (part < mPartNum && word', 'if (part < 1 && word'),
    'the sum leaves out a copy': ('word = (u32*)mPart[part++].mpCopy;', 'word = (u32*)(mPart[part].mpCopy + mPart[part].mSize - 4), part++;'),
    'a changed file is not reported': ('getSum() == mSum ? "as made" : "CHANGED"', '"as made"'),
    'only the images are asked for, and the animations come too': ('strcmp(type, ".bti") == 0', 'strcmp(type, ".blo") != 0'),
    'only the images are asked for, and the archive is asked for the rest': ('''        if (isKeptFile(i_archive, i, i_imagesOnly)) {
            void* file''', '''        if (isKeptFile(i_archive, i, false)) {
            void* file'''),
    'told not to keep, it keeps': ('    if (sMode == 1) {\n        return false;\n    }\n', ''),
    'a heap is destroyed twice': ('        mpHeap = NULL;\n    }\n}\n\nJKRHeap*', '    }\n}\n\nJKRHeap*'),
}

STATE = re.compile(r'\b(?:dComIf\w+|dMeter2\w+|dMeter_\w+|dMsg(?!Scrn\w*\b)\w+|daPy_\w+|daAlink\w*|dCam\w*|dKy_\w+|fopAc\w+|mDo\w+|g_\w+|getSelect\w+)')
# What makes a kept object, in which file, and what of the game it may ask for: archives, the font (asked for again at every
# use) and the heap. The choice menu asks for an option on Japanese discs, for which dMsgScrnKeep_build() keeps nothing.
MAKERS = {
    'void dMeterButton_c::screenInitButton()': ('d_meter_button.cpp', {'dComIfGp_getMeterButtonArchive', 'mDoExt_getMesgFont', 'mDoExt_getCurrentHeap'}),
    'dMsgScrnArrow_c::dMsgScrnArrow_c()': ('d_msg_scrn_arrow.cpp', {'dComIfGp_getMsgArchive'}),
    'dMsgScrn3Select_c::dMsgScrn3Select_c()': ('d_msg_scrn_3select.cpp', {'dComIfGp_getMsgArchive', 'mDoExt_getMesgFont', 'dComIfGs_getOptRuby'}),
    'dMsgScrnLight_c::dMsgScrnLight_c(u8 i_colorType, u8 param_1)': ('d_msg_scrn_light.cpp', {'dComIfGp_getMain2DArchive'}),
    'dSelect_cursor_c::dSelect_cursor_c(u8 param_0, f32 param_1, JKRArchive* param_2)': ('d_select_cursor.cpp', {'dComIfGp_getMain2DArchive'}),
    'static J2DScreen* makeScreen(int i_part)': ('d_msg_scrn_keep.cpp', {'dComIfGp_getMsgArchive', 'dComIfGp_getMsgCommonArchive'}),
    'static void makeBuffers(int i_part, J2DScreen* i_screen)': ('d_msg_scrn_keep.cpp', set()),
}


def body_of(text, head):
    return re.search(r'^' + re.escape(head) + r' \{\n(.*?)^\}', text, re.M | re.S)[1]


def state_read(text, head, allowed):
    return sorted(set(STATE.findall(re.sub(r'//.*', '', body_of(text, head)))) - allowed)


def source_checks():
    """(name, whether it holds, what was found), and the same with a mistake planted, which must not hold."""
    for head, (name, allowed) in MAKERS.items():
        text = (SOURCE / 'src/d' / name).read_text()
        found = state_read(text, head, allowed)
        yield f'{head} reads no state of the game', not found, found
        planted = state_read(text.replace(head + ' {\n', head + ' {\n    u8 item = dComIfGs_getItem(SLOT_20, false);\n', 1), head, allowed)
        yield f'control: a read of the state in {head}', planted == ['dComIfGs_getItem'], planted
    keep = (SOURCE / 'src/d/d_msg_scrn_keep.cpp').read_text()
    menu = body_of((SOURCE / 'src/d/d_msg_scrn_3select.cpp').read_text(), 'dMsgScrn3Select_c::dMsgScrn3Select_c()')
    japanese = re.search(r'if \(dusk::version::isRegionJpn\(\)\) \{\n        if \(dComIfGs_getOptRuby\(\) == 0\)', menu)
    yield 'the option is asked for on Japanese discs only, which keep nothing', bool(japanese) and 'if (!dusk::version::isRegionJpn() && sKeep.mHeap.create(' in keep, []


def main():
    failures = 0
    with tempfile.TemporaryDirectory(prefix='dusk-kept-heap-') as name:
        folder = Path(name)

        def compile_unit(source, target):
            subprocess.run(['clang++', *FLAGS, '-c', str(source), '-o', str(target)], check=True, timeout=300)
            return target

        def run(program, objects):
            subprocess.run(['clang++', '-fsanitize=address,undefined', '-Wl,-dead_strip', *map(str, objects), '-o', str(program)], check=True, timeout=300)
            done = subprocess.run([str(program), '300'], capture_output=True, text=True, errors='replace', timeout=300)
            said = (done.stdout + done.stderr).splitlines()
            why = [line for line in said if re.match(r'round \d+:|.*(ERROR: |runtime error: )', line)]
            return done.returncode, (why or done.stdout.splitlines() or [f'exit {done.returncode}'])[0]

        with ThreadPoolExecutor(4) as pool:
            objects = dict(zip(UNITS, pool.map(lambda unit: compile_unit(unit, folder / f'{unit.stem}.o'), UNITS)))
            code, said = run(folder / 'whole', objects.values())
            failures += code != 0
            print('FAIL' if code else 'PASS', 'kept heap:', said[:300], flush=True)

            def control(numbered):
                number, (label, (old, new)) = numbered
                text = KEPT.read_text()
                if text.count(old) != 1:
                    raise RuntimeError(f'the text of a control is not in {KEPT.name} once: {old}')
                own = folder / f'control{number}'
                own.mkdir()
                broken = own / KEPT.name
                broken.write_text(text.replace(old, new).replace('"../../platforms/3ds', f'"{SOURCE}/platforms/3ds'))
                code, said = run(own / 'run', [*(o for unit, o in objects.items() if unit != KEPT), compile_unit(broken, own / 'kept.o')])
                return label, code, said

            for label, code, why in pool.map(control, enumerate(MISTAKES.items())):
                failures += code == 0
                print('FAIL' if code == 0 else 'PASS', f'control: {label} ->', why[:160], flush=True)

    for name, holds, found in source_checks():
        failures += not holds
        print('PASS' if holds else 'FAIL', name, '->' if found else '', *found)
    return failures != 0


if __name__ == '__main__':
    raise SystemExit(main())
