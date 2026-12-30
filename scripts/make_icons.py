#!/usr/bin/env python3
"""Draws the menu icons (configs/icons/<name>.png, 128x128 RGBA) from simple shapes.

Original art made from polygons and ellipses: a light metal gradient silhouette with a dark
outline and a soft shadow, in the manner of the game's menu text. The adapter tints each icon
like the row it sits on: since 2026-11-29 as badges (a hexagon with the drawing cut out; --silhouette for the
earlier look). Run from the repository root: python scripts/make_icons.py [--sheet] [--silhouette]
(--sheet also writes build/icons_sheet.png, every icon on a dark background, for review; --launcher writes only
Rogue Launcher's strip, tools/launcher/app/res/icons.png).
"""
import math
import os
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter

SIZE = 128
SS = 4                    # supersampling
CANVAS = SIZE * SS
UNIT = CANVAS / 100.0     # shapes are drawn in a 100 x 100 space
OUT = os.path.join('configs', 'icons')


def P(points):
    return [(x * UNIT, y * UNIT) for x, y in points]


def spline(points, steps=8, closed=True):
    """Catmull-Rom curve through the points (a smooth outline from a few control points)."""
    pts = list(points)
    n = len(pts)
    out = []
    last = n if closed else n - 1
    for i in range(last):
        p0 = pts[(i - 1) % n] if closed or i > 0 else pts[0]
        p1, p2 = pts[i], pts[(i + 1) % n]
        p3 = pts[(i + 2) % n] if closed or i + 2 < n else pts[-1]
        for s in range(steps):
            t = s / steps
            t2, t3 = t * t, t * t * t
            out.append(tuple(0.5 * ((2 * p1[k]) + (-p0[k] + p2[k]) * t + (2 * p0[k] - 5 * p1[k] + 4 * p2[k] - p3[k]) * t2 +
                                    (-p0[k] + 3 * p1[k] - 3 * p2[k] + p3[k]) * t3) for k in range(2)))
    return out


def rotate(points, degrees, cx=50.0, cy=50.0):
    a = math.radians(degrees)
    c, s = math.cos(a), math.sin(a)
    return [(cx + (x - cx) * c - (y - cy) * s, cy + (x - cx) * s + (y - cy) * c) for x, y in points]


class Shape:
    """A mask built from filled (add) and cut (cut) primitives in the 100-unit space."""

    def __init__(self):
        self.mask = Image.new('L', (CANVAS, CANVAS), 0)
        self.d = ImageDraw.Draw(self.mask)

    def poly(self, points, cut=False):
        self.d.polygon(P(points), fill=0 if cut else 255)

    def ellipse(self, cx, cy, rx, ry, cut=False):
        self.d.ellipse([(cx - rx) * UNIT, (cy - ry) * UNIT, (cx + rx) * UNIT, (cy + ry) * UNIT], fill=0 if cut else 255)

    def rect(self, x0, y0, x1, y1, r=0.0, cut=False):
        self.d.rounded_rectangle([x0 * UNIT, y0 * UNIT, x1 * UNIT, y1 * UNIT], radius=r * UNIT, fill=0 if cut else 255)

    def ring(self, cx, cy, r, width, cut=False):
        self.d.ellipse([(cx - r) * UNIT, (cy - r) * UNIT, (cx + r) * UNIT, (cy + r) * UNIT], outline=0 if cut else 255,
                       width=max(1, int(width * UNIT)))

    def line(self, points, width, cut=False):
        self.d.line(P(points), fill=0 if cut else 255, width=max(1, int(width * UNIT)), joint='curve')
        for x, y in (points[0], points[-1]):  # round caps
            self.ellipse(x, y, width / 2, width / 2, cut)


def render(shape):
    mask = shape.mask
    outline_px = int(3.2 * UNIT)
    grown = mask.filter(ImageFilter.MaxFilter(outline_px | 1))
    # Shadow: the outlined shape, blurred, a little down and right.
    shadow = grown.filter(ImageFilter.GaussianBlur(2.5 * UNIT))
    shadow = ImageChops.offset(shadow, int(1.2 * UNIT), int(2.0 * UNIT))
    img = Image.new('RGBA', (CANVAS, CANVAS), (0, 0, 0, 0))
    img.paste((0, 0, 0, 255), (0, 0), shadow.point(lambda v: int(v * 0.65)))
    img.paste((14, 14, 14, 255), (0, 0), grown)
    # Fill: a vertical metal gradient with a faint bright band near the top.
    grad = Image.new('RGBA', (CANVAS, CANVAS))
    gd = ImageDraw.Draw(grad)
    for y in range(CANVAS):
        t = y / (CANVAS - 1)
        v = 246 - 92 * t + (14 if 0.18 < t < 0.30 else 0)
        v = max(0, min(255, int(v)))
        gd.line([(0, y), (CANVAS, y)], fill=(v, v, int(v * 0.97), 255))
    img.paste(grad, (0, 0), mask)
    return img.resize((SIZE, SIZE), Image.LANCZOS)


def render_badge(shape):
    """Kijuju Heat's badge (the user's pick on the Menu Style Board, 2026-11-29): a hexagon the adapter tints like its row,
    the drawing cut out of it at 60 percent (the row shows through), a light shade top to bottom."""
    small = shape.mask.resize((int(CANVAS * 0.6), int(CANVAS * 0.6)), Image.LANCZOS)
    glyph = Image.new('L', (CANVAS, CANVAS), 0)
    off = (CANVAS - small.size[0]) // 2
    glyph.paste(small, (off, off))
    hexagon = Image.new('L', (CANVAS, CANVAS), 0)
    ImageDraw.Draw(hexagon).polygon(P([(50, 2.5), (91.5, 26.5), (91.5, 73.5), (50, 97.5), (8.5, 73.5), (8.5, 26.5)]), fill=255)
    alpha = ImageChops.subtract(hexagon, glyph)
    grad = Image.new('RGBA', (CANVAS, CANVAS))
    gd = ImageDraw.Draw(grad)
    for y in range(CANVAS):
        v = int(255 - 42 * (y / (CANVAS - 1)))
        gd.line([(0, y), (CANVAS, y)], fill=(v, v, v, 255))
    img = Image.new('RGBA', (CANVAS, CANVAS), (255, 255, 255, 0))
    img.paste(grad, (0, 0), alpha)
    return img.resize((SIZE, SIZE), Image.LANCZOS)


