#!/usr/bin/env python3
"""The draws for alpha tests of two ranges, and for alphas that wrap, against the integer TEV.

Every form the disc has: the GameCube's own arithmetic gives the light one pixel
adds, the PICA stages (rounded to bytes after each one) have to add the same with
all their draws together. At the ends of a range one step of an input decides, so
the native light may be the one of a neighbouring input.
"""
import copy
import itertools
import random

from j3d_material_source import materials
from j3d_native_materials import compile_material
from test_j3d_native_materials import source_fixture

BASE = list(materials(source_fixture()))[0]
ADD, OVER, SOLID = (1, 4, 1, 3), (1, 4, 5, 3), (0, 1, 0, 3)
PREV, REGISTER, TEX, RAS, KONST, ZERO = 0, 2, 4, 5, 6, 7 # GX_CA_APREV, A1, TEXA, RASA, KONST, ZERO


def form(blend, compare, *alpha, konst=(255, 255, 255, 255), register=255, images=(3, 5), colour=None):
    """A material with these alpha stages: (a, b, c, d), (op, bias, scale, clamp), konst selector."""
    m = copy.deepcopy(BASE)
    stages = []
    for n, (args, operation, selector) in enumerate(alpha):
        textured = n < 2 and TEX in args
        rgb, rgb_op = colour[n] if colour else ((15, 15, 15, 10), SUM_COLOUR)
        stages.append(dict(m['stages'][0], rgb=rgb, rgb_op=rgb_op, alpha=args, alpha_op=(*operation, 0),
                           coordinate=n if textured else 255, texture_slot=n if textured else 255, raster=4, raster_swap=(0, 1, 2, 3),
                           texture_swap=(0, 1, 2, 3), konst_color_selector=12, konst_alpha_selector=selector))
    m.update(stages=stages, textures=[*images] + [None]*6, generators=[(1, 4, 60, 255), (1, 5, 60, 255)])
    m['konst'][1] = konst
    m['registers'][1] = (255, 255, 255, register)
    m['states'] = dict(m['states'], blend=blend, alpha=(*compare, 255, 255, 255), depth=(1, 3, 1 if blend is SOLID else 0, 255), early_depth=0,
                       cull=0, fog=(0,)*len(m['states']['fog']))
    return m


