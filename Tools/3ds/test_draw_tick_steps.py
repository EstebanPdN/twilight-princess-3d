#!/usr/bin/env python3
"""Host property test: what the game advances while it draws keeps its pace (I-PACE-11).

The original draws at every logic tick, and some of its code advances an animation, a fade or a
flame inside a draw. The 3DS draws once per picture, which can stand for several ticks
(f_pc_manager.cpp), so that state repeats its step per tick (DUSK_EACH_TICK, global.h).

This runner cuts the game's own text and builds tests/draw_tick_steps_test.cpp with it: the text
as the 3DS compiles it, drawn on the last tick of random pictures of 1 to 4 ticks (fixed xorshift
seeds), against the same text as the original compiles it, drawn at every tick:
  * the macros and the clock they read, on the shapes of step the draws have, and the scaled
    looping frame of the message icons and menu cursors;
  * the level emitters (d_particle.cpp): a flame its draws keep never goes out, and ends when
    the original's does; those an execute sets are untouched;
  * a blend whose pose is made in the draw (m_Do_ext.cpp mDoExt_McaMorfSO::play);
  * the weather director's rain (d_a_kytag06.cpp) and two draws that wait for one tick.
With one tick a picture both must agree to the bit. Planted faults in the text must be caught.

It also reads every use of the macros: the file includes the clock, and nothing repeated by one of
them calls a function that repeats its own steps (the steps would run ticks x ticks times).

  python3 -I Tools/3ds/test_draw_tick_steps.py [--runs 600] [--no-mutants]
"""
import argparse
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / 'Source'
TESTS = SOURCE / 'platforms/3ds/tests'
FLAGS = ['-std=c++20', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-Wno-unused-parameter',
         '-I', str(SOURCE / 'src'), '-I', str(TESTS)]
MACRO = re.compile(r'\bDUSK_EACH_(?:UNDRAWN_)?TICK\b')


def read(path):
    return (SOURCE / path).read_text()


def between(text, first, last, inclusive=True):
    """The text from `first` (which must be unique) to the next `last`."""
    if text.count(first) != 1:
        raise SystemExit(f'expected one {first!r}, found {text.count(first)}')
    start = text.index(first)
    end = text.find(last, start)
    if end < 0:
        raise SystemExit(f'{last!r} not found after {first!r}')
    return text[start:end + len(last) if inclusive else end] + '\n'


def function(text, signature):
    return between(text, signature, '\n}\n')


def cut():
    particle, particle_h = read('src/d/d_particle.cpp'), read('include/d/d_particle.h')
    ext, ext_h = read('src/m_Do/m_Do_ext.cpp'), read('include/m_Do/m_Do_ext.h')
    clock, clib = read('src/dusk/game_clock.cpp'), read('src/SSystem/SComponent/c_lib.cpp')
    tag, demo, logo = read('src/d/actor/d_a_kytag06.cpp'), read('src/d/actor/d_a_demo00.cpp'), read('src/d/d_s_logo.cpp')
    level = 'dPa_control_c::level_c::'
    return {
        'cut_macros.inc': between(read('include/global.h'), '#if defined(DUSK_TARGET_3DS)\n#define DUSK_EACH_TICK', '#endif\n'),
        'cut_clock.inc': ''.join(function(clock, name) for name in (
            'void set_presentation_frames(float frames) {', 'float presentation_frames() {',
            'void set_picture_frames(float frames) {', 'float picture_frames() {')),
        'cut_clib.inc': function(clib, 'f32 cLib_addCalc(f32* pvalue,') + function(clib, 'int cLib_chaseF(f32* pvalue,') +
                        function(read('include/SSystem/SComponent/c_lib.h'), 'template <typename T>\nT cLib_calcTimer(T* value) {'),
        'cut_loop.inc': function(read('src/dusk/interp/user_interface.h'), 'inline void advance_looping_frame('),
        'cut_level_class.inc': between(particle_h, '    class level_c {', '};  // Size: 0x1008'),
        'cut_level.inc': ''.join(function(particle, signature) for signature in (
            f'void {level}emitter_c::onActive() {{', f'void {level}emitter_c::entry(u32 id,', f'{level}level_c() {{',
            f'void {level}execute({level}emitter_c* i_emitter) {{', f'void {level}execute() {{',
            f'{level}emitter_c* {level}get(u32 id) {{', f'u32 {level}entry(u16 i_name,',
            f'void {level}addTable(', f'void {level}cutTable(')),
        'cut_morf_class.inc': '#if defined(DUSK_TARGET_3DS)\n' +
                              between(ext_h, '    void nativePoseSkipped(bool skipped)', '}') +
                              between(ext_h, '    bool mNativePoseSkipped', ';') + '#endif\n',
        'cut_morf.inc': function(ext, 'void mDoExt_morf_c::setMorf(') + function(ext, 'void mDoExt_morf_c::frameUpdate() {') +
                        function(ext, 'int mDoExt_McaMorfSO::play('),
        'cut_morf_lerp.inc': between(function(ext, 'void mDoExt_McaMorfSO::calcOriginal() {'), 'lerp_factor = (mCurMorf', ';'),
        'cut_rain.inc': between(tag, '#if TARGET_PC\n// daKytag06_Draw', '#endif\n') + function(tag, 'static void dice_rain_minus() {') +
                        function(tag, 'static int daKytag06_Draw('),
        'cut_ripple.inc': between(demo, '#if TARGET_PC\n            // The tick it falls on', '#endif\n'),
        'cut_logo.inc': between(logo, '#if defined(DUSK_TARGET_3DS)\n    // The tick at 90', '#endif\n'),
        'cut_logo_timer.inc': between(function(logo, 'int dScnLogo_c::draw() {'), '    DUSK_EACH_TICK cLib_calcTimer<u16>(', ';'),
    }


