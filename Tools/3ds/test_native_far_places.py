#!/usr/bin/env python3
"""Texture places brought nearer by whole repeats (native_far_places.py).

A floor like that of the bridge in Hyrule Field, three hundred repeats long,
goes through the module with every kind of image and program a place may have.
Each corner must show the texel it showed, all three of a triangle must move
together, and nothing may move that is not a plain place of repeating images.
Then faults are planted in the module, and each must be found.
"""
import random
import types
from pathlib import Path

import j3d_native_geometry as geometry
from test_j3d_native_geometry import model

SOURCE = (Path(__file__).resolve().parent / 'native_far_places.py').read_text()
UV0, UV1, MOVING, CLOUDS = (1, 4, 60, 255), (1, 5, 60, 255), (1, 4, 30, 255), (0, 0, 33, 255)
SIZES = {1: (128, 128), 2: (256, 64), 3: (128, 128)}
REPEAT, MIRROR, CLAMP = (dict(wrap_s=w, wrap_t=w) for w in ('repeat', 'mirror', 'clamp'))
ACROSS = dict(wrap_s='clamp', wrap_t='repeat')


def floor(far=300., start=-298.62, wide=3):
    """A strip of quads along u and v at once, with a second place that stays near; one triangle in seven is large."""
    vertices, indices, across = [], [], wide+1
    count = 60
    for n in range(count+1):
        for m in range(across):
            u = start + far*n/count
            vertices.append(dict(position=[n*10., 0., m*10.], normal=[0, 1, 0], uv=[[u, m*.7+u/2], [n % 2, m*.25], [0, 0]], color=[n, m, 0, 255], bones=[0]*4, weights=[255, 0, 0, 0]))
    for n in range(count):
        for m in range(wide):
            a, b = n*across+m, (n+1)*across+m
            indices += [a, b, a+1, a+1, b, b+1]
            if (n*wide+m) % 7 == 0 and n+6 <= count:
                indices += [a, (n+6)*across+m, a+1]
    return dict(id=1, vertices=vertices, indices=indices)


def world(units, generators, images=(1, 0, 0), flags={}, indirect=False, more=()):
    """(sources, plan, records) of one material that reads these [(sampler, coordinate)]."""
    coordinates = [c+1 for _, c in units] + [0]*(3-len(units))
    parts = [dict(mesh=1, material=1, uniform_slot=0, samplers=[s for s, _ in units] + [{}]*(3-len(units)))]
    uniforms = [dict(coordinates=coordinates, **flags)]
    records = {1: dict(images=list(images))}
    for n, (sampler, coordinate, image) in enumerate(more, 1): # further programs of the same draw
        parts.append(dict(mesh=1, material=1 | n << 16, uniform_slot=n, samplers=[sampler, {}, {}]))
        uniforms.append(dict(coordinates=[coordinate+1, 0, 0]))
        records[1 | n << 16] = dict(images=[image, 0, 0])
    return {1: dict(source_indirect=indirect, generators=list(generators))}, dict(parts=parts, uniforms=uniforms), records


CASES = [ # what it is, the world, the axes that move ('' for none) and the patterns
    ('a floor that repeats', world([(REPEAT, 0)], [UV0]), 'uv', ()),
    ('one that mirrors', world([(MIRROR, 0)], [UV0]), 'uv', ()),
    ('two images at one place', world([(REPEAT, 0), (MIRROR, 0)], [UV0], (1, 2, 0)), 'uv', ()),
    ('with the shadow of the clouds', world([(REPEAT, 0), (REPEAT, 1)], [UV0, CLOUDS], (1, 3, 0)), 'uv', ()),
    ('held at the edge across', world([(ACROSS, 0)], [UV0]), 'v', ()),
    ('held at the edge', world([(CLAMP, 0)], [UV0]), '', ()),
    ('the second image held', world([(REPEAT, 0), (CLAMP, 0)], [UV0], (1, 2, 0)), '', ()),
    ('another program holds it', world([(REPEAT, 0)], [UV0], more=[(ACROSS, 0, 1)]), 'v', ()),
    ('two programs that repeat', world([(REPEAT, 0)], [UV0], more=[(REPEAT, 0, 2)]), 'uv', ()),
    ('a matrix moves it', world([(REPEAT, 0)], [MOVING]), '', ()),
    ('read plain and by a matrix', world([(REPEAT, 0), (REPEAT, 1)], [UV0, MOVING], (1, 2, 0)), '', ()),
    ('made from another place', world([(REPEAT, 0), (REPEAT, 1)], [UV0, (1, 12, 60, 255)], (1, 2, 0)), '', ()),
    ('moved in the vertex program', world([(REPEAT, 0)], [UV0], flags=dict(motion_code=4)), '', ()),
    ('thrown about by an image', world([(REPEAT, 0)], [UV0], indirect=True), '', ()),
    ('a pattern brings an image that is held', world([(REPEAT, 0)], [UV0]), '', [dict(program=1, unit=0, images={4: CLAMP})]),
    ('a pattern of images that repeat', world([(REPEAT, 0)], [UV0]), 'uv', [dict(program=1, unit=0, images={4: MIRROR})]),
    ('only the near place is read', world([(REPEAT, 0)], [UV1]), '', ()),
]