SUM_COLOUR = (0, 0, 0, 1, 0)
SUM = (0, 0, 0, 0)          # no clamp: ten bits, the low byte counts
STOP = (0, 0, 0, 1)
PRODUCT = ((ZERO, RAS, TEX, ZERO), SUM, 0)
FORMS = {
    'lake of the spirits, Kakariko: 191 + P': form(ADD, (3, 90, 1, 6, 240), PRODUCT, ((ZERO, PREV, TEX, KONST), SUM, 2)),
    'Ordon, Zora: 191 + P, 100': form(ADD, (3, 100, 1, 6, 240), PRODUCT, ((ZERO, PREV, TEX, KONST), SUM, 2)),
    'stream of Ordon, moved by the producer: 223 + P': dict(form(ADD, (3, 100, 1, 6, 240), PRODUCT, ((ZERO, PREV, TEX, KONST), SUM, 1)), motion_code=3),
    'lake bottom: 191 + P, 120 and 200': form(ADD, (3, 120, 1, 6, 200), PRODUCT, ((ZERO, PREV, TEX, KONST), SUM, 2)),
    'Lake Hylia: 159 + P': form(ADD, (3, 100, 1, 6, 240), PRODUCT, ((ZERO, PREV, TEX, KONST), SUM, 3)),
    'Lake Hylia, second image first: 159 + P': form(ADD, (3, 100, 1, 6, 240), PRODUCT, ((ZERO, PREV, TEX, KONST), SUM, 3), images=(5, 3)),
    'river ring: 159 - P': form(ADD, (3, 60, 1, 6, 240), PRODUCT, ((ZERO, PREV, TEX, KONST), (1, 0, 0, 0), 3)),
    'Lakebed: 2 P': form(ADD, (3, 50, 1, 6, 240), ((TEX, ZERO, ZERO, ZERO), SUM, 0), ((ZERO, TEX, PREV, ZERO), (0, 0, 1, 0), 0)),
    'attic water: P + 132': form(ADD, (3, 120, 1, 6, 230), ((ZERO, KONST, TEX, ZERO), SUM, 0), ((ZERO, PREV, TEX, ZERO), (0, 1, 0, 0), 28),
                                 ((ZERO, KONST, KONST, PREV), SUM, 7)),
    # Its colour, texture x raster + 128, 32-level compare and a tint, reads the constant alpha of the second stage.
    'attic water with its colour': form(ADD, (3, 120, 1, 6, 230), ((ZERO, KONST, TEX, ZERO), SUM, 0), ((ZERO, PREV, TEX, ZERO), (0, 1, 0, 0), 28),
                                        ((ZERO, KONST, KONST, PREV), SUM, 7), images=(2, 3),
                                        colour=(((15, 8, 10, 14), (0, 0, 3, 0, 0)), ((8, 0, 12, 14), (8, 3, 0, 1, 0)), ((15, 4, 0, 15), SUM_COLOUR))),
    'springs: P': form(ADD, (3, 65, 1, 6, 210), ((ZERO, KONST, TEX, ZERO), STOP, 0), ((ZERO, TEX, PREV, ZERO), STOP, 0)),
    'springs, dim: P / 4': form(ADD, (3, 65, 1, 6, 210), ((ZERO, TEX, KONST, ZERO), STOP, 7), ((ZERO, TEX, PREV, ZERO), (0, 0, 1, 1), 0)),
    'Diababa, no clamp at the end: 3/8 P': form(ADD, (3, 50, 1, 6, 87), ((ZERO, TEX, KONST, ZERO), STOP, 5), ((ZERO, TEX, PREV, ZERO), STOP, 0), ((PREV, ZERO, ZERO, ZERO), SUM, 28)),
    'Diababa: 3/8 P': form(ADD, (3, 50, 1, 6, 87), ((ZERO, TEX, KONST, ZERO), STOP, 5), ((ZERO, TEX, PREV, ZERO), STOP, 0)),
    'boomerang: 20 to 50': form(OVER, (6, 20, 0, 3, 50), ((ZERO, RAS, TEX, ZERO), STOP, 0), ((ZERO, PREV, TEX, ZERO), STOP, 0), ((ZERO, REGISTER, PREV, ZERO), SUM, 0)),
    'portal: over 75, under 255': form(SOLID, (4, 75, 0, 1, 255), ((ZERO, TEX, KONST, ZERO), STOP, 29), konst=(255, 255, 255, 200)),
    'hole: over 75, under 200': form(SOLID, (4, 75, 0, 1, 200), ((ZERO, TEX, KONST, ZERO), STOP, 29)),
}
# Three stages make its alpha and three are left: the four values under its upper end are dimmer.
DIMMER = {'boomerang: 20 to 50': .02}


def passed(compare, value):
    f0, r0, op, f1, r1 = compare
    a, b = (bool(f & (1 if value < r else 2 if value == r else 4)) for f, r in ((f0, r0), (f1, r1)))
    return [a and b, a or b, a != b, a == b][op]


def konst(m, selector):
    return ((8 - selector)*255 + 4)//8 if selector < 8 else m['konst'][(selector - 16) % 4][(selector - 16)//4]


def gx(m, ras, *texels):
    """(passes, alpha byte) of the GameCube's combiner."""
    registers = [0] + [r[3] for r in m['registers'][:3]]
    for n, s in enumerate(m['stages']):
        value = lambda code: registers[code] if code < 4 else texels[n] if code == TEX else ras if code == RAS else konst(m, s['konst_alpha_selector']) if code == KONST else 0
        a, b, c, d = (value(code) for code in s['alpha'])
        a, b, c = a & 255, b & 255, c & 255
        negative, bias, scale, clamp = s['alpha_op'][:4]
        c += c >> 7
        mix = ((((a << 8) + (b - a)*c) << (scale if scale < 3 else 0)) + (127 if negative else 128)) >> 8
        out = ((d + [0, 128, -128][bias]) << (scale if scale < 3 else 0)) + (-mix if negative else mix)
        if scale == 3:
            out >>= 1
        registers[0] = max(0, min(255, out)) if clamp else (out + 1024) % 2048 - 1024
    alpha = registers[0] & 255
    return passed(m['states']['alpha'][:5], alpha), alpha


