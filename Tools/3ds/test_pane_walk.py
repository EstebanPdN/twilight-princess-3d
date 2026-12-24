#!/usr/bin/env python3
"""The native draw of a pane tree places only what moved (J2DPane::walk, I-HUD-18).

Runs Source/platforms/3ds/tests/pane_walk_test.cpp under ASan and UBSan with the real J2DPane.cpp: random trees drawn
the shipped way and with the walk that places every pane at every draw, and CPaneMgr's corner of a pane over the screen
against the original's recursion. Then with one rule broken in a copy: each of those must fail. Last, no other source
may write a pane's place without a mark.
"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / 'Source'
JSYSTEM = SOURCE / 'libs/JSystem'
HEADER = 'include/JSystem/J2DGraph/J2DPane.h'
UNIT = 'src/J2DGraph/J2DPane.cpp'
MANAGER = '../../src/d/d_pane_class.cpp'
BASE = ['-O1', '-g', '-w', '-fsanitize=address,undefined', '-fno-sanitize-recover=undefined', '-fno-omit-frame-pointer', '-ffunction-sections',
        '-fno-strict-aliasing', '-ffp-contract=off', '-DTARGET_PC=1', '-DDUSK_TARGET_3DS=1', '-DMTX_USE_PS=1', '-DDUSK_PICA_GAME_DRAW=1']
AURORA = SOURCE / 'extern/aurora'
GAME = ['-std=c++20', '-DDUSK_BUILDING_GAME=1', '-DVERSION=0', '-DPARTIAL_DEBUG=1', '-DAVOID_UB=1', '-DDUSK_TEST_KERNEL=1',
        *(f'-I{SOURCE / folder}' for folder in ('extern/aurora/include', 'include', 'libs/JSystem/include', 'extern/aurora/include/dolphin', 'sdk/include', 'src')),
        '-include', str(AURORA / 'include/dolphin/types.h'), '-include', str(SOURCE / 'include/global.h')]
CONTROLS = {
    'a mark does not go up the tree': (UNIT, 'pane->mPlaceMarks |= markBelow;\n    }', '}'),
    'the way up ends one pane early': (UNIT, 'if ((pane->mPlaceMarks & markBelow) != 0) {', 'if ((mPlaceMarks & markBelow) != 0 || (pane->mPlaceMarks & markBelow) != 0) {'),
    'a pane hung elsewhere has no mark (appendChild)': (UNIT, 'appendChild(&p_child->mPaneTree);\n    p_child->notePlace(markPlace);',
                                                        'appendChild(&p_child->mPaneTree);'),
    'a pane hung elsewhere has no mark (insertChild)': (UNIT, ': NULL, &p_child->mPaneTree);\n    p_child->notePlace(markPlace);',
                                                        ': NULL, &p_child->mPaneTree);'),
    'makeMatrix leaves no mark': (UNIT, 'buildMatrix(param_0, param_1, param_2, param_3);\n    notePlace(markPlace);', 'buildMatrix(param_0, param_1, param_2, param_3);'),
    'the panes below are not told that a pane moved': (UNIT, 'moved = placeAgain(parent, x, y, state.graf) ||', 'placeAgain(parent, x, y, state.graf), moved ='),
    'a pane drawn alone trusts the last draw': (UNIT, 'walk(state, x, y, param_4, true);', 'walk(state, x, y, param_4, false);'),
    'a moved corner is not noticed': (UNIT, 'std::memcmp(&corner, &mGlobalBounds.i, sizeof(corner)) != 0 ||', ''),
    'a moved matrix is not noticed': (UNIT, ' ||\n           std::memcmp(matrix, mGlobalMtx, sizeof(matrix)) != 0;', ';'),
    'marks below a hidden pane are not looked for': (UNIT, 'moved || child->mPlaceMarks != 0 ||', 'moved ||'),
    'a mark is never taken away': (UNIT, 'const u32 marks = mPlaceMarks;\n    mPlaceMarks = 0;', 'const u32 marks = mPlaceMarks;'),
    'a colour alpha is not taken from the pane above': (UNIT, '? (mAlpha * parent->mColorAlpha) / 255 : mAlpha;\n    }\n    if (shown &&', '? mAlpha : mAlpha;\n    }\n    if (shown &&'),
    'settling a matrix leaves a mark': (HEADER, 'buildMatrix(mTranslateX, mTranslateY, -mBounds.i.x, -mBounds.i.y);', 'makeMatrix(mTranslateX, mTranslateY);'),
    'calcMtx leaves no mark': (HEADER, 'mMtxStale = true;\n            notePlace(markPlace);', 'mMtxStale = true;'),
    'setMtx leaves no mark': (HEADER, 'MTXCopy(m, mPositionMtx);\n        notePlace(markPlace);', 'MTXCopy(m, mPositionMtx);'),
    'a global matrix written outside is not told to the panes below': (HEADER, 'notePlace(markPlace | markRest);\n        return mGlobalMtx;', 'notePlace(markPlace);\n        return mGlobalMtx;'),
    'a corner leaves out where the pane above is': (MANAGER, '        bounds.addPos(corner);\n', ''),
    'a corner leaves out the matrix above': (MANAGER, 'MTXConcat(m, *p_pane->getMtx(), o_mtx);', 'MTXCopy(*p_pane->getMtx(), o_mtx);'),
    'a corner trusts the matrix the last draw left in the root': (MANAGER, '        p_pane->calcMtx();\n', ''),
}
FIELDS = 'Bounds|GlobalBounds|TranslateX|TranslateY|ScaleX|ScaleY|RotateX|RotateY|RotateZ|RotateOffsetX|RotateOffsetY|RotAxis|PlaceMarks|MtxStale'
WRITES = re.compile(rf'\bm(?:{FIELDS})\b(?:\.[if]\.[xy])?\s*[-+*/|&]?=(?!=)|\bm(?:PositionMtx|GlobalMtx)(?:\[\w\]\[\w\]\s*[-+*/]?=(?!=)|\);)')
# Members of the same names in other classes: actors, key frames, J2DPrint and the contexts.
OTHERS = re.compile(r'(?:_this|\]|info2D|[pP]\w*Info)(?:->|\.)m(?:ScaleX|ScaleY)\b')
OTHER_FILES = {'J2DGrafContext.cpp', 'J2DOrthoGraph.cpp', 'J2DPrint.cpp', 'J2DPane.cpp', 'J2DPane.h'}


def unmarked_writes():
    """Lines outside J2DPane that write a pane's place and are not followed by notePlace."""
    found = []
    # src: through a pointer or reference; J2DGraph: also a subclass writing its own.
    for folder, through in ((SOURCE / 'src', True), (SOURCE / 'platforms/3ds/runtime', True), (JSYSTEM / 'src/J2DGraph', False), (JSYSTEM / 'include/JSystem/J2DGraph', False)):
        for path in sorted(folder.rglob('*')):
            if path.suffix not in ('.cpp', '.h', '.hpp', '.inc') or path.name in OTHER_FILES:
                continue
            lines = path.read_text(errors='replace').splitlines()
            for number, line in enumerate(lines):
                write = WRITES.search(line)
                if not write or OTHERS.search(line) or (through and not re.search(r'(?:->|\.)' + re.escape(write.group(0)), line)):
                    continue
                if 'GXLoadPosMtxImm' in line or 'setPosition' in line or 'position(' in line:
                    continue  # reads it
                if number + 1 == len(lines) or 'notePlace(markPlace | markRest);' not in lines[number + 1]:
                    found.append(f'{path.relative_to(ROOT)}:{number + 1}: {line.strip()}')
    return found


