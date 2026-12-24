#!/usr/bin/env python3
"""A picture pane's draw is sent again while everything it read is the same (j2dnative::repeatPicture, I-HUD-19).

Runs Source/platforms/3ds/tests/kept_panes_test.cpp under ASan and UBSan with the real J2DPictureEx, J2DNative, material,
texture and palette code: every bit of what a draw reads turned over by itself, then whole pictures of more panes than
places. Then with one mistake planted in a copy: each of those must fail. Where something is left out of the compare,
the console's check (hudkeepverify, way 2) must find it too. Last, a build that gets no memory draws everything anew.
"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / 'Source'
JSYSTEM = SOURCE / 'libs/JSystem'
AURORA = SOURCE / 'extern/aurora'
BASE = ['-O1', '-g', '-w', '-fsanitize=address,undefined', '-fno-sanitize-recover=undefined', '-fno-omit-frame-pointer', '-ffunction-sections',
        '-fno-strict-aliasing', '-ffp-contract=off', '-DTARGET_PC=1', '-DDUSK_TARGET_3DS=1', '-DMTX_USE_PS=1', '-DDUSK_PICA_GAME_DRAW=1']
GAME = ['-std=c++20', '-fno-access-control', '-DDUSK_BUILDING_GAME=1', '-DVERSION=0', '-DPARTIAL_DEBUG=1', '-DAVOID_UB=1', '-DDUSK_TEST_KERNEL=1',
        *(f'-I{SOURCE / folder}' for folder in ('extern/aurora/include', 'include', 'libs/JSystem/include', 'extern/aurora/include/dolphin', 'sdk/include', 'src')),
        '-include', str(AURORA / 'include/dolphin/types.h'), '-include', str(SOURCE / 'include/global.h')]
C = ['-std=c11', f'-I{AURORA / "include"}', f'-I{AURORA / "include/dolphin"}', f'-I{SOURCE / "sdk/include"}']
TEST = SOURCE / 'platforms/3ds/tests/kept_panes_test.cpp'
UNITS = [JSYSTEM / f'src/{unit}.cpp' for unit in (
    'J2DGraph/J2DNative', 'J2DGraph/J2DPictureEx', 'J2DGraph/J2DPicture', 'J2DGraph/J2DPane', 'J2DGraph/J2DMaterial', 'J2DGraph/J2DMatBlock', 'J2DGraph/J2DTevs',
    'JUtility/JUTTexture', 'JUtility/JUTPalette', 'JSupport/JSUList', 'JSupport/JSUInputStream', 'JSupport/JSUMemoryStream')] + [AURORA / 'lib/dolphin/mtx/mtx.c', TEST]
DRAWS = 'src/J2DGraph/J2DNative.cpp'
PANE = 'src/J2DGraph/J2DPictureEx.cpp'
HEADER = 'include/JSystem/J2DGraph/J2DNative.h'
READERS = ['J2DNative', 'J2DPictureEx', 'kept_panes_test']  # units that compare: KeptReads is in the header
MEMORY = 'static_cast<KeptPicture*>(std::aligned_alloc(alignof(KeptPicture), keptPlaces * sizeof(KeptPicture)))'
LEFT_OUT = {
    'the colour alpha': (PANE, 'mColorAlpha | u32(mIsInfluencedAlpha) << 8', 'u32(mIsInfluencedAlpha) << 8'),
    'whether the alpha above counts': (PANE, 'mColorAlpha | u32(mIsInfluencedAlpha) << 8', 'mColorAlpha'),
    'the corner colours': (PANE, 'reads(mCornerColor, 4) && ', ''),
    'the global matrix': (PANE, 'reads(mGlobalMtx, 12) && ', ''),
    'the box': (PANE, 'reads(&mBounds, 4) &&', ''),
    'the texture coordinates': (PANE, 'reads(field_0x10a, 4) && ', ''),
    'the matrix of the context': (PANE, ' && reads(context, 12)', ''),
    'the scissor': (DRAWS, ' || port.flat.scissor != kept.flat.scissor ||', ' ||'),
    'the camera': (DRAWS, 'std::memcmp(&port.flat.viewProjection, &kept.flat.viewProjection, sizeof(kept.flat.viewProjection)) != 0 ||', ''),
    'a port set since the last draw': (DRAWS, 'if (!preparePort() || port.flat.scissor', 'if (port.flat.scissor'),
    'the first words of the material': (DRAWS, 'reinterpret_cast<const u8*>(&material.mIndex)', 'reinterpret_cast<const u8*>(&material.mColorBlock)'),
    'the pixel operations': (DRAWS, '- first) / 4)', '- first) / 4 - 4)'),
    'the TEV block': (DRAWS, '!reads(tev, bytes / 4)', 'false'),
    'the end of a block of one stage': (DRAWS, '? sizeof(J2DTevBlock1)', '? sizeof(J2DTevBlock1) / 2'),
    'the end of a block of two stages': (DRAWS, '? sizeof(J2DTevBlock2)', '? sizeof(J2DTevBlock2) / 2'),
    'the end of a block of four stages': (DRAWS, '? sizeof(J2DTevBlock4)', '? sizeof(J2DTevBlock4) / 2'),
    'the texture matrices': (DRAWS, '!reads(matrix, 12)', 'false'),
    'the last row of a texture matrix': (DRAWS, '!reads(matrix, 12)', '!reads(matrix, 8)'),
    'the image': (DRAWS, 'view.texture.value != kept.flat.textures[u].value || ', ''),
    'the sampler': (DRAWS, ' || sampler != kept.flat.samplers[u]', ''),
    'the first word of every block': (HEADER, 'for (u32 i = 0; i < words; i++)', 'for (u32 i = 1; i < words; i++)'),
    'the last word of every block': (HEADER, 'for (u32 i = 0; i < words; i++)', 'for (u32 i = 0; i + 1 < words; i++)'),
}
RULES = {
    'a kept draw does not ask for its look': (DRAWS, '!pica::askLook(kept.look)', 'false'),
    'the look of a kept draw is not noted': (DRAWS, 'kept.look = pica::lastLook();', ''),
    'the maps of a kept draw are not noted': (DRAWS, 'kept.maps = compiled.maps;', ''),
    'a kept draw leaves no culling': (DRAWS, 'inheritedCull = material.getColorBlock()->nativeCullMode();', ''),
    'a kept draw leaves no position': (DRAWS, 'MTXConcat(context, pane.mGlobalMtx, loaded);', ''),
    'a kept draw goes into an open run': (DRAWS, 'if (run.open || !material.isVisible())', 'if (!material.isVisible())'),
    'a copy of the picture is kept': (DRAWS, 'making = NULL;  // the copy', ';  // the copy'),
    'a pane moved by an image is kept': (DRAWS, 'if (making != NULL && program.warpCount == 0)', 'if (making != NULL)'),
    'a draw that was not made anew stays valid': (DRAWS, '    if (making != NULL) {\n        making->units = notKept;\n    }\n', ''),
    'a small position is not settled': (DRAWS, 'x = pica::game::settleFlat(x);', ''),
    'a small coordinate is not settled': (DRAWS, 'uv = {pica::game::settleFlat(uv[0]), pica::game::settleFlat(uv[1])};', ''),
    'a pane more takes the place of one still drawn': (DRAWS, 'u32 longest = 1,', 'u32 longest = 0,'),
    'a place does not say when it was drawn': (DRAWS, '        keptUse[place].picture = picture;\n', ''),
    'the places of panes no longer drawn stay taken': (DRAWS, 'if (unused > longest)', 'if (unused == ~0u && found == keptPlaces)'),
}


def main():
    failures = 0
    with tempfile.TemporaryDirectory(prefix='dusk-kept-') as name:
        folder = Path(name)

        def compile_unit(source, target, overlay=None):
            compiler, extra = ('clang', C) if source.suffix == '.c' else ('clang++', GAME)
            subprocess.run([compiler, *BASE, *([f'-I{overlay}'] if overlay else []), *extra, '-c', str(source), '-o', str(target)], check=True, timeout=300)
            return target

        def run(program, objects, *arguments):
            subprocess.run(['clang++', '-fsanitize=address,undefined', '-Wl,-dead_strip', *map(str, objects), '-o', str(program)], check=True, timeout=300)
            done = subprocess.run([str(program), '60', *arguments], capture_output=True, text=True, timeout=300)
            return done.returncode, done.stdout + done.stderr

        with ThreadPoolExecutor(4) as pool:
            objects = dict(zip((unit.stem for unit in UNITS), pool.map(lambda unit: compile_unit(unit, folder / f'{unit.stem}.o'), UNITS)))
            code, said = run(folder / 'whole', objects.values())
            failures += code != 0
            print('FAIL' if code else 'PASS', 'kept panes:', said.strip()[:3000], flush=True)

            def changed(number, file, old, new, *arguments):
                """The test with one text changed in a copy: its exit code, wrong draws and wrong checks, and what it said."""
                text = (JSYSTEM / file).read_text()
                if text.count(old) != 1:
                    raise RuntimeError(f'the text of a control is not in {file} once: {old}')
                own = folder / f'control{number}'
                broken = own / ('JSystem/J2DGraph/J2DNative.h' if file == HEADER else Path(file).name)
                broken.parent.mkdir(parents=True)
                broken.write_text(re.sub(r'"(?:\.\./){4,5}platforms/3ds', f'"{SOURCE}/platforms/3ds', text.replace(old, new)))
                mine = dict(objects)
                for unit in UNITS if file == HEADER else [broken]:
                    if file != HEADER or unit.stem in READERS:
                        mine[unit.stem] = compile_unit(unit, own / f'{unit.stem}.o', own)
                code, said = run(own / 'run', mine.values(), *arguments)
                counts = re.search(r'(\d+) wrong draws, (\d+) wrong checks', said)
                return code, *(map(int, counts.groups()) if counts else (0, 0)), said

            def control(numbered):
                number, (label, (file, old, new)) = numbered
                return label, *changed(number, file, old, new)

            for label, code, draws, checks, said in pool.map(control, enumerate((LEFT_OUT | RULES).items())):
                stopped = next((line.strip() for line in said.splitlines() if 'ERROR: ' in line or 'runtime error: ' in line), '')
                caught = code != 0 and (label not in LEFT_OUT or bool(draws and checks) or stopped != '')
                failures += not caught
                why = stopped or said.strip().splitlines()[-1]
                print('PASS' if caught else 'FAIL', 'control:', 'not compared: ' + label if label in LEFT_OUT else label, '->', why[:200], flush=True)
            code, _, _, said = changed('memory', DRAWS, MEMORY, 'NULL', 'no-places')
            failures += code != 0
            print('FAIL' if code else 'PASS', 'no memory for the places: every pane is drawn anew ->', said.strip().splitlines()[-1][:200], flush=True)
    return failures != 0


if __name__ == '__main__':
    raise SystemExit(main())
