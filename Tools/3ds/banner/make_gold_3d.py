#!/usr/bin/env python3
"""The gold "3D" of the logo, in the look and at the place of the "HD" of the HD logo.

make_gold_3d.py HD_LOGO.png OUT.png [--shape SHAPE.png] [--whole LOGO_3D.png]
HD_LOGO.png is the 3223x2223 logo with "HD". The D is the logo's own; the 3 gets the
same gold, light edge and brown line. OUT.png has the size of the logo: only the 3D and
its black halo, everything else clear, so it can be laid over the logo without the HD.
SHAPE.png is the plain silhouette of the two letters (without halo), same size.
LOGO_3D.png is the whole logo with "3D" where it had "HD".
"""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont
from scipy import ndimage as nd

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("logo", type=Path)
p.add_argument("out", type=Path)
p.add_argument("--shape", type=Path)
p.add_argument("--whole", type=Path)
a = p.parse_args()
FONT = ("/System/Library/Fonts/Palatino.ttc", 2)
BOX = (2620, 1490, 3120, 1750)      # the work area
THREE = (2723, 1549, 129, 141)      # x, y, width, height of the 3 inside its brown line
MOVE = -14                          # both letters, to share the room the narrower 3 leaves
S = 4

logo = Image.open(a.logo).convert("RGBA")
assert logo.size == (3223, 2223), logo.size
src = np.asarray(logo.crop(BOX)).astype(np.float32)
h, w = src.shape[:2]
ink = src[..., :3].max(2) * src[..., 3] / 255 > 42
ink[:, :60] = False                 # the last s of Princess
label, n = nd.label(ink)
size = nd.sum(ink, label, range(1, n + 1))
order = [i + 1 for i in np.argsort(size)[::-1] if size[i] > 800]
boxes = {i: nd.find_objects(label)[i - 1] for i in order}
print({i: (b[1].start + BOX[0], b[0].start + BOX[1], b[1].stop + BOX[0], b[0].stop + BOX[1]) for i, b in boxes.items()})
d = max(order, key=lambda i: boxes[i][1].stop)
d_body = nd.binary_fill_holes(nd.binary_closing(np.pad(label == d, 8), iterations=3))[8:-8, 8:-8]
hole = nd.binary_opening(d_body & (src[..., :3].max(2) < 42), iterations=6)
hole = nd.binary_propagation(hole, mask=d_body & (src[..., :3].max(2) < 42))
d_ink = d_body & ~hole

# The gold by rows, from the upright strokes of the H and the D.
strips = []
for x0, x1 in ((2718, 2734), (2812, 2827), (2900, 2914)):
    strips.append(src[:, x0 - BOX[0]:x1 - BOX[0], :3])
sheet = np.concatenate([strips[1], strips[1][:, ::-1], strips[2], strips[2][:, ::-1], strips[1], strips[1][:, ::-1]], 1)
sheet = np.concatenate([sheet, sheet], 1)
rows = np.where((sheet[..., 0] > 140).mean(1) > .9)[0]
top, bottom = rows[0] + 6, rows[-1] - 6
pick = np.clip(np.arange(h), top, bottom)
pick = np.where(np.arange(h) < top, np.minimum(2 * top - np.arange(h), bottom), pick)
pick = np.where(np.arange(h) > bottom, np.maximum(2 * bottom - np.arange(h), top), pick)
sheet = sheet[pick]

font = ImageFont.truetype(FONT[0], 1600, index=FONT[1])
big = Image.new("L", (2400, 2400), 0)
ImageDraw.Draw(big).text((400, 200), "3", font=font, fill=255)
x, y, tw, th = THREE
three = Image.new("L", (w * S, h * S), 0)
three.paste(big.crop(big.getbbox()).resize((tw * S, th * S), Image.LANCZOS), ((x - BOX[0]) * S, (y - BOX[1]) * S))
three = np.asarray(three) > 127
grow = lambda m, r: nd.distance_transform_edt(~m) <= r * S
def moved(m, dx, dy):
    return nd.shift(m.astype(np.float32), (dy * S, dx * S), order=1) > .5
soft = lambda m, r: nd.gaussian_filter(m.astype(np.float32), r * S)[..., None]
line = grow(three, 5.2)             # the brown line
rgb = np.zeros((h * S, w * S, 3), np.float32)
rgb += np.array([70, 42, 14]) * line[..., None]
dark = moved(three, 1.7, 1.9) & ~three
rgb *= 1 - .9 * np.minimum(1, soft(dark, .35) * 1.15)
tile = np.zeros((h, w, 3), np.float32)
x3 = x - BOX[0]
tile[:, x3 - 4:x3 - 4 + min(sheet.shape[1], w - x3 + 4)] = sheet[:, :w - x3 + 4]
tile = np.stack([np.asarray(Image.fromarray(tile[..., c]).resize((w * S, h * S), Image.BICUBIC)) for c in range(3)], 2)
light = three & ~moved(three, 1.5, 1.9)
shade = three & ~moved(three, -1.3, -1.5)
face = tile * (1 - .38 * soft(shade, .5)) 
face = face + (np.array([255, 250, 226]) - face) * np.minimum(1, soft(light, .4) * 1.2)
m = soft(three, .12)
rgb = rgb * (1 - m) + face * m
down = lambda v: v.reshape(h, S, w, S, -1).mean((1, 3))
rgb3, a3 = down(rgb), down(line.astype(np.float32)[..., None])[..., 0]

premul = src[..., :3] * d_ink[..., None]
alpha = d_ink.astype(np.float32)
alpha = np.maximum(alpha, a3)
premul = premul + rgb3 * (1 - d_ink[..., None])
silhouette = alpha.copy()
halo = nd.gaussian_filter((nd.distance_transform_edt(alpha < .5) <= 13).astype(np.float32), 6)
edge = nd.gaussian_filter(alpha, .8)
total = edge + halo * (1 - edge)
color = np.where(total[..., None] > .002, premul / np.maximum(total[..., None], .002), 0)
picture = np.dstack([color, total * 255]).clip(0, 255).astype(np.uint8)
out = Image.new("RGBA", logo.size, (0, 0, 0, 0))
out.paste(Image.fromarray(picture), (BOX[0] + MOVE, BOX[1]))
out.save(a.out)
if a.shape:
    s = Image.new("L", logo.size, 0)
    inner = np.maximum(down(three.astype(np.float32)[..., None])[..., 0], d_ink & (nd.distance_transform_edt(d_ink) > 5.2))
    s.paste(Image.fromarray((inner * 255).astype(np.uint8)), (BOX[0] + MOVE, BOX[1]))
    s.save(a.shape)
if a.whole:
    # Without the HD: its halo goes, the shadow under the A fades out under its foot.
    base = np.asarray(logo).copy().astype(np.float32)
    y0, y1, x0 = 1503, 1760, 2640
    fade = np.clip(1 - np.arange(y1 - y0) / 60, 0, 1)
    fade = (fade * fade * (3 - 2 * fade))[:, None]
    under = np.minimum(base[y0 - 2, x0:, 3][None] * fade, base[y0:y1, x0:, 3])
    keep = np.clip(1 - np.arange(base.shape[1] - x0) / 25, 0, 1)[None]
    base[y0:y1, x0:, 3] = base[y0:y1, x0:, 3] * keep + under * (1 - keep)
    base[y0:y1, x0:, :3] *= keep[..., None]
    whole = Image.fromarray(base.clip(0, 255).astype(np.uint8))
    whole.alpha_composite(out)
    whole.save(a.whole)
