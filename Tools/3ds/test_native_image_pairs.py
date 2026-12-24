#!/usr/bin/env python3
"""Images stored in pairs (native_image_pairs.py) against the GX TEV on bytes.

The materials are the disc's own: a light spirit's body (five images, two
compares), Zant's magic circle (five reads of four images) and the hood of
Zelda (two passes that fit one without a pair). Each compiles to one pass and
must give the TEV's bytes from the stored pair: colour of one image, one
channel of the other in the alpha. A compare drawn as a 32-level ramp may
differ only while the compared value is inside the ramp. The moss of Diababa's
room is one pass already, but only a pair leaves room for its fog. Also
checked: what may not be paired, which images the bank leaves out, and the
texels of a pair through the real decoder.
"""
import argparse
from fractions import Fraction as F
from hashlib import sha256
from pathlib import Path
import random
import struct
from tempfile import TemporaryDirectory

import j3d_native_materials as native
import native_image_pairs as pairing
from j3d_native_geometry import Unsupported, u16
from j3d_native_materials import compile_material, exact_fog
from j3d_native_textures import build_decoder, convert as texture_bank, decoded, paired_bti, texel
from test_native_multipass import ALWAYS, DIRECT, ZELDA, disc_material, material
from test_native_tev_lowering import gx_eval, native_eval, wire

ROOT = Path(__file__).resolve().parents[2]
OPTIONS = dict(allow_normalized_arithmetic=True, preserve_color_parameters=True, allow_native_temporaries=True)
I4, I8, CMPR, RGB5A3 = 0, 1, 14, 5
# D_MN05A R50, material 16: a dark and a light moss, and the mask that chooses between them. The ground under it is the
# same with its mask at the shadow's place, D_MN08D R53 has one more like it.
MOSS = dict(textures=[0, 1, 2], generators=[(1, 4, 60, 255)], blend=(1, 4, 5), depth=(1, 3, 0), alpha=ALWAYS,
            stages=[((14, 8, 10, 2), (0, 0, 2, 1, 3), (7, 5, 4, 7), (0, 0, 0, 1, 3), 0, 0, 4, 12, 31),
                    ((14, 8, 10, 2), (0, 0, 2, 1, 2), (7, 5, 4, 7), (0, 0, 0, 1, 0), 1, 0, 4, 12, 28),
                    ((8, 14, 12, 15), (8, 3, 0, 1, 0), (0, 3, 6, 7), (0, 0, 0, 1, 0), 2, 0, 4, 29, 29),
                    ((6, 4, 0, 15), (0, 0, 0, 0, 0), (5, 7, 7, 7), (0, 0, 0, 0, 0), 255, 255, 4, 12, 28)])


def header(kind, width=256, height=256, wrap=(0, 0), levels=1, minify=1):
    row = bytearray(32)
    row[0] = kind
    struct.pack_into('>2H', row, 2, width, height)
    row[6:8] = bytes(wrap)
    row[20], row[21], row[24] = minify, 1, levels
    struct.pack_into('>I', row, 28, 32)
    return bytes(row)


def model(rows, names=None):
    """A J3D file that holds nothing but texture headers and their names."""
    names = names or [f'image{n:02}' for n in range(len(rows))]
    head = 32
    table = head + 32*len(rows)
    text, places = b'', []
    for name in names:
        places.append(4 + 4*len(rows) + len(text))
        text += name.encode() + b'\0'
    listed = struct.pack('>2H', len(rows), 65535) + b''.join(struct.pack('>2H', 0, at) for at in places) + text
    block = struct.pack('>4s I 2H 2I', b'TEX1', 0, len(rows), 65535, head, table) + bytes(head-20) + b''.join(rows) + listed
    block += bytes(-len(block) % 32)
    block = block[:4] + struct.pack('>I', len(block)) + block[8:]
    # The other blocks a J3D file must have, empty; the images may grow at the end.
    empty = b''.join(struct.pack('>4s I', kind, 32) + bytes(24) for kind in (b'VTX1', b'JNT1', b'SHP1', b'DRW1'))
    return b'J3D2bmd3' + struct.pack('>2I', 32+len(empty)+len(block), 5) + bytes(16) + empty + block


def compiled(m):
    return compile_material(m, **OPTIONS, allow_multipass=True)


