"""The Samurai Edge's item picture (the game has none: its record is missing from the item box table, and the sheet holds no
picture of it). Made from the game's own M92F picture (its base gun): a compensator on the muzzle, a stainless slide, a gold
S.T.A.R.S. star on the grip. 102x102 RGBA like the sheet's cuts."""
import math, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

src, out = sys.argv[1], sys.argv[2]
a = Image.open(src).convert('RGBA')
S = 4  # work at 4x for clean edges
big = a.resize((102 * S, 102 * S), Image.LANCZOS)
# 1) room for the compensator: the gun scaled to 90 percent toward the bottom right
k = 0.9
small = big.resize((round(102 * S * k), round(102 * S * k)), Image.LANCZOS)
canvas = Image.new('RGBA', big.size, (0, 0, 0, 0))
off = 102 * S - small.size[0] - 2 * S
canvas.alpha_composite(small, (off, off))
mp = lambda x, y: (off / S + x * k, off / S + y * k)  # original 102-space point -> new 102-space point
# 2) the stainless slide: the band above the slide/frame line, lightened toward steel at its own brightness
slide = [(2, 8), (10, 2), (95, 32), (95, 42), (70, 39), (20, 26), (4, 20)]
mask = Image.new('L', big.size, 0)
ImageDraw.Draw(mask).polygon([tuple(v * S for v in mp(x, y)) for x, y in slide], fill=255)
mask = mask.filter(ImageFilter.GaussianBlur(1.2 * S / 2))
px = np.array(canvas).astype(np.float32)
m = np.array(mask).astype(np.float32)[..., None] / 255.0
rgb = px[..., :3]
lum = (0.299 * rgb[..., 0] + 0.587 * rgb[..., 1] + 0.114 * rgb[..., 2])[..., None]
steel = np.clip(lum * 1.35 + 70, 0, 255) * np.array([0.93, 0.96, 1.0])
px[..., :3] = rgb * (1 - 0.72 * m) + steel * (0.72 * m)
canvas = Image.fromarray(np.clip(px, 0, 255).astype(np.uint8), 'RGBA')
d = ImageDraw.Draw(canvas)
# 3) the compensator: a block on the muzzle, along the slide's axis
ax = np.array([-0.968, -0.252])  # rear -> muzzle
nrm = np.array([0.252, -0.968])  # up, across the slide
front_top = np.array(mp(6, 3))
front_bot = np.array(mp(2, 17))
length = 10.0
p0, p1 = front_top, front_bot
p2, p3 = front_bot + ax * length, front_top + ax * length
poly = [tuple(v * S) for v in (p0, p1, p2, p3)]
d.polygon(poly, fill=(46, 48, 52, 255))
# its lit top edge and a dark lower edge
d.line([tuple(p3 * S), tuple(p0 * S)], fill=(150, 156, 165, 255), width=int(1.2 * S))
d.line([tuple(p1 * S), tuple(p2 * S)], fill=(18, 18, 20, 255), width=int(1.0 * S))
# two vent slots on its top
for t in (0.3, 0.65):
    c = p0 + (p3 - p0) * t
    q0, q1 = c + (p1 - p0) * 0.12, c + (p1 - p0) * 0.42
    d.line([tuple(q0 * S), tuple(q1 * S)], fill=(10, 10, 12, 255), width=int(1.3 * S))
# the muzzle face
d.ellipse([tuple((p2 + (p3 - p2) * 0.45 - 1.6) * S), tuple((p2 + (p3 - p2) * 0.45 + 1.6) * S)], fill=(8, 8, 9, 255))
# 4) the S.T.A.R.S. star on the grip
cx, cy = mp(84, 80)
r1, r2 = 4.6, 1.9
pts = []
for i in range(10):
    r = r1 if i % 2 == 0 else r2
    ang = math.radians(-90 + i * 36)
    pts.append(((cx + r * math.cos(ang)) * S, (cy + r * math.sin(ang)) * S))
d.polygon(pts, fill=(226, 184, 74, 255), outline=(70, 50, 10, 255))
out_img = canvas.resize((102, 102), Image.LANCZOS)
out_img.save(out)
print('wrote', out)
