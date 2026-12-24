#!/usr/bin/env python3
"""Lists of fewer triangles: the poses, the map and its section of a pack
(native_mesh_levels.py), then the reducers, the pictures that judge them and the
console's reader (tests/mesh_levels_test.cpp). The private set is the pass's
own: every pack it writes is opened again by cook_models.py."""
from pathlib import Path
import random
import struct
import subprocess
import tempfile
import zlib

import native_mesh_levels as levels
from native_asset_pack import compile_asset, with_levels
import texture_lab_formats as lab

HERE = Path(__file__).resolve().parent
NATIVE = HERE.parents[1] / 'Source/platforms/3ds'


def bck(joints, last, shift=0):
    """joints: for each, three axes of (scale, angle, translation) keys: one value,
    or (time, value, slope) and (time, value, slope in, slope out) rows."""
    banks, table = ([], [], []), b''
    for axes in joints:
        for axis in axes:
            for kind, keys in enumerate(axis):
                bank = banks[kind]
                if not isinstance(keys, (list, tuple)):
                    table += struct.pack('>3H', 1, len(bank), 0)
                    bank.append(keys)
                    continue
                table += struct.pack('>3H', len(keys), len(bank), int(len(keys[0]) == 4))
                bank.extend(x for key in keys for x in key)
    data = b''.join((struct.pack(f'>{len(bank)}{form}', *bank) + bytes(4))[:4 * (len(bank) + 1) if form == 'f' else 2 * len(bank) + len(bank) % 2 * 2]
                    for bank, form in zip(banks, 'fhf'))
    sizes = [4 * (len(banks[0]) + 1), 2 * len(banks[1]) + len(banks[1]) % 2 * 2]
    first = 36 + len(table) + 3 & ~3
    starts = first, first + sizes[0], first + sum(sizes)
    block = struct.pack('>4sIBBHH6x', b'ANK1', first + len(data), 2, shift, last, len(joints)) + struct.pack('>4I', 36, *starts)
    block = block.ljust(36, b'\0') + table
    block = block.ljust(first, b'\0') + data
    return b'J3D1bck1' + struct.pack('>II', 32 + len(block), 1) + bytes(16) + block


def test_animation():
    still = (1., 0, 0.)
    # A constant; two keys with flat slopes; the slope of a straight line; a key with
    # another slope on each side.
    joint = [(2., 0x100, 5.), (1., [(0, 0, 0), (10, 100, 0)], [(0., 0., 3.), (10., 30., 3.)]), (1., 0, [(0., 0., 0., 0.), (4., 8., 2., -1.), (8., 0., 0., 0.)])]
    count, last, pose = levels.animation(bck([joint, [still] * 3], 10, shift=2))
    assert count == 2 and last == 10
    scale, turn, move = pose(5)[0]
    assert scale == [2, 1, 1] and turn == [0x400, 200, 0] and abs(move[1] - 15) < 1e-6 and move[0] == 5
    # J3DGetKeyFrameInterpolation at half a span of 4: v0/2 + v1/2 + (out - in) * 4/8.
    assert abs(pose(2)[0][2][2] - (4 + (0 - 2) * .5)) < 1e-6 and abs(pose(6)[0][2][2] - (4 + (-1 - 0) * .5)) < 1e-6
    assert pose(4)[0][2][2] == 8 and pose(10)[0][2][1] == 30 and pose(0)[0][1][1] == 0  # at a key, past the last, before the first
    assert pose(3)[1] == ([1, 1, 1], [0, 0, 0], [0, 0, 0])
    # Angles are shorts: the shift wraps.
    assert levels.animation(bck([[(1., 0x3000, 0.)] * 3], 1, shift=2))[2](0)[0][1] == [-0x4000] * 3
    for wrong in (b'J3D1btk1' + bytes(100), b'J3D1bck1' + bytes(100)):
        try:
            levels.animation(wrong)
        except ValueError:
            continue
        raise AssertionError('another file read as an animation')