# ---- the icons ------------------------------------------------------------------------------

def grenade():
    s = Shape()
    s.ellipse(48, 62, 25, 29)
    s.rect(38, 24, 58, 36, 2)
    # grooves of the body
    for y in (52, 64, 76):
        s.line([(24, y), (72, y)], 2.4, cut=True)
    s.line([(48, 34), (48, 92)], 2.4, cut=True)
    # spoon along the right side and the pin ring
    s.poly([(56, 22), (66, 22), (74, 30), (73, 60), (67, 60), (67, 33), (60, 28)])
    s.ring(31, 24, 8, 3.4)
    return s


def flash():
    s = Shape()
    s.rect(37, 42, 63, 94, 4)
    s.rect(41, 34, 59, 43, 2)
    s.poly([(55, 32), (64, 32), (70, 39), (69, 64), (64, 64), (64, 41), (58, 37)])
    s.line([(37, 56), (63, 56)], 2.2, cut=True)
    s.line([(37, 80), (63, 80)], 2.2, cut=True)
    for a in (-162, -126, -90, -54, -18):
        r = math.radians(a)
        s.line([(50 + 18 * math.cos(r), 36 + 18 * math.sin(r)), (50 + 31 * math.cos(r), 36 + 31 * math.sin(r))], 4.4)
    return s


def fire():
    s = Shape()
    outer = [(50, 6), (60, 22), (70, 30), (76, 46), (78, 60), (72, 80), (58, 93), (42, 93), (28, 82), (22, 64),
             (26, 46), (34, 34), (38, 46), (42, 30)]
    s.poly(spline(outer, 10))
    inner = [(52, 44), (60, 58), (63, 72), (57, 85), (47, 87), (39, 78), (40, 64), (46, 56)]
    s.poly(spline(inner, 10), cut=True)
    s.poly(spline([(50, 60), (56, 70), (55, 80), (49, 83), (44, 77), (45, 68)], 10))
    return s


def medkit():
    s = Shape()
    s.rect(33, 30, 67, 92, 6)
    s.rect(39, 18, 61, 30, 3)
    s.rect(58, 18, 74, 25, 2)
    s.rect(46, 50, 54, 78, 0, cut=True)
    s.rect(36, 60, 64, 68, 0, cut=True)
    return s


def heart_points():
    pts = []
    for i in range(72):
        t = i / 72 * 2 * math.pi
        x = 16 * math.sin(t) ** 3
        y = 13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t) - math.cos(4 * t)
        pts.append((50 + x * 2.65, 52 - y * 2.65))
    return pts


def heal():
    s = Shape()
    s.poly(heart_points())
    s.rect(45, 30, 55, 66, 0, cut=True)
    s.rect(32, 43, 68, 53, 0, cut=True)
    return s


def second_wind():
    s = Shape()
    s.poly(heart_points())
    s.line([(14, 50), (34, 50), (41, 36), (49, 66), (57, 30), (63, 50), (86, 50)], 5.5, cut=True)
    return s


def ammo():
    s = Shape()
    for x in (26, 50, 74):
        s.rect(x - 9, 46, x + 9, 92, 1.5)
        s.poly(spline([(x - 9, 47), (x - 8, 34), (x - 4, 22), (x, 16), (x + 4, 22), (x + 8, 34), (x + 9, 47)], 6, closed=False)
               + [(x + 9, 48), (x - 9, 48)])
        s.line([(x - 9, 50), (x + 9, 50)], 2.2, cut=True)
        s.line([(x - 9, 84), (x + 9, 84)], 2.2, cut=True)
    return s


def gun(points, extra=(), cuts=(), angle=-32):
    s = Shape()
    s.poly(rotate(points, angle))
    for e in extra:
        s.poly(rotate(e, angle))
    for c in cuts:
        s.poly(rotate(c, angle), cut=True)
    return s


def shotgun():
    body = [(2, 46), (10, 42), (30, 40), (36, 43), (98, 43), (98, 49), (62, 49), (62, 52), (40, 52), (38, 56),
            (34, 63), (28, 63), (31, 55), (24, 53), (4, 60)]
    pump = [(56, 49), (84, 49), (84, 55), (56, 55)]
    return gun(body, [pump], [[(29, 50), (35, 50), (33, 57), (30, 57)]])


def smg():
    body = [(14, 40), (24, 38), (30, 34), (78, 34), (78, 38), (96, 38), (96, 43), (78, 43), (76, 48), (60, 48),
            (58, 52), (50, 52), (46, 46), (40, 48), (36, 58), (28, 58), (30, 48), (14, 50)]
    mag = [(48, 50), (56, 50), (60, 76), (52, 78)]
    stock = [(4, 38), (14, 38), (14, 41), (8, 41), (8, 47), (14, 47), (14, 50), (4, 50)]
    return gun(body, [mag, stock], [[(40, 47), (44, 47), (42, 52)]], angle=-28)


