#!/usr/bin/env python3
"""Build Source/platforms/3ds/native/dump_screen.zst, the lower screen shown while
L+R+SELECT writes a full dump, while the game waits for an SD card that cannot be
read or for a good copy of a damaged data.twilight, and while the first start
copies a data.twilight that lies in many pieces (runtime/beta_screen.cpp).

It is the Public Beta 01/02 lower screen (native/beta_face.zst at the beta-02 tag):
the same background, bar box and glyphs, with the wordmark of Twilight Princess 3D
(assets/3ds/wordmark.png, made by Tools/3ds/banner/make_wordmark.py), "v1.0" in the header, without the hide button, and the dump messages in the stats area,
drawn with the font of the Beta 02 labels ("FPS", "Game speed", "Frame time").
The gold save-menu trim is not in the blob: the console borrows it from the
player's own disc at boot, as Beta 02 did.

The blob is two zstd frames:
  1. the background, RGB565, already in the lower framebuffer's order
     (240x320 rotated: column x holds screen rows bottom to top), so the console
     decompresses it straight into the framebuffer;
  2. the Beta 02 glyphs (2 sets x 29 x 26 x 16) then the message masks
     (len(LINES) x LINE_H x LINE_W) and ten 12x20 digit masks, 8-bit coverage.

Needs Pillow:  python3 Tools/3ds/make_dump_screen_art.py --preview /tmp/dump-screen.png
"""
import argparse
import subprocess
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

W, H = 320, 240
ALPHABET = "0123456789.-% msDUMPO NEFAICL"
GLYPHS = 2 * len(ALPHABET) * 26 * 16
LINE_W, LINE_H = 280, 20
# Keep in step with the Line enum in runtime/beta_screen.cpp.
LINES = [
    ("Saving Dump", 14),
    ("Saved Dump", 14),
    ("Dump cancelled", 14),
    ("Dump failed", 14),
    ("Do not turn off the console", 10),
    ("Press B to cancel", 10),
    ("Saved in /3ds/zeldatp/dumps", 10),
    ("The game goes on", 10),
    ("The SD card cannot be read", 14),
    ("The game goes on as soon as it can", 10),
    ("If this stays, copy the game files again", 10),
    ("Press HOME to leave the game", 10),
    ("data.twilight is damaged", 14),
    ("Copy it to the SD card again", 10),
    ("Block", 14),
    ("Preparing files", 14),
    ("Only once, for shorter loading times", 10),
    ("Press B to skip", 10),
    ("Older save loaded", 14),
    ("The last save could not be read", 10),
    ("This is the one before it", 10),
    ("Touch to close", 10),
]
FONT = ("/System/Library/Fonts/ヒラギノ角ゴシック W6.ttc", 0)  # matches the Beta 02 labels at 10 px
BG = (24, 24, 24)

root = Path(__file__).resolve().parents[2]
p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("--face", type=Path, help="beta_face.zst of Beta 02 (default: read from the beta-02 tag)")
p.add_argument("--output", type=Path, default=root / "Source/platforms/3ds/native/dump_screen.zst")
p.add_argument("--preview", type=Path, help="PNG of the eight states, without the trim, at 2x")
a = p.parse_args()

if a.face:
    packed = a.face.read_bytes()
else:
    packed = subprocess.run(["git", "-C", str(root), "show", "beta-02:Source/platforms/3ds/native/beta_face.zst"],
                            check=True, capture_output=True).stdout
raw = subprocess.run(["zstd", "-d", "-q", "-c"], input=packed, check=True, capture_output=True).stdout
assert len(raw) == W * H * 2 + GLYPHS, len(raw)


def rgb(v):
    return ((v >> 11) << 3, ((v >> 5) & 63) << 2, (v & 31) << 3)


face = Image.new("RGB", (W, H))
fp = face.load()
for y in range(H):
    for x in range(W):
        i = (y * W + x) * 2
        fp[x, y] = rgb(raw[i] | raw[i + 1] << 8)
glyphs = raw[W * H * 2:]

# The heading names the release, in the gold and the weight of the Beta 02 one.
HEADING = "v1.0"
LETTERS = {
    "v": ("......", "......", "##..##", "##..##", "##..##", ".####.", ".####.", "..##.."),
    "1": ("..##", ".###", "####", "..##", "..##", "..##", "..##", "..##"),
    ".": ("..", "..", "..", "..", "..", "..", "##", "##"),
    "0": (".####.", "##..##", "##..##", "##..##", "##..##", "##..##", "##..##", ".####."),
}
for y in range(8, 26):
    for x in range(90, 230):
        fp[x, y] = BG
x = 160 - (sum(len(LETTERS[c][0]) + 2 for c in HEADING) - 2) // 2
for c in HEADING:
    for y, row in enumerate(LETTERS[c], 13):
        for i, on in enumerate(row):
            if on == "#":
                fp[x + i, y] = (200, 176, 128)
    x += len(LETTERS[c][0]) + 2

# The wordmark of Twilight Princess 3D over the one of Beta 02 (Tools/3ds/banner/make_wordmark.py).
mark = Image.open(root / "assets/3ds/wordmark.png").convert("RGB")
for y in range(28, 109):
    for x in range(16, 304):
        fp[x, y] = BG
