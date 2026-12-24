#!/usr/bin/env python3
"""A row the renderer has just changed is compared with its new values.

The renderer sends a row of shader constants only when its words are not those
the program already holds (sameWords in native/renderer.cpp). The rows hold
floats and the comparison reads whole words: unless the type of those words
says that they may stand for anything, the compiler may compare what the row
held before the last store. The build guided by the console's counts did, and
the plants were drawn with the row of the draw before them: white.

This takes the function as the engine has it, compiles a row that changes just
before it is compared, with the options CMakeLists.txt gives to the engine, and
looks for the new value in the machine code. The same with the words read
through a plain integer, and through `auto`, which drops the attribute, must
lose it: a probe that finds the value either way would prove nothing.

usage: test_row_words.py
"""
import os
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CMAKE = ROOT / 'Source/platforms/3ds/CMakeLists.txt'
RENDERER = ROOT / 'Source/platforms/3ds/native/renderer.cpp'
DEVKITPRO = Path(os.environ.get('DEVKITPRO', Path.home() / 'devkitpro'))
TOOLS = DEVKITPRO / 'devkitARM/bin'
BASE = ['-march=armv6k', '-mtune=mpcore', '-mfloat-abi=hard', '-mfpu=vfp', '-mtp=soft', '-std=gnu++20']
TOLERANT = '-fno-strict-aliasing'
PROBE = """
#include <array>
#include <cstdint>
#include <type_traits>
using Row = std::array<float, 4>;
%s
bool kept(const Row& before, unsigned mask) {
    Row channel{-1, -1, -1, -1};
    if (mask == 4) channel[0] = -2.f;
    return sameWords(before, channel);
}
"""
MINUS_TWO = '0xc0000000'


def comparison():
    """The engine's own sameWords, with the type of its words."""
    text = RENDERER.read_text()
    found = re.search(r'^using AnyWord=.*?;\n(?:^template<class T> inline bool sameWords\(.*?^\}\n)', text, re.M | re.S)
    if not found:
        raise SystemExit('FAIL native/renderer.cpp: sameWords is not where this test looks for it')
    return found.group(0)


def engine_options():
    """What CMakeLists.txt gives to every file and to the engine's."""
    text = CMAKE.read_text()
    common = re.findall(r'^add_compile_options\((.*?)\)', text, re.M)
    engine = re.search(r'target_compile_options\(dusk_pica_engine PRIVATE(.*?)\)', text, re.S)
    words = [word for part in [*common, engine.group(1)] for word in part.split() if word.startswith('-')]
    # The planted faults may warn: they are compiled to be looked at.
    return [word for word in words if word not in ('-fstack-usage', '-Werror', '-Wall', '-Wextra')]


def compares_new_value(code, options, folder, name):
    source, target = folder / f'{name}.cpp', folder / f'{name}.o'
    source.write_text(PROBE % code)
    subprocess.run([TOOLS / 'arm-none-eabi-g++', *BASE, *options, '-c', source, '-o', target], check=True)
    text = subprocess.run([TOOLS / 'arm-none-eabi-objdump', '-d', '--no-show-raw-insn', target], check=True,
                          capture_output=True, text=True).stdout
    return MINUS_TWO in text


def planted(code):
    """The function with each of the faults it must not have."""
    plain = code.replace(' __attribute__((__may_alias__))', '')
    deduced = code.replace('const AnyWord* x=', 'const auto* x=').replace('const AnyWord* y=', 'const auto* y=')
    if plain == code or deduced == code:
        raise SystemExit('FAIL the text of sameWords changed: the planted faults no longer apply')
    return {'words of a plain integer': plain, 'words of a deduced type': deduced}


def main():
    code, options = comparison(), engine_options()
    strict = [word for word in options if word != TOLERANT]
    cases = {'the engine as it is built': (code, options, True)}
    for level in ('-O2', '-O3'):
        cases[f'its comparison alone, {level}'] = (code, [*strict, level], True)
        for fault, text in planted(code).items():
            cases[f'{fault}, {level}'] = (text, [*strict, level], False)
    with tempfile.TemporaryDirectory() as name, ThreadPoolExecutor(4) as pool:
        folder = Path(name)
        jobs = {label: pool.submit(compares_new_value, text, words, folder, f'probe{n}')
                for n, (label, (text, words, _)) in enumerate(cases.items())}
        seen = {label: job.result() for label, job in jobs.items()}
    failures = []
    for label, (_, _, expected) in cases.items():
        if seen[label] != expected:
            failures.append(f'{label}: ' + ('compares the value the row was made with' if expected else
                                            'the probe does not see the lost value'))
    if TOLERANT not in options:
        failures.append(f'the engine is built without {TOLERANT}, unlike every other file of the image')
    for failure in failures:
        print('FAIL', failure)
    if not failures:
        print(f'PASS row words: a changed row is compared with its new values in {sum(e for *_, e in cases.values())} '
              f'builds; {sum(not e for *_, e in cases.values())} planted faults lose them')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
