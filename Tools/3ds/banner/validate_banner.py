#!/usr/bin/env python3
"""validate_banner.py BANNER.bnr|BANNER.cgfx ...

Looks up every name of a HOME banner the way the HOME menu does. The menu does
not check the answer: one name it cannot find stops the whole console (ARM11
data abort of `menu`, address 8; v1.0 28a890de, whose bones 'Logo' and 'Words'
were in the skeleton's dictionary but not where its search tree led).
"""
import struct
import sys
from pathlib import Path


def fail(why):
    raise SystemExit(f'banner: {why}')


def unpack(data):
    """The CGFX of a CBMD file (LZ11), or the CGFX itself."""
    if data[:4] == b'CGFX':
        return data
    if data[:4] != b'CBMD':
        fail('neither a BNR nor a CGFX')
    at, = struct.unpack_from('<I', data, 8)
    sound, = struct.unpack_from('<I', data, 0x84)
    if data[sound:sound + 4] != b'CWAV' or struct.unpack_from('<I', data, sound + 12)[0] > len(data) - sound:
        fail('no whole CWAV')
    if data[at] != 0x11:
        fail('the model is not LZ11')
    size, at, out = int.from_bytes(data[at + 1:at + 4], 'little'), at + 4, bytearray()
    while len(out) < size:
        flags, at = data[at], at + 1
        for bit in range(7, -1, -1):
            if len(out) >= size:
                break
            if not flags >> bit & 1:
                out.append(data[at]); at += 1
                continue
            a, b = data[at], data[at + 1]
            if a >> 4 == 0:
                c = data[at + 2]; at += 3; count, back = ((a & 15) << 4 | b >> 4) + 0x11, ((b & 15) << 8 | c) + 1
            elif a >> 4 == 1:
                c, e = data[at + 2], data[at + 3]; at += 4; count, back = ((a & 15) << 12 | b << 4 | c >> 4) + 0x111, ((c & 15) << 8 | e) + 1
            else:
                at += 2; count, back = (a >> 4) + 1, ((a & 15) << 8 | b) + 1
            if back > len(out):
                fail('damaged LZ11')
            for _ in range(count):
                out.append(out[-back])
    return bytes(out)


class Cgfx:
    def __init__(self, data):
        self.d = data
        if data[:4] != b'CGFX' or struct.unpack_from('<I', data, 12)[0] != len(data) or len(data) >= 0x80000:
            fail('no CGFX, not its length, or 512 KB or more')

    def word(self, at):
        return struct.unpack_from('<i', self.d, at)[0]

    def to(self, at):
        """Where the relative pointer at `at` leads; None: nowhere."""
        go = self.word(at)
        if go and not 0 < at + go < len(self.d):
            fail(f'pointer out of the file at {at:#x}')
        return at + go if go else None

    def text(self, at):
        to = self.to(at)
        return self.d[to:self.d.index(b'\0', to)] if to else b''

    def names(self, at):
        """{name: object} of the dictionary at `at`, each found as the console finds it."""
        if at is None:
            return {}
        size, count = struct.unpack_from('<II', self.d, at + 4)
        if self.d[at:at + 4] != b'DICT' or size != 12 + 16 * (count + 1):
            fail(f'damaged dictionary at {at:#x}')
        rows = [struct.unpack_from('<IHH', self.d, at + 12 + 16 * n) + (self.text(at + 20 + 16 * n), self.to(at + 24 + 16 * n)) for n in range(count + 1)]
        for *_, name, _ in rows[1:]:
            before, now = rows[0], rows[rows[0][1]]
            for _ in range(count + 2):
                if before[0] <= now[0]:
                    break
                bit = now[0]
                before, now = now, rows[now[1 + (name[bit >> 3] >> (bit & 7) & 1 if bit >> 3 < len(name) else 0)]]
            if now[3] != name:
                fail(f'the dictionary at {at:#x} finds {now[3].decode()!r} for {name.decode()!r}')
        return {name: to for *_, name, to in rows[1:]}

    def every(self, magic):
        at = self.d.find(magic)
        while at >= 0:
            yield at - 4
            at = self.d.find(magic, at + 4)


def check(data):
    c = Cgfx(unpack(data))
    keys = dictionaries = 0
    for at in c.every(b'DICT'):
        keys += len(c.names(at + 4))
        dictionaries += 1
    # The tables of the DATA block: (count, dictionary) each, in the order of the format.
    kinds = ('models', 'textures', 'luts', 'materials', 'shaders', 'cameras', 'lights', 'fogs', 'scenes', 'motions')
    data_at = struct.unpack_from('<H', c.d, 6)[0]
    tables = {kind: c.names(c.to(data_at + 12 + 8 * n)) for n, kind in enumerate(kinds)}
    if b'COMMON' not in tables['models']:
        fail('no model COMMON')
    looked = 0
    bones = {}
    for at in c.every(b'SOBJ'):
        if c.d[at + 3] == 2:  # a skeleton
            bones |= c.names(c.to(at + 0x1c))
    def look(name, where, what):
        nonlocal looked
        looked += 1
        if name not in where:
            fail(f'{what} {name.decode()!r} is not there')
    for at in c.every(b'SOBJ'):
        if c.d[at + 3] == 1 and c.text(at + 0x70):  # a mesh and the bone it hangs on
            look(c.text(at + 0x70), bones, 'the bone')
    for at in c.every(b'TXOB'):
        if c.word(at) == 0x20000004:  # a material's picture
            look(c.text(at + 0x18), tables['textures'], 'the texture')
    for at in tables['motions'].values():
        for name in c.names(c.to(at + 0x1c)):
            look(name, bones, 'the moving bone')
    lights = {name: c.names(c.to(at + 0x1c)) for name, at in tables['luts'].items()}
    for at in range(data_at, len(c.d) - 12, 4):
        if c.word(at) == 0x40000000 and 0 < c.word(at + 4) < len(c.d) - at - 4 and c.d[at + 4 + c.word(at + 4):].startswith(tuple(n + b'\0' for n in lights)):
            look(c.text(at + 8), lights[c.text(at + 4)], 'the light table')
    return c, dict(dictionaries=dictionaries, keys=keys, bones=len(bones), looked=looked, bytes=len(c.d), tables={k: len(v) for k, v in tables.items() if v})


if __name__ == '__main__':
    for path in sys.argv[1:]:
        print(Path(path).name, check(Path(path).read_bytes())[1])
