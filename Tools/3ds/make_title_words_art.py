#!/usr/bin/env python3
"""Make "Twilight Princess 3D", the small words of the title logo (runtime/title_words_art.hpp).

make_title_words_art.py HD_LOGO.png GOLD_3D.png [--preview OUT.png]
HD_LOGO.png is the 3223x2223 logo with "HD": its white and blue letters. GOLD_3D.png is
made from it by banner/make_gold_3d.py. The words are scaled to the size they have on the
400x240 screen (times 1.5), so they need no mipmaps. d_a_title.cpp draws them in place of
the logo's own, larger words. Needs Pillow, numpy and scipy.
"""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter
from scipy import ndimage as nd

W, H = 256, 32                      # the texture
BOX = (1290, 1520, 3070, 1770)      # the part of the logo
USED_W, USED_H = 208, 30            # its size in the texture, at (1, 1)
SHARPEN = 60                        # per cent

root = Path(__file__).resolve().parents[2]
p = argparse.ArgumentParser(description=__doc__)
p.add_argument("logo", type=Path)
p.add_argument("gold", type=Path)
p.add_argument("--output", type=Path, default=root / "Source/platforms/3ds/runtime/title_words_art.hpp")
p.add_argument("--preview", type=Path)
a = p.parse_args()

logo, gold = Image.open(a.logo).convert("RGBA"), Image.open(a.gold).convert("RGBA")
assert logo.size == gold.size == (3223, 2223)
src = np.asarray(logo.crop(BOX)).astype(np.float32)
r, g, b, _ = src.transpose(2, 0, 1)
# The letters, without the lines of the emblem behind them.
seed = (src[..., :3].min(2) > 190) | ((b - r > 70) & (b - g > 25))
seed[:, 2655 - BOX[0]:] = False
seed[:1555 - BOX[1]] = False
# The black halo keeps the emblem away from the letters.
body = (b > 80) & (b > r - 8)
body[:, 2655 - BOX[0]:] = False
label, n = nd.label(nd.binary_propagation(nd.binary_opening(seed, iterations=2), mask=body))
size = nd.sum(np.ones_like(label), label, range(1, n + 1))
print("letters:", sorted(int(s) for s in size)[::-1][:20])
letters = np.isin(label, [i + 1 for i in range(n) if size[i] > 900])
core = nd.binary_erosion(letters)
letters = nd.binary_dilation(letters, iterations=3)  # a stroke is one screen pixel: a little bolder
row = np.arange(src.shape[0])
known = [i for i in row if core[i].sum() > 6]
color = np.stack([np.interp(row, known, [np.median(src[i][core[i]][:, c]) for i in known]) for c in range(3)], 1)
ink = nd.gaussian_filter(letters.astype(np.float32), .7)
halo = nd.gaussian_filter((nd.distance_transform_edt(~letters) <= 14).astype(np.float32), 6)
top = np.asarray(gold.crop(BOX)).astype(np.float32) / 255
alpha = ink + halo * (1 - ink)
rgb = color[:, None] / 255 * ink[..., None]          # premultiplied from here
rgb = top[..., :3] * top[..., 3:] + rgb * (1 - top[..., 3:])
alpha = top[..., 3] + alpha * (1 - top[..., 3])
full = np.dstack([rgb, alpha])
small = np.dstack([np.asarray(Image.fromarray(full[..., c]).resize((USED_W, USED_H), Image.BOX)) for c in range(4)])
soft = np.dstack([nd.gaussian_filter(small[..., c], .9) for c in range(3)])
small[..., :3] = small[..., :3] + (small[..., :3] - soft) * SHARPEN / 100
picture = np.zeros((H, W, 4), np.float32)
picture[1:1 + USED_H, 1:1 + USED_W] = small
al = picture[..., 3].clip(0, 1)
rgb = np.where(al[..., None] > .004, picture[..., :3] / np.maximum(al[..., None], .004), 0)
image = (np.dstack([rgb, al]).clip(0, 1) * 255 + .5).astype(np.uint8)

# GX RGBA8: 4x4 tiles, 32 bytes of alpha and red, then 32 of green and blue.
data = bytearray()
for ty in range(0, H, 4):
    for tx in range(0, W, 4):
        tile = image[ty:ty + 4, tx:tx + 4].reshape(16, 4)
        data += tile[:, [3, 0]].tobytes() + tile[:, [1, 2]].tobytes()
rows = "\n".join("    " + "".join(f"{v}," for v in data[i:i + 32]) for i in range(0, len(data), 32))
a.output.write_text(f"""#pragma once
// Made by Tools/3ds/make_title_words_art.py: "Twilight Princess 3D" of the title
// logo, {W}x{H} GX RGBA8. Do not edit.
#include <cstdint>
namespace dusk::native::titlewords {{
constexpr unsigned width = {W}, height = {H};
// The part of the {logo.size[0]}x{logo.size[1]} logo that the texels 1..{USED_W} x 1..{USED_H} show.
constexpr float left = {BOX[0]}, top = {BOX[1]}, right = {BOX[2]}, bottom = {BOX[3]};
constexpr float usedWidth = {USED_W}, usedHeight = {USED_H};
alignas(32) constexpr std::uint8_t texels[] = {{
{rows}
}};
static_assert(sizeof(texels) == width * height * 4);
}}
""")
print(a.output, len(data), "bytes of texels")
if a.preview:
    Image.fromarray(image).save(a.preview)
