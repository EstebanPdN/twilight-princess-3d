#!/usr/bin/env python3
"""Wake-ups and the priority loan of the production thread layer with real threads (docs/INVARIANTS.md, I-THR-24 to 26).

Runs Source/platforms/3ds/tests/thread_wake_test.cpp over two sets of locks: the standard library's
and libctru's own algorithm, which can lose a wake-up that the standard one cannot
(host_ctru_primitives.cpp). ASan/UBSan and TSan. Each negative control breaks one rule in a copy of
a runtime file; the case named with it must then fail.

  python3 -I Tools/3ds/test_thread_wakes.py [--output DIR]
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT / 'Source'
RUNTIME = SRC / 'platforms/3ds/runtime'
TESTS = SRC / 'platforms/3ds/tests'
CASES = ['messages', 'running', 'suspension', 'cancellation', 'parking', 'held-table', 'forgotten', 'loader-burst', 'loans']
# With audio-checkpoint.txt 0 (the old polls) the requests must still work.
OLD = ['messages', 'running', 'suspension', 'cancellation', 'parking']
# name: (text of os_thread.cpp or, for the marks of a section, jas_critical_section.cpp; what replaces it;
#        the case that must fail; what it must say)
BURST = "the mixer does not wait for a loader's burst"
CONTROLS = {
    'one condition for every worker': (
        'return &state().wake[&slot - controls.data()];', 'return &state().changed;',
        'parking', 'LOST: a '),
    'a request does not reach a queue wait': (
        '    if (slot.waitingCondition) native::conditionBroadcast(slot.waitingCondition);\n', '',
        'suspension', 'a suspend is answered from a queue wait'),
    'a request is signalled once': (
        '                rouse(*slot);\n                waitChanged();',
        '                rouse(*slot);\n                while (!slot->paused && native::platformThreadTime() - start < stopTimeout) waitChanged();',
        'suspension', 'a suspend is answered from a queue wait'),
    'the hint is lowered outside the lock': (
        '            current->publish(false);\n            return;',
        '            unlock(&state().lock); platformThreadSleep(0); current->publish(false); lock(&state().lock);\n            return;',
        'running', 'not acknowledged'),
    'the game thread does not wait for its lender': (
        'LoanGuard guard; own = loan.own; loan.own = 0;', 'own = loan.own; loan.own = 0;',
        'loans', 'a loan made while the game thread leaves does not stay'),
    'a loan is noted after it is made': (
        'loan.inside.compare_exchange_strong(inside, 2)) {\n        const int own = platformGetThreadPriority(loan.borrower);\n'
        '        if (own > lentPriority && platformSetThreadPriority(loan.borrower, lentPriority)) {',
        'loan.inside.load() == inside) {\n        const int own = platformGetThreadPriority(loan.borrower);\n'
        '        if (own > lentPriority && platformSetThreadPriority(loan.borrower, lentPriority)) {\n'
        '            loan.inside.compare_exchange_strong(inside, 2);',
        'loans', 'a loan made while the game thread leaves does not stay'),
    'the game thread looks for a loan before it ends the time for one': (
        'loan.inside.exchange(0, std::memory_order_relaxed) != 2',
        '[] { const auto was = loan.inside.load(); platformThreadSleep(2000000); loan.inside.store(0); return was; }() != 2',
        'loans', 'the game thread never keeps a lent priority'),
    'a change of priority forgets the loan': (
        'if (!platformIsMainThread() || !loan.depth) return', 'return',
        'loans', 'a change of priority leaves the loan alone'),
    'a change of priority takes the lock of the loans before it raises': (
        'if (!platformSetThreadPriority({}, lentPriority)) return false;\n    LoanGuard guard;',
        'LoanGuard guard;\n    if (!platformSetThreadPriority({}, lentPriority)) return false;',
        'loader-burst', BURST),
    'a section is marked with its lock already taken': (
        '    dusk::native::enterWatchedLock();\n    if (!duskAudioLockTimed) {\n        OSLockMutex(&lock.mutex);\n',
        '    if (!duskAudioLockTimed) {\n        OSLockMutex(&lock.mutex);\n        dusk::native::enterWatchedLock();\n',
        'loader-burst', BURST),
    'the mark ends before the lock is released': (
        '    OSUnlockMutex(&lock.mutex);\n    dusk::native::leaveWatchedLock();\n',
        '    dusk::native::leaveWatchedLock();\n    OSUnlockMutex(&lock.mutex);\n',
        'loader-burst', BURST),
}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--output', type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='dusk-wakes-') as tmp:
        out = args.output or Path(tmp)
        out.mkdir(parents=True, exist_ok=True)
        return check(out)


def check(out):
    common = ['clang++', '-std=c++20', '-O1', '-g', '-fno-omit-frame-pointer', '-Wall', '-DTARGET_PC=1', '-DDUSK_TARGET_3DS=1',
              '-DDUSK_NATIVE_THREAD_RUNTIME=1', '-DDUSK_TEST_KERNEL=1', '-DDUSK_BUILDING_GAME=1', '-DVERSION=0',
              '-DPARTIAL_DEBUG=1', '-DAVOID_UB=1', '-DMTX_USE_PS=1', '-Wno-multichar', '-Wno-deprecated-declarations']
    common += ['-I' + str(SRC / p) for p in ['include', 'libs/JSystem/include', 'extern/aurora/include',
                                             'extern/aurora/include/dolphin', 'sdk/include', 'src', 'platforms/3ds/runtime']]
    for p in ['extern/aurora/include/dolphin/types.h', 'include/global.h']:
        common += ['-include', str(SRC / p)]
    env = {**os.environ, 'ASAN_OPTIONS': 'halt_on_error=1:abort_on_error=1',
           'UBSAN_OPTIONS': 'halt_on_error=1:print_stacktrace=1', 'TSAN_OPTIONS': 'halt_on_error=1'}

    def build(name, primitives, flags, broken=None):
        binary = out / name
        files = [TESTS / 'thread_wake_test.cpp', RUNTIME / 'os_thread.cpp', RUNTIME / 'os_sync.cpp', RUNTIME / 'jas_critical_section.cpp',
                 TESTS / 'host_thread_backend.cpp', TESTS / primitives]
        files = [broken if broken and broken.name.endswith(f.name) else f for f in files]
        subprocess.run([*common, *flags, *map(str, files), '-o', str(binary)], check=True, timeout=120)
        return binary

    def breaking(number, name):
        old, new = CONTROLS[name][:2]
        file, = [f for f in (RUNTIME / 'os_thread.cpp', RUNTIME / 'jas_critical_section.cpp') if old in f.read_text()]
        assert file.read_text().count(old) == 1, (name, 'is no longer one place of', file.name)
        broken = out / f'broken{number}-{file.name}'
        broken.write_text(file.read_text().replace(old, new))
        return build(f'broken{number}', 'host_ctru_primitives.cpp', ['-DDUSK_TEST_CTRU_SYNC=1'], broken)

    def run(binary, *arguments):
        done = subprocess.run([str(binary), *arguments], capture_output=True, text=True, timeout=60, env=env)
        return done.returncode, done.stdout + done.stderr

    failures = 0
    with ThreadPoolExecutor(4) as pool: # The builds. The cases run one at a time: they have deadlines.
        kinds = {name: pool.submit(build, name, primitives, flags) for name, primitives, flags in [
            ('standard-asan', 'host_primitives.cpp', ['-fsanitize=address,undefined']),
            ('standard-tsan', 'host_primitives.cpp', ['-fsanitize=thread']),
            ('libctru', 'host_ctru_primitives.cpp', ['-DDUSK_TEST_CTRU_SYNC=1']),
            ('libctru-tsan', 'host_ctru_primitives.cpp', ['-DDUSK_TEST_CTRU_SYNC=1', '-fsanitize=thread'])]}
        broken = {name: pool.submit(breaking, number, name) for number, name in enumerate(CONTROLS)}
    for name, built in kinds.items():
        binary = built.result()
        rounds = [[case] for case in CASES + (['idling'] if 'libctru' in name else [])] + [[case, 'old'] for case in OLD]
        for arguments in rounds:
            code, text = run(binary, *arguments)
            failures += code != 0
            print('FAIL' if code else 'PASS', name, *arguments, text if code else '', flush=True)
    # The old checkpoint stops the mixer while another thread holds the table, the old idle workers poll, and nobody lent.
    controls = [('the old checkpoint', *run(out / 'libctru', 'held-table', 'old'), 'the mixer goes on'),
                ('the old polls', *run(out / 'libctru', 'idling', 'old'), 'an idle worker stays asleep'),
                ('no loan', *run(out / 'libctru', 'loader-burst', 'old'), BURST)]
    for name, (_, _, case, expected) in CONTROLS.items():
        controls.append((name, *run(broken[name].result(), case), expected))
    for name, code, text, expected in controls:
        found = code != 0 and expected in text
        failures += not found
        print('PASS' if found else 'FAIL', 'control:', name, '' if found else (code, text), flush=True)
    print('PASS' if not failures else f'{failures} failures')
    return failures != 0


if __name__ == '__main__':
    raise SystemExit(main())
