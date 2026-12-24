#!/usr/bin/env python3
"""Ready models (cooked_model.hpp) of two made-up packs: cooked, adopted, damaged
and refused. The whole private set is cook_models.py --check's."""
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
NATIVE = HERE.parents[1] / 'Source/platforms/3ds'
sys.path.insert(0, str(HERE))
from cook_models import build, jobs
from native_asset_pack import compile_asset, identity, with_levels
from native_deform_map import compile_map
from native_material_pack import compile_materials
from native_mesh_levels import compile_map as compile_levels
from native_mesh_pack import MOTION_PHASES, align16, compile_pack
from native_model_plan import compile_plan
from native_pattern_map import compile_map as compile_patterns
from native_texture_pack import compile_images, extent


def original():
    """A model file with only textures: a skin, an eye (CMPR) and a coat."""
    names = [b'made_face', b'made_eye', b'made_coat']
    headers, data = bytearray(), bytearray()
    table_at = 32 + 32 * len(names)
    strings, text = bytearray(), bytearray()
    for name in names:
        strings += struct.pack('>HH', 0, 4 + 4 * len(names) + len(text))
        text += name + b'\0'
    table = struct.pack('>HH', len(names), 0xffff) + strings + text
    data_at = table_at + len(table) + 31 & ~31
    for n in range(len(names)):
        header = bytearray(32)
        struct.pack_into('>B', header, 0, 14)
        struct.pack_into('>HH', header, 2, 16, 16)
        struct.pack_into('>I', header, 28, data_at + len(data) - (32 + 32 * n))
        headers += header
        data += bytes((7 * i + 31 * n) & 255 for i in range(16 * 16 // 2))
    block = struct.pack('>4sIHHII', b'TEX1', data_at + len(data), len(names), 0xffff, 32, table_at).ljust(32, b'\0') + headers + table
    block = block.ljust(data_at, b'\0') + data
    return struct.pack('>8sII', b'J3D2bmd3', 32 + len(block), 1).ljust(32, b'\0') + block


def grid(identifier, columns, rows, **vertex):
    vertices = [{'position': [x, y, (7 * x + 3 * y) % 5 / 8], 'uv': [[x / 4, y / 4], [0, 0], [0, 0]], **vertex}
                for y in range(rows + 1) for x in range(columns + 1)]
    at = lambda x, y: y * (columns + 1) + x
    # Strip after strip down the columns: an order the vertex store can better.
    indices = [i for x in range(columns) for y in range(rows)
               for i in (at(x, y), at(x + 1, y), at(x, y + 1), at(x, y + 1), at(x + 1, y), at(x + 1, y + 1))]
    return {'id': identifier, 'vertices': vertices, 'indices': indices}


def plan(draws, materials, requirements):
    """One part and one parameter slot for each (mesh, material, palette) of `draws`."""
    uniforms, parts = [], []
    for slot, (mesh, number, palette) in enumerate(draws):
        material = next(m for m in materials if m['id'] == number)
        mask = sum(1 << n for n, image in enumerate(material.get('images', [0] * 3)) if image)
        uniforms.append({'material': number, 'anchor': number & 0xffff, 'palette': palette, 'color_mask': 1 if number in (1, LATER) else 0,
                         'coordinates': [1 if mask & 1 << n else 0 for n in range(3)], 'scene_inputs': 8 if material.get('requires_fog') else 0,
                         'motion_code': 6 if mesh == 6 else 0})
        parts.append({'mesh': mesh, 'material': number, 'uniform_slot': slot, 'sampler_mask': mask, 'pass': 'opaque',
                      'samplers': [{'wrap_s': 'repeat', 'last_level': 1 if n == 0 and number in (2, 3, 7) else 0, 'lod_bias': -64} for n in range(3)]})
    version = 4 if any(len(palette) > 8 for *_, palette in draws) else 3
    return compile_plan({'schema': f'dusklight-native-model-plan/{version}', 'requirements': requirements, 'parts': parts, 'uniforms': uniforms})


LATER = 7 | 1 << 16  # the second pass of material 7


def fewer(mesh, vertices=None):
    """Lists over a grid's vertices: one of a third of its triangles for the picture,
    then its own, one of a ninth and none for a shadow caster."""
    ix = mesh['indices']
    some = lambda step: struct.pack(f'<{len(ix[:len(ix) // step // 3 * 3])}H', *ix[:len(ix) // step // 3 * 3]).hex()
    return {'id': mesh['id'], 'vertices': vertices or len(mesh['vertices']), 'indices': len(ix), 'picture': [[1, 0]],
            'caster': [[2.5, -1], [5, 1], [10, 2]], 'together': 1, 'reach': 2, 'bones': [[8, 6, 0, 8, 6, 1]], 'lists': [some(3), some(9), '']}


def still(source, vertices=None):
    meshes = [grid(1, 16, 12), grid(2, 16, 12), grid(3, 8, 2), grid(4, 5, 2, bones=[0, 1, 0, 0], weights=[200, 55, 0, 0]), grid(5, 1, 1), grid(6, 2, 1)]
    moving = align16(4 * len(meshes[5]['vertices']))
    track = b''.join(bytes((255, phase & 255, n, 128)) * 1 for phase in range(MOTION_PHASES) for n in range(moving // 4))
    images = [{'id': n, 'width': 16, 'height': 16, 'format': kind, 'levels': [bytes((13 * n + i) & 255 for i in range(size)) for size in extent(16, 16, levels, kind)]}
              for n, kind, levels in ((1, 'etc1', 1), (2, 'etc1a4', 1), (3, 'rgb565', 2), (4, 'la8', 2), (5, 'l8', 1), (6, 'rgba8', 1), (7, 'etc1', 2), (8, 'etc1', 2))]
    texture = {'rgb': ['texture0', 'constant', 'primary'], 'alpha': ['texture0', 'constant', 'primary'], 'rgb_function': 'modulate', 'alpha_function': 'modulate'}
    after = lambda unit: {'rgb': ['previous', f'texture{unit}', 'primary'], 'alpha': ['previous', 'primary', 'primary'], 'rgb_function': 'interpolate', 'rgb_scale': 1}
    materials = [{'id': 1, 'images': [1, 0, 0], 'stages': [{**texture, 'constant_bindings': [1, 2, 3, 4]}], 'requires_fog': True},
                 {'id': 2, 'images': [3, 0, 0], 'stages': [{**texture, 'constant': 0xff402010, 'alpha': ['constant'] * 3, 'alpha_function': 'replace'}],
                  'blend': 'alpha', 'depth_write': False, 'requires_fog': True},
                 {'id': 3, 'images': [3, 4, 5], 'stages': [texture, after(1), after(2)], 'cull': 'none'},
                 {'id': 4, 'images': [2, 0, 0], 'stages': [texture], 'alpha': 'greater', 'alpha_reference': 128},
                 {'id': 5, 'stages': [{}], 'depth_test': False, 'depth_write': False, 'buffer_alpha_mask': 1, 'buffer_color': 0x12345678},
                 {'id': 6, 'images': [6, 0, 0], 'stages': [texture], 'custom_blend': {'color_source': 'sourceAlpha', 'color_destination': 'one'}, 'blend': 'custom'},
                 # Two passes straight into the picture: the second adds a live register.
                 {'id': 7, 'images': [7, 0, 0], 'stages': [texture], 'alpha': 'greater', 'depth_write': False, 'alpha_test_depth_only': True},
                 {'id': LATER, 'stages': [{'rgb': ['primary', 'constant', 'primary'], 'rgb_function': 'add', 'constant_bindings': [1, 2, 3, 0]}],
                  'blend': 'custom', 'custom_blend': {'color_destination': 'one'}, 'depth_write': False, 'later_pass': True, 'fog_black': True, 'requires_fog': True}]
    # The third has more matrices than normal rows, the fifth draws what the
    # fourth draws, posed by other matrices.
    # Texture patterns swap the second image of 3 and the one of 7; image 8 is theirs alone.
    blink = {'wrap_t': 'mirror', 'last_level': 1}
    patterns = compile_patterns([{'program': 3, 'unit': 1, 'rest': 3, 'images': {4: {}, 7: blink}}, {'program': 7, 'unit': 0, 'rest': 6, 'images': {7: blink}}],
                                {n: n for n in range(1, 9)})
    draws = [(1, 1, [1]), (2, 2, [1]), (3, 3, [*range(1, 13)]), (4, 4, [1, 2]), (4, 4, [3, 2]), (5, 5, [1]), (6, 6, [1]), (3, 7, [1]), (3, LATER, [1])]
    asset = compile_asset(source, compile_pack({'schema': 'dusklight-native-mesh/1', 'meshes': meshes}, tracks={6: (64, track)}),
                          compile_images(images), compile_materials(materials), plan(draws, materials, ['poses', 'texgen', 'fog', 'colors']),
                          [0, 1, 2, 3, 3, 4, 9, 10, 10], patterns=patterns)
    return with_levels(asset, compile_levels([fewer(meshes[0], vertices), fewer(meshes[2])]))


def miscounted(source):
    """The same with levels of another mesh than its own."""
    return still(source, vertices=220)


def moved(source):
    """A face whose vertices the game rewrites: a map says from which elements."""
    materials = [{'id': 3, 'stages': [{}]}]
    meshes = [grid(4, 5, 2), grid(8, 1, 1)]
    elements = {4: [(17 - n, n // 2) for n in range(18)], 8: [(n, 8) for n in range(4)]}
    return compile_asset(source, compile_pack({'schema': 'dusklight-native-mesh/1', 'meshes': meshes}), b'', compile_materials(materials),
                         plan([(4, 3, [1]), (8, 3, [2])], materials, ['poses']), [0, 1], deform=compile_map(elements))


def test_jobs(folder):
    """cook_models.py finds every pack's file on the disc, or stops."""
    disc, packs, report = folder / 'disc.iso', folder / 'packs', folder / 'report.json'
    names = b'\0res\0one.arc\0'
    table = struct.pack('>III', 1 << 24, 0, 3) + struct.pack('>III', 1 << 24 | 1, 0, 3) + struct.pack('>III', 5, 0x900, 77) + names
    disc.write_bytes(bytes(0x424) + struct.pack('>II', 0x500, len(table)) + bytes(0x500 - 0x42c) + table)
    packs.mkdir()
    base, stage = 'aa' * 32, 'bb' * 32
    row = {'archive': '/res/one.arc', 'model': 'two words .bmd', 'source_sha256': base, 'bank_key': base}
    report.write_text(json.dumps({'models': [row, {**row, 'bank_key': stage}, {'archive': '/res/one.arc', 'status': 'unsupported'}]}))
    (packs / f'{base}.dna').touch()
    for wanted in (None, [stage, f'{base} {0x900} 77 two words .bmd']):
        try:
            found = jobs(packs, disc, [report])
        except SystemExit:
            found = None
        assert found == wanted, found
        (packs / f'{stage}.dna').touch()


def main():
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        test_jobs(folder)
        (folder / 'banks').mkdir()
        scene = original()
        face, wrong = scene[:-1] + b'\x55', scene[:-1] + b'\x56'
        for name, source, pack in (('scene', scene, still), ('face', face, moved), ('wrong', wrong, miscounted)):
            (folder / name).write_bytes(source)
            (folder / 'banks' / f'{identity(source).hex()}.dna').write_bytes(pack(source))
        # Diagnostic builds may take a bank instead; its detail maps are linked into some images only.
        weak = ['-Wl,-U,_duskNativeDetail'] if sys.platform == 'darwin' else []
        for name, options in (('play', []), ('diagnostic', ['-DDUSK_GAME_DIAGNOSTICS=1', *weak])):
            build(NATIVE / 'tests/cooked_model_test.cpp', folder / name, '-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', *options)
            subprocess.run([str(folder / name), str(folder / 'banks'), str(folder / 'scene'), str(folder / 'face'), str(folder / 'wrong')], check=True)


if __name__ == '__main__':
    main()