# (fault, file, text, its replacement): each must make the test fail.
MUTANTS = [
    ('a step per picture', 'cut_macros.inc', 'draw_ticks(); dusk_tick > 0;', 'draw_ticks() > 0; dusk_tick > 0;'),
    ('a step too many before a use', 'cut_macros.inc', 'dusk_tick > 1;', 'dusk_tick > 0;'),
    ('a looping frame per picture', 'cut_loop.inc', '* game_clock::original_frames()', ''),
    ('the original level pass', 'cut_level.inc', '!dNativeLogic::g_tickDraws', 'false'),
    ('a draw\'s mark used up by the wrong pass', 'cut_level.inc', '!dNativeLogic::g_tickDraws', 'dNativeLogic::g_tickDraws'),
    ('an execute\'s mark kept too', 'cut_level.inc', 'dNativeLogic::g_execProcess == NULL', 'true'),
    ('a blend that forgets the skipped poses', 'cut_morf.inc', 'if (mNativePoseSkipped)', 'if (false)'),
    ('a blend that always goes back', 'cut_morf.inc', 'if (mNativePoseSkipped)', 'if (true)'),
    ('every tick of a picture on the last counter', 'cut_rain.inc', 'IF_DUSK(- l_ticksBehind)', ''),
    ('a rain step per picture', 'cut_rain.inc', 'dusk::game_clock::draw_ticks() - 1', '0'),
    ('a ripple only on a drawn tick', 'cut_ripple.inc', '< dusk::game_clock::draw_ticks()', '== 0'),
    ('the logo\'s tick only when drawn', 'cut_logo.inc', 'mTimer <= 90 && mTimer + dusk::game_clock::draw_ticks() > 90', 'mTimer == 90'),
]


def build(cuts, folder, extra):
    folder.mkdir()
    for name, text in cuts.items():
        (folder / name).write_text(text)
    out = folder / 'test'
    result = subprocess.run([shutil.which('clang++') or 'clang++', *FLAGS, *extra, '-I', str(folder),
                             str(TESTS / 'draw_tick_steps_test.cpp'), '-o', str(out)],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=120)
    if result.returncode:
        raise SystemExit('the test does not compile:\n' + result.stdout[-3000:])
    return out