def model(joints, draws, envelopes=()):
    """A skeleton alone: joints as (parent, scale, short angles, translation), draws
    as (envelope?, number), an envelope as [(joint, weight, inverse bind)]."""
    def block(tag, head, *tables):
        """head: a format and its values, then the offsets of the tables."""
        start = struct.calcsize('>' + head[0]) + 8 + 4 * len(tables)
        places, body = [], b''
        for t in tables:
            places.append(start + len(body))
            body += t + bytes(-len(t) % 4)
        out = struct.pack('>' + head[0], *head[1:]) + struct.pack(f'>{len(places)}I', *places) + body
        out += bytes(-(len(out) + 8) % 32)
        return tag + struct.pack('>I', 8 + len(out)) + out
    tree = b''
    # Every joint is the child of the one before it.
    assert [p for p, *_ in joints] == [None, *range(len(joints) - 1)]
    for n in range(len(joints)):
        tree += struct.pack('>2H', 16, n) + struct.pack('>2H', 1, 0)
    tree += struct.pack('>2H', 2, 0) * len(joints) + bytes(4)
    info = block(b'INF1', ('HHII', 0, 0xffff, 1, 0), tree)
    rows = b''.join(struct.pack('>HBx3f3h2x3f', 0, 0, *s, *r, *t).ljust(64, b'\0') for _, s, r, t in joints)
    joint = block(b'JNT1', ('HH', len(joints), 0xffff), rows, struct.pack(f'>{len(joints)}H', *range(len(joints))), bytes(4))
    draw = block(b'DRW1', ('HH', len(draws), 0xffff), bytes(int(e) for e, _ in draws), struct.pack(f'>{len(draws)}H', *(n for _, n in draws)))
    terms = [t for e in envelopes for t in e]
    inverse = [None] * len(joints)
    for j, _, matrix in terms:
        inverse[j] = matrix
    skin = block(b'EVP1', ('HH', len(envelopes), 0xffff), bytes(len(e) for e in envelopes), struct.pack(f'>{len(terms)}H', *(j for j, *_ in terms)),
                 struct.pack(f'>{len(terms)}f', *(w for _, w, _ in terms)), b''.join(struct.pack('>12f', *(x for row in m or [[0] * 4] * 3 for x in row)) for m in inverse))
    blocks = [info, block(b'VTX1', ('I', 0)), joint, block(b'SHP1', ('I', 0)), draw] + ([skin] if envelopes else [])
    return struct.pack('>8sII', b'J3D2bmd3', 32 + sum(map(len, blocks)), len(blocks)).ljust(32, b'\0') + b''.join(blocks)


def moved(x, y, z):
    return [[1, 0, 0, x], [0, 1, 0, y], [0, 0, 1, z]]


def near(a, b):
    return all(abs(x - y) < 1e-4 for r, s in zip(a, b) for x, y in zip(r, s))


ARM = model([(None, (1, 1, 1), (0, 0, 0), (0, 10, 0)), (0, (1, 1, 1), (0, 0, 0), (20, 0, 0))], [(False, 0), (False, 1), (True, 0)],
            [[(0, .25, moved(0, -10, 0)), (1, .75, moved(-20, -10, 0))]])


def test_matrices():
    upper, lower, both = levels.matrices(ARM)
    assert near(upper, moved(0, 10, 0)) and near(lower, moved(20, 10, 0)) and near(both, moved(0, 0, 0))
    # The forearm a quarter turn up: x to y.
    rest = ((1, 1, 1), (0, 0, 0), (0, 10, 0))
    upper, lower, both = levels.matrices(ARM, [rest, ((1, 1, 1), (0, 0, 0x4000), (20, 0, 0))])
    assert near(upper, moved(0, 10, 0)) and near(lower, [[0, -1, 0, 20], [1, 0, 0, 10], [0, 0, 1, 0]])
    turned = [[0, -1, 0, 30], [1, 0, 0, -10], [0, 0, 1, 0]]
    assert near(both, [[.25 * a + .75 * b for a, b in zip(r, s)] for r, s in zip(moved(0, 0, 0), turned)])


def test_pose_file():
    def read(data):
        matrices, poses = struct.unpack_from('<2I', data)
        flat = struct.unpack_from(f'<{matrices * (poses + 1) * 12}f', data, 8)
        assert len(data) == 8 + 4 * len(flat)
        one = lambda n: [list(flat[12 * n + 4 * r:12 * n + 4 * r + 4]) for r in range(3)]
        return [[one(p * matrices + m) for m in range(matrices)] for p in range(poses + 1)]
    quarter = [(1., 0, 0.), (1., 0, 10.), (1., 0, 0.)], [(1., 0, 20.), (1., 0, 0.), (1., 0x4000, 0.)]
    own, other = bck(quarter, 1), bck([quarter[0]], 1)
    sets = read(levels.pose_file(ARM, [own] * 3 + [other, b'J3D1btk1' + bytes(64)], 'a'))
    assert len(sets) == 9 and near(sets[0][1], moved(20, 10, 0))
    # Three from the animation of two joints, the others turned at random but for the root.
    assert all(near(s[1], [[0, -1, 0, 20], [1, 0, 0, 10], [0, 0, 1, 0]]) for s in sets[1:4])
    assert all(near(s[0], moved(0, 10, 0)) and not near(s[1], moved(20, 10, 0)) for s in sets[4:])
    assert levels.pose_file(ARM, [], 'a') == levels.pose_file(ARM, [], 'a') != levels.pose_file(ARM, [], 'b')
    # A room's parts are not turned.
    assert len(read(levels.pose_file(ARM, [own] * 2 + [other], 'a', False))) == 3 and len(read(levels.pose_file(ARM, [], 'a', False))) == 1
    # One joint has no pose of its own.
    assert len(read(levels.pose_file(model([(None, (1, 1, 1), (0, 0, 0), (0, 0, 0))], [(False, 0)]), [own], 'a'))) == 1


