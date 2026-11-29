"""Draws configs/charms/samurai_edge_parts.png: the mod's own parts of the Samurai Edge's item picture, on a transparent
102x102 frame (original art; nothing of the game). The adapter puts them over the player's own M92F picture when the game
runs (adapters/re5/src/samurai_edge.h: the gun at 90 percent toward the bottom right, its slide stainless): a compensator
on the muzzle with two vents and its muzzle, the S.T.A.R.S. star on the grip.

  python scripts/samurai_edge_parts.py [out.png]
"""
import math
import os
import sys

from PIL import Image, ImageDraw

SIZE = 102
S = 4                      # drawn at 4x, scaled down
SCALE = 0.9                # samurai_edge.h kScale
OFFSET = SIZE - SIZE * SCALE - 2.0  # samurai_edge.h kOffset

out = sys.argv[1] if len(sys.argv) > 1 else os.path.join('configs', 'charms', 'samurai_edge_parts.png')


def mp(x, y):
    """A point of the M92F's frame where the scaled gun puts it."""
    return (OFFSET + x * SCALE, OFFSET + y * SCALE)


def px(p):
    return (p[0] * S, p[1] * S)


canvas = Image.new('RGBA', (SIZE * S, SIZE * S), (0, 0, 0, 0))
d = ImageDraw.Draw(canvas)

# The compensator: a block on the muzzle, along the slide's axis (rear -> muzzle), the slide's front height.
ax = (-0.968, -0.252)
front_top = mp(6, 3)
front_bot = mp(2, 17)
length = 10.0
p0, p1 = front_top, front_bot
p2 = (front_bot[0] + ax[0] * length, front_bot[1] + ax[1] * length)
p3 = (front_top[0] + ax[0] * length, front_top[1] + ax[1] * length)
d.polygon([px(p0), px(p1), px(p2), px(p3)], fill=(46, 48, 52, 255))
d.line([px(p3), px(p0)], fill=(150, 156, 165, 255), width=int(1.2 * S))  # its lit top edge
d.line([px(p1), px(p2)], fill=(18, 18, 20, 255), width=int(1.0 * S))     # its dark lower edge
for t in (0.3, 0.65):  # two vents on its top
    c = (p0[0] + (p3[0] - p0[0]) * t, p0[1] + (p3[1] - p0[1]) * t)
    q0 = (c[0] + (p1[0] - p0[0]) * 0.12, c[1] + (p1[1] - p0[1]) * 0.12)
    q1 = (c[0] + (p1[0] - p0[0]) * 0.42, c[1] + (p1[1] - p0[1]) * 0.42)
    d.line([px(q0), px(q1)], fill=(10, 10, 12, 255), width=int(1.3 * S))
mid = (p2[0] + (p3[0] - p2[0]) * 0.45, p2[1] + (p3[1] - p2[1]) * 0.45)  # the muzzle
d.ellipse([px((mid[0] - 1.6, mid[1] - 1.6)), px((mid[0] + 1.6, mid[1] + 1.6))], fill=(8, 8, 9, 255))

# The S.T.A.R.S. star on the grip.
cx, cy = mp(84, 80)
r1, r2 = 4.6, 1.9
pts = []
for i in range(10):
    r = r1 if i % 2 == 0 else r2
    a = math.radians(-90 + i * 36)
    pts.append(px((cx + r * math.cos(a), cy + r * math.sin(a))))
d.polygon(pts, fill=(226, 184, 74, 255), outline=(70, 50, 10, 255))

canvas.resize((SIZE, SIZE), Image.LANCZOS).save(out)
print('wrote', out)
