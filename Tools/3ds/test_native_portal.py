#!/usr/bin/env python3
"""The clouds of a portal averaged along the warp the converter drops (native_portal.py), on images made here."""
import sys
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import native_portal as portal


def i4(side, value):
    """BTI of a square I4 image; value(x, y): 0..15."""
    header = bytearray(32)
    header[2:6], header[24], header[28:32] = side.to_bytes(2, 'big')*2, 1, (32).to_bytes(4, 'big')
    texels = [value(left+x, top+y) for top in range(0, side, 8) for left in range(0, side, 8) for y in range(8) for x in range(8)]
    return bytes(header) + bytes(a << 4 | b for a, b in zip(texels[::2], texels[1::2]))


def main():
    count = 0
    clouds = i4(32, lambda x, y: (3*x + 5*y) % 16)
    rows = portal.grey(clouds, 32)
    assert rows[9][20] == 17*((60 + 45) % 16) and len(rows) == 32 and {len(row) for row in rows} == {32}; count += 1
    # Lines of one brightness b: every place reads the clouds (b - 128)*STEP away, to the left and down, round the edge.
    for level in (0, 15):
        light = portal.shares([[255]*128]*128, [[17*level]*256]*256)
        assert light == [float(n == level) for n in range(16)]
        move = portal.STEP*(17*level - 128)
        row = [[17*(8 + (x == 20)*7) for x in range(32)] for y in range(32)]
        got = portal.averaged(row, light)
        at = 20 + move
        for x in range(32):
            near = max(0, 1 - abs((x - at + 16) % 32 - 16))
            assert abs(got[7][x] - (136 + 119*near)) <= .51, (level, x, got[7][x]); count += 1
        column = portal.averaged([[17*(8 + (y == 20)*7)]*32 for y in range(32)], light)
        peak = max(range(32), key=lambda y: column[y][0])
        assert abs((peak - (20 - move) + 16) % 32 - 16) <= .5, (level, peak, move); count += 1
    # Only what shows counts, and an even ground stays as it is.
    light = portal.shares([[0]*64 + [255]*64]*128, [[0]*128 + [255]*128]*256)
    assert light[15] == 1 and not any(light[:15]); count += 1
    assert portal.averaged([[136]*32]*32, [1/16]*16) == [[136]*32]*32; count += 1
    images = [(0, i4(128, lambda x, y: 15*(x == y)), {'a': 1}), (1, i4(256, lambda x, y: 15*(x//2 == y//2)), {}), (2, clouds, {'mip_levels': 1})]
    made = portal.portal_images((0, 1, 2), iter(images))
    assert made[:2] == images[:2] and made[2][0] == 2 and made[2][2]['source_format'] == 1 and made[2][2]['mip_levels'] == 1; count += 1
    bti = made[2][1]
    want = portal.averaged(rows, portal.shares(portal.grey(images[0][1], 128), portal.grey(images[1][1], 256)))
    assert bti[0] == 1 and bti[1:28] == clouds[1:28] and len(bti) == 32 + 1024
    assert all(bti[32 + (y//4*4 + x//8)*32 + y%4*8 + x%8] == want[y][x] for y in range(32) for x in range(32)); count += 1
    for wrong in (b'\1' + clouds[1:], i4(64, lambda x, y: 0)):
        try:
            portal.grey(wrong, 32)
        except ValueError:
            count += 1
        else:
            raise AssertionError('An image of another kind was taken')
    assert portal.portal(b'') is None and all(len(key) == 64 for key in portal.PORTALS); count += 1
    print('PASS', count)


if __name__ == '__main__':
    main()
