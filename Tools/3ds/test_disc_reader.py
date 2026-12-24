#!/usr/bin/env python3
"""The thread that reads for the loaders of the game's core (runtime/disc_reader.cpp) with real threads, ASan/UBSan and TSan."""
import os
from pathlib import Path
import subprocess
import tempfile

SOURCE = Path(__file__).resolve().parents[2] / 'Source/platforms/3ds'
FILES = ('tests/disc_reader_test.cpp', 'runtime/disc_reader.cpp', 'runtime/disc.cpp', 'runtime/data_file.cpp',
         'tests/host_ctru_primitives.cpp')


def main():
    with tempfile.TemporaryDirectory(prefix='disc-reader-') as folder:
        for sanitizers in ('address,undefined', 'thread'):
            binary = Path(folder) / 'disc-reader-test'
            subprocess.run(['clang++', '-std=c++20', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-DDUSK_GAME_DIAGNOSTICS=1',
                            '-fno-omit-frame-pointer', '-fsanitize=' + sanitizers, *(SOURCE / name for name in FILES),
                            '-o', binary], check=True)
            subprocess.run([binary, folder], check=True, timeout=120, env={
                **os.environ, 'ASAN_OPTIONS': 'halt_on_error=1', 'UBSAN_OPTIONS': 'halt_on_error=1',
                'TSAN_OPTIONS': 'halt_on_error=1'})


if __name__ == '__main__':
    main()
