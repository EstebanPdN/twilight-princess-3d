#!/usr/bin/env python3
"""Fogged materials without room for their fog, written so that it fits in their own draw.

The fog takes a combiner stage and an input. Without them the renderer draws an opaque
surface a second time, with all its triangles, and leaves the fog out where the surface
blends (fog_mode.hpp fogRoute). For each form every pair of the two bytes that decide
its picture goes through the GameCube's integer TEV and through the native stages, with
a byte after each stage. The new program may not be wrong more often than the one it
replaces, and for the surfaces of a room it must give the same bytes.
Also checked: the programs for the triangles with one alpha in their three vertices, that
for vertices which hold their alpha as their colour, and the materials that must keep
their program. --table prints both programs for each material listed.
"""
import argparse
import copy
import hashlib

import j3d_native_materials as native
from j3d_material_source import materials
from test_j3d_native_materials import source_fixture

OPTIONS = dict(allow_normalized_arithmetic=True, preserve_color_parameters=True, allow_native_temporaries=True, allow_multipass=True)
BASE = list(materials(source_fixture()))[0]
WHITE, GREY = (255, 255, 255, 255), (128, 128, 128, 255)
KEEP = (0, 0, 0, 1, 0)
UV0, UV1, TOON = (1, 4, 60, 255), (1, 4, 33, 255), (10, 19, 60, 255)
OVER, TIMES, OPAQUE = (1, 4, 5, 3), (1, 2, 0, 3), (0, 1, 0, 3) # source alpha, one minus source alpha; picture x source
ANY, POSITIVE, HALF = (7, 0, 1, 7, 0), (6, 0, 0, 3, 255), (6, 128, 0, 3, 255)


def water(selector):
    """(K + image 0 x vertex colour) / 2 against image 1, plus K1."""
    return [((15, 8, 10, 14), (0, 0, 3, 0, 0), (7, 6, 5, 7), KEEP, 0, 4, selector, 31),
            ((8, 0, 12, 14), (8, 3, 0, 1, 0), (7, 7, 7, 0), KEEP, 1, 255, 13, 28)]


def magnet(alpha_scale):
    return [((2, 14, 8, 15), KEEP, (7, 7, 7, 7), KEEP, 2, 255, 12, 30), ((15, 0, 8, 15), KEEP, (7, 6, 4, 7), KEEP, 0, 255, 19, 19),
            ((8, 13, 14, 0), (8, 3, 0, 1, 0), (7, 0, 6, 7), (0, 0, alpha_scale, 1, 0), 1, 255, 14, 31)]