def one(pairs, m):
    record, row = compiled(m)
    assert pairs.wanted(m, row), 'The material has no passes to spare'
    return pairs.one_pass(m, lambda x: compile_material(x, **OPTIONS, crossed=True))


def converted(m, data, pairs):
    """As the game's models are converted: the records and rows of a file with this one material."""
    kept = native.materials, native.vertex_alphas, native.vertex_colours, pairing.Pairs
    native.materials, native.vertex_alphas, native.vertex_colours = lambda data: iter([m]), lambda data, material: {None: 3000}, lambda data, material: ()
    pairing.Pairs = lambda data: pairs
    native.converted.cache_clear() # one file, another material each time
    try:
        result = native.convert(data, **OPTIONS, allow_multipass=True)[1]
        return result['records'], result['materials']
    finally:
        native.converted.cache_clear()
        native.materials, native.vertex_alphas, native.vertex_colours, pairing.Pairs = kept


def foggy(pairs, m):
    """A material of one pass that has no room for its fog without a pair."""
    record, row = compiled(m)
    assert not pairs.wanted(m, row) and not row['passes'] and not exact_fog(record['stages'], row['bindings']), 'Its fog has room'
    (record,), (row,) = converted(m, pairs.data, pairs)
    return exact_fog(record['stages'], row['bindings']) and (record, row)


def randomized(m, rng):
    return dict(m, registers=[tuple(rng.randrange(256) for _ in range(4)) for _ in range(4)],
                konst=[tuple(rng.randrange(256) for _ in range(4)) for _ in range(4)])


def compare(name, m, rows, rng, *, thresholds=(), expect, draws=4000, form=one):
    """One pass of m over a model with these texture headers, against GX on bytes."""
    pairs = pairing.Pairs(model(rows))
    pairs.extents = {m['source_material']: [[0.01, 0.99, 0.01, 0.99]]*3}
    m = randomized(m, rng)
    got = form(pairs, m)
    assert got, (name, 'does not fit one pass')
    record, row = got
    listed, unread = pairs.receipt([row])
    assert (sorted((p['colour'], p['alpha']) for p in listed), unread) == expect, (name, listed, unread)
    assert not row['passes'] and [p['image'] for p in listed] == list(range(len(rows), len(rows)+len(listed)))
    assert not m['states']['fog'][0] or record['requires_fog'] and len(record['stages']) <= 5
    reads = pairing.reads(m)
    pick = lambda: F(rng.choice([rng.randrange(256), 0, 255, 127, 128, 129]), 255)
    worst = worst_ramp = F(0)
    for _ in range(draws):
        samples = {}
        for image, coordinate in reads:
            grey = pick()
            samples[image, coordinate] = [grey]*4 if rows[image][0] in pairing.GREY else [pick() for _ in range(3)] + [F(1)]
        stored = dict(samples)
        for pair in listed:
            for (image, coordinate), value in samples.items():
                if image == pair['colour']:
                    other = next(v for (i, _), v in samples.items() if i == pair['alpha'])
                    stored[pair['image'], coordinate] = value[:3] + [other[pair['channel']]]
        primary = [pick() for _ in range(4)]
        error = max(abs(a-b) for a, b in zip(gx_eval(m, samples, primary, True), native_eval(wire(record, m), row['bindings'], stored, primary, True)))*255
        inside = any(0 < value[0]*255-128 < 8 for (image, _), value in samples.items() if image in thresholds)
        if inside:
            worst_ramp = max(worst_ramp, error)
        else:
            worst = max(worst, error)
    assert worst <= 2, (name, float(worst))
    assert bool(worst_ramp) == any('ramp' in a for a in row['approximations']), (name, float(worst_ramp), row['approximations'])
    return f'{name}: one pass of {len(record["stages"])} stages, {len(listed)} pairs, worst {float(worst):.1f} bytes'


