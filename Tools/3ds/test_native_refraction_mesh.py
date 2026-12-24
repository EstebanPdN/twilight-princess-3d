#!/usr/bin/env python3
"""Offsets of a still picture written into the mesh (native_refraction_mesh.BENT); --iso also checks the disc's own files."""
import argparse
from hashlib import sha256
from math import floor
from pathlib import Path
import random
import struct
from unittest.mock import patch

import native_refraction_mesh as refraction
from j3d_native_geometry import Arrays, convert, descriptor, finished, packets, sections, shaped, span, u16, u32
from test_j3d_native_geometry import append, finish, half, word


def grid_model(offsets):
    """One quad of two triangles whose fourth coordinate set runs twice over
    an 8x8 I4 picture. The triangles share an edge, but the second one hangs
    a repeat further along the picture: equal in every native attribute."""
    vertices = bytearray(64)
    formats = [(9, 1, 4, 0), (13, 1, 4, 0), (14, 1, 4, 0), (16, 1, 4, 0)]
    word(vertices, 8, append(vertices, 16, b''.join(struct.pack('>IIIB3x', *f) for f in formats) + struct.pack('>I12x', 255)))
    corners = [(0, 0), (1, 0), (0, 1), (1, 1)]
    word(vertices, 12, append(vertices, 16, b''.join(struct.pack('>3f', x * 80, 0, y * 80) for x, y in corners)))
    word(vertices, 32, append(vertices, 16, b''.join(struct.pack('>2f', x, y * 2) for x, y in corners)))
    word(vertices, 36, append(vertices, 16, b''.join(struct.pack('>2f', x * 3, y - 1) for x, y in corners)))
    fourth = [(x * 2 + turn, y * 2) for turn in (0, .5) for x, y in corners]
    word(vertices, 44, append(vertices, 16, b''.join(struct.pack('>2f', *p) for p in fourth)))
    vertices = finish(vertices, b'VTX1')
    draw = bytearray(20); half(draw, 8, 1)
    word(draw, 12, append(draw, 4, bytes(1))); word(draw, 16, append(draw, 4, bytes(2))); draw = finish(draw, b'DRW1')
    joints = bytearray(24); half(joints, 8, 1); joints = finish(joints, b'JNT1')
    shape = bytearray(44); half(shape, 8, 1)
    record = bytearray(40); half(record, 2, 1)
    word(shape, 12, append(shape, 4, record)); word(shape, 16, append(shape, 2, bytes(2)))
    word(shape, 24, append(shape, 4, b''.join(struct.pack('>II', a, 2) for a in (9, 13, 14, 16)) + struct.pack('>II', 255, 0)))
    word(shape, 28, append(shape, 2, bytes(2)))
    display = struct.pack('>BH', 0x90, 6) + b''.join(bytes((i, i, i, i + 4 * second)) for i, second in
                                                     ((0, 0), (1, 0), (2, 0), (2, 1), (1, 1), (3, 1)))
    display += bytes(-len(display) % 32)
    word(shape, 32, append(shape, 32, display))
    word(shape, 36, append(shape, 4, struct.pack('>HHI', 0, 1, 0)))
    word(shape, 40, append(shape, 4, struct.pack('>II', len(display), 0))); shape = finish(shape, b'SHP1')
    images = bytearray(32); half(images, 8, 1); word(images, 12, 32)
    header = bytearray(32); header[2:6] = struct.pack('>HH', 8, 8); header[6:8] = b'\1\1'; word(header, 28, 32)
    images = finish(images + header + bytes(a << 4 | b for a, b in zip(offsets[::2], offsets[1::2])), b'TEX1')
    blocks = vertices + draw + joints + shape + images
    return b'J3D2bmd3' + struct.pack('>II16x', 32 + len(blocks), 5) + blocks


def picture(offsets, s, t, size=8):
    """What the original samples at (s, t): a repeating picture, bilinear."""
    x, y = s * size - .5, t * size - .5
    level = 0
    for dx in (0, 1):
        for dy in (0, 1):
            weight = abs(1 - dx - (x - floor(x))) * abs(1 - dy - (y - floor(y)))
            level += weight * 17 * offsets[(floor(y) + dy) % size * size + (floor(x) + dx) % size]
    return level