def test_colours():
    """Of every material seven colours, white where the reader has none."""
    before = levels.materials
    levels.materials = lambda model: [dict(registers=[(1, -2, 3, 4)] * 4, konst=[(5, 6, 7, 8)] * 4), dict(error='of a kind not read')]
    try:
        data = levels.colours(b'')
    finally:
        levels.materials = before
    assert data == struct.pack('<I12h', 2, *(1, -2, 3, 4) * 3) + bytes((5, 6, 7, 8) * 4) + struct.pack('<12h', *[255] * 12) + b'\xff' * 16


def test_uses():
    npc, gate, room, joined, link = '/res/Object/Kolin.arc', '/res/Object/Gate.arc', '/res/Stage/F_SP103/R00_00.arc', '/res/Object/@bg0001.arc', '/res/Object/Kmdl.arc'
    assert levels.uses([(npc, 'kolin.bmd')], False) == levels.uses([(npc, 'kolink.bmd')], False) == 'cp'
    assert levels.uses([(gate, 'gate.bmd')], True) == 'cpo' and levels.uses([(link, 'al.bmd')], True) == 'c'
    assert levels.uses([(room, 'model.bmd')], False) == levels.uses([(joined, 'model0.bmd'), (room, 'model.bmd')], True) == 's'
    assert levels.uses([('/res/Object/HyShd.arc', 'al_sha.bmd')], False) == levels.uses([('/res/Object/AlAnm.arc', 'al_bow.bmd')], False) == 'c'
    # In any place of several: a caster, a part of the scenery, whole.
    assert levels.uses([(gate, 'door.bmd'), (room, 'door.bmd')], True) == 'cs'
    scene = '/res/Object/Demo17_00.arc'
    for name in ('demo00_link_cut00_hl_tmp', 'demo17_blink_cut00_gp_1', 'demo18_dlink_cut00_gp_1', 'demo04_wl_cut00_gp_1_o', 'demo31_alswm_cut00_gp_1',
                 'demo02_link_cut00_hd_1_o', 'demo17_blface_cut00_gp_1'):
        assert levels.uses([(npc, 'body.bmd'), (scene, name + '.bmd')], False) == 'c', name
    for name in ('demo18_blind_cut00_gp_1', 'demo00_midna_cut00_fc_blend', 'demo33_blackball_cut00_gp_1'):
        assert levels.uses([(scene, name + '.bmd')], False) == 'cp', name


# Lists for the picture, for a caster (the mesh's own, another and nothing), and both.
MESHES = [dict(id=9, vertices=4, indices=6, picture=[[1, 0]], caster=[[2, 0]], together=0, reach=0, bones=[[0, 0, 0, 1, 1, 1]], lists=[struct.pack('<3H', 2, 1, 3).hex()]),
          dict(id=3, vertices=40, indices=12, picture=[[.5, 0], [2, 1]], caster=[[2.5, -1], [5, 1], [10, 2]], together=1, reach=12.5,
               bones=[[1, 2, 3, 4, 5, 6], [0, 0, 0, -1, -1, -1]],
               lists=[struct.pack('<9H', *range(30, 39)).hex(), struct.pack('<3H', 39, 0, 7).hex(), '']),
          dict(id=5, vertices=3, indices=6, picture=[], caster=[[2.5, 0]], together=0, reach=0, bones=[], lists=[struct.pack('<3H', 0, 1, 2).hex()])]