def magnum():
    s = Shape()
    a = -22
    s.poly(rotate([(54, 36), (97, 36), (97, 43), (54, 43)], a))                      # barrel
    s.poly(rotate([(92, 32), (96, 32), (96, 36), (92, 36)], a))                      # front sight
    s.poly(rotate(spline([(38, 33), (58, 32), (60, 41), (58, 50), (38, 50)], 6), a))  # frame and cylinder
    s.poly(rotate([(33, 28), (39, 28), (42, 35), (36, 36)], a))                      # hammer
    s.poly(rotate(spline([(36, 47), (47, 50), (45, 58), (41, 70), (38, 80), (26, 82), (24, 74), (29, 58)], 6), a))  # grip
    s.poly(rotate([(47, 50), (54, 50), (55, 55), (50, 60), (44, 60), (45, 56)], a))  # trigger guard
    s.poly(rotate([(47, 52), (51, 52), (49, 57)], a), cut=True)
    for x in (44, 50):
        s.line(rotate([(x, 35), (x, 48)], a), 2.0, cut=True)                        # cylinder flutes
    return s


def rifle():
    body = [(2, 44), (8, 40), (32, 42), (40, 42), (40, 40), (98, 40), (98, 44), (60, 44), (58, 48), (40, 48),
            (36, 56), (31, 56), (33, 48), (26, 48), (4, 56)]
    scope = [(42, 30), (68, 30), (70, 33), (66, 35), (60, 35), (60, 39), (52, 39), (52, 35), (44, 35), (40, 33)]
    mag = [(44, 47), (50, 47), (52, 58), (46, 58)]
    return gun(body, [scope, mag], [[(32, 49), (36, 49), (34, 54)]], angle=-30)


def handgun():
    s = Shape()
    a = -18
    s.poly(rotate([(30, 34), (90, 34), (90, 46), (30, 46)], a))                      # slide
    s.poly(rotate([(84, 30), (88, 30), (88, 34), (84, 34)], a))                      # front sight
    s.poly(rotate([(30, 46), (64, 46), (64, 50), (30, 50)], a))                      # frame
    s.poly(rotate(spline([(30, 48), (46, 48), (44, 60), (40, 76), (24, 78), (22, 70), (28, 56)], 6), a))  # grip
    s.poly(rotate([(46, 48), (60, 48), (58, 56), (52, 62), (44, 62)], a))            # trigger guard
    s.poly(rotate([(48, 51), (55, 51), (52, 58), (47, 58)], a), cut=True)
    for x in (38, 44, 50):
        s.line(rotate([(x, 37), (x, 43)], a), 2.0, cut=True)                        # slide serrations
    return s


def credits():
    s = Shape()
    w = max(1, int(3.0 * UNIT))
    for y in (78, 64, 50, 36):                                                       # a stack of coins, bottom up
        s.rect(18, y, 82, y + 10, 0)
        s.ellipse(50, y + 10, 32, 8)
        s.ellipse(50, y, 32, 8)
        # The rim of this coin's top face; the next coin covers its upper half.
        s.d.ellipse([18 * UNIT, (y - 8) * UNIT, 82 * UNIT, (y + 8) * UNIT], outline=0, width=w)
    s.ellipse(50, 36, 30, 6.5)
    s.ellipse(50, 36, 20, 4, cut=True)
    s.ellipse(50, 36, 13, 2.2)
    return s


def clock():
    s = Shape()
    s.rect(43, 6, 57, 14, 2)                                                         # stopwatch button
    s.rect(47, 12, 53, 22, 0)
    s.ellipse(50, 56, 38, 38)
    s.ellipse(50, 56, 30, 30, cut=True)
    s.line([(50, 56), (50, 34)], 5.0)                                                # hands
    s.line([(50, 56), (66, 64)], 5.0)
    s.ellipse(50, 56, 5, 5)
    for k in range(12):
        ang = math.radians(k * 30)
        r0, r1 = (22, 27) if k % 3 else (19, 27)
        s.line([(50 + r0 * math.sin(ang), 56 - r0 * math.cos(ang)), (50 + r1 * math.sin(ang), 56 - r1 * math.cos(ang))], 2.4)
    return s


def flag():
    s = Shape()
    s.rect(18, 8, 25, 94, 2)                                                         # pole
    s.ellipse(21.5, 8, 6, 6)
    cloth = [(25, 14), (40, 10), (58, 16), (76, 12), (88, 14), (84, 34), (88, 54), (72, 52), (56, 58), (40, 52), (25, 56)]
    s.poly(spline(cloth, 6))
    s.poly(star(54, 34, 11, 4.5), cut=True)
    return s


def trophy():
    s = Shape()
    s.poly(spline([(24, 10), (76, 10), (74, 34), (64, 52), (50, 58), (36, 52), (26, 34)], 6))  # cup
    s.ring(22, 26, 12, 5.0)                                                          # handles
    s.ring(78, 26, 12, 5.0)
    s.rect(24, 10, 76, 14, 0)
    s.rect(45, 56, 55, 72, 0)                                                        # stem
    s.rect(32, 72, 68, 80, 2)                                                        # base
    s.rect(26, 80, 74, 90, 2)
    s.poly(star(50, 30, 12, 5), cut=True)
    return s


def person():
    s = Shape()
    s.ellipse(50, 32, 18, 21)                                                        # head
    s.poly(spline([(14, 94), (16, 72), (30, 60), (50, 56), (70, 60), (84, 72), (86, 94)], 6))  # shoulders
    s.ellipse(50, 56, 20, 6, cut=True)                                               # neck gap
    s.ellipse(50, 32, 18, 21)
    return s


def mine():
    s = Shape()
    s.ellipse(50, 66, 40, 16)                                                        # base disc
    s.rect(10, 56, 90, 66, 0)
    s.ellipse(50, 56, 40, 14)
    s.ellipse(50, 56, 30, 9, cut=True)
    s.ellipse(50, 52, 22, 14)                                                        # dome
    s.rect(47, 22, 53, 42, 1)                                                        # sensor
    s.ellipse(50, 20, 7, 7)
    s.ellipse(50, 20, 3, 3, cut=True)
    for x in (22, 78):
        s.line([(x, 70), (x, 76)], 2.6, cut=True)
    return s