def synthetic():
    rng = random.Random(3)
    offsets = [rng.randrange(16) for _ in range(64)]
    data = grid_model(offsets)
    plain = convert(data)[0]['meshes'][0]
    assert len(plain['vertices']) == 4 and len(plain['indices']) == 6
    rule = dict(shape=0, levels=2, attribute=16, image=0, step=.03125, reads={0: (8, 16), 1: (32, 4)})
    shaped.cache_clear(), finished.cache_clear()  # they remember the model without the rule
    with patch.dict(refraction.BENT, {sha256(data).hexdigest(): rule}):
        mesh = convert(data)[0]['meshes'][0]
    # Two of the four corners belong to both triangles with another offset in each.
    assert len(mesh['vertices']) == 2 * 15 and len(mesh['indices']) == 2 * 3 * 16
    bent = 0
    for n, index in enumerate(mesh['indices']):
        v = mesh['vertices'][index]
        assert set(v) == {'position', 'normal', 'uv', 'color', 'bones', 'weights'} and len(v['uv']) == 3
        x, y = v['position'][0] / 80, v['position'][2] / 80
        offset = (picture(offsets, x * 2 + (.5 if n >= 48 else 0), y * 2) - 128) * .03125
        bent += abs(offset) > .5
        for got, expected in zip(v['uv'][0] + v['uv'][1], (x + offset / 8, y * 2 + offset / 16, x * 3 + offset / 32, y - 1 + offset / 4), strict=True):
            assert abs(got - expected) < 1e-9, (n, got, expected)
        assert v['uv'][2] == [0, 0]
    assert bent > 40
    print('PASS offsets of a still picture at every point of the refined mesh, seams included')


