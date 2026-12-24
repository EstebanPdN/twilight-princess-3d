#!/usr/bin/env python3
"""The refresh lock (runtime/refresh_lock.hpp, I-PACE-12) against a model of the screen, GSP and the game loop.

The same test is built with planted faults in a copy of the header: each must fail."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
NATIVE = ROOT / 'Source/platforms/3ds'
TEST = NATIVE / 'tests/refresh_lock_test.cpp'
FAULTS = {
    'a refresh too long': ('now + 1 - (since', 'now - (since'),
    'a refresh too early': ('now + 1 - (since', 'now + 2 - (since'),
    'the first one kept': ('|| !known ', ''),
    'kept with nobody to ask': ('!running.load(std::memory_order_relaxed) || ', ''),
    'every picture at once': ('state.store(kept, std::memory_order_release);\n        count(counted.kept);\n        return false;', 'return true;'),
    'kept and forgotten': ('state.store(kept, std::memory_order_release);', ''),
    'asked for at the next refresh': ('return was == kept && due(now);', 'return was == kept;'),
    'never asked for': ('return was == kept && due(now);', 'return false;'),
    'a late swap taken for shown': ('                count(counted.late);\n                return false;', '                count(counted.late);'),
    'never settled': ('            state.store(settled, std::memory_order_release);\n', ''),
    'counted from the refresh before': ('since = now;', 'since = now - 1;'),
    'the eyes of the picture before': ('        twoEyes = stereo;\n', ''),
    'a kept picture free to write over': ('interval.load(std::memory_order_relaxed) || holding()', 'interval.load(std::memory_order_relaxed)'),
    'asked for looks settled': ('{ state.store(asked, std::memory_order_release); }', '{ state.store(settled, std::memory_order_release); }'),
    'kept without end': ('least < longest ? least : longest', 'least'),
    'locked counted without the lock': ('if (interval.load(std::memory_order_relaxed)) count(counted.locked);', 'count(counted.locked);'),
    'locked counts the kept ones': ('if (interval.load(std::memory_order_relaxed)) count(counted.locked);', 'if (interval.load() && known && !due(now)) count(counted.locked);'),
}


def main():
    compiler = os.environ.get('CXX', 'clang++')
    header = (NATIVE / 'runtime/refresh_lock.hpp').read_text()

    def run(folder, text):
        folder.mkdir()
        (folder / 'refresh_lock.hpp').write_text(text)
        subprocess.run([compiler, '-std=c++20', '-O1', '-fsanitize=address,undefined', '-Wall', '-Wextra', '-I', str(folder), str(TEST),
                        '-o', str(folder / 'test')], check=True, capture_output=True, text=True)
        return subprocess.run([str(folder / 'test')], capture_output=True, text=True, timeout=120)

    with tempfile.TemporaryDirectory(prefix='refresh-lock-') as temp:
        temp = Path(temp)
        result = run(temp / 'real', header)
        print(result.stdout, end='')
        if result.returncode:
            raise SystemExit(result.stderr or 1)
        for n, (name, (old, new)) in enumerate(FAULTS.items()):
            if header.count(old) != 1:
                raise SystemExit(f'planted fault "{name}": its text is there {header.count(old)} times')
            if not run(temp / str(n), header.replace(old, new)).returncode:
                raise SystemExit(f'planted fault "{name}" not found')
    print(f'PASS {len(FAULTS)} planted faults found')


if __name__ == '__main__':
    main()
