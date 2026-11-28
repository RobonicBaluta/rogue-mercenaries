"""Scales the flamethrower's render (scripts/flamethrower_picture.py) to the item sheet's 102x102 into
configs/charms/flamethrower.png (gun_looks paints it into the flamethrower's own cut).

  python scripts/flamethrower_picture_finish.py <render.png>
"""
import os
import sys

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
big = Image.open(sys.argv[1]).convert('RGBA')
# Premultiplied scaling, so the transparent edge does not darken or fringe.
r, g, b, a = big.split()
pre = Image.merge('RGBA', [Image.composite(c, Image.new('L', big.size, 0), a) for c in (r, g, b)] + [a])
small = pre.resize((102, 102), Image.LANCZOS)
px = small.load()
for y in range(102):
    for x in range(102):
        cr, cg, cb, ca = px[x, y]
        px[x, y] = (min(255, cr * 255 // ca), min(255, cg * 255 // ca), min(255, cb * 255 // ca), ca) if ca else (0, 0, 0, 0)
out = os.path.join(ROOT, 'configs', 'charms', 'flamethrower.png')
small.save(out, optimize=True)
print(out)
