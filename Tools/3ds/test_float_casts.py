#!/usr/bin/env python3
"""Host test: a float the game writes into a byte or a halfword keeps its low bits below zero too (I-LOGIC-30).

The original turns a float into u8 or u16 through a signed integer (fctiwz, then stb, sth or clrlwi), so -3.2 gives
253. GCC for ARM takes the unsigned instruction (vcvt.u32), which gives 0 for every negative. The Mac build cannot
show it: clang takes the signed one there.

This runner cuts out of the game's own text the statements that can meet a negative, compiles them and compares them
with the PowerPC rule, written here on its own:
  * each statement, on values around the edges of the types and on random ones;
  * the light of the second kind of flower: the whole function, its eight colours, every light 0..255.
The same text with the console's old conversion in the place of the signed step must fail at every one of them. Where
devkitARM is installed, the ARM code of the statements may not hold an unsigned conversion, and that of the plain
casts must: the proof that the old conversion modelled here is the one the compiler takes.

  python3 -I Tools/3ds/test_float_casts.py
"""
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / 'Source'
JSYSTEM = 'libs/JSystem/src/'
# Name, file, the statement (every match is taken, all must read alike), the names it uses in terms of x, what it
# writes, the bits kept, the value before the conversion, and what the converted value is added to.
SITES = [
    ('start angle of a particle', JSYSTEM + 'JParticle/JPAParticle.cpp', r'mRotateAngle = [^;]*getRotateInitAngle[^;]*;',
     'struct { f32 v; f32 getRotateInitAngle() { return v; } f32 getRotateRndmAngle() { return 0.0f; } } e{x}, *esp = &e;'
     'struct { f32 get_r_zh() { return 0.5f; } } m, *emtr = &m; u16 mRotateAngle;', 'mRotateAngle', 16, 'x', 0),
    ('size of the twilight bloom', 'src/d/d_kankyo.cpp', r'blure_size \+= [^;]*;',
     'u8 blure_size = 64; const f32 sin = x;', 'blure_size', 8, 'x * (0.2f * 64)', 64),
    ('phase of a mote', 'src/d/d_kankyo_rain.cpp', r'effect->field_0x4c = [^;]*cM_rndFX[^;]*;',
     'struct { u16 field_0x4c; } s, *effect = &s; auto cM_rndFX = [x](f32) { return x; };', 'effect->field_0x4c', 16, 'x', 0),
    ('offset of a line at the right', JSYSTEM + 'J2DGraph/J2DPrint.cpp', r'local_2b0\[i\] = (?:\(\w+\))*\(?param_1 - local_2b0\[i\]\)?;',
     'u16 local_2b0[1] = {100}; const int i = 0; const f32 param_1 = x;', 'local_2b0[0]', 16, 'x - 100.0f', 0),
    ('offset of a centred line', JSYSTEM + 'J2DGraph/J2DPrint.cpp', r'local_2b0\[i\] = [^;]*/ 2\)?;',
     'u16 local_2b0[1] = {100}; const int i = 0; const f32 param_1 = x;', 'local_2b0[0]', 16, '(x - 100.0f) / 2', 0),
    ('width of a line', JSYSTEM + 'J2DGraph/J2DPrint.cpp', r'param_3\[someIndex\] = [^;]*f31\)?;',
     'u16 param_3[1]; const int someIndex = 0; const f32 f31 = x;', 'param_3[0]', 16, '0.5f + x', 0),
    ('LOD bias of a texture', JSYSTEM + 'J3DGraphBase/J3DGD.cpp', r'(?:\(\w+\))*\(32\.0f \* lod_bias\)',
     'const f32 lod_bias = x; u8 out; out =', 'out', 8, '32.0f * x', 0),
    ('dust of the horse', 'src/d/actor/d_a_horse.cpp', r'u8 sp21 = [^;]*;', 'const f32 var_f31 = x;', 'sp21', 8, '255.0f * x', 0),
    *((f'cutscene light, {c}', 'src/d/actor/d_a_demo00.cpp', rf'color\.{c} = [^;]*scale\.{a};',
       'struct { f32 x, y, z; } scale{x, x, x}; struct { u8 r, g, b; } color;', f'color.{c}', 8, 'x', 0) for c, a in zip('rgb', 'xyz')),
]
FLOWER = 'static GXColor hana01_amb_color(int idx, const dKy_tevstr_c* tevstr) {'
STEP = re.compile(r'\((u8|u16)\)\(s32\)')
AS_IS, OLD, PLAIN = r'\g<0>', r'(old_\1)', r'(\1)'  # What stands in the place of the signed step.

