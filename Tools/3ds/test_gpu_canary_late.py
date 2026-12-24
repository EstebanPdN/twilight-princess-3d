#!/usr/bin/env python3
"""Host test of the native GPU guard reading a picture's command words late.

Builds Source/platforms/3ds/tests/gpu_canary_late_test.cpp (what it compares is
written there) with the guard as the native build has it, the pinned Citro3D
1.7.1 and libctru 2.7.0 C sources and ASan/UBSan, in the diagnostic and the
play flavour. Each planted fault of the guard or its snapshot must then fail.

The SDK sources are DUSK_SDK_SOURCES or Upstream/extracted in this tree or a
folder above it.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[2]
NATIVE = ROOT / 'Source/platforms/3ds'
RUNTIME = NATIVE / 'runtime'
CITRO3D = [(name, []) for name in ('base', 'attribs', 'buffers', 'effect', 'fog', 'framebuffer', 'immediate', 'light', 'lightenv',
                                   'lightlut', 'texenv', 'texture', 'uniforms')]
CITRO3D.append(('drawElements', ['-DC3D_DrawElements=__real_C3D_DrawElements']))  # the linker's --wrap
LIBCTRU = ('gpu', 'shaderProgram', 'shbin')

# <3ds.h> without the headers whose inline ARM code a host compiler refuses.
HEADERS = {
    '3ds.h': '''#pragma once
#ifdef __cplusplus
#include <cstddef>
extern "C" {
#endif
''' + ''.join(f'#include <3ds/{name}.h>\n' for name in (
        'types', 'result', 'svc', 'os', 'synchronization', 'gfx', 'allocator/linear', 'allocator/vram', 'services/apt',
        'services/gspgpu', 'gpu/gx', 'gpu/gpu', 'gpu/shbin', 'gpu/shaderProgram')) + '''#ifdef __cplusplus
}
#endif
''',
    '3ds/synchronization.h': '''#pragma once
#include <3ds/types.h>
typedef s32 LightLock;
void LightLock_Lock(LightLock* lock);
int LightLock_TryLock(LightLock* lock);
void LightLock_Unlock(LightLock* lock);
''',
}
# c3d_context.hpp's offsets are the console's: a host pointer is wider. The
# test compares its members with Citro3D's own structure instead.
CONTEXT = (
    ('    u8 frameBuf[16];', '    alignas(C3D_FrameBuf) u8 frameBuf[sizeof(C3D_FrameBuf)];'),
    ('__asm__("__C3D_Context")', '__asm__("___C3D_Context")'),  # Mach-O
)

GUARD, SNAPSHOT = 'gpu_canary_ctru.cpp', 'c3d_snapshot.hpp'
MUTANTS = (
    ('combiner stages left out of the snapshot', SNAPSHOT,
     'for (int n = 0; n < 6; ++n) C3Di_TexEnvBind(n, &state.texEnv[n]);', ''),
    ('uniform rows not kept', SNAPSHOT, 'std::memcpy(rows, C3D_FVUnif[GPU_VERTEX_SHADER], sizeof(rows));', ''),
    ('textures kept by address', SNAPSHOT, 'C3Di_SetTex(n, &textures[n]);', 'C3Di_SetTex(n, state.tex[n]);'),
    ('constants of a bind that still waits', SNAPSHOT, 'if (state.program && !(state.flags & flagProgram))', 'if (state.program)'),
    ('scissor left out of the snapshot', SNAPSHOT, 'GPUCMD_AddIncrementalWrites(GPUREG_SCISSORTEST_MODE, state.scissor, 3);', ''),
    ('the open list is not read', GUARD, 'if(parsedOffset<offset)parse(open,parsedOffset,offset);', ''),
    ('lists of the arena before are kept', GUARD, 'spanListCount=listsRead=0;', 'listsRead=0;'),
    ('a reclaim is not noticed', GUARD, 'if(before&&reading)return;', 'if(!picture||(before&&reading))return;'),
    ('lists past the table are lost', GUARD, 'catchUp();reading=true;', 'return;'),
    ('single draws are never watched', GUARD, 'reading=gpuCanaryWatchesDraws()||', 'reading=false&&'),
    ('the stopped list starts from the state after it', GUARD,
     'shadow=spanStart.registers;uniforms=spanStart.uniforms;uniformWordsStored=spanStart.stored;programHash=spanStart.program;signatureDirty=7;\n'
     '    u32* const rows', 'signatureDirty=7;\n    u32* const rows'),
    ('kinds of the silent list count as known', GUARD, 'row[4]=seen(value,known);', 'row[4]=seen(value,listed);'),
    ("the left eye's scissor", GUARD, 'drawnScissor(0),drawnScissor(1),drawnScissor(2),viewport};',
     'drawnScissor(0),drawnScissor(2),drawnScissor(1),viewport};'),
    ("the right eye's texture", GUARD, 'osConvertVirtToPhys(texture->data)>>3:0;', 'osConvertVirtToPhys(texture->data):0;'),
)


def sdk_sources():
    named = os.environ.get('DUSK_SDK_SOURCES')
    for folder in [Path(named)] if named else [p / 'Upstream/extracted' for p in (ROOT, *ROOT.parents)]:
        if (folder / 'citro3d-1.7.1/source/internal.h').is_file() and (folder / 'libctru-2.7.0/libctru/source/gpu/gpu.c').is_file():
            return folder.resolve()
    raise SystemExit('The Citro3D 1.7.1 and libctru 2.7.0 sources are needed: Upstream/extracted, or DUSK_SDK_SOURCES')


def replaced(text, pairs, name):
    for old, new in pairs:
        assert text.count(old) == 1, f'{name}: {old.strip()!r} found {text.count(old)} times'
        text = text.replace(old, new)
    return text


def guard_copies(folder, mutant=None):
    """The guard and the headers it takes from its own folder, for the host."""
    folder.mkdir(parents=True)
    context = (RUNTIME / 'c3d_context.hpp').read_text()
    first, last = context.index('static_assert(sizeof(Effect) == 52'), context.index('// C3DiF_* (internal.h).')
    (folder / 'c3d_context.hpp').write_text(replaced(context[:first] + context[last:], CONTEXT, 'c3d_context.hpp'))
    for name in (GUARD, SNAPSHOT):
        text = (RUNTIME / name).read_text()
        if mutant and mutant[1] == name:
            text = replaced(text, [mutant[2:]], name)
        (folder / name).write_text(text)
    return folder / GUARD


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--sessions', type=int, default=60)
    parser.add_argument('--hang-record', action='append', default=[], type=Path, help='a gpu-hang-NN.bin of a console')
    args = parser.parse_args()
    sdk, out = sdk_sources(), args.output.resolve()
    records = [p.resolve() for p in args.hang_record]
    citro3d, libctru = sdk / 'citro3d-1.7.1', sdk / 'libctru-2.7.0/libctru'
    (out / 'include/3ds').mkdir(parents=True, exist_ok=False)
    for name, text in HEADERS.items():
        (out / 'include' / name).write_text(text)
    test, layout = NATIVE / 'tests/gpu_canary_late_test.cpp', NATIVE / 'tests/gpu_canary_late_sdk.c'
    inputs = [test, layout, NATIVE / 'tests/gpu_canary_reference.hpp', *(RUNTIME / n for n in (GUARD, SNAPSHOT, 'c3d_context.hpp', 'gpu_canary.hpp', 'release.hpp', 'release.cpp')),
              *(citro3d / 'source' / (n + '.c') for n, _ in CITRO3D), *(libctru / 'source/gpu' / (n + '.c') for n in LIBCTRU), Path(__file__).resolve()]

    def hashes():
        return {str(p.relative_to(ROOT) if p.is_relative_to(ROOT) else p.relative_to(sdk)): hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs}
    receipt = {'schema': 1, 'status': 'running', 'input_sha256': hashes(),
               'limits': ['Real Citro3D and libctru command writers; the GX queue, GSP and the SD card are stand-ins',
                          'Random state changes through the setters the renderer uses; recorded pictures only with --hang-record',
                          'No PICA: the words are compared, not what they draw']}
    includes = ['-I' + str(p) for p in (out / 'include', citro3d / 'include', libctru / 'include')]

    def call(command, cwd=None):
        result = subprocess.run(list(map(str, command)), cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=600,
                                env={**os.environ, 'ASAN_OPTIONS': 'halt_on_error=1', 'UBSAN_OPTIONS': 'halt_on_error=1'})
        return result.returncode, result.stdout

    def compiled(command):
        code, text = call(command)
        assert not code, text[-4000:]

    def flavour(name, flags, mutant=None):
        """Builds the test with one copy of the guard and runs it."""
        folder = out / name
        guard = guard_copies(folder / 'guard', mutant)
        compiled(['clang++', '-std=c++20', '-O1', '-fshort-enums', '-Wall', '-Wextra', '-D__3DS__=1', '-DDUSK_TARGET_3DS=1',
                  '-DDUSK_PICA_GAME_DRAW=1', *flags, f'-DDUSK_GUARD_SOURCE="{guard}"', includes[0], '-I' + str(RUNTIME), '-I' + str(NATIVE),
                  *includes[1:], test, RUNTIME / 'release.cpp', *objects, '-o', folder / 'probe'])
        (folder / 'work').mkdir()
        code, text = call([folder / 'probe', args.sessions, *records], folder / 'work')
        (folder / 'output.txt').write_text(text)
        return code, text

    objects = []
    try:
        c = ['clang', '-std=gnu11', '-O1', '-w', '-fshort-enums', '-D__3DS__=1', *includes]
        for name, flags in CITRO3D:
            objects.append(out / f'citro3d-{name}.o')
            compiled([*c, *flags, '-c', citro3d / 'source' / (name + '.c'), '-o', objects[-1]])
        for name in LIBCTRU:
            objects.append(out / f'ctru-{name}.o')
            compiled([*c, '-c', libctru / 'source/gpu' / (name + '.c'), '-o', objects[-1]])
        objects.append(out / 'layout.o')
        compiled([*c, '-I' + str(citro3d / 'source'), '-c', layout, '-o', objects[-1]])
        sanitized = ['-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-Werror']
        receipt['flavours'] = {}
        for name, flags in (('diagnostic', ['-DDUSK_GAME_DIAGNOSTICS=1']), ('play', [])):
            code, text = flavour(name, [*sanitized, *flags])
            receipt['flavours'][name] = {'returncode': code, 'output': text}
            print(f'{name}: {text}', end='', flush=True)
            assert not code, f'the {name} flavour failed'
        with ThreadPoolExecutor(4) as pool:
            results = list(pool.map(lambda n: flavour(f'mutant-{n + 1}', ['-DDUSK_GAME_DIAGNOSTICS=1'], MUTANTS[n]), range(len(MUTANTS))))
        receipt['mutants'] = []
        for mutant, (code, text) in zip(MUTANTS, results):
            caught = code == 1 and 'FAIL' in text
            receipt['mutants'].append({'fault': mutant[0], 'caught': caught, 'output': text[-600:]})
            print(f'mutant "{mutant[0]}" {"caught" if caught else "NOT CAUGHT"}: {next(iter(text.splitlines()), "")[:150]}')
        assert all(m['caught'] for m in receipt['mutants']), 'a planted fault was not caught'
        assert hashes() == receipt['input_sha256'], 'an input changed during the test'
        receipt['status'] = 'pass'
    except (AssertionError, OSError, subprocess.SubprocessError) as error:
        receipt.update(status='fail', error=str(error))
        print(error)
    (out / 'results.json').write_text(json.dumps(receipt, indent=2) + '\n')
    print('status:', receipt['status'])
    return int(receipt['status'] != 'pass')


if __name__ == '__main__':
    raise SystemExit(main())
