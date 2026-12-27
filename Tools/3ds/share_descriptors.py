#!/usr/bin/env python3
"""Give one PICA shader binary the operand descriptors of another.

The PICA has 512 instructions and 128 operand descriptors for its vertex unit.
The straight world programs and the fast world program they replace need 913
instructions together, so the renderer sends parts of them as draws need them
(native/pica_direct.hpp SharedCode). The descriptors do fit together: the
binary written here is SOURCE with its table replaced by BASE's, then what
BASE lacks, and every instruction pointing at the same descriptor as before.

usage: share_descriptors.py source.shbin base.shbin output.shbin
"""
import struct
import sys

FLOW = range(0x20, 0x2e)    # with nop and end: no descriptor
MAD = range(0x30, 0x40)     # five bits of descriptor, the others seven


def field(word):
    """The bits of an instruction that name its descriptor, or 0."""
    op = word >> 26
    return 0 if op in FLOW else 31 if op in MAD else 127


def tables(data):
    count = struct.unpack_from('<I', data, 4)[0]
    at = 8 + 4 * count
    if data[:4] != b'DVLB' or data[at:at + 4] != b'DVLP':
        raise ValueError('not a shader binary')
    code, words, descriptors, number = struct.unpack_from('<IIII', data, at + 8)
    return (at + code, list(struct.unpack_from('<%dI' % words, data, at + code)),
            [struct.unpack_from('<II', data, at + descriptors + 8 * n) for n in range(number)], at)


def share(source, base):
    at, code, own, header = tables(source)
    table = list(tables(base)[2])
    place = {}
    # The ones of a mad first: they must be among the first 32.
    used = sorted({(field(w) != 31, w & field(w)) for w in code if field(w)})
    for _, n in used:
        same = [m for m, entry in enumerate(table) if entry[0] == own[n][0]]
        if not same:
            same = [len(table)]
            table.append(own[n])
        place[n] = same[0]
    if len(table) > 128:
        raise ValueError('%d operand descriptors' % len(table))
    moved = []
    for w in code:
        mask = field(w)
        if mask and place[w & mask] > mask:
            raise ValueError('a mad needs descriptor %d' % place[w & mask])
        moved.append(w & ~mask | place[w & mask] if mask else w)
    out = bytearray(source)
    struct.pack_into('<%dI' % len(moved), out, at, *moved)
    out += b'\0' * (-len(out) % 4)
    struct.pack_into('<II', out, header + 16, len(out) - header, len(table))
    for entry in table:
        out += struct.pack('<II', *entry)
    return bytes(out)


def main():
    source, base = (open(name, 'rb').read() for name in sys.argv[1:3])
    with open(sys.argv[3], 'wb') as file:
        file.write(share(source, base))


if __name__ == '__main__':
    main()
