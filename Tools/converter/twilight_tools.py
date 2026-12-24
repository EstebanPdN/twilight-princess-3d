"""Make the programs that data_twilight.py --tools takes instead of compiling its own.

  python3 -I Tools/converter/twilight_tools.py FOLDER [--arch arm64]

They are compiled by the converter's own steps, with a clang++ in front of the
real one that leaves the sanitizers out (their library is not on every Mac) and
asks for an old enough macOS.
"""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile

TOOLS = Path(__file__).resolve().parents[1] / '3ds'
CLANG = '''#!/bin/bash
args=()
for a in "$@"; do case "$a" in -fsanitize=*|-fno-omit-frame-pointer) ;; *) args+=("$a");; esac; done
exec /usr/bin/clang++ -arch %s -mmacosx-version-min=%s "${args[@]}"
'''


def make(folder, arch='arm64', macos='14.0', codec=Path.home() / 'dkp-work/src-tools/tex3ds', lz4=Path('/opt/homebrew/opt/lz4')):
    folder.mkdir(parents=True, exist_ok=True)
    sys.path.insert(0, str(TOOLS))
    import data_twilight_steps as steps
    import native_image_bank
    with tempfile.TemporaryDirectory() as temp:
        temp = Path(temp)
        (temp / 'bin').mkdir()
        (temp / 'tools').mkdir()
        shim = temp / 'bin/clang++'
        shim.write_text(CLANG % (arch, macos))
        shim.chmod(0o755)
        os.environ['PATH'] = f"{shim.parent}:{os.environ['PATH']}"
        steps.WORK = temp
        steps.converters(codec)
        steps.writer(lz4)
        os.replace(native_image_bank.converter(temp / 'images'), temp / 'tools/image_bank_build')
        for name in steps.READY:
            subprocess.run(['strip', '-x', temp / 'tools' / name], check=True, stderr=subprocess.DEVNULL)
            subprocess.run(['codesign', '--force', '--sign', '-', temp / 'tools' / name], check=True, stderr=subprocess.DEVNULL)
            linked = subprocess.run(['otool', '-L', temp / 'tools' / name], check=True, capture_output=True, text=True).stdout.splitlines()[1:]
            if foreign := [line.split()[0] for line in linked if not line.split()[0].startswith(('/usr/lib/', '/System/'))]:
                raise SystemExit(f'{name} needs {foreign[0]}, which is not on every Mac')
            (folder / name).write_bytes((temp / 'tools' / name).read_bytes())
            (folder / name).chmod(0o755)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('folder', type=Path)
    parser.add_argument('--arch', default='arm64')
    args = parser.parse_args()
    make(args.folder.resolve(), args.arch)
