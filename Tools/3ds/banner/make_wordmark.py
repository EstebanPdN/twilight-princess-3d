#!/usr/bin/env python3
"""The wordmark of the lower screen while files are copied or a dump is written.

make_wordmark.py LOGO_3D.png OUT.png   writes the band between the heading and the first rule, 300x78.
LOGO_3D.png is the whole logo (3223x2223) made by make_gold_3d.py --whole: "Twilight Princess" small and
under ZELDA, the gold 3D where the HD logo has its HD.
"""
import sys
import numpy as np
from PIL import Image, ImageFilter

W, H, BG = 300, 78, 24
logo = Image.open(sys.argv[1]).convert('RGBA')
assert logo.size == (3223, 2223)
black = Image.new('RGBA', logo.size, (0, 0, 0, 255))
black.alpha_composite(logo)
im = np.array(black.convert('RGB')).astype(float)
im[760:900, 2745:2850] = 0                        # the trade mark, a dot at this size
# Behind the small words the lines of the emblem are only noise at this size: keep the letters.
for y0, y1, x0, x1 in ((557, 774, 1295, 2745), (1505, 1852, 1212, 2660)):
    part = im[y0:y1, x0:x1]
    letter = (part.min(2) > 185) | (part[..., 2]-part[..., 0] > 60) & (part[..., 2]-part[..., 1] > 22)
    red = part[..., 0]-part[..., 2] > 60
    soft = np.array(Image.fromarray(((letter | red)*255).astype(np.uint8)).filter(ImageFilter.MedianFilter(5)).filter(ImageFilter.MaxFilter(7)))/255
    im[y0:y1, x0:x1] = part*np.maximum(soft, .22)[..., None]
# The band: the letters whole, the emblem fading out above and below them.
top, bottom = 613, 1797
rows = np.arange(im.shape[0])
im *= np.clip(np.minimum((rows-top+28)/56, (bottom+28-rows)/56), 0, 1)[:, None, None]
half = W/(H/(bottom-top))/2
cx = logo.size[0]/2
pic = Image.fromarray(im.clip(0, 255).astype(np.uint8)).transform((W*8, H*8), Image.EXTENT, (cx-half, top, cx+half, bottom), Image.BILINEAR)
pic = pic.resize((W, H), Image.LANCZOS).filter(ImageFilter.UnsharpMask(.8, 60, 0))
out = BG+np.array(pic).astype(float)*(255-BG)/255   # black becomes the ground of the screen
Image.fromarray(out.clip(0, 255).astype(np.uint8)).save(sys.argv[2])
