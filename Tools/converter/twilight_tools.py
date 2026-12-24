"""Make the programs that data_twilight.py --tools takes instead of compiling its own.

  python3 -I Tools/converter/twilight_tools.py FOLDER TARGET --lz4 SOURCE [--zig PROGRAM]

TARGET: mac-arm64, mac-intel, windows-x64 or linux-x64, all of them from a Mac. They
are compiled by the converter's own steps, with a clang++ in front that leaves the
sanitizers out (their library is not on every computer) and compiles for the target:
the one of Xcode for a Mac, Zig's (https://ziglang.org) for Windows and Linux.
SOURCE is the source tree of lz4 1.10 or later.
"""
import argparse
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
TOOLS = HERE.parent / '3ds'
HOST = HERE / 'host'
MACOS = '14.0'
TARGETS = {
    'mac-arm64': ['-arch', 'arm64', f'-mmacosx-version-min={MACOS}'],
    'mac-intel': ['-arch', 'x86_64', f'-mmacosx-version-min={MACOS}'],
    # Bit fields as everywhere else, and files of more than 2 GiB.
    'windows-x64': ['-target', 'x86_64-windows-gnu', '-mcpu=x86_64', '-mno-ms-bitfields', '-D_FILE_OFFSET_BITS=64', '-D_USE_MATH_DEFINES'],
    'linux-x64': ['-target', 'x86_64-linux-gnu.2.28', '-mcpu=x86_64'],
}
CLANG = '''#!/bin/bash
args=(); link=(%(link)s)
for a in "$@"; do case "$a" in -fsanitize=*|-fno-omit-frame-pointer|-Wl,-w) ;; -c) link=(); args+=("$a");; *) args+=("$a");; esac; done
exec %(compiler)s "${args[@]}" "${link[@]}"
'''


def make(folder, target, lz4, codec=Path.home() / 'dkp-work/src-tools/tex3ds', zig='zig'):
    folder.mkdir(parents=True, exist_ok=True)
    sys.path.insert(0, str(TOOLS))
    import data_twilight_steps as steps
    import native_image_bank
    mac, options = target.startswith('mac'), TARGETS[target]
    c, cxx = (['/usr/bin/clang'], ['/usr/bin/clang++']) if mac else ([zig, 'cc'], [zig, 'c++'])
    with tempfile.TemporaryDirectory() as temp:
        temp = Path(temp)
        for name in 'bin', 'tools', 'lz4/lib':
            (temp / name).mkdir(parents=True)
        link, before = [], []
        if not mac:
            link = ['-s']
            # As with Xcode's: the asserts stay, and undefined behaviour is not looked for.
            options = [*options, '-UNDEBUG', '-fno-sanitize=all']
        if target == 'windows-x64':
            subprocess.run([*cxx, *options, '-std=c++20', '-O2', '-c', HOST / 'windows.cpp', '-o', temp / 'windows.o'], check=True)
            subprocess.run([zig, 'rc', '/fo', temp / 'windows.res', '--', HOST / 'windows.rc'], check=True, cwd=HOST)
            link += [str(temp / 'windows.o'), str(temp / 'windows.res')]
            before = ['-include', str(HOST / 'windows.hpp')]
        for unit in 'lz4', 'lz4hc':
            subprocess.run([*c, *options, '-O3', '-c', lz4 / f'lib/{unit}.c', '-o', temp / f'{unit}.o'], check=True)
        subprocess.run([*(['ar'] if mac else [zig, 'ar']), 'rcs', temp / 'lz4/lib/liblz4.a', temp / 'lz4.o', temp / 'lz4hc.o'], check=True)
        (temp / 'lz4/include').symlink_to(lz4 / 'lib')
        shim = temp / 'bin/clang++'
        shim.write_text(CLANG % dict(link=shlex.join(link), compiler=shlex.join([*map(str, cxx), *options, *before])))
        shim.chmod(0o755)
        os.environ['PATH'] = f"{shim.parent}:{os.environ['PATH']}"
        steps.WORK = temp
        steps.converters(codec)
        steps.writer(temp / 'lz4')
        os.replace(native_image_bank.converter(temp / 'images'), temp / 'tools/image_bank_build')
        for name in steps.READY:
            made = temp / 'tools' / name
            if mac:
                subprocess.run(['strip', '-x', made], check=True, stderr=subprocess.DEVNULL)
                subprocess.run(['codesign', '--force', '--sign', '-', made], check=True, stderr=subprocess.DEVNULL)
                linked = subprocess.run(['otool', '-L', made], check=True, capture_output=True, text=True).stdout.splitlines()[1:]
                if foreign := [line.split()[0] for line in linked if not line.split()[0].startswith(('/usr/lib/', '/System/'))]:
                    raise SystemExit(f'{name} needs {foreign[0]}, which is not on every Mac')
            ready = folder / (name + '.exe' * (target == 'windows-x64'))
            ready.write_bytes(made.read_bytes())
            ready.chmod(0o755)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('folder', type=Path)
    parser.add_argument('target', choices=TARGETS)
    parser.add_argument('--lz4', type=Path, required=True)
    parser.add_argument('--zig', default='zig')
    args = parser.parse_args()
    make(args.folder.resolve(), args.target, args.lz4.resolve(), zig=args.zig)