def pica(m, record, ras, *texels):
    """(passes, alpha byte) of one native draw, a byte after every stage."""
    vectors = [r[3] for r in m['registers'][:3]] + [k[3] for k in m['konst']] + [255]
    channels = [list(r) for r in m['registers'][:3]] + [list(k) for k in m['konst']] + [[255]*4]
    previous = kept = waiting = 0
    for n, s in enumerate(record['stages']):
        selector = s.get('constant_bindings', [0]*4)[3]
        constant = channels[(selector - 1)//4][(selector - 1) % 4] if selector else s['constant'] >> 24 & 255
        values = []
        for source, operand in zip(s['alpha'], s['alpha_operand']):
            v = {'primary': ras, 'previous': previous, 'buffer': kept, 'constant': constant, 'texture0': texels[0], 'texture1': texels[1]}[source]
            assert operand in ('alpha', 'oneMinusAlpha')
            values.append((255 - v if operand != 'alpha' else v)/255)
        a, b, c = values
        out = {'replace': a, 'modulate': a*b, 'add': a + b, 'subtract': a - b, 'interpolate': a*c + b*(1 - c), 'addSigned': a + b - 128/255,
               'multiplyAdd': a*b + c, 'addMultiply': min(1, a + b)*c}[s['alpha_function']]*(1 << s['alpha_scale'])
        previous = int(max(0, min(1, out))*255 + .5)
        kept = waiting # the output of stage k shows at stage k + 2
        if record.get('buffer_alpha_mask', 0) >> n & 1:
            waiting = previous
    r = record['alpha_reference']
    return {'always': True, 'lessEqual': previous <= r, 'greaterEqual': previous >= r, 'less': previous < r, 'greater': previous > r,
            'notEqual': previous != r}[record['alpha']], previous


def light(m, draws):
    additive = m['states']['blend'][:3] == (1, 4, 1)
    shown = [a for ok, a in draws if ok]
    if m['states']['blend'][0] == 0:
        return 255 if shown else 0
    return sum(shown) if additive else (shown[0] if shown else 0)


def record_of(m):
    return compile_material(m, allow_normalized_arithmetic=True, preserve_color_parameters=True, allow_native_temporaries=True, allow_multipass=True)[0]


def main():
    rng = random.Random(57)
    for name, m in FORMS.items():
        record, row = compile_material(m, allow_normalized_arithmetic=True, preserve_color_parameters=True, allow_native_temporaries=True, allow_multipass=True)
        records = [record] + [p['record'] for p in row['passes']]
        assert all(len(r['stages']) <= 6 for r in records) and (len(records) == 1 or not record['depth_write'])
        # Every draw has the colour the material had, whatever its alpha needs.
        assert len({repr([(s['rgb_function'], s['rgb'], s['rgb_operand'], s['rgb_scale'], s['constant'] & 0xffffff) for s in r['stages'][:2]]) for r in records}) == 1, name
        assert not any('interval' in a or 'Unclamped' in a for a in row['approximations']), (name, row['approximations'])
        cases = [(rng.randrange(256), rng.randrange(256), rng.randrange(256)) for _ in range(1500)]
        cases += [(255, 255, b) for b in range(256)] + [(255, a, 255) for a in range(256)]
        shown = worst = off = 0
        for ras, a, b in cases:
            got = light(m, [pica(m, r, ras, a, b) for r in records])
            near = [light(m, [gx(m, *(max(0, min(255, v + d)) for v, d in zip((ras, a, b), step)))]) for step in itertools.product((0, -1, 1), repeat=3)]
            error = min(abs(got - v) for v in near)
            shown += near[0] > 0
            worst = max(worst, error)
            off += error > 4
        assert off <= len(cases)*DIMMER.get(name, .005), (name, off, worst)
        print(f'{name}: {len(records)} draw(s) of {[len(r["stages"]) for r in records]} stages, {shown} of {len(cases)} samples show, '
              f'{off} further than 4 of 255, worst {worst}')
    # One comparison and a sum that stops at 255, as every bank had it: the lake's layer never shows.
    m = FORMS['lake of the spirits, Kakariko: 191 + P']
    one = dict(record_of(m), alpha='less', alpha_reference=91, stages=[
        dict(alpha_function='modulate', alpha=['primary', 'texture0', 'primary'], alpha_operand=['alpha']*3, alpha_scale=0, constant=0),
        dict(alpha_function='modulate', alpha=['previous', 'texture1', 'primary'], alpha_operand=['alpha']*3, alpha_scale=0, constant=0),
        dict(alpha_function='add', alpha=['constant', 'previous', 'primary'], alpha_operand=['alpha']*3, alpha_scale=0, constant=191 << 24)])
    one.pop('buffer_alpha_mask', None)
    lost = [b for b in range(256) if light(m, [gx(m, 255, 255, b)]) and not light(m, [pica(m, one, 255, 255, b)])]
    assert len(lost) > 100
    print(f'control: with one comparison {len(lost)} of 256 values of the product lose their light')
    print('PASS alpha ranges')


if __name__ == '__main__':
    main()
