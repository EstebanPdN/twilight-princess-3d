#!/usr/bin/env python3
"""Fail the build when a memory function of the image is not runtime/memory_arm.S's.

newlib's memcpy, memmove, memset and memcmp are C loops over single words, or
single bytes where the pointers do not both lie on words. The image defines
its own; the linker then leaves the library's out, for the objects of the
libraries as well. This reads the linked image and checks that each name is
there once, inside the section of memory_arm.S's functions, and that nothing
else of newlib brought its own along.

usage: check_memory_functions.py <image.elf>
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from check_eh_globals import read_elf  # noqa: E402

NAMES = ('memcpy', 'memmove', 'memset', 'memcmp')
# First and last of the file: both are its own names, whatever the library calls its functions.
BEGIN, END = 'duskMemoryFunctions', 'duskMemoryFunctionsEnd'


def problems(path):
    symbols = {}
    for name, value, _, _ in read_elf(Path(path).read_bytes())[1]:
        if name in NAMES or name in (BEGIN, END):
            symbols.setdefault(name, set()).add(value & ~1)
    found = []
    for name in (BEGIN, END, *NAMES):
        if len(symbols.get(name, ())) != 1:
            found.append(f'{name} is in the image {len(symbols.get(name, ()))} times, not once')
    if found:
        return found
    begin, end = min(symbols[BEGIN]), min(symbols[END])
    return [f'{name} at {min(symbols[name]):#x} is not of memory_arm.S ({begin:#x} to {end:#x})'
            for name in NAMES if not begin <= min(symbols[name]) < end]


def main():
    if len(sys.argv) != 2:
        print('usage: check_memory_functions.py <image.elf>', file=sys.stderr)
        return 2
    try:
        found = problems(sys.argv[1])
    except (OSError, ValueError) as error:
        found = [str(error)]
    for problem in found:
        print(f'check_memory_functions.py: error: {problem}', file=sys.stderr)
    if not found:
        print('check_memory_functions.py: memcpy, memmove, memset and memcmp are memory_arm.S\'s')
    return bool(found)


if __name__ == '__main__':
    sys.exit(main())
