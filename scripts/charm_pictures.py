#!/usr/bin/env python3
"""Draws the charms' pictures and parts (configs/charms/, 102x102 RGBA, the size of an item's picture in the game's item
sheet), all original art: nothing of the game is read or shipped.

  python scripts/charm_pictures.py [--preview] [--game "<RE5 folder>"]

- fidelity_card.png: a golden card, drawn here in the sheet's rendered style (the door keycards are key items, whose
  pictures no Mercenaries archive loads). gun_looks.cpp paints it over the treasure the charm stands for.
- uroboros_virus_parts.png, grapple_gun_parts.png, reloading_tool_parts.png: the mod's parts of three pictures the adapter
  makes when the game runs, from the player's own item pictures (adapters/re5/src/made_pictures.h): black tendrils over the
  green herb's vial (0x0305, its liquid turned black and violet), a grappling hook and its cable over the M93R (0x011E), a
  small press under the grenade launcher's flame, acid and nitrogen rounds (0x020E, 0x0207, 0x0208), fanned out: Classic
  Jill's RE3 gunpowder.

--preview reads the player's own item sheet (id\\jpn\\cockpit\\cp05_360_NOMIP_BM in ShopResource.arc, read only), makes the
three pictures as made_pictures.h does and writes build/charms_preview.png (never shipped).
"""
import argparse
import math
import os
import struct
import sys
import zlib

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'configs', 'charms')
SIZE = 102
SS = 4
BS = chr(92)

parser = argparse.ArgumentParser()
parser.add_argument('--game', default=r'G:\SteamLibrary\steamapps\common\Resident Evil 5')
parser.add_argument('--preview', action='store_true')
args = parser.parse_args()


def big():
    return Image.new('RGBA', (SIZE * SS, SIZE * SS), (0, 0, 0, 0))


def shadowed(img):
    """A soft dark shadow under the drawing, as the sheet's pictures have."""
    alpha = img.split()[3]
    shadow = Image.new('RGBA', img.size, (0, 0, 0, 0))
    shadow.paste((0, 0, 0, 150), (0, 0), alpha.filter(ImageFilter.GaussianBlur(3 * SS)))
    shadow = ImageChops.offset(shadow, 2 * SS, 3 * SS)
    shadow.alpha_composite(img)
    return shadow


