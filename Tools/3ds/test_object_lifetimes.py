#!/usr/bin/env python3
"""The console's compiler keeps what is written to an object outside its life.

The game stores values in an actor and then constructs it in place, and it reads
memory whose object it destroyed. With -flifetime-dse=2, GCC's default, such
writes are dead and are left out. This compiles two such functions with the
options the tree gives to every file and looks for the writes in the machine
code, then does the same without the option, where they must be missing: a probe
that finds them either way would prove nothing.

usage: test_object_lifetimes.py
"""
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CMAKE = ROOT / 'Source/platforms/3ds/CMakeLists.txt'
DEVKITPRO = Path(os.environ.get('DEVKITPRO', Path.home() / 'devkitpro'))
TOOLS = DEVKITPRO / 'devkitARM/bin'
BASE = ['-march=armv6k', '-mtune=mpcore', '-mfloat-abi=hard', '-mfpu=vfp', '-mtp=soft', '-std=gnu++20', '-O2',
        '-fno-strict-aliasing', '-ffunction-sections']
PROBE = """
#include <new>
struct Part { int kept[4]; Part(); };
struct Actor { unsigned parameters; unsigned char ready; Part part; unsigned char kind; Actor() {} };
struct Slot { int count; void* data; ~Slot(); };
int open(int kind);
void release(void* data);
int create(Actor* actor) {
    actor->kind = static_cast<unsigned char>(actor->parameters);
    new (actor) Actor();
    return open(actor->kind);
}
Slot::~Slot() { release(data); data = nullptr; }
"""
# Offsets of what the two functions write outside the object's life.
KIND, DATA = 24, 4


def functions(options, folder):
    source, target = folder / 'probe.cpp', folder / 'probe.o'
    source.write_text(PROBE)
    subprocess.run([TOOLS / 'arm-none-eabi-g++', *BASE, *options, '-c', source, '-o', target], check=True)
    text = subprocess.run([TOOLS / 'arm-none-eabi-objdump', '-dr', '--no-show-raw-insn', target], check=True,
                          capture_output=True, text=True).stdout
    return {name: body for name, body in re.findall(r'<(\w+)>:\n(.*?)(?=\n\n|\Z)', text, re.S)}


def kept(options, folder):
    """Whether each of the two writes is in the machine code."""
    code = functions(options, folder)
    destroy = next(body for name, body in code.items() if name.startswith('_ZN4SlotD'))
    return {'before the constructor': bool(re.search(rf'\tstrb\s+\w+, \[\w+, #{KIND}\]', code['_Z6createP5Actor'])),
            'at the end of the destructor': bool(re.search(rf'\tstr\s+\w+, \[\w+, #{DATA}\]', destroy))}


def tree_options():
    """The options CMakeLists.txt gives to every file of the image."""
    return [word for line in re.findall(r'^add_compile_options\((.*?)\)', CMAKE.read_text(), re.M)
            for word in line.split() if word.startswith('-')]


def main():
    with tempfile.TemporaryDirectory() as name:
        folder = Path(name)
        options = tree_options()
        built = kept(options, folder)
        dropped = kept([word for word in options if 'lifetime' not in word], folder)
    failures = [f'the image loses what is written {place}' for place, stays in built.items() if not stays]
    failures += [f'the probe does not see a write lost {place}' for place, stays in dropped.items() if stays]
    for failure in failures:
        print('FAIL', failure)
    if not failures:
        print('PASS object lifetimes: what is written before a constructor and at the end of a destructor stays '
              f'({" ".join(options)}); without the option both are lost')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
