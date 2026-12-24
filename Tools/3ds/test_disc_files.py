#!/usr/bin/env python3
"""The disc's file table in data.twilight: synthetic files by default, optional read-only probe of a real one."""
import argparse
import json
import os
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / 'Source/platforms/3ds'
BUILD = ROOT / 'Build/3ds-disc-files'
OUT = ROOT / 'Diagnostics/host/disc'


def main():
    global BUILD, OUT
    parser = argparse.ArgumentParser()
    parser.add_argument('--data', type=Path, help='a real data.twilight')
    parser.add_argument('--output', type=Path)
    args = parser.parse_args()
    if args.output:
        OUT = args.output
        BUILD = OUT / 'build'
    BUILD.mkdir(parents=True, exist_ok=True)
    OUT.mkdir(parents=True, exist_ok=True)
    binary = BUILD / 'disc-files-test'
    flags = ['-std=c++20', '-O1', '-g', '-fno-omit-frame-pointer', '-fsanitize=address,undefined',
             '-Wall', '-Wextra', '-Werror']
    command = ['clang++', *flags, str(SOURCE / 'runtime/disc.cpp'), str(SOURCE / 'runtime/data_file.cpp'),
               str(SOURCE / 'tests/disc_file_test.cpp'), '-o', str(binary)]
    (OUT / 'build-command.json').write_text(json.dumps(command, indent=2) + '\n')
    with (OUT / 'build.log').open('w') as log:
        subprocess.run(command, check=True, stdout=log, stderr=subprocess.STDOUT)
    env = {**os.environ, 'ASAN_OPTIONS': 'halt_on_error=1:abort_on_error=1',
           'UBSAN_OPTIONS': 'halt_on_error=1:print_stacktrace=1'}
    result = subprocess.run([str(binary), str(BUILD)], env=env, capture_output=True, text=True, timeout=60)
    (OUT / 'synthetic.log').write_text(result.stdout + result.stderr)
    print(result.stdout, end='')
    result.check_returncode()
    summary = {'synthetic': 'pass', 'sanitizers': 'ASan/UBSan', 'hardware': 'not run',
               'real_data': 'not requested', 'payload_output': 'none'}
    if args.data:
        before = args.data.stat()
        result = subprocess.run([str(binary), '--data', str(args.data)],
                                env=env, capture_output=True, text=True, timeout=60)
        (OUT / 'private-probe.log').write_text(result.stdout + result.stderr)
        print(result.stdout, end='')
        result.check_returncode()
        after = args.data.stat()
        if (before.st_size, before.st_mtime_ns) != (after.st_size, after.st_mtime_ns):
            raise RuntimeError('Private source size/mtime unexpectedly changed')
        summary['real_data'] = 'read-only bounded probe passed; size/mtime unchanged'
    (OUT / 'results.json').write_text(json.dumps(summary, indent=2) + '\n')


if __name__ == '__main__':
    main()
