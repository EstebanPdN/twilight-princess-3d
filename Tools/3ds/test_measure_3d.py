#!/usr/bin/env python3
"""Host test of the 3D measurement run (runtime/measure_3d.hpp)."""
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
NATIVE = ROOT / 'Source/platforms/3ds'
FLAGS = ['-std=c++20', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined']


def main():
    with tempfile.TemporaryDirectory(prefix='measure-3d-') as work:
        binary = Path(work) / 'test'
        subprocess.run([os.environ.get('CXX', 'c++'), *FLAGS, str(NATIVE / 'tests/measure_3d_test.cpp'), '-o', str(binary)],
                       cwd=ROOT, check=True)
        result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60)
    print(json.dumps({'status': 'pass' if result.returncode == 0 else 'fail', 'origin': 'host synthetic',
                      'output': (result.stdout + result.stderr).strip().splitlines()}, indent=2))
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