def gatling():
    s = Shape()
    a = -24
    for dy in (-6, 0, 6):                                                            # barrels
        s.line(rotate([(46, 46 + dy), (96, 46 + dy)], a), 4.0)
    s.poly(rotate([(84, 36), (90, 36), (90, 56), (84, 56)], a))                      # muzzle ring
    s.poly(rotate(spline([(14, 34), (48, 34), (52, 46), (48, 58), (14, 58), (8, 46)], 6), a))  # body
    s.poly(rotate([(22, 58), (32, 58), (30, 80), (20, 80)], a))                      # grip
    s.poly(rotate([(32, 26), (44, 26), (44, 34), (32, 34)], a))                      # carry handle
    s.line(rotate([(20, 46), (40, 46)], a), 2.4, cut=True)
    return s


def bow():
    s = Shape()
    arc = spline([(30, 8), (52, 22), (60, 50), (52, 78), (30, 92)], 8, closed=False)
    s.line(arc, 6.0)
    s.line([(30, 8), (30, 92)], 1.8)                                                 # string
    s.line([(12, 50), (86, 50)], 3.0)                                                # arrow
    s.poly([(96, 50), (84, 43), (84, 57)])                                           # head
    s.poly([(8, 44), (18, 50), (8, 56), (14, 50)])                                   # fletching
    return s


def key():
    s = Shape()
    s.ring(28, 50, 17, 7.0)                                                          # bow of the key
    s.rect(42, 45, 92, 55, 2)                                                        # shaft
    s.rect(70, 55, 78, 70, 1)                                                        # bit
    s.rect(82, 55, 90, 66, 1)
    return s


def dash():
    s = Shape()
    s.poly([(44, 18), (88, 50), (44, 82), (56, 50)])                                 # chevron
    s.poly([(20, 26), (54, 50), (20, 74), (30, 50)])
    for y, x0 in ((30, 4), (50, 0), (70, 4)):                                        # speed lines
        s.line([(x0, y), (x0 + 12, y)], 3.0)
    return s


def dual_smg():
    gun = smg().mask.resize((int(CANVAS * 0.82), int(CANVAS * 0.82)), Image.LANCZOS)
    s = Shape()
    back = Image.new('L', (CANVAS, CANVAS), 0)
    back.paste(gun, (int(-6 * UNIT), int(-4 * UNIT)))
    front = Image.new('L', (CANVAS, CANVAS), 0)
    front.paste(gun, (int(22 * UNIT), int(26 * UNIT)))
    # The front gun cuts a gap into the back one so the two read apart.
    gap = front.filter(ImageFilter.MaxFilter(int(4 * UNIT) | 1))
    s.mask = ImageChops.lighter(ImageChops.subtract(back, gap), front)
    s.d = ImageDraw.Draw(s.mask)
    return s


# Battle Suit Jill's Twin Fury moves (the Twin Fury rebuilt workshop, 2026-12-14): the spin, the slide and the stream (the
# sweep keeps dual_smg).
def smg_spin():
    small = dual_smg().mask.resize((int(CANVAS * 0.6), int(CANVAS * 0.6)), Image.LANCZOS)
    s = Shape()
    s.mask.paste(small, (int(20 * UNIT), int(20 * UNIT)))
    s.d = ImageDraw.Draw(s.mask)
    # A turning arrow around them: a ring open at the lower right, its head there pointing on round.
    s.d.arc([7 * UNIT, 7 * UNIT, 93 * UNIT, 93 * UNIT], start=80, end=380, fill=255, width=int(6.5 * UNIT))
    end = math.radians(20)
    cx, cy, r = 50 + 43 * math.cos(end), 50 + 43 * math.sin(end), 43
    tx, ty = -math.sin(end), math.cos(end)  # on round (PIL's angles run clockwise)
    nx, ny = math.cos(end), math.sin(end)
    s.poly([(cx + tx * 13, cy + ty * 13), (cx + nx * 10 - tx * 3, cy + ny * 10 - ty * 3), (cx - nx * 10 - tx * 3, cy - ny * 10 - ty * 3)])
    return s


def smg_slide():
    small = smg().mask.resize((int(CANVAS * 0.74), int(CANVAS * 0.74)), Image.LANCZOS)
    s = Shape()
    s.mask.paste(small, (int(28 * UNIT), int(16 * UNIT)))
    s.d = ImageDraw.Draw(s.mask)
    s.line([(6, 82), (94, 82)], 4.0)                                                 # the floor she slides on
    for y, x0, x1 in ((44, 8, 30), (58, 2, 30), (72, 8, 30)):                         # speed lines
        s.line([(x0, y), (x1, y)], 3.4)
    return s


def smg_stream():
    body = [(14, 40), (24, 38), (30, 34), (78, 34), (78, 38), (96, 38), (96, 43), (78, 43), (76, 48), (60, 48),
            (58, 52), (50, 52), (46, 46), (40, 48), (36, 58), (28, 58), (30, 48), (14, 50)]
    mag = [(48, 50), (56, 50), (60, 76), (52, 78)]
    stock = [(4, 38), (14, 38), (14, 41), (8, 41), (8, 47), (14, 47), (14, 50), (4, 50)]
    level = gun(body, [mag, stock], [[(40, 47), (44, 47), (42, 52)]], angle=0).mask
    small = level.resize((int(CANVAS * 0.66), int(CANVAS * 0.66)), Image.LANCZOS)
    s = Shape()
    back = Image.new('L', (CANVAS, CANVAS), 0)
    back.paste(small, (int(0 * UNIT), int(-5 * UNIT)))
    front = Image.new('L', (CANVAS, CANVAS), 0)
    front.paste(small, (int(5 * UNIT), int(25 * UNIT)))
    gap = front.filter(ImageFilter.MaxFilter(int(4 * UNIT) | 1))
    s.mask = ImageChops.lighter(ImageChops.subtract(back, gap), front)
    s.d = ImageDraw.Draw(s.mask)
    for y0, x0 in ((22, 69), (52, 74)):                                              # each gun's stream ahead
        for k in range(2):
            s.line([(x0 + k * 13, y0), (x0 + k * 13 + 7, y0)], 3.6)
    return s


