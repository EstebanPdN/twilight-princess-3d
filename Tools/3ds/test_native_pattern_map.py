#!/usr/bin/env python3
"""The converter's list of what a texture pattern can bring to a material (native_pattern_map.py)."""
import struct
import zlib

import native_pattern_map as patterns
from j3d_native_geometry import u16, u32
from j3d_native_materials import convert
from native_asset_pack import compile_asset
from test_j3d_native_materials import source_fixture


def named(source, names, maps=None):
    """The material fixture's model with a texture name table, map numbers `maps` in its material."""
    source = bytearray(source)
    if maps is not None:
        at = source.index(b'MAT3')
        struct.pack_into('>2H', source, at + u32(source, at + 72), *maps)
    table = bytearray(struct.pack('>HH', len(names), 0xffff)) + bytes(4 * len(names))
    for n, name in enumerate(names):
        struct.pack_into('>H', table, 6 + 4 * n, len(table))
        table += name.encode('shift_jis') + b'\0'
    block = struct.pack('>4sIHHII12x', b'TEX1', 0, len(names), 0xffff, 32, 32 + 32 * len(names)) + bytes(32 * len(names)) + table
    block += bytes(-len(block) % 32)
    source += block[:4] + struct.pack('>I', len(block)) + block[8:]
    struct.pack_into('>II', source, 8, len(source), u32(source, 12) + 1)
    return bytes(source)


def programs(data):
    return convert(data, allow_normalized_arithmetic=True, preserve_color_parameters=True, allow_native_temporaries=True,
                   allow_multipass=True)[1] # As compile_native_assets.py does.


def units(names, maps=None):
    data = named(source_fixture(), names, maps)
    return patterns.units(data, programs(data))


def test_siblings():
    wolf = ['wl_eyeL', 'wl_eye.10', 'wl_eye.2', 'wl_eye.1', 'wl_eye.1', 'wl_eyeball.1', 'wl_eye']
    assert patterns.siblings(wolf, 4) == [1, 2, 3]
    # The rest image may have no number of its own; one without siblings has no pattern.
    assert patterns.siblings(wolf, 6) == [1, 2, 3, 4]
    assert patterns.siblings(wolf, 5) == patterns.siblings(wolf, 0) == []


def test_units():
    # The fixture's first stages read GX maps 0 and 1, texture numbers 0 and 1.
    found, refused = units(['eye.1', 'eye.2', 'light', 'eye.3'])
    assert not refused and [(u.program, u.rest, u.siblings) for u in found] == [(1, 0, [1, 3])]
    assert found[0].binding['image'] == 0 and found[0].material['id'] == 1
    # Map 1 has siblings too, but no pattern animates it.
    assert units(['light', 'eye.1', 'eye.2']) == ([], [])
    # The same numbers the other way around: the unit is the map's, not the image's.
    found, _ = units(['light', 'eye.1', 'eye.2'], maps=(1, 0))
    assert [(u.binding['image'], u.rest, u.siblings) for u in found] == [(1, 1, [2])]
    assert units([]) == ([], [])


def test_composed_units_are_refused():
    data = named(source_fixture(), ['eye.1', 'eye.2'])
    fragments = programs(data)
    fragments['materials'][0]['phase_atlas'] = True
    found, refused = patterns.units(data, fragments)
    assert not found and refused == [(1, 'composed image')]
    # One native unit for maps 0 and 1: a pattern would change both.
    fragments['materials'][0]['phase_atlas'] = False
    original = patterns.materials
    try:
        def aliased(source):
            rows = list(original(source))
            for stage in rows[0]['stages'][:1]:
                rows[0]['stages'].append(dict(stage, texture_slot=1))
            rows[0]['textures'][1] = 0
            return rows
        patterns.materials = aliased
        found, refused = patterns.units(data, fragments)
    finally:
        patterns.materials = original
    assert not found and refused == [(1, 'its units and GX maps are not one to one')]


def image(identifier, digest, **extra):
    return dict(id=identifier, width=32, height=32, native_format='rgb565', native_mip_bytes=2048, native_sha256=digest, **extra)