def refusals(rng):
    """What must stay as it was."""
    spec = DIRECT['zant_circle'][2]
    rows = [header(I8)]*6
    same = dict(expect=([(4, 5)], [4, 5]))
    base = randomized(disc_material(spec), rng)

    def result(rows, names=None, m=base, extents=None):
        # The search is remembered by file and material, and these cases share a file.
        pairing.CHOSEN.clear()
        pairs = pairing.Pairs(model(rows, names))
        pairs.extents = extents or {m['source_material']: [[0.01, 0.99, 0.01, 0.99]]*3}
        got = one(pairs, m)
        return got and pairs.receipt([got[1]])
    assert result(rows), same
    both = lambda four, five: rows[:4] + [four, five]
    for why, changed in (('another size', header(I8, 128)), ('levels of its own', header(I8, levels=2)), ('another filter', header(I8, minify=0)),
                         ('texels in another file', header(I8)[:28] + bytes(4))):
        assert result(both(rows[4], changed)) is None, why
    # Image 5 gives its colour, image 4 its intensity in colour and alpha.
    assert result(both(rows[4], header(CMPR))), 'a colour image with one grey partner'
    assert result(both(header(CMPR), rows[5])) is None, 'the alpha of a colour image'
    assert result(both(header(RGB5A3), header(RGB5A3))) is None, 'an alpha read from both'
    # Another wrap only where no vertex comes near the edge, with the vertex coordinates as they are.
    other = both(rows[4], header(I8, wrap=(1, 1)))
    identity = base['source_material']
    assert result(other) and result(other, extents={identity: [[0, 1, 0, 1]]*3}) is None, 'another wrap at the edge'
    moved = dict(base, generators=[(g[0], g[1], 30, g[3]) for g in base['generators']])
    assert result(rows, m=moved) and result(other, m=moved) is None, 'another wrap under a moving matrix'
    # What the game replaces: numbered siblings (eye.1, eye.2) and its copy of the picture.
    assert result(rows, ['a', 'b', 'c', 'd', 'eye.1', 'eye.2']) is None, 'a texture pattern'
    assert result(rows, ['a', 'b', 'c', 'd', 'e', 'fbtex_dummy']) is None, 'the frame copy'
    # A number the search found once is found again, without a search, by the next conversion.
    pairs = pairing.Pairs(model(rows))
    pairs.extents = {identity: [[0.01, 0.99, 0.01, 0.99]]*3}
    first, known = one(pairs, base), dict(pairing.CHOSEN)
    pairs.candidates = None
    assert first and known and one(pairs, base) == first and pairing.CHOSEN == known, 'The search is not remembered'
    return 'refusals: size, levels, filter, other file, alpha read twice, wrap at the edge or under a matrix, pattern, frame copy'


def without_room(rng):
    """The materials that keep the program they have: the fog off, or no pair to be had."""
    moss, rows = disc_material(MOSS), [header(CMPR), header(CMPR), header(I8)]
    moss = randomized(dict(moss, states=dict(moss['states'], fog=(2,)+tuple(moss['states']['fog'][1:]))), rng)
    apart = dict(moss, generators=[*moss['generators'], (1, 5, 60, 255)], stages=[dict(s, coordinate=1) if s['texture_slot'] == 2 else s for s in moss['stages']])
    dry = dict(moss, states=dict(moss['states'], fog=(0,)+tuple(moss['states']['fog'][1:])))
    for why, m, images in (('the mask at another place', apart, rows), ('a mask of another size', moss, [*rows[:2], header(I8, 128)]),
                           ('the mask in colour', moss, [*rows[:2], header(CMPR)]), ('no fog', dry, rows)):
        pairing.CHOSEN.clear()
        pairs = pairing.Pairs(model(images))
        pairs.extents = {m['source_material']: [[0.01, 0.99, 0.01, 0.99]]*3}
        records, listed = converted(m, pairs.data, pairs)
        # A CMPR mask answers with one channel as well (red): the pair is made of it.
        if why == 'the mask in colour':
            assert exact_fog(records[0]['stages'], listed[0]['bindings']) and pairs.numbers == {(1, 2, 0): 3}, why
            continue
        assert records == [compiled(m)[0]] and not pairs.numbers, why
    # What the vertex program or the game moves apart is never tried: nothing to compile it with here.
    for flag in ('motion_code', 'phase_atlas', 'splash_window', 'cursor_constant'):
        assert native.fog_in_a_pair(dict(moss, **{flag: 1}), pairs, None, None) is None, flag
    return 'without room for the fog: a mask at another place or of another size, moved coordinates and no fog keep their program'