def radio():
    s = Shape()
    s.rect(30, 30, 72, 92, 6)                                                        # body
    s.rect(58, 6, 64, 32, 2)                                                         # antenna
    s.rect(38, 40, 64, 60, 3, cut=True)                                              # screen
    for y in (68, 76, 84):                                                           # speaker grille
        s.line([(40, y), (62, y)], 2.4, cut=True)
    s.rect(24, 50, 30, 64, 1)                                                        # side button
    return s


def fist():
    s = Shape()
    s.rect(22, 34, 80, 80, 10)                                                       # back of the hand
    for x in (30, 44, 58, 72):                                                       # knuckles
        s.ellipse(x, 34, 8, 9)
    for x in (37, 51, 65):                                                           # finger gaps
        s.line([(x, 30), (x, 52)], 2.4, cut=True)
    s.poly(spline([(16, 52), (30, 50), (44, 58), (36, 70), (18, 66)], 6))           # thumb
    s.rect(34, 80, 70, 94, 3)                                                        # wrist
    return s


def lunge():
    small = fist().mask.resize((int(CANVAS * 0.66), int(CANVAS * 0.66)), Image.LANCZOS)
    s = Shape()
    s.mask.paste(small, (int(32 * UNIT), int(18 * UNIT)))
    s.d = ImageDraw.Draw(s.mask)
    for y, x0, x1 in ((34, 6, 30), (50, 2, 30), (66, 6, 30)):                         # speed lines
        s.line([(x0, y), (x1, y)], 3.4)
    return s


def shockwave():
    s = Shape()
    s.ellipse(50, 50, 12, 12)                                                        # the core
    s.ring(50, 50, 28, 6.5)                                                          # two waves
    s.ring(50, 50, 44, 5.0)
    for a in (45, 135, 225, 315):                                                    # broken at the diagonals
        r = math.radians(a)
        s.line([(50 + 20 * math.cos(r), 50 + 20 * math.sin(r)), (50 + 50 * math.cos(r), 50 + 50 * math.sin(r))], 7.0,
               cut=True)
    return s


def crown():
    s = Shape()
    s.poly([(10, 34), (30, 56), (50, 18), (70, 56), (90, 34), (82, 78), (18, 78)])
    s.rect(16, 80, 84, 90, 2)
    for x, y in ((10, 32), (50, 16), (90, 32)):                                      # jewels on the points
        s.ellipse(x, y, 6, 6)
    s.ellipse(50, 62, 6, 6, cut=True)
    return s


def big_star():
    s = Shape()
    s.poly(star(50, 54, 44, 18))
    s.poly(star(50, 54, 26, 11), cut=True)
    s.poly(star(50, 54, 14, 6))
    return s


def crosshair():
    s = Shape()
    s.ring(50, 50, 30, 5.5)
    for (x0, y0, x1, y1) in ((50, 6, 50, 30), (50, 70, 50, 94), (6, 50, 30, 50), (70, 50, 94, 50)):
        s.line([(x0, y0), (x1, y1)], 5.5)
    s.ellipse(50, 50, 5.5, 5.5)
    return s


def supplies():
    s = Shape()
    s.rect(14, 30, 86, 88, 2.5)
    s.rect(10, 22, 90, 34, 2)
    s.line([(10, 34), (90, 34)], 2.6, cut=True)
    for y in (52, 70):
        s.line([(14, y), (86, y)], 2.4, cut=True)
    for x in (24, 76):
        s.line([(x, 36), (x, 86)], 2.4, cut=True)
    s.rect(43, 38, 57, 48, 1.5, cut=True)
    s.rect(46, 41, 54, 45, 1)
    return s


def last_stand():
    s = Shape()
    s.ellipse(50, 42, 30, 30)
    s.rect(32, 56, 68, 82, 6)
    s.ellipse(38, 46, 8, 9, cut=True)
    s.ellipse(62, 46, 8, 9, cut=True)
    s.poly([(50, 56), (45, 66), (55, 66)], cut=True)
    for x in (40, 50, 60):
        s.line([(x, 72), (x, 84)], 2.6, cut=True)
    return s


def shield():
    s = Shape()
    outline = [(50, 8), (66, 14), (84, 16), (84, 46), (76, 68), (62, 84), (50, 92), (38, 84), (24, 68), (16, 46),
               (16, 16), (34, 14)]
    s.poly(spline(outline, 6))
    inner = [(50, 18), (63, 23), (76, 24), (76, 46), (70, 64), (59, 77), (50, 83), (41, 77), (30, 64), (24, 46),
             (24, 24), (37, 23)]
    s.poly(spline(inner, 6), cut=True)
    s.poly([(28, 34), (50, 52), (72, 34), (72, 46), (50, 64), (28, 46)])            # chevron
    s.poly([(34, 58), (50, 71), (66, 58), (64, 66), (50, 77), (36, 66)])
    return s


def star(cx, cy, r_out, r_in, points=5, rot=-90):
    pts = []
    for i in range(points * 2):
        r = r_out if i % 2 == 0 else r_in
        a = math.radians(rot + i * 180 / points)
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def medal():
    s = Shape()
    s.poly([(30, 6), (46, 6), (56, 40), (44, 46)])
    s.poly([(54, 6), (70, 6), (56, 46), (44, 40)])
    s.line([(46, 6), (46, 20)], 2.0, cut=True)
    s.ellipse(50, 64, 28, 28)
    s.ellipse(50, 64, 22, 22, cut=True)
    s.poly(star(50, 65, 18, 7.5))
    return s


