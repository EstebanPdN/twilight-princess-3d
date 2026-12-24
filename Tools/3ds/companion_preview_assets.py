#!/usr/bin/env python3
"""The game's pictures and message font that companion_preview.cpp draws with, from the player's own disc.

  python3 Tools/3ds/companion_preview_assets.py game.iso FOLDER   (private data: keep it out of the repository)
"""
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from list_stage_spawns import rarc_files, read_fst, yaz0


def font(data):
    """ascent, descent, cell; then 256 (left, advance) and 256 masks of a cell, one byte a texel."""
    blocks, at = {}, 32
    for _ in range(struct.unpack_from('>I', data, 12)[0]):
        kind, size = struct.unpack_from('>4sI', data, at)
        blocks.setdefault(kind, []).append(data[at:at + size])
        at += size
    ascent, descent = struct.unpack_from('>HH', blocks[b'INF1'][0], 10)
    widths, codes = [(0, 0)] * 256, {}
    for block in blocks[b'WID1']:
        first, last = struct.unpack_from('>HH', block, 8)
        for code in range(first, min(last, 255) + 1):
            widths[code] = struct.unpack_from('>BB', block, 12 + (code - first) * 2)
    for block in blocks[b'MAP1']:
        kind, first, last, count = struct.unpack_from('>HHHH', block, 8)
        for code in range(first, min(last, 255) + 1):
            if kind == 0:
                codes[code] = code - first
            elif kind == 2:
                codes[code], = struct.unpack_from('>H', block, 16 + (code - first) * 2)
            elif kind == 3:
                for i in range(count):
                    key, value = struct.unpack_from('>HH', block, 16 + i * 4)
                    codes[key] = value
    glyphs = blocks[b'GLY1'][0]
    first, last, cw, ch, sheet, kind, across, down, width, height = struct.unpack_from('>HHHHIHHHHH', glyphs, 8)
    if kind:
        raise SystemExit('the font is not I4')
    masks = bytearray()
    for code in range(256):
        cell = bytearray(cw * ch)
        index = codes.get(code)
        if index is not None and first <= index <= last:
            page, inside = divmod(index - first, across * down)
            row, column = divmod(inside, across)
            for y in range(ch):
                for x in range(cw):
                    u, v = column * cw + x, row * ch + y
                    pair = glyphs[32 + page * sheet + ((v // 8) * (width // 8) + u // 8) * 32 + (v % 8) * 4 + u % 8 // 2]
                    cell[y * cw + x] = (pair & 15 if u & 1 else pair >> 4) * 17
        masks += cell
    # Widths are read by character, as the game does (JUTResFont::getWidthEntry).
    by_character = b''.join(bytes(widths[codes.get(c, 0)] if codes.get(c, 0) < 256 else (0, 0)) for c in range(256))
    return struct.pack('<4H', ascent, descent, cw, ch) + by_character + bytes(masks)


def main():
    iso, folder = Path(sys.argv[1]), Path(sys.argv[2])
    folder.mkdir(parents=True, exist_ok=True)
    text = ''.join(path.read_text() for path in Path(__file__).resolve().parent.glob('companion_preview*.cpp'))
    wanted = set(re.findall(r'"([a-z0-9]+_[a-z0-9_]+)"', text)) | {f'im_font_number_32_32_ganshinkyo_{d}' for d in re.findall(r'"(\d_\d\d)"', text)}
    with iso.open('rb') as disc:
        for path, (at, size) in read_fst(disc).items():
            if not re.match(r'/?res/(Layout/|Font(us|eu)/fontres)', path) or not path.endswith('.arc'):
                continue
            disc.seek(at)
            data = disc.read(size)
            for name, contents in rarc_files(yaz0(data)):
                name = name.split('/')[-1].lower()
                if name.endswith('.bfn') and 'font' in path.lower():
                    (folder / 'font.raw').write_bytes(font(contents))
                elif name.endswith('.bti') and name[:-4] in wanted:
                    (folder / name).write_bytes(contents)
                    wanted.discard(name[:-4])


if __name__ == '__main__':
    main()
