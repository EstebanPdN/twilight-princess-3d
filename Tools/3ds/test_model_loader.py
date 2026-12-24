#!/usr/bin/env python3
"""The loader of ready models with the game's asset store, a small data.twilight
and its own threads (tests/model_loader_test.cpp): memory and arithmetic checked
in the diagnostic build, what the threads share in the play build."""
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
NATIVE = HERE.parents[1] / 'Source/platforms/3ds'
sys.path.insert(0, str(HERE))
from cook_models import build


def main():
    weak = ['-Wl,-U,_duskNativeDetail'] if sys.platform == 'darwin' else []  # Linked into some images only.
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        for name, options in (('diagnostic', ['-DDUSK_GAME_DIAGNOSTICS=1', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', *weak]),
                              ('play', ['-fsanitize=thread'])):
            build(NATIVE / 'tests/model_loader_test.cpp', folder / name, '-O1', '-g', *options)
            subprocess.run([str(folder / name), str(folder)], check=True, timeout=300)


if __name__ == '__main__':
    main()