def test_equal_images():
    rows = [image(1, 'a'), image(2, 'b'), image(3, 'a'), image(4, 'a', scene_copy=True), image(5, 'b')]
    # The copy shown at rest is resident anyway; otherwise the first one.
    assert patterns.equal_images(rows, {3: 3}) == {1: 3, 2: 2, 3: 3, 5: 2}
    assert patterns.equal_images(rows + [dict(image(6, 'a'), width=64, height=16)], {})[6] == 6
    # A copy without the levels the one at rest was given; a frame copy is none.
    assert patterns.equal_images(rows, {3: 3, 2: 3, 4: 4, 5: 4}) == {1: 3, 2: 3, 3: 3, 5: 2}


def bti(kind=5, wrap=1, levels=1, palette=0, pixels=b'pixels'):
    return struct.pack('>BBHHBBBBHI8xBBhI', kind, 0, 32, 32, wrap, wrap, bool(palette), palette, 16 * bool(palette), 32, levels, 0, 0, 32) + pixels


def test_resident_copies():
    # Images 4, 5 and 7 are drawn at rest, 7 is the picture of 4 again. 1 is
    # also that picture and repeats; 2, 3 and 6 differ in one thing each.
    headers = {1: bti(), 2: bti(pixels=b'others'), 3: bti(levels=2), 4: bti(wrap=0), 5: bti(9, palette=2), 6: bti(9, palette=1), 7: bti(wrap=2),
               8: bti(9, wrap=0, palette=2)}
    assert all(len(b) == 38 for b in headers.values())
    assert patterns.resident_copies(headers, {4, 5, 7, 70}) == {4: 4, 5: 5, 7: 7, 1: 4, 8: 5}
    assert patterns.resident_copies(headers, set()) == {}


def test_map():
    sampler, sharp = {'wrap_s': 'repeat', 'last_level': 2}, {'lod_bias': -128}
    rows = [dict(program=4, unit=0, rest=5, images={2: sampler, 0: sharp}), dict(program=3, unit=1, rest=5, images={0: sharp, 2: sampler}),
            dict(program=3 | 1 << 16, unit=0, rest=5, images={0: sharp, 7: sampler})]
    wire = patterns.compile_map(rows, {1: 1, 3: 6})
    magic, version, size, units, choices, zero, checksum = struct.unpack_from('<8s6I', wire)
    assert (magic, version, size, units, choices, zero) == (b'DUSKTP01', 1, len(wire), 3, 3, 0)
    assert checksum == zlib.crc32(wire[:28] + wire[32:])
    # By program; the first two (a face's eyes) share one list. Number 7 has no plain image.
    assert [struct.unpack_from('<IBBBBHHI', wire, 32 + 16 * n) for n in range(3)] == \
        [(3, 1, 0, 5, 0, 0, 2, 0), (4, 0, 0, 5, 0, 0, 2, 0), (0x10003, 0, 0, 5, 0, 2, 1, 0)]
    first, second = wire[80:96], wire[96:112]
    assert struct.unpack_from('<BBH', first) == (0, 0, 1) and struct.unpack_from('<h', first, 12)[0] == -128
    assert struct.unpack_from('<BBH', second) == (2, 0, 6) and second[4] == 1 and second[10] == 2
    assert patterns.compile_map([], {}) == b''


def test_envelope():
    """The section is the last one, and an envelope without it keeps its bytes."""
    source = b'J3D2bmd3' + struct.pack('>I', 32) + bytes(20)
    bank = lambda magic, extra=b'': magic + struct.pack('<II', 1, 32 + len(extra)) + bytes(16) + extra
    plan = bytearray(bank(b'DUSKML01'))
    struct.pack_into('<I', plan, 16, 1)
    parts = source, bank(b'DUSKPN01'), b'', bank(b'DUSKMT01'), bytes(plan), [0]
    plain, section = compile_asset(*parts), bank(b'DUSKTP01', b'\1' * 20)
    packed = compile_asset(*parts, patterns=section)
    assert plain[100:124] == bytes(24)
    assert struct.unpack_from('<4I', packed, 100) == (0, 0, len(plain), len(section)) and packed[len(plain):] == section + bytes(12)
    assert packed[128:len(plain)] == plain[128:] and packed[16:100] == plain[16:100]
    both = compile_asset(*parts, deform=bank(b'DUSKDM01'), patterns=section)
    assert struct.unpack_from('<4I', both, 100) == (len(plain), 32, len(plain) + 32, len(section))


if __name__ == '__main__':
    for name, test in list(globals().items()):
        if name.startswith('test_'):
            test()
            print('PASS', name)