def run(test, runs):
    return subprocess.run([str(test), str(runs)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=300)


def blank_comments(text):
    """`text` with comments and strings blanked, offsets kept."""
    pattern = r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\''
    return re.sub(pattern, lambda m: re.sub(r'[^\n]', ' ', m.group()), text, flags=re.S)


def repeated(text, at):
    """The statement after a macro that ends at `at`: to its `;`, or its last block with the `else` after it."""
    depth = 0
    for i in range(at, len(text)):
        c = text[i]
        if c in '({':
            depth += 1
        elif c in ')}':
            depth -= 1
            if c == '}' and depth == 0 and not re.match(r'\s*else\b', text[i + 1:i + 200]):
                return text[at:i + 1]
        elif c == ';' and depth == 0:
            return text[at:i + 1]
    raise SystemExit('unterminated statement after a tick macro')


def check_uses():
    """Every use of the macros in the game's sources; returns their number and that of the files."""
    uses, stepping, files = [], set(), 0
    for path in sorted((SOURCE / 'src').rglob('*')):
        if path.suffix not in ('.cpp', '.h', '.inc') or not path.is_file():
            continue
        raw = path.read_text(errors='replace')
        if not MACRO.search(raw):
            continue
        text = blank_comments(raw)
        sites = [m for m in MACRO.finditer(text)]
        if not sites:
            continue
        files += 1
        # An .inc is part of a .cpp, which includes the clock for it.
        if path.suffix != '.inc' and not re.search(r'#include "dusk/(game_clock|interp/user_interface)\.h"', raw):
            raise SystemExit(f'{path.relative_to(ROOT)} uses a tick macro and does not include dusk/game_clock.h')
        for site in sites:
            uses.append((path, text.count('\n', 0, site.start()) + 1, repeated(text, site.end())))
            opened = [m for m in re.finditer(r'^[A-Za-z_][^\n;{}]*?([\w~]+)\s*\([^;{}]*\)\s*(?:const\s*)?\{', text, re.M)
                      if m.start() < site.start()]
            if opened:
                stepping.add(opened[-1].group(1))
    # Names too common to say which function they call.
    stepping -= {'draw', 'update', 'Draw', 'Execute', 'execute'}
    for path, number, statement in uses:
        twice = stepping & set(re.findall(r'\b(\w+)\s*\(', statement))
        if twice:
            raise SystemExit(f'{path.relative_to(ROOT)}:{number} repeats {", ".join(sorted(twice))}, which repeats its own steps')
    return len(uses), files


def check_pairs():
    """Sites that must stay together, by their text."""
    demo, fairy = read('src/d/actor/d_a_demo00.cpp'), read('src/d/actor/d_a_npc_fairy.cpp')
    rain = read('src/d/d_kankyo_rain.cpp')
    demo = function(demo, 'int daDemo00_c::actPerformance(')
    fairy = function(fairy, 'int daNpc_Fairy_c::Execute() {')
    ease = r'cLib_addCalc\)?\(\s*&%s, sp5C, 0\.5f, 0\.1f, 0\.01f\);'
    for good, what in (
        (demo.rfind('mpModelMorf->play(') < demo.find('mpModelMorf->nativePoseSkipped(J3DModel::sNativeTickNoDraw)'),
         'd_a_demo00.cpp tells its blend about undrawn ticks after each play'),
        (0 < fairy.find('mFairyFeather.playAnm()') < fairy.find('mpMorf->nativePoseSkipped(J3DModel::sNativeTickNoDraw)'),
         'd_a_npc_fairy.cpp tells the wings\' blend about undrawn ticks after each play'),
        (re.search(r'DUSK_EACH_TICK DUSK_DESKTOP_ORIGINAL\(dusk::vdt::present_addCalc, ' + ease % r'effect->field_0x2c', rain) and
         re.search(r'for \(int tick = in\.ticks; tick > 0; tick--\) \{\s*' + ease % 'glow', rain) and
         'in.ticks = dusk::game_clock::draw_ticks();' in rain,
         'd_kankyo_rain.cpp eases the mist\'s glow by the same steps in the draw and in core 3\'s job'),
    ):
        if not good:
            raise SystemExit('no longer true: ' + what)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--runs', type=int, default=600)
    parser.add_argument('--no-mutants', action='store_true')
    args = parser.parse_args()
    uses, files = check_uses()
    check_pairs()
    cuts = cut()
    with tempfile.TemporaryDirectory(prefix='dusk-draw-ticks-') as tmp:
        tmp = Path(tmp)
        result = run(build(cuts, tmp / 'real', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all']), args.runs)
        print(result.stdout, end='')
        if result.returncode:
            raise SystemExit(1)
        missed = []
        for index, (fault, name, old, new) in enumerate([] if args.no_mutants else MUTANTS):
            if old not in cuts[name]:
                raise SystemExit(f'planted fault {fault!r}: its text is gone from {name}')
            faulty = {**cuts, name: cuts[name].replace(old, new)}
            if run(build(faulty, tmp / str(index), ['-O1']), args.runs).returncode == 0:
                missed.append(fault)
        if missed:
            raise SystemExit('planted faults not caught: ' + ', '.join(missed))
    print(f'draw tick steps: {uses} uses in {files} files, {0 if args.no_mutants else len(MUTANTS)} planted faults caught')


if __name__ == '__main__':
    main()