def burst(cx, cy, r_out, r_in, points, jitter):
    pts = []
    for i in range(points * 2):
        r = (r_out if i % 2 == 0 else r_in) * (1.0 + jitter[i % len(jitter)])
        a = math.radians(-90 + i * 180 / points)
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def explosion():
    s = Shape()
    jitter = [0.0, 0.05, -0.12, 0.0, 0.06, -0.05, -0.08, 0.04, 0.03, -0.1, 0.07, 0.0]
    s.poly(burst(50, 52, 46, 28, 12, jitter))
    s.poly(burst(50, 52, 29, 19, 12, jitter[::-1]), cut=True)
    s.poly(burst(50, 52, 19, 11, 9, jitter))
    return s


def oval(cx, cy, rx, ry, angle=0.0, steps=48):
    pts = [(cx + rx * math.cos(2 * math.pi * i / steps), cy + ry * math.sin(2 * math.pi * i / steps)) for i in range(steps)]
    return rotate(pts, angle, cx, cy)


def chain():
    """Iron Grip: two chain links pulled apart, the break between them."""
    s = Shape()
    for cx, cy in ((31, 67), (69, 33)):
        s.poly(oval(cx, cy, 23, 12.5, -45))
        s.poly(oval(cx, cy, 14.5, 5, -45), cut=True)
    for a in (-20, 45, 110):  # the snap
        r = math.radians(a)
        s.line([(50 + 7 * math.cos(r), 50 + 7 * math.sin(r)), (50 + 15 * math.cos(r), 50 + 15 * math.sin(r))], 3.6)
    return s


def skull():
    """Finisher."""
    s = Shape()
    s.ellipse(50, 42, 31, 30)
    s.rect(34, 58, 66, 86, 6)
    s.ellipse(38, 46, 8, 9, cut=True)
    s.ellipse(62, 46, 8, 9, cut=True)
    s.poly([(50, 55), (45, 65), (55, 65)], cut=True)
    for x in (43, 50, 57):
        s.line([(x, 74), (x, 86)], 2.6, cut=True)
    return s


def shades():
    """Superior Being: Wesker's sunglasses."""
    s = Shape()
    s.poly(spline([(12, 40), (46, 40), (45, 54), (38, 64), (22, 64), (13, 54)], 6))
    s.poly(spline([(54, 40), (88, 40), (87, 54), (78, 64), (62, 64), (55, 54)], 6))
    s.line([(42, 43), (58, 43)], 5)
    s.line([(14, 42), (4, 34)], 4)
    s.line([(86, 42), (96, 34)], 4)
    s.line([(20, 47), (30, 47)], 2.4, cut=True)
    s.line([(62, 47), (72, 47)], 2.4, cut=True)
    return s


def herb():
    """Chemist: a herb sprig."""
    s = Shape()
    leaf = [(50, 10), (59, 24), (60, 42), (50, 58), (40, 42), (41, 24)]
    vein = [(50, 18), (50, 52)]
    s.line([(50, 56), (50, 92)], 5)
    for angle in (-52, 0, 52):
        s.poly(rotate(spline(leaf, 8), angle, 50, 60))
        s.line(rotate(vein, angle, 50, 60), 2.0, cut=True)
    return s


def parachute():
    """Golden Parachute."""
    s = Shape()
    canopy = [(50 + 40 * math.cos(math.radians(a)), 46 - 30 * math.sin(math.radians(a))) for a in range(0, 181, 6)]
    scallops = [(10 + 80 * i / 4 + 10, 50) for i in range(4)]
    s.poly(canopy + [(10, 46)] + [p for x, y in scallops for p in ((x - 10, 46), (x, y))] + [(90, 46)])
    for x in (30, 50, 70):
        s.line([(x, 20 if x == 50 else 24), (x, 46)], 2.2, cut=True)
    for x in (12, 31, 50, 69, 88):
        s.line([(x, 48), (50, 80)], 2.4)
    s.rect(42, 78, 58, 94, 3)
    return s


def syringe():
    """Field Trials (Excella the Experimenter): a syringe."""
    s = Shape()
    body = [(30, 70), (62, 38), (72, 48), (40, 80)]
    s.poly(body)
    s.poly([(26, 74), (36, 84), (31, 89), (21, 79)])            # the collar
    s.line([(67, 43), (83, 27)], 5)                              # the plunger rod
    s.poly(rotate([(78, 14), (98, 14), (98, 22), (78, 22)], 45, 88, 18))  # the thumb rest
    s.line([(24, 82), (8, 98)], 2.4)                             # the needle
    for t in (0.3, 0.5, 0.7):                                    # the scale
        x, y = 30 + (62 - 30) * t + 4, 70 + (38 - 70) * t + 4
        s.line([(x - 3, y - 3), (x + 2, y + 2)], 2.0, cut=True)
    s.ellipse(14, 40, 7, 9)                                      # a drop
    s.poly([(14, 24), (8, 38), (20, 38)])
    return s


def wolf():
    """Scorched Earth (Hound Wolf Squad Sheva): a wolf's head in profile."""
    s = Shape()
    head = [(6, 54), (12, 48), (30, 42), (44, 32), (52, 26), (58, 6), (66, 22), (72, 14), (76, 34), (84, 46),
            (90, 66), (94, 94), (78, 90), (70, 82), (60, 88), (54, 78), (44, 80), (40, 70), (28, 66), (14, 64), (8, 60)]
    s.poly(head)
    s.poly([(44, 42), (54, 40), (50, 46)], cut=True)            # the eye
    s.line([(14, 60), (30, 60)], 2.0, cut=True)                  # the mouth
    s.line([(64, 30), (66, 22)], 2.0, cut=True)                  # the ear's line
    for a, b in (((70, 58), (80, 66)), ((66, 68), (76, 76))):
        s.line([a, b], 2.0, cut=True)                            # the ruff
    return s


