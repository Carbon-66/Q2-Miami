#!/usr/bin/env python3
"""The card's icons, drawn: a Miami sunset over the sea with a palm, in a rounded square.
card/icon.png (52 px, Library's Games row) and card/icon-40.png (40 px). Usage: tools/icon.py"""
import math, pathlib
from PIL import Image, ImageDraw

def icon(size):
    S = size * 8  # drawn large, then scaled down smooth
    im = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    sky = Image.new('RGB', (S, S))
    px = sky.load()
    for y in range(S):
        t = y / S
        top, mid = (38, 20, 92), (255, 92, 150)
        c = tuple(int(top[i] + (mid[i] - top[i]) * min(1, t / 0.62)) for i in range(3))
        for x in range(S):
            px[x, y] = c
    d = ImageDraw.Draw(sky)
    # the sun, cut by stripes as it sets
    cx, cy, r = S * 0.5, S * 0.6, S * 0.27
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(255, 206, 84))
    for k in range(4):
        y = cy + r * (0.08 + k * 0.22)
        d.rectangle([0, y, S, y + S * 0.018 * (k + 1)], fill=(255, 92, 150))
    # the sea
    sea = S * 0.68
    d.rectangle([0, sea, S, S], fill=(18, 160, 170))
    for k in range(5):
        y = sea + S * 0.05 + k * S * 0.055
        d.rectangle([S * 0.1 + k * S * 0.05, y, S * 0.9 - k * S * 0.05, y + S * 0.012], fill=(120, 230, 220))
    # a palm: a leaning trunk and fronds
    trunk = [(S * 0.2 + math.sin(t * 1.2) * S * 0.08, S * 0.95 - t * S * 0.62) for t in [i / 20 for i in range(21)]]
    for (x0, y0), (x1, y1) in zip(trunk, trunk[1:]):
        d.line([x0, y0, x1, y1], fill=(28, 14, 40), width=int(S * 0.045))
    hx, hy = trunk[-1]
    for a in (-160, -125, -90, -55, -20, 15):
        ra = math.radians(a)
        pts = []
        for i in range(12):
            t = i / 11
            pts.append((hx + math.cos(ra) * S * 0.3 * t, hy + math.sin(ra) * S * 0.3 * t + (t * t) * S * 0.12))
        for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
            d.line([x0, y0, x1, y1], fill=(28, 14, 40), width=int(S * 0.05 * (1.1 - (y0 - hy) / S)))
    mask = Image.new('L', (S, S), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, S - 1, S - 1], radius=int(S * 0.22), fill=255)
    im.paste(sky, (0, 0), mask)
    return im.resize((size, size), Image.Resampling.LANCZOS)

out = pathlib.Path(__file__).resolve().parent.parent / 'card'
icon(52).save(out / 'icon.png', optimize=True)
icon(40).save(out / 'icon-40.png', optimize=True)