def main():
    failures = 0
    with tempfile.TemporaryDirectory(prefix='dusk-panes-') as name:
        folder = Path(name)

        def compile_unit(source, target, overlay=None, extra=GAME):
            compiler = 'clang' if Path(source).suffix == '.c' else 'clang++'
            subprocess.run([compiler, *BASE, *([f'-I{overlay}'] if overlay else []), *extra, '-c', str(source), '-o', str(target)], check=True, timeout=300)
            return target

        def run(program, objects):
            subprocess.run(['clang++', '-fsanitize=address,undefined', '-Wl,-dead_strip', *map(str, objects), '-o', str(program)], check=True, timeout=300)
            done = subprocess.run([str(program), '400'], capture_output=True, text=True, timeout=300)
            return done.returncode, done.stdout + done.stderr

        test = SOURCE / 'platforms/3ds/tests/pane_walk_test.cpp'
        c = ['-std=c11', f'-I{AURORA / "include"}', f'-I{AURORA / "include/dolphin"}', f'-I{SOURCE / "sdk/include"}']
        with ThreadPoolExecutor(4) as pool:
            jobs = {'pane': (JSYSTEM / UNIT, GAME), 'manager': (JSYSTEM / MANAGER, GAME), 'test': (test, GAME), 'graf': (JSYSTEM / 'src/J2DGraph/J2DGrafContext.cpp', GAME),
                    'ortho': (JSYSTEM / 'src/J2DGraph/J2DOrthoGraph.cpp', GAME), 'list': (JSYSTEM / 'src/JSupport/JSUList.cpp', GAME),
                    'mtx': (AURORA / 'lib/dolphin/mtx/mtx.c', c)}
            objects = dict(zip(jobs, pool.map(lambda job: compile_unit(jobs[job][0], folder / f'{job}.o', extra=jobs[job][1]), jobs)))
            code, said = run(folder / 'whole', objects.values())
            failures += code != 0
            print('FAIL' if code else 'PASS', 'pane walk:', said.strip()[:3000], flush=True)

            def control(numbered):
                number, (label, (file, old, new)) = numbered
                text = (JSYSTEM / file).read_text()
                if text.count(old) != 1:
                    return label, 0, f'the text of this control is not in {file} once: update it'
                own = folder / f'control{number}'
                broken = own / ('JSystem/J2DGraph/J2DPane.h' if file == HEADER else Path(file).name)
                broken.parent.mkdir(parents=True)
                broken.write_text(text.replace(old, new).replace('"../../../../platforms/3ds', f'"{SOURCE}/platforms/3ds'))
                mine = dict(objects)
                if file == HEADER:
                    for unit, source in ('pane', JSYSTEM / UNIT), ('manager', JSYSTEM / MANAGER), ('test', test):
                        mine[unit] = compile_unit(source, own / f'{unit}.o', own)
                else:
                    mine['pane' if file == UNIT else 'manager'] = compile_unit(broken, own / 'broken.o')
                return label, *run(own / 'run', mine.values())

            for label, code, said in pool.map(control, enumerate(CONTROLS.items())):
                failures += code == 0
                why = next((line.strip() for line in said.splitlines() if line.startswith('FAIL') or 'ERROR' in line), said.strip())
                print('PASS' if code else 'FAIL', 'control:', label, '->', why[:200], flush=True)
    writes = unmarked_writes()
    failures += len(writes)
    print('FAIL' if writes else 'PASS', 'every other write of a pane\'s place leaves a mark', *writes, sep='\n  ' if writes else ' ', flush=True)
    return failures != 0


if __name__ == '__main__':
    raise SystemExit(main())
