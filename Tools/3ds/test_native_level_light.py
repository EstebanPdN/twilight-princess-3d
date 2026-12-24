#!/usr/bin/env python3
"""The made levels of an image keep the light a draw takes from its alpha.

1. native_level_light.py: the alpha a material leaves, against the exact model
   of the original's stages; what the test and the blend show of it, against
   the words of the GX manual; and the role of an image in materials of every
   form the disc has.
2. The levels of compile_native_texture.cpp, "plain", "spread" and "ramp",
   texel by texel against averages worked out here, and through every threshold.
Then faults are planted in both files, and each must be found.
"""
import random
import struct
import subprocess
import tempfile
import types
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import j3d_native_textures as compiler
import j3d_native_world_mips as world
from test_native_tev_lowering import F, gx_eval, stage, template

ROOT = Path(__file__).resolve().parents[2]
RULE = (ROOT / 'Tools/3ds/native_level_light.py').read_text()
TOOL = (ROOT / 'Tools/3ds/compile_native_texture.cpp').read_text()
NOTHING, STORE = (7, 7, 7, 7), (0, 0, 0, 1, 0)      # an alpha lane without inputs; add, no bias, times one, clamped
ALWAYS, OPAQUE, OVER = (7, 0, 1, 7, 0), (0, 4, 5), (1, 4, 5)


def bti(kind, width, height, texel):
    """An image of one level; texel(x, y) -> (alpha, grey), (r5, g6, b5) for RGB565, or the word of RGB5A3."""
    across, down, _ = compiler.BLOCKS[kind]
    head = bytearray(32)
    head[0] = kind
    struct.pack_into('>HH', head, 2, width, height)
    head[6:8], head[20:22], head[24] = b'\1\1', b'\1\1', 1
    struct.pack_into('>i', head, 28, 32)
    data = bytearray()
    for top in range(0, height, down):
        for left in range(0, width, across):
            for y in range(top, top+down):
                for x in range(left, left+across):
                    value = texel(x, y)
                    if kind == 1:
                        data.append(value[0])
                    elif kind == 2:
                        data.append(value[0] & 240 | value[1] >> 4)
                    elif kind == 3:
                        data += bytes(value[:2])
                    elif kind == 5:
                        data += struct.pack('>H', value)
                    else:
                        data += struct.pack('>H', value[0] << 11 | value[1] << 5 | value[2])
    return bytes(head+data)


