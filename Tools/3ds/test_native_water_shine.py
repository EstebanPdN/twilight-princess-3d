#!/usr/bin/env python3
"""The water shine compares two images as the GameCube does, whatever number its material has in the model."""
from hashlib import sha256
from pathlib import Path
import types
from unittest.mock import patch

import native_water

REDS = (0, 64, 153, 255)
SHINE = native_water.ROOMS['78d91739eac60469a0ce696c7719b306b9ab9d72da3489eda1ca17a1c4f4395b']


def images(count, width):
    """TEX1 with `count` repeating I4 images of width x width."""
    block = bytearray(32 + 32 * count)
    block[8:10] = count.to_bytes(2, 'big'); block[12:16] = (32).to_bytes(4, 'big')
    for n in range(count):
        at = 32 + 32 * n
        block[at + 2:at + 6] = width.to_bytes(2, 'big') * 2; block[at + 6:at + 8] = b'\1\1'
        block[at + 28:at + 32] = (len(block) - at).to_bytes(4, 'big')
    return bytes(block) + bytes(range(256)) * (width * width // 512)


def baked(module, data, specs, rooms):
    """Vertex red the converter leaves in each shape of `specs`."""
    meshes = [dict(id=n + 1, vertices=[dict(weights=[255, 0, 0, 0], color=[r, 7, 9, 200], uv=[[r / 256, .25]]) for r in REDS])
              for n in range(len(specs))]
    bindings = [dict(source_shape=s[1]) for s in specs]
    with patch.dict(module.ROOMS, rooms, clear=True), patch('native_indirect.derive', return_value=tuple(specs)):
        assert set(module.samples(data, images(8, 256), meshes, bindings)) == {m['id'] for m in meshes}
    for m in meshes:
        assert all(v['color'][1:] == [7, 9, 200] for v in m['vertices'])
    return [[v['color'][0] for v in m['vertices']] for m in meshes]


def shine(red, stored, program):
    """Levels where the native compare leaves the GameCube's by more than its rounding."""
    first, difference = program[0], program[1]
    assert (first['rgb'], first['rgb_function'], first['rgb_operand'][:2]) == (['texture0', 'primary', 'constant'], 'multiplyAdd', ['red', 'red'])
    assert (difference['rgb'][:2], difference['rgb_function']) == (['texture1', 'previous'], 'subtract')
    base = first['constant'] & 255
    wrong = 0
    for a in range(0, 256, 5):
        native, source = base + a * stored / 255, (223 + a * red / 255) / 2
        wrong += sum((b > native) != (b > source) for b in range(256) if abs(b - source) > 1.5)
    return wrong


def check(module):
    program = module.stage_program(dict(motion_code=7, textures=[0, 1], generators=[(1, 4, 30), (1, 4, 33)]))[0]
    # A shine at any material number: 28 is the fountain of the City in the Sky.
    for material in (0, 14, 27, 28):
        got, = baked(module, b'any room', [(material, 5, 2, 256, 32766, 2)], {})
        wrong = [shine(r, s, program) for r, s in zip(REDS, got, strict=True)]
        if any(wrong):
            return f'the shine of material {material} differs from the source at {wrong} of {52 * 256} level pairs (reds {got})'
    # The verified room: its shine is halved too, its additive crest keeps the authored colour.
    room = b'verified room'
    rooms = {sha256(room).hexdigest(): SHINE}
    with patch.dict(module.ROOMS, rooms, clear=True):
        both = module.recipes(room)
        assert [s[0] for s in both] == [27, 28] and [module.motion_code(room, s) for s in both] == [2, 3]
    got = baked(module, room, both, rooms)
    if got != [[(r + 1) // 2 for r in REDS], list(REDS)]:
        return f'the verified room has reds {got}'
    return ''


def main():
    error = check(native_water)
    assert not error, error
    path = Path(native_water.__file__)
    source = path.read_text()
    faults = {'by the material number': ('if not screen and not crest:', 'if not screen and spec[0]!=28:'),
              'the crest too': ('if not screen and not crest:', 'if not screen:'),
              'never': ('if not screen and not crest:', 'if False:')}
    for name, (old, new) in faults.items():
        assert source.count(old) == 1, name
        planted = types.ModuleType('native_water')
        exec(compile(source.replace(old, new), str(path), 'exec'), planted.__dict__)
        assert check(planted), 'planted fault not seen: ' + name
    print(f'PASS the water shine: the source\'s compare at 4 material numbers and {len(REDS)} reds, the crest untouched; {len(faults)} planted faults found')


if __name__ == '__main__':
    main()