def test_map():
    wire = levels.compile_map(MESHES)
    magic, version, size, count, *zero, checksum = struct.unpack_from('<8s6I', wire)
    assert (magic, version, size, count, zero) == (b'DUSKLV01', 1, len(wire), 3, [0, 0]) and checksum == zlib.crc32(wire[:28] + wire[32:])
    # By number; the runs in that order, and every list in them, 16-byte aligned.
    rows = [struct.unpack_from('<5I', wire, 32 + 20 * n) for n in range(3)]
    assert rows == [(3, 40, 12, 96, 176), (5, 3, 6, 272, 48), (9, 4, 6, 320, 80)] and size == 400
    assert [struct.unpack_from('<4Bf', wire, r[3]) for r in rows] == [(2, 3, 2, 1, 12.5), (0, 1, 0, 0, 0), (1, 1, 1, 0, 0)]
    row = lambda n: struct.unpack_from('<fIHH', wire, 96 + 8 + 12 * n)
    assert [row(n) for n in range(5)] == [(.5, 128, 9, 0), (2, 160, 3, 0), (2.5, 0, 12, 0), (5, 160, 3, 0), (10, 176, 0, 0)]
    assert struct.unpack_from('<12f', wire, 96 + 68) == (1, 2, 3, 4, 5, 6, 0, 0, 0, -1, -1, -1)
    assert struct.unpack_from('<9H', wire, 96 + 128) == tuple(range(30, 39)) and struct.unpack_from('<3H', wire, 96 + 160) == (39, 0, 7)
    assert levels.compile_map([]) == b''
    return wire


def test_envelope():
    """The section is the last one; without it a pack has the bytes it had."""
    source = b'J3D2bmd3' + struct.pack('>I', 32) + bytes(20)
    bank = lambda magic, extra=b'': magic + struct.pack('<II', 1, 32 + len(extra)) + bytes(16) + extra
    plan = bytearray(bank(b'DUSKML01'))
    struct.pack_into('<I', plan, 16, 1)
    parts = source, bank(b'DUSKPN01'), b'', bank(b'DUSKMT01'), bytes(plan), [0]
    section = levels.compile_map(MESHES[:1]) + b'tail'
    for extra in ({}, dict(deform=bank(b'DUSKDM01'), patterns=bank(b'DUSKTP01', b'\1' * 20))):
        before = compile_asset(*parts, **extra)
        after = with_levels(before, section)
        assert struct.unpack_from('<2I', after, 116) == (len(before), len(section)) and after[len(before):] == section + bytes(-len(section) % 16)
        assert after[128:len(before)] == before[128:] and after[16:116] == before[16:116] and struct.unpack_from('<I', after, 12)[0] == len(after)
        assert struct.unpack_from('<I', after, 124)[0] == zlib.crc32(after[:124] + after[128:])
        assert with_levels(after, section) == after and with_levels(after, b'') == before


def pictures():
    """An image of every format of a bank, and what the texture tools read from it."""
    pick, out, wide, high = random.Random(1), b'', 16, 8

    def texels(size, colour):
        def decode(data):
            rows = bytearray(4 * wide * high)
            for y in range(high):
                for x in range(wide):
                    at = (x // 8 * 64 + lab.morton(x, y)) * size
                    rows[4 * (y * wide + x):4 * (y * wide + x) + 4] = bytes(colour(data[at:at + size]))
            return bytes(rows)
        return size * wide * high, decode
    kinds = [texels(4, lambda t: t[::-1]), texels(2, None), (64, 'ETC1'), (128, 'ETC1A4'), texels(2, lambda t: (t[1],) * 3 + (t[0],)),
             texels(1, lambda t: (t[0],) * 3 + (255,)), texels(2, None), texels(1, lambda t: (t[0] // 16 * 17,) * 3 + (t[0] % 16 * 17,))]
    for kind, (size, decode) in enumerate(kinds):
        while True:
            data = pick.randbytes(size)
            try:
                if kind in (1, 6):
                    want = lab.decode16(data, wide, high, 'RGB565' if kind == 1 else 'RGB5A1')
                else:
                    want = lab.decode_etc(data, wide, high, decode) if isinstance(decode, str) else decode(data)
                break
            except ValueError:  # a block no encoder writes
                continue
        out += struct.pack('<4I', kind, wide, high, size) + data + want
    return out


def test_console():
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        (folder / 'map').write_bytes(test_map())
        (folder / 'images').write_bytes(pictures())
        subprocess.run(['clang++', '-std=c++20', '-O2', '-g', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-I' + str(NATIVE), str(NATIVE / 'tests/mesh_levels_test.cpp'), str(NATIVE / 'native/pack.cpp'), str(NATIVE / 'native/contracts.cpp'),
                        '-o', str(folder / 'test')], check=True)
        subprocess.run([str(folder / 'test'), str(folder / 'map'), str(folder / 'images')], check=True)


if __name__ == '__main__':
    for name, test in list(globals().items()):
        if name.startswith('test_'):
            test()
            print('PASS', name, flush=True)
