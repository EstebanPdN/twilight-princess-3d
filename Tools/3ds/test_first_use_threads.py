#!/usr/bin/env python3
"""New 2D looks and images made while the other thread draws (Renderer::admitMaterial, admitTexture).

Runs Source/platforms/3ds/tests/first_use_threads_test.cpp under ThreadSanitizer: the game's flat draws through the
real queue, renderer and caches, with the drawing thread at work. Then with one rule broken in a copy: each of
those must fail. The cases one thread can show are in tests/native_first_use_cases.hpp.
"""
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
PLATFORM = ROOT / 'Source/platforms/3ds'
UNITS = ['native/' + name for name in (
    'contracts', 'renderer', 'quad_batch', 'pack', 'texture_pack', 'material_pack', 'model', 'model_plan', 'scene', 'pose', 'game_draw', 'foliage',
    'sky', 'game_source', 'asset_pack', 'game_assets', 'model_loader', 'camera', 'image_cache', 'source_material', 'flat_programs', 'look_bank',
    'image_bank', 'image_pack')] + ['runtime/resource_archive', 'runtime/data_file', 'runtime/native_queue', 'tests/first_use_threads_test']
MADE = 's.live=true;stats.textureBytes+=size;\n    return {token'
CONTROLS = {
    'a record goes out before what it names': ('runtime/native_queue', 'head.store(head_,std::memory_order_release);\n    if(mode_',
                                               'head.store(head_,std::memory_order_relaxed);\n    if(mode_'),
    'a new image writes the drawing side\'s error': ('native/renderer', MADE, MADE.replace('\n', 'failure=Error::none;\n')),
    'memory given back is free at once': ('native/renderer', 'bool Renderer::release(TextureHandle h){return retire(textures,h.value);}',
                                          'bool Renderer::release(TextureHandle h){const bool done=retire(textures,h.value);collect();return done;}'),
    'changed bytes do not wait': ('native/image_cache', '        wait(beforeRenderer);\n        retire(*known);', '        retire(*known);'),
    'a look this picture asked for gives its slot at once': ('native/source_material',
                                                             'const auto wait=[&]{if(beforeRenderer){beforeRenderer();', 'const auto wait=[&]{if(beforeRenderer){'),
}


def main():
    flags = ['clang++', '-std=c++20', '-O1', '-g', '-w', '-fsanitize=thread', '-DDUSK_TEST_THREADS=1', '-I', str(PLATFORM / 'tests/native_engine_stubs'),
             '-I', str(PLATFORM), '-I', str(PLATFORM / 'native'), '-I', str(PLATFORM / 'runtime'),
             '-I', str(Path(os.environ.get('DEVKITPRO', Path.home() / 'devkitpro')) / 'libctru/include')]
    failures = 0
    with tempfile.TemporaryDirectory(prefix='dusk-first-') as folder:
        def compile_unit(source, target):
            subprocess.run([*flags, '-c', str(source), '-o', str(target)], check=True, timeout=300)
            return target

        def run(name, objects):
            program = Path(folder) / name
            subprocess.run(['clang++', '-g', '-fsanitize=thread', *map(str, objects), '-o', str(program)], check=True, timeout=300)
            said = ''
            for seed in ('1', '2', '3'):
                done = subprocess.run([str(program), seed, '200'], capture_output=True, text=True, timeout=300, env={**os.environ, 'TSAN_OPTIONS': 'halt_on_error=1'})
                said = done.stdout + done.stderr
                if done.returncode:
                    return done.returncode, said
            return 0, said

        with ThreadPoolExecutor(4) as pool:
            objects = dict(zip(UNITS, pool.map(lambda unit: compile_unit(PLATFORM / f'{unit}.cpp', Path(folder) / (Path(unit).name + '.o')), UNITS)))
        code, said = run('whole', objects.values())
        failures += code != 0
        print('FAIL' if code else 'PASS', 'first uses beside the drawing thread:', said.strip()[:3000], flush=True)
        for number, (name, (unit, old, new)) in enumerate(CONTROLS.items()):
            text = (PLATFORM / f'{unit}.cpp').read_text()
            assert text.count(old) == 1, name
            broken = Path(folder) / f'broken{number}.cpp'
            broken.write_text(text.replace(old, new))
            code, said = run(f'broken{number}', [*(target for other, target in objects.items() if other != unit), compile_unit(broken, broken.with_suffix('.o'))])
            failures += code == 0
            why = next((line.strip() for line in said.splitlines() if line.startswith(('FAIL', 'SUMMARY')) or 'Assertion' in line), '')
            print('PASS' if code else 'FAIL', 'control:', name, '->', why[:200], flush=True)
    return failures != 0


if __name__ == '__main__':
    raise SystemExit(main())