SHADE = (15, 12, 14, 8), (0, 0, 0, 1, 3), (7, 7, 7, 0), KEEP, 1, 255, 17, 28 # the shadow of the clouds
EDGE = [((14, 6, 0, 2), (0, 0, 2, 1, 0), (7, 7, 7, 0), KEEP, 255, 255, 12, 31), ((4, 0, 1, 15), KEEP, (7, 7, 7, 0), KEEP, 255, 4, 12, 28)]
CLOUDS = [((15, 8, 10, 15), KEEP, (4, 7, 6, 5), KEEP, 0, 4, 0, 31), SHADE, *EDGE]
# (stages: colour, operation, alpha, operation, image, raster, konst selectors), generators, blend, alpha test, depth write
FORMS = {
    # Drawn twice: the ground and the walls of rooms.
    'shore': (CLOUDS, (UV0, (0, 0, 33, 255)), OPAQUE, ANY, 1),
    'castle': ([CLOUDS[0], ((14, 8, 0, 2), (0, 0, 2, 1, 0), (7, 7, 7, 0), KEEP, 1, 255, 12, 28), ((4, 0, 1, 15), KEEP, (7, 7, 7, 0), KEEP, 255, 255, 12, 31)],
               (UV0, UV0), OPAQUE, ANY, 1),
    'withering': ([((14, 8, 10, 2), (0, 0, 2, 1, 3), (7, 5, 4, 7), (0, 0, 0, 1, 3), 0, 4, 12, 31), ((14, 8, 10, 2), (0, 0, 2, 1, 2), (7, 5, 4, 7), KEEP, 1, 4, 12, 28),
                   ((8, 14, 12, 15), (8, 3, 0, 1, 0), (0, 3, 6, 7), KEEP, 2, 4, 29, 29), ((6, 4, 0, 15), (0, 0, 0, 0, 0), (5, 7, 7, 7), (0, 0, 0, 0, 0), 255, 4, 12, 28)],
                  (UV0, UV0, UV0), OPAQUE, ANY, 1),
    'rock': ([((15, 8, 10, 15), KEEP, (7, 5, 4, 7), KEEP, 0, 4, 0, 0), SHADE, ((15, 8, 0, 15), KEEP, (7, 7, 7, 0), KEEP, 2, 255, 12, 28),
              ((14, 6, 0, 2), (0, 0, 2, 1, 0), (7, 6, 0, 7), KEEP, 255, 255, 12, 28)], ((1, 4, 30, 255), (0, 0, 33, 255), UV0), OPAQUE, ANY, 1),
    'warp': ([((15, 8, 10, 15), KEEP, (7, 4, 5, 7), KEEP, 0, 4, 12, 28), ((15, 8, 14, 0), (0, 0, 2, 1, 0), (5, 7, 7, 7), KEEP, 1, 4, 13, 28),
              ((15, 8, 13, 0), (0, 0, 3, 0, 0), (5, 7, 7, 7), KEEP, 2, 4, 12, 28)], (UV0, UV0, (1, 1, 36, 255)), OPAQUE, ANY, 1),
    # The fishing hole's: a stage less where konst 0 is a known black (j3d_native_materials.py BLACK_KONST0).
    'pond': ([((15, 8, 10, 15), KEEP, (7, 5, 4, 7), KEEP, 0, 4, 0, 0), ((15, 12, 14, 8), (0, 0, 0, 1, 3), (7, 7, 7, 0), (0,)*5, 1, 255, 17, 28),
              ((14, 6, 0, 2), (0, 0, 2, 1, 2), (7, 6, 0, 7), (0,)*5, 255, 255, 12, 31), ((15, 0, 6, 15), (0, 0, 2, 1, 0), (5, 7, 7, 7), (0,)*5, 255, 4, 12, 28),
              ((4, 0, 8, 15), KEEP, (5, 7, 7, 7), (0,)*5, 2, 4, 12, 28)], (UV0, (0, 0, 33, 255), UV0), OPAQUE, ANY, 1),
    # The magnetic rock of the Goron Mines: a stage less where the colour of its vertices is a constant.
    'magnet rock': ([((15, 14, 11, 8), (0, 0, 0, 1, 3), (4, 7, 7, 7), KEEP, 0, 4, 14, 31), ((15, 5, 8, 4), (0, 0, 1, 1, 0), (0, 7, 7, 7), KEEP, 1, 255, 12, 28),
                     ((15, 6, 0, 6), KEEP, (0, 7, 7, 7), KEEP, 255, 255, 12, 28), ((15, 14, 8, 0), KEEP, (7, 6, 0, 7), KEEP, 1, 255, 13, 31),
                     ((15, 10, 0, 15), KEEP, (0, 7, 7, 7), (0,)*5, 255, 4, 13, 28)], (UV0, (1, 1, 33, 255)), OPAQUE, ANY, 1),
    # One factor for the whole draw: cut out by an alpha test, which no second draw follows.
    'planks': ([((15, 8, 10, 15), (0, 0, 2, 1, 0), (7, 5, 4, 7), KEEP, 0, 4, 12, 31), ((15, 2, 8, 15), (0, 0, 0, 1, 3), (7, 5, 4, 7), (0, 0, 0, 1, 3), 1, 4, 12, 28),
                ((15, 8, 6, 0), KEEP, (7, 7, 7, 0), KEEP, 2, 4, 12, 28)], (UV0, UV0, (1, 4, 36, 255)), OPAQUE, HALF, 1),
    # Left out: they blend.
    'water': (water(1), (UV0, UV1), TIMES, ANY, 0),
    'water, live K0': (water(28), (UV0, UV1), TIMES, ANY, 0),
    'cloud wall': (CLOUDS, (UV0, (0, 0, 33, 255)), OVER, ANY, 0),
    'wound': ([((8, 14, 4, 6), (8, 3, 0, 1, 0), (7, 2, 4, 7), KEEP, 0, 4, 29, 31), ((15, 14, 8, 0), KEEP, (7, 4, 0, 7), KEEP, 0, 4, 14, 28),
               ((15, 9, 0, 15), KEEP, (7, 6, 0, 7), KEEP, 0, 255, 12, 31)], (UV0,), OVER, ANY, 0),
    'spell': ([((14, 8, 10, 2), (0, 0, 2, 1, 0), (7, 6, 4, 7), KEEP, 0, 4, 12, 31), ((8, 13, 14, 0), (8, 3, 0, 1, 0), (7, 7, 7, 0), KEEP, 1, 4, 13, 30)],
              (UV0, UV1), OVER, ANY, 0),
    'bottle': ([((2, 14, 8, 15), KEEP, (4, 7, 7, 7), KEEP, 1, 255, 12, 30), ((15, 4, 0, 15), KEEP, (4, 7, 7, 0), KEEP, 0, 255, 12, 31),
                ((15, 14, 1, 0), KEEP, (2, 6, 0, 7), KEEP, 255, 255, 19, 30)], ((0, 1, 30, 255), TOON), OVER, POSITIVE, 0),
    'lens': ([((2, 14, 8, 15), KEEP, (7, 7, 7, 7), KEEP, 2, 255, 12, 28), ((15, 8, 0, 15), KEEP, (7, 6, 4, 7), KEEP, 0, 255, 12, 31),
              ((8, 13, 14, 0), (8, 3, 0, 1, 0), (0, 7, 7, 7), KEEP, 1, 255, 30, 28)], (UV0, (1, 1, 33, 255), TOON), OVER, HALF, 1),
    'magnet, outside': (magnet(0), (UV0, UV1, TOON), OVER, POSITIVE, 1),
    'magnet, inside': (magnet(3), (UV0, UV1, TOON), OVER, POSITIVE, 0),
}
BLACK, BLUE = (0, 0, 0, 255), (55, 55, 55, 255)
MILKY = (200, 200, 210, 255)
CLIFF = (BLACK, BLACK, WHITE, (255, 255, 255, 150)), (BLACK, (89, 178, 255, 255), WHITE)
# Their vertices all have alpha 255 and take it unlit (j3d_native_geometry.py vertex_alphas).
SOLID = 'withering', 'rock', 'warp', 'pond', 'planks'
# Or they are all white, with any alpha (vertex_colours).
PLAIN = 'magnet rock',
# Where, material, form, konst 0 to 3, colour registers 0 to 2.
DISC = [
    *(('F_SP115 R00', f'aa_MA16_{name}', 'shore', *CLIFF) for name in ('IwaGake1_v', 'bou1_v_x')),
    ('R_SP107 R02', 'aa_MA16_ZcastleAll_v_x', 'castle', *CLIFF),
    # The room's model.brk moves the alpha of their second constant: between the two images here.
    *((place, 'aa_MA12_Wall_DK_v', 'withering', (BLACK, (255, 255, 255, 100), WHITE, WHITE), (BLACK, WHITE, WHITE)) for place in ('D_MN05A R50', 'D_MN08D R53')),
    ('F_SP112 R01', 'aa_MA00_IwaKabe_v', 'rock', (BLACK, BLACK, WHITE, WHITE), (BLACK, WHITE, WHITE)),
    # Winter's register 0 (d_a_bg.cpp fishing_hole_season).
    *((place, 'aa_MA00_Gake_v', 'pond', (BLACK, (90, 0, 0, 255), WHITE, WHITE), ((18, 17, 25, 255), WHITE, WHITE)) for place in ('F_SP127 R00', 'R_SP127 R00')),
    *((place, name, 'magnet rock', (BLACK, (0, 25, 20, 0), (*glow, 255), WHITE), (BLACK, (32, 32, blue, 48), BLACK)) for place, name, glow, blue in (
        ('D_MN04 R06', 'aa_magnestone_v_x', (20, 40, 36), 46), ('D_MN04 R04', 'aa_Magnet_v_x', (18, 36, 32), 45), ('D_MN04 R05', 'aa_Magnet_v_x', (0, 1, 1), 32),
        ('D_MN04 R13', 'aa_magnet_v_x', (20, 41, 38), 47), ('D_Marm', 'cc_Magne_v_x', (9, 18, 16), 38), ('MagLiftL', 'magne_v', (11, 22, 20), 40))),
    ('Lv6Warp', 'aa_wrp_bel_v', 'warp', (WHITE, BLACK, WHITE, WHITE), (WHITE, WHITE, WHITE)),
    ('@bg0024', 'aa_maro_ita_v', 'planks', (BLACK, WHITE, WHITE, WHITE), ((0, 50, 60, 255), WHITE, WHITE)),
    ('F_SP108 R01', 'cg_MA09_water_v', 'water', ((0, 255, 255, 255), (235, 255, 245, 255), WHITE, WHITE), (WHITE, BLUE, WHITE)),
    ('F_SP108 R04', 'cc_MA02_Water_v', 'water', ((0, 255, 255, 255), (170, 150, 160, 255), WHITE, WHITE), (WHITE, BLUE, WHITE)),
    *((place, name, 'water', ((0, 255, 255, 255), MILKY, WHITE, WHITE), (WHITE, BLUE, WHITE)) for place, name in (
        ('Obj_otubo', 'cc_MA02_Water_v'), ('F_SP124 R00', 'cd_MA09_MeraWater_v'), ('@bg0020', 'cd_MA09_MeraWater_v'),
        ('F_SP128 R00', 'cc_MA09_water_v'), ('@bg003a', 'cc_MA03_water_v'))),
    ('D_MN08D R53', 'cc_MA09_MeraWater_v', 'water, live K0', ((0, 255, 255, 128), MILKY, WHITE, WHITE), (WHITE, BLUE, WHITE)),
    *((place, 'aa_MA16_IwaKabe_v_x', 'cloud wall', *CLIFF) for place in ('@bg0032', '@bg0033')),
    *((place, 'gnd_injury_m', 'wound', (BLACK, (255, 255, 255, edge), (157, 133, 194, 107), WHITE), ((0, 0, 0, 0), (230, 230, 230, 255), (*glow, 255)))
      for place, edge, glow in (('B_gnd', 220, (81, 105, 31)), ('gnd', 165, (46, 40, 0)), ('Demo27_01', 191, (54, 89, 35)), ('Demo29_00', 165, (46, 40, 0)))),
    # The game raises its last constant's alpha from 0 while the words show.
    ('Obj_cs_f', 'cs_f_spell_word_m', 'spell', (BLACK, (108, 160, 0, 255), WHITE, (255, 255, 255, 200)), (BLACK, WHITE, WHITE)),
    *((f'itemmdl vbin{c}', 'SC_inside', 'bottle', (WHITE, (220, 160, 32, 255), WHITE, (60, 255, 255, 255)), (GREY, (150, 240, 225, 100), WHITE)) for c in 'bgrx'),
    ('itemmdl vboxn', 'SC_Vbox_lens', 'lens', (WHITE, WHITE, (255, 255, 255, 50), WHITE), (GREY, WHITE, WHITE)),
    ('itemmdl vtele', 'SC_Vtele_lens', 'lens', (WHITE, WHITE, (255, 255, 255, 50), WHITE), (GREY, WHITE, WHITE)),
    ('itemmdl vmags', 'VmagS_0_out_v', 'magnet, outside', (WHITE, WHITE, (255, 60, 60, 255), (162, 255, 255, 255)), (GREY, WHITE, WHITE)),
    ('itemmdl vmags', 'VmagS_2_in_v', 'magnet, inside', (WHITE, WHITE, WHITE, (162, 255, 255, 255)), (GREY, WHITE, WHITE)),
]