def launcher():
    """Last Escape (Jill, classic): a grenade launcher."""
    s = Shape()
    body = [(10, 46), (62, 46), (62, 60), (10, 60)]
    s.poly(rotate(body, -18))
    s.poly(rotate([(58, 40), (78, 40), (80, 66), (58, 66)], -18))          # the cylinder
    s.poly(rotate([(78, 48), (94, 52), (94, 66), (78, 64)], -18))          # the stock
    s.poly(rotate([(60, 64), (68, 64), (64, 84), (54, 84)], -18))          # the grip
    s.ring(*rotate([(50, 69)], -18)[0], 7, 2.6)                             # the trigger guard
    s.ellipse(*rotate([(14, 53)], -18)[0], 7, 8)                            # the muzzle
    s.ellipse(*rotate([(14, 53)], -18)[0], 3.5, 4, cut=True)
    for x in (64, 70, 76):
        s.line(rotate([(x, 42), (x, 64)], -18), 1.8, cut=True)            # the cylinder's flutes
    return s


def flamethrower():
    """The flamethrower: a nozzle, a fuel tank under the body, a pistol grip, its flame out of the tip."""
    s = Shape()
    a = -16

    def fit(points):  # into the canvas once turned
        return [(7 + x * 0.9, 3 + y * 0.94) for x, y in points]

    s.poly(rotate(fit(spline([(4, 32), (44, 32), (49, 43), (44, 54), (4, 54), (0, 43)], 6)), a))   # the body
    s.line(rotate(fit([(44, 41), (72, 41)]), a), 7.0)                                    # the nozzle tube
    s.poly(rotate(fit([(70, 33), (79, 33), (79, 49), (70, 49)]), a))                     # its tip
    s.poly(rotate(fit(spline([(8, 58), (46, 58), (52, 67), (46, 76), (8, 76), (3, 67)], 6)), a))   # the fuel tank
    s.line(rotate(fit([(16, 53), (16, 59)]), a), 4.0)                                    # the tank's straps
    s.line(rotate(fit([(38, 53), (38, 59)]), a), 4.0)
    s.poly(rotate(fit([(16, 76), (29, 76), (25, 97), (12, 97)]), a))                     # the grip
    s.line(rotate(fit([(12, 67), (42, 67)]), a), 2.2, cut=True)                          # the tank's seam
    s.poly(rotate(fit(spline([(81, 41), (90, 33), (100, 24), (96, 38), (100, 52), (90, 50)], 8)), a))  # the flame
    s.ellipse(*rotate(fit([(89, 41)]), a)[0], 3.5, 3.0, cut=True)
    return s


def rocket():
    """The rocket launcher: a long tube on the shoulder, a sight and a grip, the rocket's head out of the front."""
    s = Shape()
    a = -16
    s.poly(rotate([(12, 36), (82, 36), (82, 56), (12, 56)], a))                     # the tube
    s.poly(rotate([(82, 32), (89, 32), (89, 60), (82, 60)], a))                     # the front ring
    s.poly(rotate([(89, 36), (100, 46), (89, 56)], a))                              # the rocket's head
    s.poly(rotate([(4, 32), (12, 32), (12, 60), (4, 60)], a))                       # the back ring
    s.poly(rotate([(38, 56), (48, 56), (44, 78), (34, 78)], a))                     # the grip
    s.poly(rotate([(55, 25), (66, 25), (66, 36), (55, 36)], a))                     # the sight
    s.line(rotate([(20, 46), (76, 46)], a), 2.4, cut=True)
    return s


def box():
    """Reinforced field case. Keep the two catches legible in the small hex badge."""
    s = Shape()
    s.poly([(4, 27), (28, 10), (35, 9), (93, 21), (97, 26), (97, 66), (94, 72),
            (72, 89), (65, 90), (8, 77), (4, 72)])                                 # chamfered shell
    s.line([(3, 28), (69, 42), (99, 22)], 4.6, cut=True)                            # lid
    s.line([(69, 42), (69, 92)], 4.6, cut=True)
    s.line([(3, 44), (69, 58), (99, 38)], 4.6, cut=True)                            # opening seam
    for x, y in ((14, 46), (49, 53)):
        s.poly([(x, y - 7), (x + 10, y - 5), (x + 10, y + 11), (x, y + 9)], cut=True)
    s.line([(27, 68), (27, 62), (45, 66), (45, 72)], 5, cut=True)                   # recessed handle
    s.line([(79, 64), (89, 57)], 5, cut=True)                                       # side grip
    for x, y in ((22, 26), (56, 33)):
        s.line([(x, y), (x + 14, y - 10)], 5, cut=True)                              # lid ribs
    return s


def egg():
    """An egg (the chickens' in a Mercenaries match)."""
    s = Shape()
    s.poly(spline([(50, 8), (66, 18), (76, 40), (78, 62), (70, 82), (50, 92), (30, 82), (22, 62), (24, 40), (34, 18)], 10))
    s.ellipse(39, 32, 5, 8, cut=True)                                                # the shine
    return s


def badge():
    """Lucky Rookie (Leon, Darkside Chronicles): a police badge."""
    s = Shape()
    s.poly(spline([(50, 6), (70, 14), (88, 14), (86, 46), (74, 74), (50, 94), (26, 74), (14, 46), (12, 14), (30, 14)], 6))
    s.poly(star(50, 50, 22, 9), cut=True)
    s.poly(star(50, 50, 15, 6))
    s.ring(50, 50, 30, 2.4, cut=True)
    return s


def boot():
    """Roundhouse (Leon): a kicking boot."""
    s = Shape()
    s.poly([(36, 8), (60, 8), (62, 50), (84, 58), (92, 70), (92, 80), (34, 80), (32, 56)])   # the boot
    s.rect(30, 82, 94, 90, 2)                                                             # the sole
    for y in (22, 34, 46):
        s.line([(38, y), (56, y)], 2.2, cut=True)                                        # the laces
    for x, y, r in ((18, 30, 4), (10, 46, 3), (20, 62, 3)):
        s.ellipse(x, y, r, r)                                                             # the motion
    return s