def ground(iso):
    """demo18's ground: the table against the file, and what the refined mesh keeps of the bend."""
    from j3d_material_source import Tables
    from j3d_native_model import hierarchy
    from native_indirect import texture_srt
    from test_native_source_defaults import load
    data = load(iso, '/res/Object/Demo18_00.arc', 'demo18_ground_cut00_gp_1.bmd')
    rule, blocks, material = refraction.BENT[sha256(data).hexdigest()], sections(data), 4
    assert hierarchy(blocks)['shape_owners'][rule['shape']] == material
    mat, tex = blocks['MAT3'], blocks['TEX1']
    table = Tables(mat)
    record = table.get(12, u16(table.get(16, material, 2), 0), 332)
    entry = lambda at, n, field, size: table.get(field, u16(record, at + 2 * n), size)
    image = lambda slot: u16(entry(132, slot, 72, 2), 0)
    size = lambda index: struct.unpack_from('>HH', tex, u32(tex, 12) + 32 * index + 2)
    generators = [tuple(entry(40, n, 56, 4)[:3]) for n in range(table.get(52, record[3], 1)[0])]
    # One lookup, its picture and matrix, on a coordinate native vertices do not carry.
    indirect = table.get(24, material, 312)
    assert indirect[1] == 1 and indirect[4:6] == bytes((3, 3)) and indirect[104:106] == bytes(2)
    assert generators[3] == (1, 4 + rule['attribute'] - 13, 60) and rule['attribute'] > 15 and image(3) == rule['image']
    rows, exponent = struct.unpack_from('>6f', indirect, 20), struct.unpack_from('>b', indirect, 44)[0]
    assert rows == (rows[0], 0, 0, 0, rows[0], 0) and rule['step'] == int(rows[0] * 1024) / 1024 * 2 ** exponent
    bent, straight = {}, set()
    for stage in range(table.get(88, record[4], 1)[0]):
        coordinate, slot = entry(188, stage, 76, 4)[:2]
        source = generators[coordinate][1] - 4
        if any(indirect[120 + 12 * stage:][:9]):
            assert indirect[120 + 12 * stage:][:9] == bytes((0, 0, 7, 1, 0, 0, 0, 0, 0))
            assert generators[coordinate] == (1, 4 + source, 30 + 3 * coordinate)
            matrix = texture_srt(mat, material, coordinate)
            assert matrix['scale'] == (1, 1) and not matrix['rotation']
            bent[source] = size(image(slot))
        else:
            straight.add(source)
    assert bent == rule['reads'] and not straight & set(bent)
    # The one animation slides both layers; it never turns, scales or moves the picture.
    slide = load(iso, '/res/Object/Demo18_00.arc', 'demo18_ground_cut07_gp_1_o.btk')[32:]
    tables, scales, turns = u16(slide, 12) // 3, u16(slide, 14), u16(slide, 16)
    assert {slide[u32(slide, 32) + n] for n in range(tables)} == set(bent)
    assert set(struct.unpack_from('>%df' % scales, slide, u32(slide, 40))) == {1.}
    assert set(struct.unpack_from('>%dh' % turns, slide, u32(slide, 44))) == {0}

    # The source triangles with their fourth set, and where the refined corners lie in one.
    shape, arrays, number = blocks['SHP1'], Arrays(blocks['VTX1']), rule['shape']
    record = u32(shape, 12) + u16(shape, u32(shape, 16) + 2 * number) * 40
    draw = u32(shape, 40) + u16(shape, record + 8) * 8
    vertices, indices, _, _ = packets(span(shape, u32(shape, 32) + u32(shape, draw + 4), u32(shape, draw)),
        descriptor(shape, u32(shape, 24) + u16(shape, record + 4), arrays), arrays, [0] + [None] * 9, (rule['attribute'],))
    unit = dict(vertices=[dict(position=[n == k for n in range(3)], normal=[0, 0, 1], uv=[[0, 0]] * 3, color=[255] * 4,
                               bones=[0] * 4, weights=[255, 0, 0, 0]) for k in range(3)], indices=[0, 1, 2])
    refraction.subdivide(unit, rule['levels'])
    places = [unit['vertices'][i]['position'] for i in unit['indices']]
    result, _, manifest = convert(data)
    mesh, = [m for m, b in zip(result['meshes'], manifest['meshes'], strict=True) if b['source_shape'] == number]
    assert len(mesh['indices']) == len(indices) * 4 ** rule['levels'] and len(mesh['vertices']) <= 2048
    offsets = [tex[u32(tex, 12) + 32 * rule['image'] + u32(tex, u32(tex, 12) + 32 * rule['image'] + 28) + n // 2] >> 4 * (1 - n % 2) & 15 for n in range(4096)]
    texels = [offsets[(y // 8 * 8 + x // 8) * 64 + y % 8 * 8 + x % 8] for y in range(64) for x in range(64)]
    lost = whole = 0
    for n in range(0, len(mesh['indices']), 3):
        corners = [vertices[i] for i in indices[n // len(places) * 3:][:3]]
        at = [sum(p) / 3 for p in zip(*places[n % len(places):][:3], strict=True)]
        mean = lambda values: [sum(w * x for w, x in zip(at, axis, strict=True)) for axis in zip(*values, strict=True)]
        s, t = mean([arrays.fetch(rule['attribute'], v['source'][0]) for v in corners])
        real = (picture(texels, s, t, 64) - 128) * rule['step']
        for source, (width, height) in rule['reads'].items():
            shown = [sum(mesh['vertices'][i]['uv'][source][k] for i in mesh['indices'][n:n + 3]) / 3 - x
                     for k, x in enumerate(mean([v['uv'][source] for v in corners]))]
            assert abs(shown[0] * width - shown[1] * height) < 1e-6
            lost += abs(shown[1] * height - real)
            whole += abs(real)
    assert lost < .3 * whole, (lost, whole)
    print('PASS demo18 ground: table, animation and mesh; %d vertices, %d triangles, %.0f %% of the bend lost' %
          (len(mesh['vertices']), len(mesh['indices']) // 3, 100 * lost / whole))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--iso', type=Path)
    args = parser.parse_args()
    synthetic()
    if args.iso:
        ground(args.iso)