def lines(x, y):
    """Thin lines: a row in four at full alpha, the rest nothing."""
    return (255, 255) if (y+x//8) % 4 == 0 else (0, 0)


def cloud(x, y):
    """Soft: every alpha within 135..185, where the steep ramp is a straight line."""
    value = 135 + (x*3+y*5) % 51
    return value, value


def dots(x, y):
    """One texel in sixteen strong, faint ones between."""
    value = 240 if x % 4 == 1 and y % 4 == 2 else 20*((x+y) % 2)
    return value, value


def bars(x, y):
    """Bars as wide as four texels: they lie on the texels of two levels, and halfway on those of the third."""
    return (255, 255) if y % 16 < 4 else (0, 0)


def haze(x, y):
    """Nearly full everywhere: it moves a ramp and leaves it one."""
    value = 220 + (x*3+y*5) % 36
    return value, value


IMAGES = {0: bti(1, 32, 32, lines), 1: bti(1, 32, 32, cloud), 2: bti(3, 32, 32, lambda x, y: (lines(x, y)[0], 90)),
          3: bti(4, 16, 16, lambda x, y: (1, 2, 3)), 4: bti(1, 32, 32, dots), 5: bti(1, 64, 64, bars), 6: bti(1, 32, 32, haze)}


def material(alphas, test=ALWAYS, blend=OPAQUE, textures=(0, 1, 2, 3, 4, 5, 6, None), registers=(), konst=()):
    """A material whose alpha lanes are [(inputs, operation, slot, konst selector)]."""
    base = template()
    base['textures'] = list(textures)
    base['stages'] = [stage((15, 15, 15, 8), STORE, lane, operation, slot=slot, ka=selector) for lane, operation, slot, selector in alphas]
    base['states'] = dict(base['states'], alpha=test, blend=(*blend, 15))
    for n, alpha in registers:
        base['registers'][n] = (0, 0, 0, alpha)
    for n, alpha in konst:
        base['konst'][n] = (0, 0, 0, alpha)
    return base


TEXEL, LIT, HALVED, AT_LEAST = (7, 7, 7, 4), (7, 4, 5, 7), (7, 4, 6, 7), lambda v: (6, v, 0, 7, 0)
STEEP = 0, 2, 2, 1, 0                               # minus a half, times four
FULL = 28                                           # the constant K0's alpha
ROLES = [  # what it is, the material, the image, its coordinate, its role
    ('an opaque surface', material([(TEXEL, STORE, 0, FULL)]), 0, 0, 'none'),
    ('a cutout', material([(TEXEL, STORE, 0, FULL)], AT_LEAST(128)), 0, 0, 'texel'),
    ('a cutout in the light of its corners', material([(LIT, STORE, 0, FULL)], AT_LEAST(128)), 0, 0, 'texel'),
    ('glass', material([(TEXEL, STORE, 0, FULL)], blend=OVER), 0, 0, 'texel'),
    ('half as strong', material([(HALVED, STORE, 0, FULL)], blend=OVER, konst=[(0, 128)]), 0, 0, 'line'),
    ('half as strong, a format without grey', material([(HALVED, STORE, 3, FULL)], blend=OVER, konst=[(0, 128)]), 3, 3, 'line'),
    ('the signs of the palace', material([(LIT, STEEP, 0, FULL)], blend=OVER), 0, 0, 'cut'),
    ('the circuits of its walls', material([(LIT, (0, 0, 2, 1, 0), 5, FULL)], AT_LEAST(128)), 5, 5, 'cut'),
    ('their form on a soft image', material([(LIT, STEEP, 1, FULL)], blend=OVER), 1, 1, 'line'),
    ('their form, a format without grey', material([(LIT, STEEP, 3, FULL)], blend=OVER), 3, 3, 'cut'),
    ('a mosaic that cuts a bridge', material([(TEXEL, STORE, 1, FULL), ((7, 4, 0, 7), STORE, 0, FULL)], AT_LEAST(50)), 0, 0, 'cut'),
    ('a soft image that never decides it', material([(TEXEL, STORE, 1, FULL), ((7, 4, 0, 7), STORE, 0, FULL)], AT_LEAST(50)), 1, 1, 'line'),
    ('the other of two that cut', material([(TEXEL, STORE, 4, FULL), ((7, 4, 0, 7), STORE, 0, FULL)], AT_LEAST(50)), 4, 4, 'cut'),
    ('the squares of a portal', material([(HALVED, STORE, 4, FULL)], AT_LEAST(10), konst=[(0, 104)]), 4, 4, 'cut'),
    ('squares as strong as their alpha', material([(HALVED, STORE, 4, FULL)], AT_LEAST(10), OVER, konst=[(0, 104)]), 4, 4, 'line'),
    ('an image for the colour alone', material([(TEXEL, STORE, 0, FULL), ((7, 7, 7, 0), STORE, 1, FULL)], blend=OVER), 1, 1, 'none'),
    ('read at another place', material([(TEXEL, STORE, 0, FULL)], blend=OVER), 0, 1, 'none'),
    ('a constant the game brings', material([((7, 4, 1, 7), STORE, 0, FULL)], AT_LEAST(128), registers=[(0, 0)]), 0, 0, 'texel'),
    ('its konst the game brings', material([(HALVED, STORE, 0, FULL)], AT_LEAST(128), konst=[(0, 0)]), 0, 0, 'texel'),
    ('grey and alpha apart', material([(TEXEL, STORE, 2, FULL)], blend=OVER), 2, 2, 'texel'),
    ('an alpha that compares colours', material([((4, 5, 6, 7), (8, 0, 0, 1, 0), 0, FULL)], blend=OVER), 0, 0, 'cut'),
    ('a step on the texel', material([((4, 6, 5, 7), (14, 3, 0, 1, 0), 4, FULL)], blend=OVER, konst=[(0, 30)]), 4, 4, 'cut'),
    ('added, whatever its alpha', material([(TEXEL, STORE, 0, FULL)], blend=(1, 1, 1)), 0, 0, 'none'),
]
# Where the vertices leave the alpha as it is: what of the above becomes a ramp, and between which alphas.
GAIN = 0, 0, 2, 1, 0                                # times four
RAMPS = [
    ('the signs of the palace', material([(LIT, STEEP, 0, FULL)], blend=OVER), 0, 0, (128, 191.5)),
    ('no more than its gain', material([(LIT, GAIN, 0, FULL)], blend=OVER), 0, 0, (0, 63.5)),
    ('and a test that drops nothing one sees', material([(LIT, STEEP, 0, FULL)], AT_LEAST(8), OVER), 0, 0, (128, 191.5)),
    ('half as strong at its best', material([(TEXEL, STEEP, 0, FULL), ((7, 0, 6, 7), STORE, 7, FULL)], blend=OVER, konst=[(0, 160)]), 0, 0, (128, 191.5)),
    ('beside an image for the colour alone', material([(TEXEL, STEEP, 0, FULL), ((7, 7, 7, 0), STORE, 1, FULL)], blend=OVER), 0, 0, (128, 191.5)),
    ('sixteen times is a threshold', material([(TEXEL, STEEP, 0, FULL), ((7, 7, 7, 0), GAIN, 7, FULL)], blend=OVER), 0, 0, 'cut'),
    ('cut in its middle', material([(LIT, STEEP, 0, FULL)], AT_LEAST(128), OVER), 0, 0, 'cut'),
    ('the circuits of its walls', material([(LIT, GAIN, 5, FULL)], AT_LEAST(128)), 5, 5, 'cut'),
    ('another image moves it', material([(TEXEL, STORE, 6, FULL), ((7, 4, 0, 7), STEEP, 0, FULL)], blend=OVER), 0, 0, 'cut'),
    ('the game moves it', material([((7, 4, 1, 7), STEEP, 0, FULL)], blend=OVER, registers=[(0, 0)]), 0, 0, 'cut'),
    ('turned over', material([((6, 7, 4, 7), GAIN, 0, FULL)], blend=OVER, konst=[(0, 255)]), 0, 0, 'cut'),
    ('a line stays one', material([(HALVED, STORE, 0, FULL)], blend=OVER, konst=[(0, 128)]), 0, 0, 'line'),
]


def check_rule(module):
    rng = random.Random(5)
    # The alpha lane against the exact stages: one stage within a byte, two within what the second makes of it.
    for _ in range(4000):
        count = rng.choice((1, 2))
        lanes = []
        for n in range(count):
            pool = [1, 2, 3, 4, 5, 6, 7] + ([0, 0] if n and lanes[0][1][4] == 0 else [])
            operation = rng.choice((0, 0, 1, 14, 15))
            bias, scale = (3, rng.choice((0, 1))) if operation >= 14 else (rng.choice((0, 1, 2)), rng.choice((0, 0, 1, 2, 3)))
            lanes.append((tuple(rng.choice(pool) for _ in range(4)), (operation, bias, scale, 1, rng.choice((0, 0, 1)) if n < count-1 else 0),
                          rng.choice((0, 1)), rng.choice((28, 29, 0, 3, 6))))
        made = material(lanes, registers=[(n, rng.randrange(256)) for n in range(3)], konst=[(n, rng.randrange(256)) for n in range(2)])
        colour, alpha = rng.randrange(256), rng.randrange(256)
        exact = gx_eval(made, {(k, k): [F(colour, 255)]*3+[F(alpha, 255)] for k in (0, 1)}, [F(1)]*4, True)[3]*255
        got = module.final_alpha(made, {(k, k): (colour, alpha) for k in (0, 1)})
        times = {0: 1, 1: 2, 2: 4, 3: 1}
        limit = 1 if count == 1 else 1+2*times[lanes[1][1][2]]
        limit *= times[lanes[-1][1][2]]
        if count == 2 and lanes[1][1][0] >= 14 and lanes[0][1][0] < 14:
            continue  # a byte apart turns a comparison over
        assert abs(got-exact) <= limit, (lanes, colour, alpha, got, float(exact))
    swapped = material([(TEXEL, STORE, 0, FULL)])
    swapped['stages'][0]['texture_swap'] = (0, 1, 2, 0)
    assert module.final_alpha(swapped, {(0, 0): (40, 200)}) == 40, 'the alpha lane reads a colour'
    # The test and the blend.
    words = [lambda a, r: False, lambda a, r: a < r, lambda a, r: a == r, lambda a, r: a <= r,
             lambda a, r: a > r, lambda a, r: a != r, lambda a, r: a >= r, lambda a, r: True]
    joined = [lambda p, q: p and q, lambda p, q: p or q, lambda p, q: p != q, lambda p, q: p == q]
    for _ in range(4000):
        test = rng.randrange(8), rng.randrange(256), rng.randrange(4), rng.randrange(8), rng.randrange(256)
        blend = rng.choice([(0, 4, 5), (1, 4, 5), (1, 4, 1), (1, 1, 5), (1, 1, 1), (1, 0, 4), (3, 4, 3)])
        alpha = rng.choice((0, 255, test[1], min(255, test[1]+1), rng.randrange(256)))
        want = 0 if not joined[test[2]](words[test[0]](alpha, test[1]), words[test[3]](alpha, test[4])) else \
            alpha/255 if blend[0] == 1 and ({4, 5} & set(blend[1:])) else 1
        assert module.shown({'alpha': test, 'blend': (*blend, 15)}, alpha) == want, (test, blend, alpha)
    for name, made, image, coordinate, want in ROLES:
        got = module.role(made, image, coordinate, IMAGES)
        assert got == want, (name, got, 'instead of', want)
    for name, made, image, coordinate, want in RAMPS:
        got = module.role(made, image, coordinate, IMAGES, True)
        assert got == want or got[0] == 'ramp' and want != 'cut' and all(abs(a-b) <= .6 for a, b in zip(got[1:], want)), (name, got, 'instead of', want)
        assert module.role(made, image, coordinate, IMAGES) in ('cut', 'line'), name
    # A model's images, asked for by the numbers of its bindings.
    asked = module.Roles(b'', IMAGES)
    asked.read = lambda data: [dict(ROLES[6][1], id=1), dict(ROLES[1][1], id=2), {'id': 3, 'error': 'refused'}, dict(RAMPS[4][1], id=4), dict(ROLES[6][1], id=5)]
    module.raster_alpha = lambda data, material: {0: 249, 4: 250}.get(material, 0)     # by the material's place in the file
    assert [asked(1, 0, 0), asked(1 | 2 << 16, 0, 0), asked(2, 0, 0), asked(3, 0, 0), asked(9, 0, 0)] == ['cut', 'cut', 'texel', 'texel', 'texel']
    assert asked(4, 0, 0)[0] == asked(5, 0, 0)[0] == 'ramp', 'no vertex in it, or full ones'
    # What the levels are asked for: one bind that cuts decides, all must hide the alpha for "plain".
    use = lambda role, **more: {'reference': 128, 'opaque_depth': False, 'weight': False, 'role': role, **more}
    asks = lambda *uses: world.requests([(0, IMAGES[0], u) for u in uses], room=False)[0]
    assert asks(use('texel')) == (128, 1, None) and asks(use('texel', weight=True)) == (128, 1, 'weight')
    assert asks(use('texel', weight=True), use('cut')) == (None, 1, 'spread') == asks(use('none'), use('cut'))
    assert asks(use('none'), use('none')) == (0, 1, 'plain') and asks(use('none'), use('texel')) == (128, 1, None)
    one, other = ('ramp', 128.0, 191.75), ('ramp', 0, 63.5)
    assert asks(use(one)) == (None, 1, 'ramp:128:191.75') == asks(use('none'), use(one, weight=True)) and asks(use(other)) == (None, 1, 'ramp:0:63.5')
    assert asks(use(one), use('texel')) == asks(use(one), use(other)) == asks(use('cut'), use(one)) == asks(use('line'), use(one)) == (None, 1, 'spread')
    assert asks(use('line')) == (0, 1, None) == asks(use('line', weight=True), use('none')) and asks(use('line'), use('texel')) == (128, 1, None)


def levels(path, width, height):
    """[rows of (alpha, blue, green, red)] of each level of the tool's file."""
    raw = path.read_bytes()
    magic, w, h, kind, count, size = struct.unpack_from('<6I', raw)
    assert magic == 0x31474d49 and (w, h) == (width, height) and size == len(raw)-24
    made, at = [], 24
    for _ in range(count):
        rows = [[None]*w for _ in range(h)]
        for n in range(w*h):
            tile, inner = divmod(n, 64)
            x = tile % (w//8)*8 + sum((inner >> 2*b & 1) << b for b in range(3))
            y = tile//(w//8)*8 + sum((inner >> 2*b+1 & 1) << b for b in range(3))
            if kind & 1:
                v, = struct.unpack_from('<H', raw, at+2*n)
                rows[y][x] = (None, v & 31, v >> 5 & 63, v >> 11)
            else:
                rows[y][x] = tuple(raw[at+4*n:at+4*n+4])
        made.append(rows)
        at += w*h*(2 if kind & 1 else 4)
        w, h = w//2, h//2
    assert at == len(raw)
    return made


RAMP = 'ramp:60.5:160.5'


def average(rows, step, x, y, value):
    return sum(value(rows[v][u]) for v in range(y*step, y*step+step) for u in range(x*step, x*step+step))/step**2


def check_tool(tool, folder):
    rng = random.Random(9)
    noise = [[rng.choice((0, 0, 0, rng.randrange(256), 255)) for _ in range(64)] for _ in range(64)]
    greys = [[rng.randrange(256) for _ in range(64)] for _ in range(64)]
    cases = [('lines', 1, 32, 64, lines), ('noise', 1, 64, 64, lambda x, y: (noise[y][x],)*2),
             ('apart', 3, 64, 32, lambda x, y: (noise[y][x], greys[y][x])),
             ('coloured', 4, 64, 64, lambda x, y: (noise[y][x] >> 3, greys[y][x] >> 2, noise[x][y] >> 3)),
             ('opaque', 2, 64, 64, lambda x, y: (255, greys[y][x])),
             # Colours with holes (alpha 0 or 255, as CMPR has it), and with alphas of three bits.
             ('punched', 5, 64, 64, lambda x, y: 0x8000 | greys[y][x] << 7 & 0x7fff | noise[x][y] >> 3 if noise[y][x] > 99 else greys[y][x] << 4),
             ('tinted', 5, 32, 64, lambda x, y: noise[y][x] >> 5 << 12 | greys[y][x] << 4 | x & 15)]
    # Blocks of one alpha: a solid square, and pairs of texels alone in the
    # empty rest, all of the same mean. Half of them can keep it.
    solid = lambda x, y: (127, 127) if x < 16 and y < 16 else (254, 254) if x % 8 == 4 and y % 8 in (2, 3) and (x >= 16 or y >= 16) else (0, 0)
    cases.append(('blocks', 1, 32, 32, solid))
    told = 0
    for name, kind, width, height, texel in cases:
        source = folder/f'{name}.bti'
        source.write_bytes(bti(kind, width, height, texel))
        ways = {}
        for way in ('', 'generated', 'plain', 'spread', RAMP):
            target = folder/f'{name}-{way}.img'
            target.unlink(missing_ok=True)
            asked = {'': (), 'generated': ('0', '1'), 'spread': ('-', '1', way), RAMP: ('-', '1', way)}.get(way, ('0', '1', way))
            subprocess.run([str(tool), str(source), str(target), *asked], check=True, timeout=60)
            ways[way] = levels(target, width, height)
        base, = ways['']
        if name in ('coloured', 'opaque'):  # nothing to see through: the generator's own levels, byte for byte
            assert len(ways['generated']) == 4 and ways['generated'] == ways['plain'] == ways['spread'] == ways[RAMP], name
            told += 1
            continue
        count = min(width, height).bit_length()-3
        # Colours whose alpha four bits hold stay in ETC1A4: the made alphas are the nearest of the sixteen.
        apart = 8.51 if name == 'punched' else .51
        assert name != 'punched' or all(t[0] % 17 == 0 for way in ('plain', 'spread', RAMP) for rows in ways[way] for row in rows for t in row), name
        for way in ('plain', 'spread', RAMP):
            made = ways[way]
            assert len(made) == count and made[0] == base, (name, way, len(made), 'levels, or another first one')
            alphas = sorted(t[0] for row in base for t in row)
            for n in range(1, count):
                step, rows = 1 << n, made[n]
                w, h = width >> n, height >> n
                if way == 'plain':
                    for y in range(h):
                        for x in range(w):
                            for k in range(4):
                                want = average(base, step, x, y, lambda t: t[k])
                                assert abs(rows[y][x][k]-want) <= (.51 if k else apart), (name, n, x, y, k, rows[y][x], want)
                                told += 1
                    continue
                if way == RAMP:
                    # A texel shows the mean of what its texels show, and its colour is theirs by as much.
                    seen = lambda t: min(1, max(0, (t[0]-60.5)/100))
                    for y in range(h):
                        for x in range(w):
                            cover, mean = average(base, step, x, y, seen), average(base, step, x, y, lambda t: t[0])
                            want = min(mean, 60.5) if cover <= 1e-9 else max(mean, 160.5) if cover >= 1-1e-9 else 60.5+100*cover
                            a, *colour = rows[y][x]
                            assert abs(a-want) <= apart, (name, n, x, y, a, want)
                            if kind == 1:
                                assert colour == [a]*3, (name, n, 'a grey image is one value')
                            elif cover > 1e-9:
                                wants = [average(base, step, x, y, lambda t: seen(t)*t[k])/cover for k in (1, 2, 3)]
                                assert all(abs(c-v) <= .51 for c, v in zip(colour, wants)), (name, n, x, y, colour, wants)
                            told += 1
                    continue
                share = len(alphas)//(w*h)
                want = [sum(alphas[i*share:(i+1)*share])/share for i in range(w*h)]
                got = sorted((rows[y][x][0], x, y) for y in range(h) for x in range(w))
                assert all(abs(a-b) <= apart for (a, _, _), b in zip(got, want)), (name, n, 'other alphas than the first level has')
                for limit in range(1, 256, 7):
                    # A texel holds the mean of `share` neighbours in the order: only the one across the limit can differ.
                    shares = sum(a >= limit for a, _, _ in got)/len(got), sum(a >= limit for a in alphas)/len(alphas)
                    assert abs(shares[0]-shares[1]) <= 1/len(got)+1e-9, (name, n, limit, shares)
                    told += 1
                mean = {(x, y): average(base, step, x, y, lambda t: t[0]) for y in range(h) for x in range(w)}
                order = sorted((mean[x, y], rows[y][x][0]) for y in range(h) for x in range(w))
                assert all(a[1] <= b[1] or a[0] == b[0] for a, b in zip(order, order[1:])), (name, n, 'not the order of the averages')
                for y in range(h):
                    for x in range(w):
                        a, *colour = rows[y][x]
                        if kind == 1:
                            assert colour == [a]*3, (name, n, 'a grey image is one value')
                        elif mean[x, y] > 0:
                            wants = [average(base, step, x, y, lambda t: t[0]*t[k])/mean[x, y] for k in (1, 2, 3)]
                            assert all(abs(c-v) <= .51 for c, v in zip(colour, wants)), (name, n, x, y, colour, wants)
                        told += 1
        if name == 'blocks':
            first = ways['spread'][1]
            inside = [first[y][x][0] for y in range(1, 7) for x in range(1, 7)]
            alone = [first[y][x][0] for y in range(16) for x in range(16) if x % 4 == 2 and y % 4 == 1 and (x >= 8 or y >= 8)]
            assert len(alone) == 12 and min(inside) >= max(alone) and min(inside) > min(alone), ('equal averages: the solid square goes first', min(inside), max(alone))
    # What gets no levels: an image that is resampled, one level asked of a small one, and a way that is none.
    odd = folder/'odd.bti'
    odd.write_bytes(bti(1, 24, 24, cloud))
    subprocess.run([str(tool), str(odd), str(folder/'odd.img'), '0', '1', 'spread'], check=True, timeout=60)
    assert struct.unpack_from('<6I', (folder/'odd.img').read_bytes())[4] == 1
    for way in ('other', 'ramp', 'ramp:9', 'ramp:9:9', 'ramp:-1:9', 'ramp:9:256', 'ramp:1:2:3', 'ramp:1:2x', 'ramp:nan:9'):
        assert subprocess.run([str(tool), str(odd), str(folder/'none.img'), '0', '1', way], timeout=60).returncode == 2, way
    return told


def loaded(text):
    module = types.ModuleType('planted')
    exec(compile(text, 'native_level_light.py', 'exec'), module.__dict__)
    return module


def build(text, folder, checked=False):
    """The tool from this text; the headers are those of the tree."""
    folder.mkdir()
    source = folder/'tool.cpp'
    source.write_text(text.replace('"../../Source/', f'"{ROOT}/Source/'))
    flags = ['-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-Wextra', '-Werror'] if checked else []
    subprocess.run(['clang++', '-std=c++20', '-O1', '-Wall', *flags, str(source), str(ROOT/'Source/platforms/3ds/runtime/texture_gx.cpp'),
                    '-o', str(folder/'tool')], check=True, capture_output=not checked, text=True, timeout=120)
    return folder/'tool'


RULE_FAULTS = [
    ('no steep ramp', 'shift = (0, 1, 2, 0)[scale]', 'shift = 0'),
    ('no bias', '(0, 128, -128)[bias]', '0'),
    ('a constant taken for another', 'selector-16) % 4', 'selector-15) % 4'),
    ('the test turned over', '1 if alpha < r else', '4 if alpha < r else'),
    ('a blend that never reads the alpha', 'if kind == 1 and', 'if kind == 9 and'),
    ('every image cuts', "if all(abs(light(level) - base)", "if all(1000+abs(light(level) - base)"),
    ('no image looked at', "limit for level, limit in zip(found[1:], TOLERANCE)):", "limit for level, limit in zip(found[1:], (999,)*3)):"),
    ('the third level forgotten', 'TOLERANCE = 5, 9, 15', 'TOLERANCE = 5, 9'),
    ('the alpha as stored, by its light alone', "if all(abs(a - value) <= 3 for", "if True or all(abs(a - value) <= 3 for"),
    ('no thought of the game\'s constants', 'for lift in (False, True):', 'for lift in (False,):'),
    ('another place is the same', 'if (image, coordinate) not in uses:', 'if image not in [u[0] for u in uses]:'),
    ('further programs forgotten', 'key = material & 0xffff', 'key = material'),
    ('an unknown format trusted', "else 'cut'\n    def light", "else 'line'\n    def light"),
    ('colours compared as alphas', 'if 8 <= operation < 14:', 'if False:'),
    ('a ramp wherever the vertices take it', 'for value in range(256))))) if full else None', 'for value in range(256)))))'),
    ('a ramp the game moves', 'for a in left(value, False)', 'for a in left(value, True)'),
    ('a threshold taken for a ramp', 'RAMP = 24 ', 'RAMP = 1 '),
    ('a cut ramp taken whole', '> .04 for v, s', '> .9 for v, s'),
    ('one of the others\' curves for all', 'if any(abs(a - b) > .01 for other in curves[1:]', 'if any(abs(a - b) > 9 for other in curves[1:]'),
    ('faint vertices taken for full', '>= FULL_ALPHA)', '>= 0)'),
    ('the material before', 'raster_alpha(self.data, key[0]-1)', 'raster_alpha(self.data, 0)'),
    ('no vertex, no ramp', "all(stage['raster'] > 5 or 5 not in stage['alpha'] for", "all(stage['raster'] > 5 for"),
]
TOOL_FAULTS = [
    ('the order turned round', 'made[a][0]<made[b][0]:', 'made[a][0]>made[b][0]:'),
    ('one alpha for a whole group', 'sum+=alphas[i*share+k];', 'sum+=alphas[i*share];'),
    ('alphas of the level above', 'alphas.push_back(t[0]);', 'alphas.push_back(t[0]*.9);'),
    ('colours weighted in plain', ':spread?above[f][0]:1.;', ':above[f][0];'),
    ('colours not weighted in spread', ':spread?above[f][0]:1.;', ':1.;'),
    ('grey images with two values', 'byte(grey?alpha[i]:t[k])', 'byte(t[k])'),
    ('equal texels in any order', ':around[a]<around[b];', ':a<b;'),
    ('the wrong neighbours', 'std::size_t(2*y+1)*pw+2*x+1};', 'std::size_t(2*y)*pw+2*x+1};'),
    ('a level laid out as the one above', 'auto* to=&level[place(x,y,w)*4];', 'auto* to=&level[place(y%w,x%h,w)*4];'),
    ('one level too few', 'count=plan.mipCount;', 'count=plan.mipCount-1;'),
    ('an opaque image made anew', 'if(alphas.front()==255)return false;', ''),
    ('finer alphas than the compressed form has', 'return coloured&&fourBits?', 'return false?'),
    ('every alpha in four bits', 'fourBits&=t[0]%17==0;', ''),
    ('a grey image rounded too', 'coloured|=t[1]!=t[2]||t[2]!=t[3];', 'coloured=true;'),
    ('refused with no threshold', 'generatedTail(source,shown?0:reference,', 'generatedTail(source,reference,'),
    ('a ramp from its end', '(t[0]-ramp->from)/(ramp->to-ramp->from)', '(t[0]-ramp->from)/ramp->to'),
    ('a ramp that never ends', '/(ramp->to-ramp->from),0.,1.)', '/(ramp->to-ramp->from),0.,9.)'),
    ('colours by the alpha on a ramp', 'return ramp?covers[f]:spread', 'return ramp?above[f][0]:spread'),
    ('the cover of the first level for all', 'covers=std::move(cover);', ''),
    ('what shows nothing at the foot', 'cover[i]<=0?std::min(alpha[i],ramp->from)', 'cover[i]<=0?ramp->from'),
    ('what shows all at the top', 'cover[i]>=1?std::max(alpha[i],ramp->to)', 'cover[i]>=1?ramp->to'),
    ('half a ramp', 'ramp->from+cover[i]*(ramp->to-ramp->from);', 'ramp->from+cover[i]*(ramp->to-ramp->from)/2;'),
]


def main():
    check_rule(loaded(RULE))
    for name, was, now in RULE_FAULTS:
        assert RULE.count(was) == 1, (name, RULE.count(was), 'places')
        try:
            check_rule(loaded(RULE.replace(was, now)))
        except (AssertionError, TypeError):
            continue
        raise SystemExit(f'FAIL the planted fault was not found: {name}')
    with tempfile.TemporaryDirectory(prefix='level-light-') as scratch:
        scratch = Path(scratch)
        told = check_tool(build(TOOL, scratch/'right', True), scratch/'right')

        def planted(numbered):
            n, (name, was, now) = numbered
            assert TOOL.count(was) == 1, (name, TOOL.count(was), 'places')
            folder = scratch/f'fault-{n}'
            try:
                check_tool(build(TOOL.replace(was, now), folder), folder)
            except AssertionError:
                return None
            return name
        with ThreadPoolExecutor(4) as pool:
            missed = [name for name in pool.map(planted, enumerate(TOOL_FAULTS)) if name]
        if missed:
            raise SystemExit(f'FAIL planted faults not found: {missed}')
    print(f'PASS level light: {len(ROLES)+len(RAMPS)} forms of material, {told} texels and thresholds, '
          f'{len(RULE_FAULTS)+len(TOOL_FAULTS)} planted faults found')


if __name__ == '__main__':
    main()
