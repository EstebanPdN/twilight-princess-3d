#!/usr/bin/env python3
"""Host test of the Circle Pad as the fishing rod (runtime/fishing_stick.hpp)."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
FLAGS = ['-std=c++20', '-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-Wall',
         '-Wno-logical-op-parentheses', '-Werror']


def main():
    with tempfile.TemporaryDirectory(prefix='fishing-stick-') as work:
        binary = Path(work) / 'test'
        subprocess.run([os.environ.get('CXX', 'clang++'), *FLAGS,
                        str(ROOT / 'Source/platforms/3ds/tests/fishing_stick_test.cpp'), '-o', str(binary)], check=True)
        return subprocess.run([str(binary)], timeout=60).returncode


if __name__ == '__main__':
    raise SystemExit(main())
