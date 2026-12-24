#!/usr/bin/env python3
"""A model without a usable native asset: a play build leaves its shapes out and goes on, a diagnostic
build and a test route stop there. An instance of a model that is here is bound without stopping the
draw queue, also when every place is taken, its binding found once for the shapes that follow each
other, and a refraction that waits keeps its image: two planted faults. The game's draw pass, engine
and asset store with real files; the SDK is a substitute."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
import native_game_packet_fixture
from native_asset_pack import compile_asset
from native_material_pack import compile_materials
from native_mesh_pack import compile_pack
from native_model_plan import compile_plan
from native_texture_pack import compile_images
from test_native_pack import fixture as meshes
from test_native_texture_pack import fixture as images

ROOT = Path(__file__).resolve().parents[2]
PLAY = ('missing', 'damaged', 'refused', 'external', 'nameless', 'unreadable', 'again', 'read', 'address', 'way', 'once', 'warp', 'table', 'many', 'direct',
        'memory', 'room', 'crowd', 'names', 'route')
DIAGNOSTIC = ('diagnostic', 'switch', 'shortage')
# What two of the cases rest on in game_draw.cpp; without it they must fail.
FAULTS = {'warp': ('            lent.add(image.texels.data(),image.texels.size());\n', '            (void)image;\n'),
          'table': ('||memoryFull()){++queueStats.notBound;', '){++queueStats.notBound;')}
# Every request to the card goes through the test.
COUNTED = '''#include <cstdio>
std::FILE* countedOpen(const char*, const char*);
namespace std { using ::countedOpen; }
#define fopen countedOpen
'''


def model(image=1, parts=3):
    """Shape 5 is two parts with an image, shape 8 one without."""
    stage = {'rgb': ['texture0', 'constant', 'primary'], 'alpha': ['texture0', 'constant', 'primary'],
             'rgb_function': 'modulate', 'alpha_function': 'modulate', 'constant_bindings': [1, 2, 3, 4]}
    part = {'mesh': 3, 'material': 23, 'uniform_slot': 0, 'sampler_mask': 1, 'samplers': [{}, {}, {}], 'pass': 'opaque'}
    uniform = {'material': 23, 'anchor': 1, 'palette': [1, 2, 3]}
    plan = {'schema': 'dusklight-native-model-plan/1', 'requirements': ['poses', 'colors'],
            'parts': [part, {**part, 'mesh': 17, 'uniform_slot': 1},
                      {**part, 'material': 29, 'uniform_slot': 2, 'sampler_mask': 0}][:parts],
            'uniforms': [uniform, uniform, {**uniform, 'material': 29}][:parts]}
    materials = [{'id': 23, 'images': [image, 0, 0], 'stages': [stage]}, {'id': 29, 'stages': [{}]}]
    source = b'J3D2bmd3' + (97).to_bytes(4, 'big') + bytes(85)
    return compile_asset(source, compile_pack(meshes()), compile_images(images()), compile_materials(materials),
                         compile_plan(plan), [5, 5, 8][:parts])


def packet_fixture(source):
    """The engine test's packets, their models asked for by source as J3DModel.cpp does."""
    native_game_packet_fixture.ROOT = source.parent
    text = native_game_packet_fixture.generate()
    call = 'SourceShape(identity,shape,data->source,parameters,nullptr,63'
    for old, new in (
            ('inline void OSReport(const char*,...){}', 'void OSReport(const char*,...);'),
            ('inline void OSPanic(const char*,int,const char* reason,...){throw std::runtime_error(reason);}',
             'void OSPanic(const char*,int,const char*,...);\n'
             'bool parameters(const void*,const dusk::pica::UniformBinding&,dusk::pica::DrawUniforms&,void*) noexcept;'),
            ('game::drawShape(identity,shape', 'game::draw' + call), ('game::queueShape(identity,shape', 'game::queue' + call)):
        if text.count(old) != 1:
            raise SystemExit('native_game_packet_fixture.py has no single "' + old + '"')
        text = text.replace(old, new)
    return text


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=ROOT / 'Source', help='another Source tree to test')
    parser.add_argument('--jobs', type=int, default=4)
    args = parser.parse_args()
    source = args.source.resolve()
    platform = source / 'platforms/3ds'
    sdk = Path(os.environ.get('DEVKITPRO', Path.home() / 'devkitpro'))
    # The test includes game_draw.cpp.
    test = ROOT / 'Source/platforms/3ds/tests/missing_model_test.cpp'
    units = [*sorted(set((platform / 'native').glob('*.cpp')) - {platform / 'native/game_draw.cpp'}), platform / 'runtime/resource_archive.cpp', test,
             *(platform / 'runtime').glob('data_file.cpp')] # The reader of data.twilight, where the tree has it.
    with tempfile.TemporaryDirectory(prefix='missing-model-') as tmp:
        work = Path(tmp)
        (work / 'packet_fixture.hpp').write_text(packet_fixture(source))
        (work / 'counted_open.hpp').write_text(COUNTED)
        engine = (platform / 'tests/native_engine_test.cpp').read_text()
        (work / 'shader_programs.inc').write_text(
            engine[engine.index('alignas(4) extern const unsigned char native_scene_shader'):engine.index('using namespace dusk::pica;')])
        flags = ['-std=c++20', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                 '-include', str(work / 'counted_open.hpp'), '-I' + str(work), '-I' + str(platform / 'tests/native_engine_stubs'),
                 '-I' + str(platform), '-I' + str(ROOT / 'Tools/3ds'), '-I' + str(sdk / 'libctru/include')]
        builds = {'play': [], 'diagnostic': ['-DDUSK_GAME_DIAGNOSTICS=1']}

        def play(program, name):
            card = work / 'cards' / program.name / name
            (card / 'sdmc:/3ds/zeldatp/native').mkdir(parents=True)
            (card / 'good.dna').write_bytes(model())
            (card / 'refused.dna').write_bytes(model(image=99))
            (card / 'small.dna').write_bytes(model(image=3, parts=1))
            if name in ('switch', 'shortage'):
                (card / 'sdmc:/3ds/zeldatp/native-missing-skip.txt').write_text('')
            return subprocess.run([str(program), name], cwd=card, timeout=60, stdout=subprocess.PIPE, text=True)

        def compile_unit(job):
            build, unit = job
            result = work / f'{build}-{unit.stem}.o'
            subprocess.run(['clang++', *flags, *builds[build], '-c', str(unit), '-o', str(result)], check=True, timeout=120)
            return result

        with ThreadPoolExecutor(args.jobs) as pool:
            objects = {build: list(pool.map(compile_unit, [(build, unit) for unit in units])) for build in builds}
        failed = []
        for build, names in (('play', PLAY), ('diagnostic', DIAGNOSTIC)):
            # Weak, linked into some of the console's diagnostic images only.
            weak = ['-Wl,-U,_duskNativeDetail', '-Wl,-U,_duskChangedBank'] if build == 'diagnostic' and sys.platform == 'darwin' else []
            subprocess.run(['clang++', '-fsanitize=address,undefined', *weak, *map(str, objects[build]), '-o', str(work / build)],
                           check=True, timeout=120)
            for name in names:
                run = play(work / build, name)
                print(run.stdout, end='')
                if run.returncode:
                    failed.append(name)
        # Another tree is only asked what the cases say of it.
        for name, (old, new) in FAULTS.items() if source == ROOT / 'Source' else ():
            text = (platform / 'native/game_draw.cpp').read_text()
            if text.count(old) != 1:
                raise SystemExit(f'FAIL no place for the fault of case {name}')
            wrong = work / f'without-{name}'
            (work / name / 'native').mkdir(parents=True)
            (work / name / 'native/game_draw.cpp').write_text(text.replace(old, new))
            subprocess.run(['clang++', '-I' + str(work / name), '-I' + str(platform / 'native'), *flags, str(test),
                            *(str(o) for o in objects['play'] if o.stem != 'play-' + test.stem), '-o', str(wrong)], check=True, timeout=120)
            if f'FAIL {name}:' in play(wrong, name).stdout:
                print('fault caught:', name)
            else:
                failed.append(f'{name} without its line')
        print(f'{"FAIL" if failed else "PASS"} models without a usable asset: {len(PLAY) + len(DIAGNOSTIC)} cases, {len(failed)} failed')
        return bool(failed)


if __name__ == '__main__':
    sys.exit(main())
