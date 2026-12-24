#!/usr/bin/env python3
"""runtime/memory_arm.S on an interpreter of its instructions (tests/memory_arm_test.cpp), and the check of the linked image.

The functions as every build has them and as a diagnostic one, then with planted faults: each must fail. Needs devkitARM.
"""
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
NATIVE = ROOT / 'Source/platforms/3ds'
SOURCE = NATIVE / 'runtime/memory_arm.S'
GATE = ROOT / 'Tools/3ds/check_memory_functions.py'
BIN = Path(os.environ.get('DEVKITARM', Path.home() / 'devkitpro/devkitARM')) / 'bin'
ARCH = ['-march=armv6k', '-mtune=mpcore', '-mfloat-abi=hard', '-mfpu=vfp']
HOOK = 0x1f000
FAULTS = {
    'an overlap not seen': ('cmp     r3, r2                      @ LO', 'cmp     r3, #0                      @ LO'),
    'bytes taken for words': ('orrhs   r3, r3, r2\n', ''),
    'no 16 bytes at the end': ('stmiacs r0!, {r3, r4, r5, r6}\n    stmiami', 'stmiacs r0, {r3, r4, r5, r6}\n    stmiami'),
    'no word at the end': ('strcs   r3, [r0]\n', ''),
    'the word of a short copy': ('and     r2, r2, #8\n', 'and     r2, r2, #4\n'),
    'the destination not handed back': ('push    {r0, r4, r5, r6, r7, r8, r9, lr}\n    cmp     r2, #LONG', 'push    {r1, r4, r5, r6, r7, r8, r9, lr}\n    cmp     r2, #LONG'),
    'a preload behind the end': ('sub     r2, r2, #AHEAD\n', 'sub     r2, r2, #AHEAD - 32\n'),
    'a preload behind the end of a shifted copy': ('movlo   r7, #0\n', ''),
    'a source word lost for the alignment': ('subne   r2, r2, #4\n    strne   r3, [r0], #4', 'strne   r3, [r0], #4'),
    'shifted by a byte too many': ('orr     r5, r5, r6, lsl #32 - 8 * \\o', 'orr     r5, r5, r6, lsl #24 - 8 * \\o'),
    'behind a shifted copy at the wrong byte': ('sub     r1, r1, #4 - \\o\n', 'sub     r1, r1, #4\n'),
    'the odd bytes behind the words': ('mov     r2, r5\n', 'mov     r2, #0\n'),
    'the last byte': ('bhi     .Lcopy_bytes\n', 'bne     .Lcopy_bytes\n    strb    r3, [r0]\n'),
    'back to front from the start': ('add     ip, r0, r2\n', 'mov     ip, r0\n'),
    'back to front without its head': ('cmp     r2, #20\n    blo     3f\n', 'cmp     r2, #16\n    blo     3f\n'),
    'back to front, one block too many': ('subs    r2, r2, #16\n    stmdb', 'subs    r2, r2, #15\n    stmdb'),
    'a register of the caller lost': ('pop     {r4, r5, r6, r7}\n', 'add     sp, sp, #16\n'),
    'a value of more than a byte': ('ands    r1, r1, #255\n', 'movs    r1, r1\n'),
    'the odd bytes in front not taken off': ('strbne  r1, [ip], #1\n    subne   r2, r2, #1\n', 'strbne  r1, [ip], #1\n'),
    'a long memset off its words': ('strne   r1, [ip], #4\n', ''),
    'a third word that differs': ('cmpeq   r5, r9\n', ''),
    'the wrong pair': ('moveq   r3, r5\n    moveq   r7, r9\n', ''),
    'another byte than the first': ('rev     r3, r3\n    rev     r7, r7\n', ''),
    'bytes behind the end compared': ('lsl     r3, r3, r2\n    lsl     r7, r7, r2\n    cmp', 'cmp'),
    'the sign of a byte': ('subs    r3, r3, ip\n', 'subs    r3, ip, r3\n'),
}


def run(*command):
    return subprocess.run([str(c) for c in command], capture_output=True, text=True, timeout=300)


def done(result):
    if result.returncode:
        raise SystemExit(result.stderr or result.stdout)
    return result.stdout


def main():
    text = SOURCE.read_text()
    with tempfile.TemporaryDirectory(prefix='memory-functions-') as temp:
        temp = Path(temp)
        test = temp / 'test'
        done(run(os.environ.get('CXX', 'clang++'), '-std=c++20', '-O2', '-fsanitize=address,undefined', '-Wall', '-Wextra', '-Werror',
                 NATIVE / 'tests/memory_arm_test.cpp', '-o', test))

        def assemble(source, diagnostic=False):
            (temp / 'memory.S').write_text(source)
            done(run(BIN / 'arm-none-eabi-gcc', *ARCH, *(['-DDUSK_GAME_DIAGNOSTICS=1'] if diagnostic else []), '-c', temp / 'memory.S', '-o', temp / 'memory.o'))

        def proof(source, diagnostic=False):
            assemble(source, diagnostic)
            done(run(BIN / 'arm-none-eabi-ld', '-Ttext=0x10000', '-e', '0x10000', *([f'--defsym=duskMemcpyOverlap={HOOK:#x}'] if diagnostic else []),
                     temp / 'memory.o', '-o', temp / 'memory.elf'))
            done(run(BIN / 'arm-none-eabi-objcopy', '-O', 'binary', temp / 'memory.elf', temp / 'memory.bin'))
            names = re.findall(r'^([0-9a-f]+) \w (mem\w+|duskMemcpyOverlap)$', done(run(BIN / 'arm-none-eabi-nm', temp / 'memory.elf')), re.M)
            return run(test, temp / 'memory.bin', *(f'{name}={at}' for at, name in names))

        print('every build:', done(proof(text)), end='')
        print('diagnostic: ', done(proof(text, True)), end='')
        noted = proof(text.replace('bl      duskMemcpyOverlap', 'nop'), True)
        if not noted.returncode:
            raise SystemExit('an overlap that nobody counts is not found')
        for name, (old, new) in FAULTS.items():
            if text.count(old) < 1:
                raise SystemExit(f'planted fault "{name}": its text is not there')
            result = proof(text.replace(old, new))
            if not result.returncode:
                raise SystemExit(f'planted fault "{name}" not found')
            if result.returncode != 1 or not result.stdout.startswith('FAIL'):
                raise SystemExit(f'planted fault "{name}": {result.stderr}')
        print(f'PASS {len(FAULTS) + 1} planted faults found')

        # The gate: a program that calls all four, linked with the object and without it.
        (temp / 'program.c').write_text('#include <string.h>\nchar a[99], b[99];\n'
                                        'int start(int n) { memcpy(a, b, n); memmove(a, b + 1, n); memset(b, n, n); return memcmp(a, b, n); }\n')
        assemble(text)
        for objects, expected in (([temp / 'memory.o'], 0), ([], 1)):
            image = temp / 'program.elf'
            done(run(BIN / 'arm-none-eabi-gcc', *ARCH, '-O1', '-fno-builtin', '-nostartfiles', '-Wl,-e,start', temp / 'program.c', *objects, '-o', image))
            gate = run(sys.executable, '-I', GATE, image)
            if gate.returncode != expected:
                raise SystemExit(f'the check of the image: {gate.returncode}, expected {expected}\n{gate.stdout}{gate.stderr}')
        print('PASS the check of the linked image accepts these functions and refuses newlib\'s')


if __name__ == '__main__':
    main()
