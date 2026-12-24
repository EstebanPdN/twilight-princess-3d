#!/usr/bin/env python3
"""The lock of libctru's linear heap (runtime/linear_heap_ctru.cpp) with real threads.

Runs Source/platforms/3ds/tests/linear_heap_test.cpp under ASan/UBSan and TSan, then with the lock broken in a
copy: each of those must fail. Also: the image wraps the functions that take the lock and no other. The memory
census calls linearGetSize with malloc's lock held, which linearMemAlign takes under this one (I-THR-27).
"""
import os
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
PLATFORM = ROOT / 'Source/platforms/3ds'
LOCK = PLATFORM / 'runtime/linear_heap_ctru.cpp'
CONTROLS = {
    'a free without the lock': ('{ const Turn turn; __real_linearFree(memory); }', '{ __real_linearFree(memory); }'),
    'a wait that does not sleep': ('svcSleepThread(50000);', ''),
    'a call that gave up opens the lock': ('if (mine) LightLock_Unlock', 'LightLock_Unlock'),
}


def main():
    text = LOCK.read_text()
    wrapped = set(re.findall(r'--wrap=(linear\w+)', (PLATFORM / 'CMakeLists.txt').read_text()))
    assert wrapped == set(re.findall(r'__wrap_(\w+)', text)), wrapped
    assert 'linearGetSize' not in wrapped
    failures = 0
    with tempfile.TemporaryDirectory(prefix='dusk-linear-') as tmp:
        def run(name, source, sanitizer):
            program = Path(tmp) / name
            subprocess.run(['clang++', '-std=c++20', '-O1', '-g', '-Wall', '-Wextra', '-Wno-deprecated-declarations', '-fsanitize=' + sanitizer,
                            '-I', str(PLATFORM / 'tests/linear_heap_stubs'), str(source), str(PLATFORM / 'tests/linear_heap_test.cpp'),
                            '-o', str(program)], check=True, timeout=120)
            done = subprocess.run([str(program)], capture_output=True, text=True, timeout=120,
                                  env={**os.environ, 'ASAN_OPTIONS': 'halt_on_error=1', 'TSAN_OPTIONS': 'halt_on_error=1'})
            return done.returncode, done.stdout + done.stderr

        for name, sanitizer in (('asan', 'address,undefined'), ('tsan', 'thread')):
            code, said = run(name, LOCK, sanitizer)
            failures += code != 0
            print('FAIL' if code else 'PASS', name, said.strip()[:1500], flush=True)
        for number, (name, (old, new)) in enumerate(CONTROLS.items()):
            assert text.count(old) == 1, name
            broken = Path(tmp) / f'broken{number}.cpp'
            broken.write_text(text.replace(old, new))
            code, said = run(f'broken{number}', broken, 'thread')
            failures += code == 0
            why = next((line for line in said.splitlines() if 'FAILED' in line or 'WARNING' in line), '')
            print('PASS' if code else 'FAIL', 'control:', name, '->', why, flush=True)
    return failures != 0


if __name__ == '__main__':
    raise SystemExit(main())
