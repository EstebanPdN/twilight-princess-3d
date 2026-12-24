#!/usr/bin/env python3
"""The faces a model shows are those of its file (I-PICA-74).

The sky and the placed scenery ask for both sides of their materials in every
picture (setCullMode(0)). Their lists are made when the archive is loaded, and
the list of changes that follows writes three fields of the mode register and
leaves the culling alone: the request never reaches the GameCube's graphics
chip. An engine that read the live value drew the inside of every closed piece
of scenery, and the ice of Zora's Domain from below.

usage: test_drawn_faces.py [--iso ISO]   (with a disc: every such model has its list made at the load)
"""
import argparse
import re
import struct
import sys
from pathlib import Path

SOURCE = Path(__file__).resolve().parents[2] / 'Source'
CULLING = 0xC000  # the two bits of BP register 0x00
ASKING = {'d_a_bg_obj.cpp', 'd_a_vrbox.cpp', 'd_a_vrbox2.cpp'}
LISTED = {'BMDR', 'BMWR', 'BMDP', 'BMDG', 'BMDA'}  # folders whose models get their list at the load (d_resorce.cpp)


def masks(text):
    """The mask each way of writing the mode register sends before it."""
    return {name: int(mask, 16) & 0xFFFFFF for name, mask in
            re.findall(r'^void (J3DGDSetGenMode\w*)\(.*?J3DGDWriteBPCmd\((0xFE[0-9A-F]{6})\);', text, re.M | re.S)}


def problems(registers, readers, asking):
    wrong = []
    got = masks(registers)
    if got.get('J3DGDSetGenMode', 0) & CULLING != CULLING:
        wrong.append('the whole list does not write the culling')
    if got.get('J3DGDSetGenMode_3Param', CULLING) & CULLING:
        wrong.append('the list of changes writes the culling')
    wrong += [f'{name} reads the live culling' for name, text in readers.items() if re.search(r'\bgetCullMode\(|\bmCullMode\b', text)]
    wrong += [f'{name} asks for other faces and was not judged' for name in sorted(asking - ASKING)]
    return wrong


def folders(archive):
    """Folder type and name of every file of a RARC archive."""
    count, nodes, _, files, _, names = struct.unpack('>6I', archive[32:56])
    for i in range(count):
        kind, _, _, number, first = struct.unpack('>4sIHHI', archive[32 + nodes + 16 * i:][:16])
        for j in range(first, first + number):
            index, _, flags, name = struct.unpack('>4H', archive[32 + files + 20 * j:][:8])
            if index != 0xFFFF and not flags >> 8 & 2:
                at = 32 + names + name
                yield kind.decode('latin-1'), archive[at:archive.index(b'\0', at)].decode('latin-1')


def on_disc(iso):
    """The sky and the placed scenery that have no list from the load, and how many there are in all."""
    import compile_native_assets as assets
    wrong, seen = [], 0
    with open(iso, 'rb') as disc:
        files = assets.read_fst(disc)
        for path in files:
            scenery = path.startswith('/res/Object/@bg')
            if not path.endswith('.arc') or not (scenery or path.startswith('/res/Stage/')):
                continue
            disc.seek(files[path][0])
            raw = disc.read(files[path][1])
            raw = assets.yaz0(raw) if raw[:4] == b'Yaz0' else raw
            if raw[:4] != b'RARC':
                continue
            for kind, name in folders(raw):
                name = name.lower()
                if not name.endswith(('.bmd', '.bdl')) or not (scenery or name.startswith('vrbox')) or kind == 'OLD ':
                    continue  # nothing loads the folder OLD
                seen += 1
                if kind not in LISTED:
                    wrong.append(f'{path} {name}: folder {kind}, no list from the load')
    return wrong, seen


def main():
    options = argparse.ArgumentParser()
    options.add_argument('--iso')
    options = options.parse_args()
    registers = (SOURCE / 'libs/JSystem/src/J3DGraphBase/J3DGD.cpp').read_text()
    animator = SOURCE / 'libs/JSystem/src/J3DGraphAnimator'
    readers = {p.name: p.read_text() for p in [*animator.glob('*.cpp'), *animator.glob('*.h')]}
    asking = {p.name for p in (SOURCE / 'src').rglob('*.cpp') if 'setCullMode(' in p.read_text(errors='replace')}
    wrong = problems(registers, readers, asking)
    # A look that finds nothing in a tree with the faults would prove nothing.
    planted = (problems(registers.replace('0xFE073C0F', '0xFE07FC3F'), readers, asking),
               problems(registers, {'J3DModel.cpp': 'both = colors->getCullMode() == 0;'}, asking),
               problems(registers, {'J3DNativePlain.h': 'cull = lit->mCullMode;'}, asking),
               problems(registers, readers, asking | {'d_a_new.cpp'}))
    if not all(planted):
        wrong.append('a planted fault was not found')
    if asking != ASKING:
        wrong.append(f'asking now: {sorted(asking)}')
    if options.iso and not wrong:
        wrong, seen = on_disc(options.iso)
        print(f'{seen} models of the sky and of placed scenery on the disc')
    for line in wrong:
        print('FAIL', line)
    if not wrong:
        print('PASS the faces drawn are those of the file')
    return bool(wrong)


if __name__ == '__main__':
    sys.exit(main())