def texels(work, rng):
    """A CMPR colour and an I4 mask through the decoder, in place, in the alpha."""
    decoder = work/'decoder'
    build_decoder(ROOT, decoder)
    size = 32
    colour_header, grey_header = header(CMPR, size, size), header(I4, size, size, (1, 1))
    colour = colour_header + bytes(rng.randrange(256) for _ in range(size*size//2))
    grey = grey_header + bytes(rng.randrange(256) for _ in range(size*size//2))
    a, b = decoded(colour, decoder, work, 'colour'), decoded(grey, decoder, work, 'grey')
    # The mask read directly from its GX bytes: 8x8 blocks, high nibble first.
    for y in range(size):
        for x in range(size):
            byte = grey[32 + ((y//8)*(size//8) + x//8)*32 + (y%8)*4 + (x%8)//2]
            value = (byte >> 4 if x%2 == 0 else byte & 15)*17
            assert b[texel(x, y, size)*4:texel(x, y, size)*4+4] == bytes([value]*4)
    pair = {'image': 2, 'colour': 0, 'alpha': 1, 'channel': 0}
    head = pairing.header_of(pair, [colour_header, grey_header])
    assert head[0] == 6 and (u16(head, 2), u16(head, 4)) == (size, size) and head[6:8] == bytes((0, 0)) and head[20:25] == colour_header[20:25]
    stored = decoded(paired_bti(head, a, b, 0), decoder, work, 'pair')
    assert stored[::4] == b[3::4] and all(stored[n::4] == a[n::4] for n in (1, 2, 3))
    # The whole bank: the pair takes the place of its two images.
    rows = [colour_header, grey_header]
    data = bytearray(model(rows))
    at = data.index(b'TEX1')
    for n, image in enumerate((colour, grey)):
        struct.pack_into('>I', data, at + 32 + 32*n + 28, len(data) - (at + 32 + 32*n))
        data += image[32:]
    struct.pack_into('>I', data, at + 4, len(data) - at)
    struct.pack_into('>I', data, 8, len(data))
    pack, receipt = texture_bank(bytes(data), decoder, work, compact=True, world_levels={2: (None, 1, False)}, pairs=[pair], unread=[0, 1])
    assert [r['id'] for r in receipt['images']] == [3] and receipt['images'][0]['native_format'] == 'rgba8'
    level = receipt['images'][0]['native_levels']
    assert level == 3 and pack # 32, 16, 8: averages of both images, not the coverage of an alpha test
    offset = struct.unpack_from('<I', pack, 32+20)[0]
    first = pack[offset:offset+size*size*4]
    second = pack[offset+size*size*4:offset+size*size*5]
    assert abs(sum(first[::4])/len(first[::4]) - sum(second[::4])/len(second[::4])) < 2
    return 'texels: CMPR colour and I4 mask in one image, bit for bit; its smaller levels are averages'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    out = parser.parse_args().output
    out.mkdir(parents=True, exist_ok=True)
    rng = random.Random('1221 pairs')
    spirit, zant = disc_material(DIRECT['lanayru'][2]), disc_material(DIRECT['zant_circle'][2])
    images = [header(I4), header(I4, wrap=(1, 1)), header(CMPR), header(I4), header(I4), header(I4, 64, 64)]
    lines = [compare('light spirit', dict(spirit, states=dict(spirit['states'], fog=(fog,)+tuple(spirit['states']['fog'][1:]))), images, rng,
                     thresholds=(3, 4), expect=([(2, 1), (4, 3)], [1, 2, 3, 4])) for fog in (2, 0)]
    lines.append(compare("Zant's circle", zant, [header(I8, 8, 128)] + [header(I8, 128, 128, (2, 2))]*2 + [header(I8, 8, 128)] + [header(I8, 128, 128, (2, 2))]*2, rng,
                         expect=([(5, 4)], [4, 5])))
    lines.append(compare("Zelda's hood", material(ZELDA), [header(CMPR)]*3, rng, expect=([], [])))
    moss = disc_material(MOSS)
    lines.append(compare("the moss of Diababa's room", dict(moss, states=dict(moss['states'], fog=(2,)+tuple(moss['states']['fog'][1:]))),
                         [header(CMPR), header(CMPR), header(I8)], rng, expect=([(1, 2)], [1, 2]), form=foggy))
    lines.append(without_room(rng))
    lines.append(refusals(rng))
    with TemporaryDirectory() as tmp:
        lines.append(texels(Path(tmp), rng))
    text = '\n'.join(lines)
    (out/'pairs.txt').write_text(text + '\n')
    print(text)
    print('PASS', sha256(text.encode()).hexdigest()[:12])


if __name__ == '__main__':
    main()