def check(module):
    """Every case; what was moved."""
    told = []
    for name, (sources, plan, records), axes, patterns in CASES:
        before, mesh = floor(), floor()
        old, order = mesh['vertices'], mesh['indices']
        moved = module.near([mesh], sources, plan, records, SIZES, patterns)
        if not axes:
            assert not moved and mesh['vertices'] is old and mesh['indices'] is order and mesh == before, (name, 'was moved')
            continue
        assert moved == {1: moved[1]} and moved[1] > 100 and len(mesh['indices']) == len(before['indices']), name
        far = 0.
        for at in range(0, len(before['indices']), 3):
            was, now = ([m['vertices'][i] for i in m['indices'][at:at+3]] for m in (before, mesh))
            steps = {tuple(tuple(a-b for a, b in zip(p, q)) for p, q in zip(v['uv'], w['uv'])) for v, w in zip(was, now)}
            for v, w in zip(was, now):
                assert {k: x for k, x in v.items() if k != 'uv'} == {k: x for k, x in w.items() if k != 'uv'}, (name, 'another vertex')
            whole = {tuple(tuple(round(x) for x in pair) for pair in s) for s in steps}
            assert len(whole) == 1 and all(abs(x-round(x)) < 1e-6 for s in steps for pair in s for x in pair), (name, 'a triangle is torn or not whole repeats away')
            (own, second, third), = whole
            assert second == third == (0, 0) and all(x % 2 == 0 for x in own), (name, 'a mirrored image would turn')
            assert ('u' in axes or not own[0]) and ('v' in axes or not own[1]), (name, 'an axis that is held')
            for axis, letter in enumerate('uv'):
                values = [w['uv'][0][axis] for w in now]
                if letter in axes:
                    far = max(far, max(map(abs, values)) - (max(values)-min(values))/2)
        assert far <= module.CELL/2+1e-6, (name, 'still far', far)
        # The corners of a cell stay one vertex: only the borders are there twice.
        borders = len(axes)*(300/module.CELL+1)
        assert len(mesh['vertices']) <= len(before['vertices']) + borders*4*8, (name, len(mesh['vertices']), 'vertices')
        assert len({id(v) for v in mesh['vertices']}) == len(mesh['vertices']) and set(mesh['indices']) == set(range(len(mesh['vertices']))), name
        told.append(f"{name} {len(before['vertices'])} -> {len(mesh['vertices'])}")
    # A draw that stays within half of what the PICA counts keeps its bytes.
    sources, plan, records = CASES[0][1]
    near = floor(far=2*module.FAR/128-2, start=1-module.FAR/128)
    kept = near['vertices']
    assert not module.near([near], sources, plan, records, SIZES) and near['vertices'] is kept, 'a near draw was moved'
    return told


def loaded(text):
    module = types.ModuleType('planted')
    exec(compile(text, 'native_far_places.py', 'exec'), module.__dict__)
    return module


FAULTS = [
    ('every corner for itself', "(min(values)+max(values))/2/CELL", "values[0]/CELL"),
    ('an odd cell', 'CELL = 32 ', 'CELL = 31 '),
    ('no cell at all', "steps.append(CELL*round((min(values)+max(values))/2/CELL))", "steps.append(round((min(values)+max(values))/2/CELL*8)*CELL/8+.5)"),
    ('images that are held', "all(s.get(wrap, 'clamp') != 'clamp' for s in samplers)", 'True'),
    ('one program for all', 'if k not in fixed[mesh]', 'if True'),
    ('any matrix', 'generator[2] == IDENTITY', 'True'),
    ('moved in the vertex program', "moved = source['source_indirect'] or any(", "moved = source['source_indirect'] and any("),
    ('what a pattern brings', "[part['samplers'][unit], *brought.get((program, unit), ())]", "[part['samplers'][unit]]"),
    ('the place another is made from', "number = source-12", 'return None'),
    ('corners kept from another cell', 'key = (i, *steps)', 'key = i'),
    ('the wrong axis', "uv[place][axis] -= step", 'uv[place][axis-1] -= step'),
    ('every draw', 'FAR = 16384 ', 'FAR = 0 '),
    ('never far', 'FAR = 16384 ', 'FAR = 1e9 '),
    ('no vertex shared', 'if key not in lookup:', 'if True:'),
]


def main():
    told = check(loaded(SOURCE))
    # The converter hands its finished meshes over before they are packed.
    seen = []

    def near(meshes):
        seen.extend(meshes)
        meshes[0]['vertices'][0]['uv'][0][0] += 32
    plain, moved = geometry.convert(model())[1], geometry.convert(model(), near=near)[1]
    assert seen and plain != moved and len(plain) == len(moved), 'convert does not hand its meshes over'
    for name, old, new in FAULTS:
        assert SOURCE.count(old) == 1, (name, 'is not there to plant')
        module = loaded(SOURCE.replace(old, new))
        try:
            check(module)
        except (AssertionError, IndexError, KeyError):
            continue
        raise SystemExit(f'Planted fault not found: {name}')
    print('PASS', len(CASES), 'kinds of place,', '; '.join(told), f'| {len(FAULTS)} planted faults found')


if __name__ == '__main__':
    main()