def inputs(form):
    """Texels of the images and the vertex colour for a pair of bytes, as expressions of p and q:
    q is the image the compare reads (or an alpha), and no two channels are alike."""
    p, q = ('p', '255-p', 'p>>1', 'p'), ('q', '255-q', 'q>>1', 'q')
    if form.startswith('water'):
        return [p, q], (255,)*4
    if form in ('cloud wall', 'shore', 'castle'):
        return [(*p[:3], 'q'), ('q', 'q>>1', '255-q', 255)], (255, 200, 90, 100)
    if form in SOLID:
        return [p, ('p>>1', '255-p', 'p', 255), ('q',)*4] if form == 'withering' else [(*p[:3], 'q'), q, (200, '255-p', 'q', 255)], (255, 200, 90, 255)
    if form in PLAIN:
        return [(*p[:3], 'q'), q], (*WHITE[:3], 100)
    if form == 'wound':
        return [('p', 'p', 'p', 'q')], (255,)*4
    if form == 'spell':
        return [p, q], (255, 128, 60, 255)
    if form == 'bottle':
        return [(0, 0, 0, 'q'), (*p[:3], '255-p>>1')], (255,)*4
    return [p, q, (200, 100, 30, 255)], (255,)*4


def source(row):
    """The material as j3d_material_source reads it."""
    place, name, form, konst, registers = row
    stages, generators, blend, test, write = FORMS[form]
    m = copy.deepcopy(BASE)
    m['stages'] = [dict(rgb=rgb, rgb_op=rop, alpha=alpha, alpha_op=aop, texture_slot=image, coordinate=image, raster=raster, konst_color_selector=ks,
                        konst_alpha_selector=ka, raster_swap=(0, 1, 2, 3), texture_swap=(0, 1, 2, 3)) for rgb, rop, alpha, aop, image, raster, ks, ka in stages]
    m.update(textures=[*range(len(generators))] + [None]*(8-len(generators)), generators=list(generators), konst=list(konst), registers=[*registers, (0, 0, 0, 0)])
    m['states'] = dict(m['states'], blend=blend, alpha=(*test, 255, 255, 255), depth=(1, 3, write, 255), early_depth=0, cull=2, fog=(2,) + (0,)*43)
    return m


