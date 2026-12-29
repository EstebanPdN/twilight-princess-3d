#!/usr/bin/env python3
"""Run every test of the port that a computer can run, several at a time.

    python3 Tools/3ds/run_host_tests.py                  everything
    python3 Tools/3ds/run_host_tests.py --list           what there is, and what each skipped test needs
    python3 Tools/3ds/run_host_tests.py --only shadow    the tests with that word in their name
    python3 Tools/3ds/run_host_tests.py --exact NAME     the tests with these names
    python3 Tools/3ds/run_host_tests.py --part 1/4       the first of four equal shares

Two kinds of test are run:

- a fixture: a C++ program of `Source/platforms/3ds/tests` compiled with the source it
  checks (FIXTURES);
- a script: every `Tools/3ds/test_*.py`, which prepares and runs its own programs.

It needs `clang++` and Python 3.14. With devkitPro installed (`DEVKITPRO`), the tests that
compile for the ARM or read the SDK's headers run as well. No game data is used. A test
that needs something else is skipped, and says what (NEEDS). The log of each test stays in
`Diagnostics/host-tests`, which Git ignores.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time

TOOLS = Path(__file__).resolve().parent
ROOT = TOOLS.parents[1]
SOURCE = ROOT / 'Source'
PORT = SOURCE / 'platforms/3ds'

PLAIN = ['-std=c++20', '-O2', '-Wall', '-Wextra', '-I', PORT / 'runtime', '-I', PORT / 'native']
CHECKED = ['-std=c++20', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']
ENGINE = ['-std=gnu++20', '-O2', '-w', '-DTARGET_PC=1', '-DDUSK_TARGET_3DS=1', '-DVERSION=0', '-DAVOID_UB=1', '-DMTX_USE_PS=1',
          *(x for d in ('include', 'libs/JSystem/include', 'extern/aurora/include', 'extern/aurora/include/dolphin', 'sdk/include', 'src')
            for x in ('-I', SOURCE / d)),
          '-include', SOURCE / 'extern/aurora/include/dolphin/types.h', '-include', SOURCE / 'include/global.h']
PLAYER = ['-D__3DS__=1', '-DDUSK_PICA_GAME_DRAW=1']
DIAGNOSTICS = ['-DDUSK_GAME_DIAGNOSTICS=1']
LOWER_SCREEN = ['runtime/lower_canvas.cpp', 'runtime/companion_view.cpp', 'runtime/companion_collect.cpp', 'runtime/companion_map.cpp']
TELEMETRY = ['runtime/frame_telemetry.cpp', 'runtime/tour_cadence.cpp']

# Fixtures that are one file: `tests/NAME_test.cpp` and the headers it includes.
SINGLE = '''
    actor_fog actor_lights bloom_gain bloom_wide camera_buffer camera_lens camera_timeline chain_draw companion_panel
    companion_switch_watch depth_of_field distance_detail entrance_models entry_window eye_boxes face_light face_source
    frame_view heap_layout layout_lookup light_history logic_pace logic_pace_property logic_trial map_base map_span
    minimap_visibility model_profile movie_clock npc_event_slot orientation_bounds packed_dump_writer paint_peak prefetch
    queued_normals ram_cuts save_repair shape_bounds spatial_visibility strip_draw sustained_view temporal_visibility
    texture_half_policy title_probe title_prompt top_swaps tour_visual_capture vertex_order vertex_store vertex_visibility vertex_weld
'''.split()

# The others: name, the test file, more sources, flags, arguments. 'LOG' stands for a source
# with the console's log functions, 'TMP' for a fresh folder.
FIXTURES = [(name, name, [], PLAIN, []) for name in SINGLE] + [
    ('achievements', 'achievements', ['runtime/dump_io.cpp'], CHECKED, ['TMP']),
    ('benchmark_capture', 'benchmark_capture', ['LOG', *TELEMETRY], PLAIN, []),
    ('billboards', 'billboards', ['native/contracts.cpp'], PLAIN, []),
    ('case_memory', 'case_memory', [], PLAIN + DIAGNOSTICS, []),
    ('companion_brightness', 'companion_brightness', ['runtime/companion_bridge.cpp'], ENGINE, []),
    ('data_contiguous', 'data_contiguous', ['runtime/data_contiguous.cpp', 'runtime/data_file.cpp'], CHECKED, []),
    ('data_file', 'data_file', ['runtime/data_file.cpp'], CHECKED, ['TMP']),
    ('disc_file', 'disc_file', ['runtime/disc.cpp', 'runtime/data_file.cpp'], CHECKED, ['TMP']),
    ('disc_read_ahead', 'disc_read_ahead', [], CHECKED, []),
    ('dump_io', 'dump_io', ['runtime/dump_io.cpp'], PLAIN, ['TMP']),
    ('frame_telemetry_csv', 'frame_telemetry_csv', ['LOG', *TELEMETRY], PLAIN, []),
    ('frame_telemetry_csv, test build', 'frame_telemetry_csv', ['LOG', *TELEMETRY], PLAIN + DIAGNOSTICS + ['-DDUSK_PICA_GAME_DRAW=1'], []),
    ('lower_screen', 'companion_render', LOWER_SCREEN, PLAIN + ['-DDUSK_TEST_MAP_TILES=1'], []),
    ('lower_screen, threads', 'companion_render', LOWER_SCREEN,
     PLAIN + ['-O1', '-g', '-fsanitize=thread', '-DDUSK_TEST_MAP_TILES=1'], ['threads']),
    ('measurement_rows', 'measurement_rows', [], PLAIN, ['TMP']),
    ('model_queue', 'model_queue', [], CHECKED, []),
    ('os_arena', 'os_arena', ['LOG', 'tests/host_primitives.cpp', 'runtime/os_arena.cpp'], ENGINE + ['-DDUSK_TEST_KERNEL=1'], []),
    ('os_time', 'os_time', ['LOG', 'tests/host_primitives.cpp', 'runtime/os_time.cpp'], ENGINE + ['-DDUSK_TEST_KERNEL=1'], []),
    ('palette_rows', 'palette_rows', ['native/game_source.cpp', 'native/contracts.cpp'], PLAIN + DIAGNOSTICS, []),
    ('particle_burst', 'particle_burst', ['../../libs/JSystem/src/JParticle/JPADynamicsBlock.cpp',
                                          '../../libs/JSystem/src/JMath/JMATrigonometric.cpp'], ENGINE, []),
    ('player_options', 'player_options', [], CHECKED, ['TMP']),
    ('controls_page', 'controls_page', [], CHECKED + ['-I', SOURCE / 'include'], ['TMP']),
    ('practice', 'practice', [], CHECKED + ['-DTARGET_PC=1', '-I', SOURCE / 'extern/aurora/include'], []),
    ('player_defaults', 'player_defaults', [], PLAIN + PLAYER, []),
    ('player_defaults, test build', 'player_defaults', [], PLAIN + PLAYER + DIAGNOSTICS, []),
    ('projected_particle', 'projected_particle', ['native/contracts.cpp'], PLAIN, []),
    ('raster_carrier', 'raster_carrier', ['runtime/gx_pica_material.cpp', 'runtime/gx_raster_color.cpp'], ENGINE, []),
    ('room_seams', 'room_seams', [], ENGINE, []),
    ('texture_half_cmpr', 'texture_half_cmpr', ['runtime/texture_gx.cpp', 'runtime/texture_i4.cpp', 'runtime/texture_ia8.cpp'], ENGINE, []),
]

SDK_SOURCES = 'the sources of Citro3D 1.7.1 and libctru 2.7.0 (DUSK_SDK_SOURCES)'
# Tests that a clean checkout cannot run as they are, by what they need.
NEEDS = {f'test_{name}': need for need, names in {
    'your disc image as an argument': '''
        data_twilight_disc ganon_barrier hylia_tunnel native_indirect native_room_materials native_scene_effects
        native_signed_half native_source_defaults seaweed_bounds
    ''',
    'your disc image and its converted banks as arguments': '''
        native_phase_atlas native_water
    ''',
    'your disc image at twilight.iso (GZ2E01)': '''
        texture_gx title_commands title_display_list title_draw_state title_geometry title_material title_stream
        title_typed_vertex title_vertex
    ''',
    SDK_SOURCES: '''
        alpha_interval alpha_interval_ownership gpu_canary_late gx_pica_tev
    ''',
    'a finished console build as an argument': '''
        compact_rigid ctru_abi_gate native_caster_program native_projective_shader
        native_shader native_uv_shader paired_lights point_program
    ''',
    'the source of rg_etc1 as an argument': '''
        native_texture_compression
    ''',
}.items() for name in names.split()}


def shares(text):
    """'2/4' as (2, 4)."""
    found = re.fullmatch(r'(\d+)/(\d+)', text)
    if not found or not 1 <= int(found[1]) <= int(found[2]):
        raise argparse.ArgumentTypeError('a share is written N/M, as in 1/4')
    return int(found[1]), int(found[2])


def scripts():
    """Each test script with its text. What a script needs is in NEEDS."""
    return {path.stem: path.read_text() for path in sorted(TOOLS.glob('test_*.py'))}


def run(command, log, environment):
    """Run one command to the end; its output goes to `log`."""
    with log.open('a') as out:
        try:
            return subprocess.run([str(x) for x in command], cwd=ROOT, env=environment, stdout=out,
                                  stderr=subprocess.STDOUT, timeout=3600).returncode
        except subprocess.TimeoutExpired:
            out.write('\nstopped after an hour\n')
            return 124


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--list', action='store_true', help='print the tests and stop')
    parser.add_argument('--only', metavar='WORD', nargs='+', help='run the tests whose name holds one of the words')
    parser.add_argument('--exact', metavar='NAME', nargs='+', help='run the tests with these names')
    parser.add_argument('--part', type=shares, default=(1, 1), metavar='N/M', help='run one of M equal shares')
    parser.add_argument('--jobs', type=int, default=max(2, (os.cpu_count() or 4) // 2), help='tests at a time')
    args = parser.parse_args()

    compiler = shutil.which(os.environ.get('CXX', 'clang++'))
    if not compiler:
        parser.error('clang++ is needed')
    sdk = Path(os.environ.get('DEVKITPRO', '/opt/devkitpro'))
    has_sdk = (sdk / 'libctru/include/3ds.h').is_file()

    texts = scripts()
    names = [f'{name} (fixture)' for name, *_ in FIXTURES]
    # The repeated-work test has many topics: together they take longer than one test may.
    for name in texts:
        names += [f'{name} {n}/4' for n in range(1, 5)] if name == 'test_repeated_work' else [name]
    if args.only:
        names = [n for n in names if any(word in n for word in args.only)]
    if args.exact:
        unknown = set(args.exact) - set(names)
        if unknown:
            parser.error('no such test: ' + ', '.join(sorted(unknown)))
        names = [n for n in names if n in args.exact]
    names = names[args.part[0] - 1::args.part[1]]

    def missing(name):
        """Why this test cannot run here; empty when it can."""
        script = name.split(' ')[0]
        if script == 'test_model_loader_tex1' and sys.platform != 'darwin':
            return 'the linker of macOS'
        if script in NEEDS and not (NEEDS[script] == SDK_SOURCES and os.environ.get('DUSK_SDK_SOURCES')):
            return NEEDS[script]
        if not has_sdk and re.search(r'DEVKITPRO|DEVKITARM|devkitARM|picasso|libctru', texts.get(script, '')):
            return 'devkitPro (DEVKITPRO)'
        return ''

    if args.list:
        for name in names:
            print(f'{name}: needs {missing(name)}' if missing(name) else name)
        return 0

    base = ROOT / 'Diagnostics/host-tests'
    base.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix='run-', dir=base))
    environment = {**os.environ, 'CXX': compiler, 'DEVKITPRO': str(sdk),
                   'DEVKITARM': os.environ.get('DEVKITARM', str(sdk / 'devkitARM'))}
    report = work / 'os_report.cpp'  # The console's log, for sources that write to it.
    report.write_text('extern "C" void OSReport(const char*, ...) {}\n'
                      'extern "C" void OSPanic(const char*, int, const char*, ...) { __builtin_trap(); }\n')
    fixtures = {f'{name} (fixture)': rest for name, *rest in FIXTURES}

    def one(name):
        start = time.monotonic()
        folder = work / re.sub(r'[^A-Za-z0-9]+', '-', name).strip('-')
        folder.mkdir()
        log = folder / 'log.txt'
        if name in fixtures:
            test, more, flags, arguments = fixtures[name]
            if test == 'controls_page':
                # Mirror CMake's enabled option set for the real native menu.
                headers = sorted((SOURCE / 'include/helpers/options').glob('*.h'))
                (folder / 'gameplay_menu.inc').write_text(
                    '#include "helpers/gameplay_option.h"\n' +
                    ''.join(f'#include "helpers/options/{h.name}"\n' for h in headers) +
                    f'constexpr dusk::options::Pages<{len(headers)}> gameplayMenu('
                    f'std::array<dusk::options::Option, {len(headers)}>{{' +
                    ''.join(f'dusk::options::{h.stem},' for h in headers) + '});\n'
                    'static_assert(gameplayMenu.valid());\n')
                flags = [*flags, '-I', folder]
            program = folder / 'program'
            code = run([compiler, *flags, PORT / f'tests/{test}_test.cpp',
                        *(report if x == 'LOG' else PORT / x for x in more), '-o', program], log, environment)
            if not code:
                code = run([program, *(folder if x == 'TMP' else x for x in arguments)], log, environment)
        else:
            script, *part = name.split(' ')
            command = [sys.executable, TOOLS / f'{script}.py']
            if part:
                command += ['--part', part[0]]
            if re.search(r"add_argument\(\s*['\"]--output", texts[script]):
                command += ['--output', folder / 'output']
            code = run(command, log, environment)
        return name, code, time.monotonic() - start, log

    passed, failed, skipped = 0, [], []
    with ThreadPoolExecutor(max(1, args.jobs)) as pool:
        waiting = []
        for name in names:
            reason = missing(name)
            if reason:
                skipped.append(name)
                print(f'SKIP {name}: needs {reason}', flush=True)
            else:
                waiting.append(pool.submit(one, name))
        for done in as_completed(waiting):
            name, code, seconds, log = done.result()
            if code:
                failed.append(name)
                lines = log.read_text(errors='replace').strip().split('\n')
                # What the compiler or the linker said, and how the test ended.
                said = [x for x in lines[:-6] if re.search(r'\berror:|[Uu]ndefined symbol|undefined reference|, referenced from', x)]
                tail = '\n'.join(x[:400] for x in said[:6] + lines[-6:])
                print(f'FAIL {name} ({seconds:.0f} s), {log.relative_to(ROOT)}\n{tail}', flush=True)
            else:
                passed += 1
                print(f'PASS {name} ({seconds:.0f} s)', flush=True)
    print(f'{passed} passed, {len(failed)} failed, {len(skipped)} skipped')
    if failed:
        print('Failed: ' + ', '.join(sorted(failed)))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