def fidelity_card():
    img = big()
    w, h = 78 * SS, 50 * SS
    mask = Image.new('L', (w, h), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, w - 1, h - 1], radius=6 * SS, fill=255)
    # Brushed gold: a diagonal light, darker edges, fine horizontal streaks.
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    t = (xx / w * 0.6 + yy / h * 0.4)
    light = 0.55 + 0.45 * np.cos((t - 0.35) * math.pi * 1.6)
    streak = 0.06 * np.sin(yy / (1.3 * SS) * 1.7) + 0.04 * np.sin(yy / (0.6 * SS))
    v = np.clip(light + streak, 0.15, 1.1)
    gold = np.stack([np.clip(240 * v, 0, 255), np.clip(190 * v, 0, 255), np.clip(80 * v, 0, 255), np.full_like(v, 255)], axis=-1)
    card = Image.fromarray(gold.astype(np.uint8), 'RGBA')
    card.putalpha(mask)
    d = ImageDraw.Draw(card)
    d.rounded_rectangle([1.5 * SS, 1.5 * SS, w - 1.5 * SS, h - 1.5 * SS], radius=5 * SS, outline=(255, 238, 170, 230), width=int(1.2 * SS))
    d.rounded_rectangle([0, 0, w - 1, h - 1], radius=6 * SS, outline=(110, 70, 20, 255), width=int(1.0 * SS))
    # The chip.
    cx, cy = 10 * SS, 16 * SS
    d.rounded_rectangle([cx, cy, cx + 14 * SS, cy + 11 * SS], radius=2 * SS, fill=(200, 160, 70, 255), outline=(120, 85, 30, 255), width=SS)
    for k in range(1, 3):
        d.line([cx + k * 14 * SS / 3, cy, cx + k * 14 * SS / 3, cy + 11 * SS], fill=(130, 95, 35, 255), width=SS)
    d.line([cx, cy + 5.5 * SS, cx + 14 * SS, cy + 5.5 * SS], fill=(130, 95, 35, 255), width=SS)
    # A five-pointed star stamped in the corner, and the number embossed along the bottom.
    sx, sy, r_out, r_in = 60 * SS, 15 * SS, 8 * SS, 3.4 * SS
    star = [(sx + (r_out if i % 2 == 0 else r_in) * math.cos(math.radians(-90 + i * 36)),
             sy + (r_out if i % 2 == 0 else r_in) * math.sin(math.radians(-90 + i * 36))) for i in range(10)]
    d.polygon([(x + 0.6 * SS, y + 0.8 * SS) for x, y in star], fill=(120, 80, 25, 200))
    d.polygon(star, fill=(255, 236, 160, 255))
    for k in range(4):
        x0 = 9 * SS + k * 16 * SS
        for j in range(4):
            px = x0 + j * 3.2 * SS
            d.ellipse([px, 37 * SS, px + 1.8 * SS, 38.8 * SS], fill=(120, 80, 25, 230))
    card = card.rotate(14, resample=Image.BICUBIC, expand=True)
    img.alpha_composite(card, ((SIZE * SS - card.width) // 2, (SIZE * SS - card.height) // 2))
    return shadowed(img).resize((SIZE, SIZE), Image.LANCZOS)


def uroboros_virus_parts():
    """Black tendrils wrapping out of the liquid, across the vial's lower half (it runs from its cap at the top right to its
    bottom at the bottom left)."""
    over = big()
    d = ImageDraw.Draw(over)
    a0, a1 = (50.0, 60.0), (34.0, 90.0)
    normal = (0.87, 0.48)
    for k, (t0, side, length) in enumerate(((0.1, 1, 20), (0.35, -1, 18), (0.6, 1, 16), (0.85, -1, 15))):
        sx, sy = a0[0] + (a1[0] - a0[0]) * t0, a0[1] + (a1[1] - a0[1]) * t0
        pts = []
        for i in range(14):
            t = i / 13
            wiggle = 3.5 * math.sin(t * math.pi * 2.2 + k)
            x = sx + side * normal[0] * length * t - normal[1] * wiggle
            y = sy + side * normal[1] * length * t + normal[0] * wiggle
            pts.append((x * SS, y * SS))
        for i in range(len(pts) - 1):  # tapering
            wdt = (3.2 - 2.4 * i / (len(pts) - 1)) * SS
            d.line([pts[i], pts[i + 1]], fill=(14, 4, 22, 245), width=int(wdt))
            d.line([pts[i], pts[i + 1]], fill=(90, 40, 120, 120), width=max(1, int(wdt * 0.25)))
    return over.resize((SIZE, SIZE), Image.LANCZOS)


def grapple_gun_parts():
    """The cable from the muzzle (the gun's picture's left), and the hook's three prongs at its end."""
    img = big()
    d = ImageDraw.Draw(img)
    hx, hy = 11 * SS, 21 * SS
    cable = [(30 * SS, 34 * SS), (22 * SS, 30 * SS), (15 * SS, 26 * SS), (hx, hy)]
    d.line(cable, fill=(30, 30, 34, 255), width=int(2.2 * SS), joint='curve')
    for ang in (-150, -95, -40):
        a = math.radians(ang)
        tip = (hx + 13 * SS * math.cos(a), hy + 13 * SS * math.sin(a))
        mid = (hx + 8 * SS * math.cos(a - 0.5), hy + 8 * SS * math.sin(a - 0.5))
        d.line([(hx, hy), mid, tip], fill=(196, 198, 204, 255), width=int(3.0 * SS), joint='curve')
        d.line([(hx, hy), mid, tip], fill=(60, 60, 66, 255), width=int(0.8 * SS), joint='curve')
    d.ellipse([hx - 2.6 * SS, hy - 2.6 * SS, hx + 2.6 * SS, hy + 2.6 * SS], fill=(150, 152, 158, 255), outline=(50, 50, 55, 255), width=SS)
    return img.resize((SIZE, SIZE), Image.LANCZOS)


def reloading_tool_parts():
    """A small press under the rounds: a dark steel base, its column and a lever with a red knob, and their shadow."""
    press = big()
    d = ImageDraw.Draw(press)
    d.rounded_rectangle([18 * SS, 74 * SS, 86 * SS, 88 * SS], radius=3 * SS, fill=(58, 60, 66, 255), outline=(25, 25, 28, 255), width=SS)
    d.rectangle([47 * SS, 46 * SS, 55 * SS, 76 * SS], fill=(84, 86, 94, 255), outline=(30, 30, 34, 255), width=SS)
    d.line([(51 * SS, 50 * SS), (82 * SS, 38 * SS)], fill=(150, 152, 160, 255), width=int(3 * SS))
    d.ellipse([79 * SS, 34 * SS, 87 * SS, 42 * SS], fill=(190, 40, 40, 255), outline=(80, 15, 15, 255), width=SS)
    return shadowed(press).resize((SIZE, SIZE), Image.LANCZOS)


# ---- --preview: the pictures as made_pictures.h makes them -----------------------------------------------------------

def arc_entry(path, wanted):
    data = open(path, 'rb').read()
    count = struct.unpack_from('<H', data, 6)[0]
    for i in range(count):
        at = 8 + i * 80
        name = data[at:at + 64].split(b'\0')[0].decode('latin1')
        _, packed, _, start = struct.unpack_from('<IIII', data, at + 64)
        if name == wanted:
            return zlib.decompress(data[start:start + packed])
    raise SystemExit(f'{wanted} not in {path}')


def sample(p, x, y):
    """samurai_edge.h Sample: bilinear, premultiplied, transparent outside (p: float array SIZE x SIZE x 4)."""
    fx, fy = x - 0.5, y - 0.5
    x0, y0 = np.floor(fx).astype(int), np.floor(fy).astype(int)
    tx, ty = fx - x0, fy - y0
    acc = np.zeros(x.shape + (4,), np.float64)
    for dx, dy, w in ((0, 0, (1 - tx) * (1 - ty)), (1, 0, tx * (1 - ty)), (0, 1, (1 - tx) * ty), (1, 1, tx * ty)):
        ix, iy = x0 + dx, y0 + dy
        inside = (ix >= 0) & (iy >= 0) & (ix < SIZE) & (iy < SIZE)
        c = p[np.clip(iy, 0, SIZE - 1), np.clip(ix, 0, SIZE - 1)] * inside[..., None]
        ca = c[..., 3] / 255.0 * w
        acc[..., :3] += c[..., :3] * ca[..., None]
        acc[..., 3] += ca
    return acc  # premultiplied colour, coverage


def draw(src, to_source):
    """made_pictures.h Draw: 3 x 3 samples a pixel through to_source."""
    n = 3
    yy, xx = np.mgrid[0:SIZE, 0:SIZE].astype(np.float64)
    acc = np.zeros((SIZE, SIZE, 4))
    for j in range(n):
        for i in range(n):
            sx, sy = to_source(xx + (i + 0.5) / n, yy + (j + 0.5) / n)
            acc += sample(src, sx, sy)
    a = acc[..., 3]
    out = np.zeros((SIZE, SIZE, 4))
    nz = a > 0
    out[nz, :3] = acc[nz, :3] / a[nz, None]
    out[..., 3] = a / (n * n) * 255.0
    return np.clip(np.rint(out), 0, 255)


def over(top, under):
    ta, ua = top[..., 3:] / 255.0, under[..., 3:] / 255.0
    oa = ta + ua * (1 - ta)
    rgb = np.where(oa > 0, (top[..., :3] * ta + under[..., :3] * ua * (1 - ta)) / np.maximum(oa, 1e-9), 0)
    return np.clip(np.rint(np.concatenate([rgb, oa * 255.0], axis=-1)), 0, 255)


def preview(parts):
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import json
    import re5tex
    archive = os.path.join(args.game, 'nativePC_MT', 'Image', 'Archive', 'ShopResource.arc')
    sheet = re5tex.to_rgba(arc_entry(archive, BS.join(['id', 'jpn', 'cockpit', 'cp05_360_NOMIP_BM'])))
    rects = json.load(open(os.path.join(ROOT, 'configs', 'item_pictures.json'), encoding='utf-8'))['pictures']

    def own(item):
        x0, y0, x1, y1 = rects[item]
        return sheet[y0:y1, x0:x1].astype(np.float64)

    p = {k: np.asarray(v).astype(np.float64) for k, v in parts.items()}
    # Uroboros Virus: the vial's liquid turned, the tendrils over it.
    vial = own('0x0305')
    r, g, b = vial[..., 0], vial[..., 1], vial[..., 2]
    green = np.clip((g - np.maximum(r, b) - 6.0) / 25.0, 0.0, 1.0)
    lit = ((0.3 * r + 0.59 * g + 0.11 * b) / 255.0) ** 2.2
    turned = np.stack([r * (1 - green) + (18 + 150 * lit) * green, g * (1 - green) + (6 + 35 * lit) * green,
                       b * (1 - green) + (28 + 200 * lit) * green, vial[..., 3]], axis=-1)
    virus = over(p['uroboros_virus_parts'], np.clip(np.rint(turned), 0, 255))
    # Grapple Gun: the M93R at 90/102 from (10, 12), the hook over it.
    scale = 90.0 / SIZE
    gun = draw(own('0x011E'), lambda x, y: ((x - 10.0) / scale, (y - 12.0) / scale))
    grapple = over(p['grapple_gun_parts'], gun)
    # Reloading Tool: the rounds fanned over the press.
    tool = p['reloading_tool_parts']
    for item, (cx, cy, deg) in zip(('0x020E', '0x0207', '0x0208'), ((42.0, 46.0, 18.0), (51.0, 31.0, 0.0), (78.0, 46.0, -18.0))):
        a = math.radians(deg)
        c, s, k = math.cos(a), math.sin(a), SIZE / 62.0
        rnd = draw(own(item), lambda x, y, cx=cx, cy=cy, c=c, s=s: (((x - cx) * c - (y - cy) * s + 31.0) * k,
                                                                    ((x - cx) * s + (y - cy) * c + 31.0) * k))
        tool = over(rnd, tool)
    made = [virus, grapple, tool]
    board = Image.new('RGBA', (len(made) * (SIZE * 2 + 12) + 12, SIZE * 2 + 24), (35, 35, 35, 255))
    for i, im in enumerate(made):
        pic = Image.fromarray(im.astype(np.uint8), 'RGBA').resize((SIZE * 2, SIZE * 2), Image.LANCZOS)
        board.alpha_composite(pic, (12 + i * (SIZE * 2 + 12), 12))
    os.makedirs(os.path.join(ROOT, 'build'), exist_ok=True)
    board.save(os.path.join(ROOT, 'build', 'charms_preview.png'))
    for name, im in zip(('uroboros_virus', 'grapple_gun', 'reloading_tool'), made):
        Image.fromarray(im.astype(np.uint8), 'RGBA').save(os.path.join(ROOT, 'build', 'charm_made_' + name + '.png'))
    print('preview: build/charms_preview.png')


os.makedirs(OUT, exist_ok=True)
made = {'fidelity_card': fidelity_card(), 'uroboros_virus_parts': uroboros_virus_parts(),
        'grapple_gun_parts': grapple_gun_parts(), 'reloading_tool_parts': reloading_tool_parts()}
for name, im in made.items():
    assert im.size == (SIZE, SIZE)
    im.save(os.path.join(OUT, name + '.png'), optimize=True)
print(len(made), 'charm pictures and parts in', OUT)
if args.preview:
    preview(made)