def compiled(lines, result):
    scope = {}
    exec('def program(p, q):\n    ' + '\n    '.join(lines) + '\n    return ' + result, scope)
    return scope['program']


def gamecube(m, texels, vertex):
    """The TEV in integers: three operands of a byte, a fourth of eleven bits, one rounding (as Dolphin's software renderer)."""
    value = [['p'], *([str(c) for c in r] for r in m['registers'][:3])]
    lines = []
    konst = lambda code, n: str(((8-code)*255+4)//8 if code < 8 else m['konst'][code-12][n] if code < 16 else m['konst'][(code-16) % 4][(code-16)//4])
    for k, s in enumerate(m['stages']):
        texel = [str(c) for c in texels[s['texture_slot']]] if s['texture_slot'] < 8 else ['0']*4
        new = {}
        for lane, channels in (('rgb', (0, 1, 2)), ('alpha', (3,))):
            op, bias, scale, clamp, target = s[lane+'_op']
            for n in channels:
                def argument(code, n=n):
                    if lane == 'alpha':
                        return value[code][3] if code < 4 else texel[3] if code == 4 else str(vertex[3]) if code == 5 else konst(s['konst_alpha_selector'], 3) if code == 6 else '0'
                    if code < 8:
                        return value[code//2][3 if code & 1 else n]
                    return {8: texel[n], 9: texel[3], 10: str(vertex[n]), 11: str(vertex[3]), 12: '255', 13: '128', 15: '0'}[code] if code != 14 else konst(s['konst_color_selector'], n)
                a, b, c, d = (argument(code) for code in s[lane])
                name = f'v{k}{n}'
                if op >= 8:
                    assert op == 8 and lane == 'rgb' # R8 greater: red decides for the three
                    lines.append(f'{name} = ({d}) + (({c}) & 255 if (({argument(s[lane][0], 0)}) & 255) > (({argument(s[lane][1], 0)}) & 255) else 0)')
                else:
                    left = scale if scale < 3 else 0
                    lines.append(f'c = ({c}) & 255; c += c >> 7')
                    lines.append(f'mix = (((({a}) & 255)*(256-c) + (({b}) & 255)*c << {left}) + {0 if scale == 3 else 127 if op else 128}) >> 8')
                    lines.append(f'{name} = ((({d}) + {[0, 128, -128][bias]} << {left}) {"-" if op else "+"} mix) >> {int(scale == 3)}')
                if clamp:
                    lines.append(f'{name} = 0 if {name} < 0 else 255 if {name} > 255 else {name}')
                new[target, n] = name
        for (target, n), name in new.items():
            value[target] = [name if c == n else old for c, old in enumerate((value[target]*4)[:4])]
    return compiled(lines, '(' + ', '.join(f'min(255, max(0, {v}))' for v in value[0]) + ')')


def pica(m, record, bindings, texels, vertex):
    """The native stages, rounded to a byte after each one."""
    vectors = [*m['registers'][:3], *m['konst']]
    previous, kept, waiting, lines = ['0']*4, ['0']*4, ['0']*4, []
    for k, s in enumerate(record['stages']):
        constant = [str(s['constant'] >> 8*n & 255) for n in range(4)]
        for n, binding in enumerate(s.get('constant_bindings', ())):
            if binding:
                constant[n] = str(vectors[(binding-1)//4][(binding-1) % 4])
        out = []
        for lane, channels in (('rgb', (0, 1, 2)), ('alpha', (3,))):
            for n in channels:
                a, b, c = ('', '', '')
                read = []
                for origin, operand in zip(s[lane], s[lane+'_operand']):
                    values = {'primary': [str(v) for v in vertex], 'previous': previous, 'buffer': kept, 'constant': constant}.get(origin)
                    if values is None:
                        values = [str(v) for v in texels[bindings[int(origin[-1])]['coordinate']]]
                    inverse = operand.startswith('oneMinus')
                    channel = operand[8:].lower() if inverse else operand
                    v = values[n if channel == 'color' else ('red', 'green', 'blue', 'alpha').index(channel)]
                    read.append(f'(255-({v}))' if inverse else f'({v})')
                a, b, c = read
                formula = {'replace': a, 'modulate': f'{a}*{b}/255', 'add': f'{a}+{b}', 'subtract': f'{a}-{b}', 'addSigned': f'{a}+{b}-128',
                           'interpolate': f'({a}*{c}+{b}*(255-{c}))/255', 'multiplyAdd': f'{a}*{b}/255+{c}', 'addMultiply': f'min(255, {a}+{b})*{c}/255'}[s[lane+'_function']]
                name = f'v{k}{n}'
                lines.append(f'{name} = ({formula})*{1 << s[lane+"_scale"]}')
                lines.append(f'{name} = 0 if {name} < 0 else 255 if {name} > 255 else int({name}+.5)')
                out.append(name)
        previous, kept = out, list(waiting) # What stage k keeps shows at stage k + 2.
        for n in range(4):
            if record.get('buffer_rgb_mask' if n < 3 else 'buffer_alpha_mask', 0) >> k & 1:
                waiting[n] = out[n]
    return compiled(lines, '(' + ', '.join(previous) + ')')


def answers(m, record, bindings, texels, vertex, reach=None):
    """(pairs more than two bytes away from the GameCube, worst, mean) over the 65,536.
    With a reach, a wrong answer has to lie between the GameCube's own for bytes that
    close: a compare may turn a step early, and nothing else may be wrong."""
    truth, mine = gamecube(m, texels, vertex), pica(m, record, bindings, texels, vertex)
    wrong = worst = total = 0
    for p in range(256):
        for q in range(256):
            away = max(abs(a-b) for a, b in zip(truth(p, q), mine(p, q)))
            if away > 2 and reach:
                near = [truth(min(255, max(0, p+x)), min(255, max(0, q+y))) for x in (-reach, 0, reach) for y in (-reach, 0, reach)]
                assert all(min(n)-4 <= v <= max(n)+4 for v, *n in zip(mine(p, q), *near)), (p, q, truth(p, q), mine(p, q)) # 4: a byte's rounding, times 4
            wrong += away > 2
            worst = max(worst, away)
            total += away
    return wrong, worst, total/65536


def converted(m, alphas={None: 3000}, black=False, colours=()):
    """(records, rows) as the game's models are converted, for a file that holds this material
    and triangles whose vertices have these alphas and colours (j3d_native_geometry.py
    vertex_alphas, vertex_colours). black: the game keeps its konst 0 black (BLACK_KONST0)."""
    data = source_fixture()
    kept = native.materials, native.vertex_alphas, native.vertex_colours, native.BLACK_KONST0
    native.materials, native.vertex_alphas, native.vertex_colours = lambda data: iter([m]), lambda data, material: alphas, lambda data, material: colours
    native.BLACK_KONST0 = {hashlib.sha256(data).hexdigest(): (m['source_material'],)} if black else {}
    native.converted.cache_clear() # one file, another material each time
    try:
        return native.convert(data, **OPTIONS)[1]
    finally:
        native.converted.cache_clear()
        native.materials, native.vertex_alphas, native.vertex_colours, native.BLACK_KONST0 = kept


def check(row):
    """What both programs answer, once the rule changed nothing but the stages."""
    m, form = source(row), row[2]
    old, before = native.compile_material(m, **OPTIONS)
    assert not before['passes'] and not native.exact_fog(old['stages'], before['bindings']), (row, 'fits without the rule')
    result = converted(m, {255: 3000} if form in SOLID else {None: 3000}, form == 'pond', {WHITE[:3]} if form in PLAIN else ())
    record, after = result['records'][0], result['materials'][0]
    assert len(result['records']) == 1 and native.exact_fog(record['stages'], after['bindings']), (row, 'no room for its fog')
    if form in PLAIN: # With one alpha as well (MagLiftL): that one read as a constant too would cost a stage.
        assert converted(m, {255: 3000}, colours={WHITE[:3]})['records'] == [record], row
    state = lambda r: {k: v for k, v in r.items() if k != 'stages' and 'buffer' not in k}
    assert state(record) == state(old) and after['bindings'] == before['bindings'], row
    texels, vertex = inputs(form)
    today = answers(m, old, before['bindings'], texels, vertex)
    if m['states']['blend'] == OPAQUE: # Another program for a room, never another picture.
        was, now = pica(m, old, before['bindings'], texels, vertex), pica(m, record, after['bindings'], texels, vertex)
        assert all(was(p, q) == now(p, q) for p in range(256) for q in range(256)), row
    ramp = any('32-level ramp' in note for note in after['approximations'])
    new = answers(m, record, after['bindings'], texels, vertex, 8 if ramp else 1)
    # A live constant leaves no stage to double the other side: that water's compare is a ramp now.
    assert new[0] <= (320 if form == 'water, live K0' else today[0]), (row, today, new)
    return today, new, f'{len(old["stages"])} -> {len(record["stages"])} stages', after['approximations']


def kept():
    """What must keep its program: no fog, no other program, or one only with a coarser compare
    where the surface is opaque (a second draw fogs that one exactly, unless an alpha test cuts it out)."""
    cases = {'no fog': source(DISC[0])}
    cases['no fog']['states']['fog'] = (0,)*44
    live = next(row for row in DISC if row[2] == 'water, live K0')
    for why, test in (('second draw', ANY), ('cut out', HALF)):
        cases[why] = source(live)
        cases[why]['states'].update(blend=OPAQUE, depth=(1, 3, 1, 255), alpha=(*test, 255, 255, 255))
    FORMS['glass'] = ([((4, 14, 8, 15), (0, 0, 2, 1, 0), (7, 7, 7, 7), KEEP, 0, 255, 14, 16), ((0, 14, 8, 15), KEEP, (5, 7, 7, 7), KEEP, 1, 4, 13, 28),
                       ((6, 14, 8, 0), KEEP, (5, 7, 7, 7), KEEP, 0, 4, 15, 28)], (UV0, (1, 1, 33, 255)), OVER, ANY, 0)
    cases['no room'] = source(('Always', 'aa_D_hutk_glass_v_x', 'glass', (BLACK, (50, 81, 78, 255), (0, 95, 83, 255), (192, 83, 0, 255)), (BLACK, (0, 15, 25, 255), BLACK)))
    # Three images and a vertex alpha that varies: the fog finds no input.
    cases['alpha in use'] = source(next(row for row in DISC if row[2] == 'rock'))
    for why, m in cases.items():
        old = native.compile_material(m, **OPTIONS)[0]
        assert converted(m)['records'] == [old], why
    m = source(next(row for row in DISC if row[2] == 'magnet rock'))
    assert converted(m, colours={WHITE[:3], BLUE[:3]})['records'] == [native.compile_material(m, **OPTIONS)[0]], 'vertices of two colours'
    # Black in its file as well, but not listed: konst 0 stays a live value.
    m = source(next(row for row in DISC if row[2] == 'pond'))
    assert converted(m, {255: 3000})['records'] == [native.compile_material(m, **OPTIONS)[0]], 'konst 0 of any file'


# Two images mixed by the vertex alpha, and the shadow of the clouds or a third image.
BOTH = ((15, 8, 11, 15), KEEP, (7, 7, 7, 6), KEEP, 0, 4, 12, 0), ((8, 15, 11, 0), KEEP, (5, 7, 7, 7), (0,)*5, 2, 4, 12, 28)
LIT = (15, 10, 0, 15), (0, 0, 2, 1, 0), (5, 7, 7, 7), (0,)*5, 255, 4, 12, 28
MIXED = {
    'F_SP109 R00, aa_MA00_wall_v_x': ([*BOTH, SHADE, ((15, 0, 6, 15), KEEP, (5, 7, 7, 7), (0,)*5, 255, 4, 12, 28), LIT], (0, 0, 33, 255)),
    'F_SP121 R10, aa_MA00_Iwa_Suna_Blend_v_x': ([BOTH[0], SHADE, BOTH[1], LIT, ((14, 6, 0, 2), KEEP, (7, 7, 7, 0), (0,)*5, 255, 255, 12, 28)], (0, 0, 33, 255)),
    'D_MN01 R01, aa_wall_v_x': ([((14, 10, 8, 15), (0, 0, 2, 1, 0), (7, 5, 4, 7), KEEP, 0, 4, 12, 0),
                                *(((8, 0, 11, 15), KEEP, (6, 7, 7, 0), KEEP, image, 4, 15, alpha) for image, alpha in ((2, 2), (1, 31)))], (1, 4, 33, 255)),
}


def pieces():
    """Their triangles with one alpha in the three vertices: a program each, with room for its fog and the same bytes."""
    texels = [(*'p 255-p p>>1'.split(), 'q'), ('q', 'q>>1', '255-q', 255), ('p>>1', 'p', '255-p', 255)]
    images = []
    for name, (stages, second) in MIXED.items():
        FORMS['mixed'] = (stages, (UV0, second, (1, 4, 36, 255)), OPAQUE, ANY, 1)
        m = source((*name.split(', '), 'mixed', ((20, 0, 0, 255), (40, 255, 255, 255), WHITE, (0, 35, 38, 255)), ((10, 0, 0, 255), WHITE, (230, 200, 140, 255))))
        old, before = native.compile_material(m, **OPTIONS)
        assert converted(m, {None: 6000, 255: native.ALONE-3})['records'] == [old], 'too few for a draw of their own'
        result = converted(m, {None: 3000, 255: 6000, 0: native.ALONE})
        first, *parts = result['records']
        rows = result['materials'][0]['passes']
        assert first == old and [(r['id'], r['vertex_alpha']) for r in rows] == [(m['id'] | 1 << 16, 255), (m['id'] | 2 << 16, 0)], name
        for record, row in zip(parts, rows, strict=True):
            state = lambda r: {k: v for k, v in r.items() if k not in ('id', 'images', 'stages') and 'buffer' not in k}
            assert record['id'] == row['id'] and state(record) == state(old) and native.exact_fog(record['stages'], row['bindings']), (name, row['vertex_alpha'])
            vertex = (255, 200, 90, row['vertex_alpha'])
            was, now = (pica(m, r, b, texels, vertex) for r, b in ((old, before['bindings']), (record, row['bindings'])))
            assert all(was(p, q) == now(p, q) for p in range(256) for q in range(256)), (name, row['vertex_alpha'])
            assert answers(m, record, row['bindings'], texels, vertex)[0] <= answers(m, old, before['bindings'], texels, vertex)[0], name
            images.append(len(row['bindings']))
    return images


def foam():
    """The foam on Kakariko's spring (F_SP109 R00, cc_MA03_awa_v_x) and a form of it that leaves the colour of its
    vertices unread. It shows three images by the alpha of its vertices, so all of it, near and far, took one factor
    for the fog. With that alpha in the colour of the vertices (j3d_native_geometry.py alpha_as_colour) the fog has
    the alpha's place, and the same bytes come out of as many stages."""
    white, other = WHITE[:3], (255, 250, 255)
    stages = [((15, 10, 12, 15), KEEP, (7, 5, 4, 7), KEEP, 0, 4, 0, 0), ((15, 14, 8, 15), (0, 0, 0, 0, 3), (6, 7, 4, 7), (0, 0, 0, 0, 3), 1, 255, 3, 0),
              ((15, 14, 0, 6), KEEP, (3, 7, 4, 0), (1, 0, 0, 1, 0), 2, 4, 5, 7)]
    unread = [((15, 12, 12, 15), *stages[0][1:]), *stages[1:]]
    texels = [(200, 100, 30, 'p'), (*'p 255-p p>>1'.split(), 'q'), (9, 9, 9, '255-p>>1')]
    # What reads the colour needs the one it had, and a channel that is lit has none to give (vertex_colours).
    for name, form, kept, fits in (('foam', stages, ((), {white, other}), {white}), ('foam, colour unread', unread, ((),), {white, other})):
        FORMS[name] = (form, (UV0, UV1, (1, 4, 36, 255)), (1, 4, 1, 3), ANY, 0)
        m = source(('F_SP109 R00', 'cc_MA03_awa_v_x', name, ((0, 0, 0, 0), WHITE, WHITE, WHITE), ((150, 150, 150, 0), (100, 85, 70, 0), WHITE)))
        old, before = native.compile_material(m, **OPTIONS)
        for colours in kept:
            assert converted(m, colours=colours)['records'] == [old], (name, colours)
        # One alpha is a constant; these vertices stay as they are.
        assert 'alpha_as_colour' not in converted(m, {128: 3000}, colours=fits)['materials'][0], name
        result = converted(m, colours=fits)
        (record,), (row,) = result['records'], result['materials']
        assert row['alpha_as_colour'] and native.exact_fog(record['stages'], row['bindings']) and len(record['stages']) == len(old['stages']), (name, row)
        state = lambda r: {k: v for k, v in r.items() if k != 'stages' and 'buffer' not in k}
        assert state(record) == state(old) and row['bindings'] == before['bindings'], name
        for alpha in (0, 38, 128, 223):
            # 77: the vertex program hands the fog's factor on as the alpha.
            was, now = (pica(m, r, before['bindings'], texels, vertex) for r, vertex in ((old, (*white, alpha)), (record, (alpha, alpha, alpha, 77))))
            assert all(was(p, q) == now(p, q) for p in range(256) for q in range(256)), (name, alpha)
        assert answers(m, old, before['bindings'], texels, (*white, 128))[1] <= 1, name
    return len(record['stages'])


def river():
    """The cliff of Zora's River (F_SP112 R01, aa_MA16_IwaKabe_v_x, 11007 indices): the clouds' wall with a third
    image. It took three passes and a draw for the fog; with its steps in the alpha lane it is one program of six stages."""
    FORMS['river'] = ([CLOUDS[0], ((12, 14, 12, 8), (0, 0, 0, 1, 3), (7, 7, 7, 0), KEEP, 1, 4, 17, 31), ((15, 8, 0, 15), KEEP, (7, 7, 7, 0), KEEP, 2, 4, 12, 0), *EDGE],
                        ((1, 4, 30, 255), (0, 0, 33, 255), UV0), OPAQUE, ANY, 1)
    m = source(('F_SP112 R01', 'aa_MA16_IwaKabe_v_x', 'river', ((0, 0, 0, 0), BLACK, (0, 36, 42, 255), WHITE), ((0, 0, 0, 0), (230, 200, 140, 255), BLACK)))
    assert len(native.compile_material(m, **OPTIONS)[1]['passes']) == 2, 'fits without the rule'
    # convert() asks for it through native_image_pairs.py one_pass, which needs the images of a model.
    record, row = native.compile_material(m, **OPTIONS, crossed=True)
    assert not row['passes'] and not row['approximations'] and len(record['stages']) == 6, row
    # Three images here; the fog has the draw at equal depth to itself (fog_mode.hpp fogOverlayExact).
    texels, vertex = [(*'p 255-p p>>1'.split(), 'q'), ('q', 'q>>1', '255-q', 255), (200, '255-p', 'q', 255)], (255, 200, 90, 100)
    assert (new := answers(m, record, row['bindings'], texels, vertex, 1))[0] <= 700, new
    # Cut out by an alpha test it would lose the draw for its fog, and keeps its passes.
    m['states']['alpha'] = (*HALF, 255, 255, 255)
    try:
        native.compile_material(m, **OPTIONS, crossed=True)
    except native.Unsupported:
        return new
    raise AssertionError('no draw for the fog of a surface cut out by its alpha')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--table', action='store_true', help='every material listed')
    args = parser.parse_args()
    kept()
    done = {}
    for row in DISC:
        if row[2] in done and not args.table:
            continue
        today, new, stages, notes = done[row[2]] = check(row)
        if args.table:
            print(f'{row[0]:14} {row[1]:23} {stages}: {today[0]:5} wrong, worst {today[1]:3}, mean {today[2]:.3f} -> '
                  f'{new[0]:5} wrong, worst {new[1]:3}, mean {new[2]:.3f}', *notes)
    print(f'PASS {len(done)} forms, 65536 pairs each: wrong', ', '.join(f'{form} {today[0]} -> {new[0]}' for form, (today, new, *_) in done.items()),
          f'| the cliff of Zora River in one pass: {river()[0]}',
          f'| {len(MIXED)} mixed grounds, images where the vertex alpha is 255 and 0: {pieces()}',
          f'| the foam of Kakariko, its alpha in the colour of its vertices: {foam()} stages')


if __name__ == '__main__':
    main()
