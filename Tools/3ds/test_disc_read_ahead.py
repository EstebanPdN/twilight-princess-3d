#!/usr/bin/env python3
"""The disc read-ahead windows (runtime/disc_read_ahead.hpp) under host ASan/UBSan.

Random reads against a plain read (bytes, failures, file ends, whole units), a sequential stream, a loader's reads."""
import argparse
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / 'Source/platforms/3ds'


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--output', type=Path, default=ROOT / 'Diagnostics/disc-read-ahead')
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    binary = args.output / 'disc-read-ahead-test'
    subprocess.run(['clang++', '-std=c++20', '-O1', '-g', '-fno-omit-frame-pointer', '-fsanitize=address,undefined',
                    '-Wall', '-Wextra', '-Werror', str(SOURCE / 'tests/disc_read_ahead_test.cpp'), '-o', str(binary)], check=True)
    return subprocess.run([str(binary)], timeout=120, env={
        **os.environ, 'ASAN_OPTIONS': 'halt_on_error=1:abort_on_error=1',
        'UBSAN_OPTIONS': 'halt_on_error=1:print_stacktrace=1'}).returncode


if __name__ == '__main__':
    sys.exit(main())