face.paste(mark, ((W - mark.width) // 2, 29))

# No hide button on this screen.
for y in range(4, 37):
    for x in range(280, W):
        fp[x, y] = BG
# Stats area (between the two rules at y 109 and 177): labels and dividers go.
for y in range(110, 177):
    for x in range(0, W):
        fp[x, y] = BG

# Message masks, centred in LINE_W x LINE_H, rendered at 4x then box-filtered.
masks = bytearray()
# Center numeric suffixes from the same font at runtime.
for text, size in LINES + [(str(i),14) for i in range(10)]:
    S = 4
    width = 12 if text.isdecimal() else LINE_W
    font = ImageFont.truetype(FONT[0], size * S, index=FONT[1])
    c = Image.new("L", (width * S, LINE_H * S), 0)
    d = ImageDraw.Draw(c)
    w = d.textlength(text, font=font)
    assert w <= width * S - 8, (text, w / S)
    asc, desc = font.getmetrics()
    d.text(((width * S - w) / 2, (LINE_H * S - (asc + desc)) / 2), text, font=font, fill=255)
    masks += c.resize((width, LINE_H), Image.BOX).tobytes()

background = bytearray(W * H * 2)
for y in range(H):
    for x in range(W):
        r, g, b = fp[x, y]
        v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
        i = (x * H + (H - 1 - y)) * 2
        background[i:i + 2] = v.to_bytes(2, "little")


def zstd(data):
    return subprocess.run(["zstd", "-19", "-q", "-c"], input=bytes(data), check=True, capture_output=True).stdout


blob = zstd(background) + zstd(glyphs + masks)
a.output.write_bytes(blob)
print(f"{a.output}: {len(blob)} bytes (background {len(background)}, text {len(glyphs) + len(masks)} raw)")

if a.preview:
    # Mirrors paint(), paintDiscError(), paintOlderSave() and paintPreparing() in beta_screen.cpp, minus the disc trim.
    BX, BY, BW, BH = 19, 185, 282, 42

    def blend(img, x, y, color, cov):
        if cov <= 0:
            return
        o = img.getpixel((x, y))
        img.putpixel((x, y), tuple((o[k] * (255 - cov) + color[k] * cov) // 255 for k in range(3)))

    def line(img, n, y, color, number=''):
        m = masks[n * LINE_W * LINE_H:(n + 1) * LINE_W * LINE_H]
        x0 = (W - LINE_W) // 2 - ((7 + len(number) * 11) // 2 if number else 0)
        for j in range(LINE_H):
            for i in range(LINE_W):
                blend(img, x0 + i, y + j, color, m[j * LINE_W + i])
        end = max(i % LINE_W for i, a in enumerate(m) if a)
        for digit, ch in enumerate(number):
            start = len(LINES) * LINE_W * LINE_H + int(ch) * 12 * LINE_H
            for i in range(12 * LINE_H):
                blend(img, x0 + end + 6 + digit * 11 + i % 12, y + i // 12, color, masks[start + i])

    def glyph_text(img, s, cx, y):
        x = cx - len(s) * 9 // 2
        for ch in s:
            k = ALPHABET.find(ch)
            if k >= 0:
                g = glyphs[((len(ALPHABET) + k) * 26) * 16:]
                for j in range(26):
                    for i in range(16):
                        if g[j * 16 + i]:
                            blend(img, x + i, y + j, rgb(0xffde), g[j * 16 + i])
            x += 9

    shots = []
    for title, sub, hint, pct, label in [(0, 4, 5, 42, "42%"), (1, 6, None, 100, "DONE"),
                                          (2, 7, None, 0, "CANCELLED"), (3, 7, None, 0, "FAILED"),
                                          (15, 16, 17, 47, "47%")]:
        img = face.copy()
        line(img, title, 118, (240, 236, 224), '002' if title in (0, 1) else '')
        line(img, sub, 140, (200, 196, 184))
        if hint is not None:
            line(img, hint, 155, (150, 146, 134))
        for x in range(BX + 4, BX + 4 + (BW - 8) * pct // 100):
            for y in range(BY + 4, BY + BH - 4):
                img.putpixel((x, y), (39, 105, 66))
        glyph_text(img, label, 160, 200)
        shots.append(img)
    for texts in ([(8, 118, (240, 236, 224), ''), (9, 140, (200, 196, 184), ''), (10, 155, (150, 146, 134), '')],
                  [(12, 114, (240, 236, 224), ''), (13, 136, (200, 196, 184), ''), (14, 153, (150, 146, 134), '10234')],
                  [(18, 118, (240, 236, 224), ''), (19, 140, (200, 196, 184), ''), (20, 155, (200, 196, 184), '')]):
        img = face.copy()
        for n, y, color, number in [*texts, (21 if texts[0][0] == 18 else 11, 196, (240, 236, 224), '')]:
            line(img, n, y, color, number)
        shots.append(img)
    sheet = Image.new("RGB", (W * 2 + 8, H * 4 + 24), (0, 0, 0))
    for k, img in enumerate(shots):
        sheet.paste(img, ((k % 2) * (W + 8), (k // 2) * (H + 8)))
    sheet.resize((sheet.width * 2, sheet.height * 2), Image.NEAREST).save(a.preview)