HEAD = '''
#include <math.h>
#include <stdio.h>
#include <initializer_list>
#include <dolphin/types.h>
// vcvt.u32.f32 and the narrow store: 0 below zero, the low bits above.
template <class T> struct old {
    T v;
    explicit old(float x) : v((T)(x > 0.0f ? x < 4294967296.0f ? (unsigned)x : 4294967295u : 0u)) {}
    operator T() const { return v; }
};
using old_u8 = old<unsigned char>;
using old_u16 = old<unsigned short>;
struct GXColor { u8 r, g, b, a; };
struct dKy_tevstr_c { struct { s16 r, g, b, a; } AmbCol; };
struct daPy_py_c { static bool checkNowWolfPowerUp() { return false; } };
struct { GXColor bg_amb_col[1]; } g_env_light;
'''
CHECK = '''
// fctiwz: towards zero, held at the ends of a signed integer; the narrow store keeps the low bits.
static s32 fctiwz(f32 v) {
    if (!(v > -2147483648.0f)) return -2147483647 - 1;
    return v >= 2147483648.0f ? 2147483647 : (s32)trunc((double)v);
}
template <class F> static int walk(F wrong) {
    int bad = 0;
    for (f32 v : {-0.5f, -1.0f, -255.9f, -65536.5f, 255.9f, 65535.9f, 0.0f, 0.5f, 1.0f, -1.9f, 127.9f, 128.0f, -128.5f, -129.0f,
                  254.9f, 255.0f, 256.0f, -256.0f, -257.0f, 32767.9f, 32768.0f, -32768.9f, -32769.0f, 65536.0f, -65535.0f, 1e6f, -1e6f})
        bad += wrong(v);
    unsigned r = 0x2545f491;
    for (int i = 0; i < 200000; i++) {
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        bad += wrong(((s32)r >> (i % 14)) * (1.0f / 8192.0f));
    }
    return bad;
}
static void report(const char* name, int bad) { printf("%s\\t%d\\n", name, bad); }
int main() {
@CALLS@
    report("light of the second flower", [] {
        int bad = 0;
        for (int idx = 0; idx < 8; idx++) for (int c = 0; c < 256; c++) {
            const u8 dimmed[8] = {1, 2, 4, 3, 6, 5, 7, 0};  // red 1, green 2, blue 4
            const dKy_tevstr_c tev = {{(s16)c, (s16)((c + 85) & 255), (s16)((c + 170) & 255), 0}};
            const GXColor out = hana01_amb_color(idx, &tev);
            const int light[3] = {tev.AmbCol.r, tev.AmbCol.g, tev.AmbCol.b}; const u8 got[3] = {out.r, out.g, out.b};
            for (int k = 0; k < 3; k++) {
                const f32 rate = fminf(light[k] * 0.03125f, 1.0f);
                const int want = idx == 7 ? 1 : light[k] - (dimmed[idx] >> k & 1 ? (int)(0.4f * light[k] * rate) : 0);
                bad += got[k] != want;
            }
        }
        return bad;
    }());
}
'''


def cut(path, pattern):
    found = set(re.findall(pattern, (SOURCE / path).read_text()))
    if len(found) != 1:
        raise SystemExit(f'{path}: expected one text for {pattern!r}, found {sorted(found)}')
    return found.pop()


def program(step):
    """The cut statements as functions, with `step` in the place of the signed one."""
    unit, calls = HEAD, []
    for n, (name, path, pattern, names, result, bits, value, base) in enumerate(SITES):
        text = STEP.sub(step, cut(path, pattern)).rstrip(';')
        unit += f'extern "C" __attribute__((noinline)) unsigned site_{n}(f32 x) {{ {names} {text}; return {result}; }}\n'
        calls.append(f'    report("{name}", walk([](f32 x) {{ return site_{n}(x) != '
                     f'(({base}u + (unsigned)fctiwz({value})) & {hex((1 << bits) - 1)}u); }}));')
    flower = (SOURCE / 'src/d/actor/d_flower.inc').read_text()
    start = flower.index(FLOWER)
    unit += STEP.sub(step, flower[start:flower.index('\n}\n', start) + 3])
    unit += f'extern "C" GXColor site_{len(SITES)}(int idx, const dKy_tevstr_c* tev) {{ return hana01_amb_color(idx, tev); }}\n'
    return unit, CHECK.replace('@CALLS@', '\n'.join(calls))


def compile_program(compiler, folder, step, options, check):
    unit, checks = program(step)
    (folder / 'casts.cpp').write_text(unit + (checks if check else ''))
    subprocess.run([compiler, *options, '-O2', '-I', SOURCE / 'extern/aurora/include', folder / 'casts.cpp',
                    '-o', folder / 'out'], check=True)


def run(compiler, folder, step):
    compile_program(compiler, folder, step, ['-std=c++20', '-Wall', '-Wextra'], True)
    out = subprocess.run([folder / 'out'], check=True, capture_output=True, text=True).stdout
    return {name: int(bad) for name, bad in (line.split('\t') for line in out.splitlines())}


def arm_conversions(compiler, folder, step):
    """Which statements, and the flower, hold an unsigned conversion in the console's own code."""
    compile_program(compiler, folder, step, ['-std=gnu++20', '-march=armv6k', '-mtune=mpcore', '-mfloat-abi=hard', '-mfpu=vfp', '-w', '-S'], False)
    text = (folder / 'out').read_text()
    return ['vcvt.u32' in text[text.index(f'\nsite_{n}:'):text.index(f'.size\tsite_{n},')] for n in range(len(SITES) + 1)]


def main():
    compiler = shutil.which('clang++')
    if not compiler:
        raise SystemExit('clang++ unavailable')
    with tempfile.TemporaryDirectory(prefix='dusk-casts-') as name:
        folder = Path(name)
        bad = {name: n for name, n in run(compiler, folder, AS_IS).items() if n}
        if bad:
            raise SystemExit(f'differs from the original: {bad}')
        print(f'{len(SITES)} statements and the light of the flower agree with the PowerPC rule')
        blind = [name for name, n in run(compiler, folder, OLD).items() if not n]
        if blind:
            raise SystemExit(f'the old conversion passes at {blind}: this test would not see it')
        print('every one of them fails with the old conversion')
        arm = Path(os.environ.get('DEVKITARM', Path.home() / 'devkitpro/devkitARM')) / 'bin/arm-none-eabi-g++'
        if arm.is_file():
            if any(arm_conversions(arm, folder, AS_IS)) or not all(arm_conversions(arm, folder, PLAIN)):
                raise SystemExit('ARM code: an unsigned conversion where the signed one belongs, or none in a plain cast')
            print('ARM code: signed conversions here, unsigned ones in the plain casts')


if __name__ == '__main__':
    main()