def snowflake():
    """Cold Snap (Rebecca, winter): a snowflake."""
    s = Shape()
    for k in range(6):
        a = math.radians(-90 + 60 * k)
        ca, sa = math.cos(a), math.sin(a)

        def at(r, side=0.0, ca=ca, sa=sa):  # r along the arm, side across it
            return (50 + r * ca - side * sa, 50 + r * sa + side * ca)

        s.line([at(8), at(45)], 5.5)
        for r, length in ((21, 12), (33, 9)):
            s.line([at(r), at(r + length * 0.8, length)], 4.2)
            s.line([at(r), at(r + length * 0.8, -length)], 4.2)
    s.ellipse(50, 50, 10, 10)
    s.ellipse(50, 50, 4.5, 4.5, cut=True)
    return s


def bolt():
    """Shock: a lightning bolt."""
    s = Shape()
    s.poly([(60, 4), (24, 54), (46, 54), (36, 96), (78, 40), (55, 40), (68, 4)])
    return s


def drop():
    """Toxic: a drop with a bubble in it."""
    s = Shape()
    s.poly(spline([(50, 4), (64, 30), (77, 54), (76, 74), (64, 91), (50, 95), (36, 91), (24, 74), (23, 54), (36, 30)], 10))
    s.ellipse(41, 68, 9, 9, cut=True)
    s.ellipse(58, 52, 5, 5, cut=True)
    return s


ICONS = {
    'bolt': bolt, 'drop': drop,
    'chain': chain, 'skull': skull, 'shades': shades, 'herb': herb, 'parachute': parachute,
    'grenade': grenade, 'flash': flash, 'fire': fire, 'medkit': medkit, 'heal': heal, 'second_wind': second_wind,
    'ammo': ammo, 'shotgun': shotgun, 'smg': smg, 'magnum': magnum, 'rifle': rifle, 'crosshair': crosshair,
    'supplies': supplies, 'last_stand': last_stand, 'shield': shield, 'medal': medal, 'explosion': explosion,
    'handgun': handgun, 'credits': credits, 'clock': clock, 'flag': flag, 'trophy': trophy, 'person': person,
    'mine': mine, 'gatling': gatling, 'bow': bow, 'key': key, 'dash': dash, 'dual_smg': dual_smg, 'radio': radio,
    'smg_spin': smg_spin, 'smg_slide': smg_slide, 'smg_stream': smg_stream,
    'fist': fist, 'crown': crown, 'star': big_star, 'lunge': lunge, 'shockwave': shockwave,
    'syringe': syringe, 'wolf': wolf, 'launcher': launcher, 'badge': badge, 'boot': boot,
    'snowflake': snowflake, 'flamethrower': flamethrower, 'rocket': rocket, 'egg': egg, 'box': box,
}


# Rogue Launcher's icons (tools/launcher/app/res/icons.png): one strip, LAUNCHER_ICONS in order, each LAUNCHER_SIZE square;
# the top row the menus' badges, the bottom row the bare drawings, both white for the launcher to tint. Its ui.cpp IconId
# lists the same names in the same order.
LAUNCHER_ICONS = ['heal', 'clock', 'trophy', 'radio', 'crosshair', 'supplies', 'key', 'chain', 'flag', 'shades', 'skull',
                  'handgun', 'rifle', 'shotgun', 'magnum', 'smg', 'launcher', 'box', 'star', 'person', 'badge', 'bolt',
                  'shield', 'medal']
LAUNCHER_SIZE = 64


def render_glyph(shape):
    """The drawing alone, white, for the launcher to tint."""
    img = Image.new('RGBA', (CANVAS, CANVAS), (255, 255, 255, 0))
    img.putalpha(shape.mask)
    return img.resize((SIZE, SIZE), Image.LANCZOS)


def launcher_strip():
    n = len(LAUNCHER_ICONS)
    strip = Image.new('RGBA', (n * LAUNCHER_SIZE, 2 * LAUNCHER_SIZE), (255, 255, 255, 0))
    for i, name in enumerate(LAUNCHER_ICONS):
        shape = ICONS[name]()
        for row, draw in enumerate((render_badge, render_glyph)):
            strip.alpha_composite(draw(shape).resize((LAUNCHER_SIZE, LAUNCHER_SIZE), Image.LANCZOS), (i * LAUNCHER_SIZE, row * LAUNCHER_SIZE))
    out = os.path.join('tools', 'launcher', 'app', 'res', 'icons.png')
    strip.save(out, optimize=True)
    print('%d launcher icons in %s' % (n, out))


def main():
    if '--launcher' in sys.argv:
        return launcher_strip()
    os.makedirs(OUT, exist_ok=True)
    images = {}
    # Badges by default (Kijuju Heat); --silhouette draws the earlier metal silhouettes.
    draw = render if '--silhouette' in sys.argv else render_badge
    for name, make in ICONS.items():
        images[name] = draw(make())
        images[name].save(os.path.join(OUT, name + '.png'), optimize=True)
    print('%d icons in %s' % (len(images), OUT))
    if '--sheet' in sys.argv:
        cols = 6
        rows = (len(images) + cols - 1) // cols
        sheet = Image.new('RGBA', (cols * (SIZE + 16) + 16, rows * (SIZE + 16) + 16), (38, 36, 32, 255))
        for i, (name, img) in enumerate(images.items()):
            x = 16 + (i % cols) * (SIZE + 16)
            y = 16 + (i // cols) * (SIZE + 16)
            sheet.alpha_composite(img, (x, y))
        os.makedirs('build', exist_ok=True)
        sheet.save(os.path.join('build', 'icons_sheet.png'))
        print('sheet: build/icons_sheet.png')


if __name__ == '__main__':
    main()
