"""Paint the drone's textures (system Python: numpy + Pillow) in the atlas of drone_layout.py, in the base model's
formats, and write them as DDS files (every mip) for Albam's texture exporter, plus PNG copies to look at.

  python make_textures.py OUT_DIR

  drone00_BM: colour, 512 x 512, DXT1, 10 mips (the base's _BM: DXT1, encoded type 2)
  drone00_NM: normal map, flat, 256 x 256, DXT5, 9 mips, in the base's own swizzle (R = B = 255, G = Y, A = X; the
              base's _NM: DXT5, encoded type 3); its blocks written directly so it decodes to ~128 / 128
  drone00_MM: mask (specular), 256 x 256, DXT1, 9 mips (the base's _MM: DXT1, encoded type 0, grey)
"""
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import drone_layout as L  # noqa: E402
import tex_tool  # noqa: E402

W = L.TEX
FONT_BOLD = ["C:/Windows/Fonts/impact.ttf", "C:/Windows/Fonts/arialbd.ttf"]
FONT_SMALL = ["C:/Windows/Fonts/bahnschrift.ttf", "C:/Windows/Fonts/arialbd.ttf"]


def font(candidates, size):
    for path in candidates:
        if os.path.exists(path):
            return ImageFont.truetype(path, size)
    return ImageFont.load_default(size=size)


def pnoise(h, w, gx, gy, seed):
    """Value noise in [0, 1], periodic over (h, w) with (gy, gx) cells (so a strip as wide as the texture tiles)."""
    rng = np.random.default_rng(seed)
    g = rng.random((gy, gx))
    y = np.arange(h) * gy / h
    x = np.arange(w) * gx / w
    y0, x0 = np.floor(y).astype(int), np.floor(x).astype(int)
    fy, fx = y - y0, x - x0
    fy, fx = fy * fy * (3 - 2 * fy), fx * fx * (3 - 2 * fx)
    y1, x1 = (y0 + 1) % gy, (x0 + 1) % gx
    a, b = g[y0][:, x0], g[y0][:, x1]
    c, d = g[y1][:, x0], g[y1][:, x1]
    top = a + (b - a) * fx[None, :]
    bot = c + (d - c) * fx[None, :]
    return top + (bot - top) * fy[:, None]


def fbm(h, w, cells, octaves, seed):
    out, amp, total = np.zeros((h, w)), 1.0, 0.0
    gx, gy = cells
    for o in range(octaves):
        out += amp * pnoise(h, w, max(1, int(gx)), max(1, int(gy)), seed + o * 101)
        total += amp
        amp *= 0.5
        gx, gy = gx * 2, gy * 2
    return out / total


class Painter:
    def __init__(self):
        self.rgb = np.zeros((W, W, 3))
        self.spec = np.zeros((W, W))

    def sl(self, rect):
        return slice(rect[1], rect[3]), slice(rect[0], rect[2])

    def worn(self, rect, base, seed, grime=0.35, mottle=0.22, cells=12, spec=100, scratches=25, scratch_rgb=None,
             dust=0.12, weave=False, tile=False, chips=None):
        """A grimy, worn surface: mottled base colour, darker grime patches, light scratches, dust specks; optional
        carbon weave and paint chips (chips=(colour under the paint, amount))."""
        x0, y0, x1, y1 = rect
        h, w = y1 - y0, x1 - x0
        cw = max(1, int(cells * w / 128)) if not tile else max(1, int(cells * w / 128))
        ch = max(1, int(cells * h / 128))
        n = fbm(h, w, (cw, ch), 4, seed)
        g = fbm(h, w, (max(1, cw // 3), max(1, ch // 3)), 3, seed + 7)
        col = np.array(base, float)[None, None, :] * (1 - mottle / 2 + mottle * n)[..., None]
        grime_mask = np.clip((g - 0.45) * 2.2, 0, 1) ** 1.5
        col *= (1 - grime * grime_mask)[..., None]
        s = spec * (0.8 + 0.4 * n) * (1 - 0.5 * grime_mask)
        if weave:
            yy, xx = np.mgrid[0:h, 0:w]
            check = (((xx // 4) + (yy // 4)) % 2) * 2 - 1
            diag = np.sin((xx + yy) * math.pi / 4) * 0.5
            col *= (1 + 0.07 * check + 0.03 * diag)[..., None]
        if chips is not None:
            under, amount = chips
            c = fbm(h, w, (cw * 2, ch * 2), 3, seed + 31)
            chip = np.clip((c - (1 - amount)) * 8, 0, 1)
            col = col * (1 - chip[..., None]) + np.array(under, float)[None, None, :] * chip[..., None]
            s = s * (1 - chip) + 40 * chip
        mask = Image.new("L", (w, h), 0)
        draw = ImageDraw.Draw(mask)
        rng = np.random.default_rng(seed + 3)
        for _ in range(scratches):
            px, py = rng.uniform(4, w - 4), rng.uniform(2, h - 2)
            ang = rng.uniform(0, math.pi)
            length = rng.uniform(3, 18)
            qx, qy = px + math.cos(ang) * length, py + math.sin(ang) * length
            if tile:
                qx = min(max(qx, 4), w - 4)
            draw.line([(px, py), (qx, qy)], fill=int(rng.uniform(90, 200)), width=1)
        sc = np.asarray(mask, float) / 255.0
        srgb = np.array(scratch_rgb or [min(255, v * 1.9 + 25) for v in base], float)
        col = col * (1 - sc[..., None]) + srgb[None, None, :] * sc[..., None]
        s = s + 70 * sc
        specks = rng.random((h, w)) < dust * 0.04
        col[specks] = col[specks] * 0.6 + np.array(L.DUST, float) * 0.4
        self.rgb[self.sl(rect)] = col
        self.spec[self.sl(rect)] = s

    def overlay(self, rect, layer_rgba, spec=None):
        """Alpha-blend an RGBA PIL layer (the rect's size) on top; `spec` sets the mask map where it covers."""
        a = np.asarray(layer_rgba, float)
        alpha = a[..., 3:4] / 255.0
        region = self.rgb[self.sl(rect)]
        self.rgb[self.sl(rect)] = region * (1 - alpha) + a[..., :3] * alpha
        if spec is not None:
            sr = self.spec[self.sl(rect)]
            self.spec[self.sl(rect)] = sr * (1 - alpha[..., 0]) + spec * alpha[..., 0]


def wear_mask(size, seed, amount=0.25, cells=10):
    """1 where paint stays, 0 where it has worn off (for decals and stencils)."""
    w, h = size
    n = fbm(h, w, (cells, max(1, cells * h // max(w, 1))), 3, seed)
    return (n > amount).astype(float)


def paint():
    p = Painter()
    # ---- duct strip: one turn of the duct, its cross-section's faces in rows ----
    bands = L.DUCT_BANDS
    strip = lambda band: (L.DUCT[0], L.DUCT[1] + bands[band][0] - 2, L.DUCT[2], L.DUCT[1] + bands[band][1] + 2)
    p.worn((0, 0, 512, 14), (22, 16, 11), 11, grime=0.3, spec=50, scratches=0, tile=True)
    p.worn(strip("outer"), L.GUNMETAL, 12, grime=0.45, spec=100, scratches=40, tile=True, dust=0.6)
    # Grime and dust thicker toward the wall's bottom (the strip's lower rows).
    r0, r1 = strip("outer")[1], strip("outer")[3]
    ramp = np.linspace(0, 1, r1 - r0)[:, None, None]
    region = p.rgb[r0:r1, :]
    p.rgb[r0:r1, :] = region * (1 - 0.35 * ramp) + np.array([70, 52, 34], float) * 0.35 * ramp * pnoise(r1 - r0, 512, 64, 6, 77)[..., None]
    gold_under = (40, 30, 22)
    p.worn(strip("flare"), (196, 112, 32), 13, grime=0.4, spec=160, scratches=25, tile=True, chips=(gold_under, 0.18))
    p.worn(strip("lip"), L.ACCENT, 14, grime=0.3, spec=190, scratches=40, tile=True, chips=(gold_under, 0.22),
           scratch_rgb=(252, 206, 140))
    p.worn(strip("top"), (226, 130, 36), 15, grime=0.35, spec=180, scratches=50, tile=True, chips=(gold_under, 0.32),
           scratch_rgb=(255, 214, 150))
    p.worn((0, 98, 512, 128), (20, 15, 11), 16, grime=0.3, spec=45, scratches=10, tile=True)
    # Stencils on the outer wall, twice round: a dust-gold arrow (the prop's turn) and a number.
    layer = Image.new("RGBA", (512, 128), (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    f = font(FONT_SMALL, 13)
    for k, x in enumerate((70, 326)):
        y = bands["outer"][0] + 18
        d.polygon([(x, y), (x + 22, y), (x + 22, y - 4), (x + 32, y + 4), (x + 22, y + 12), (x + 22, y + 8), (x, y + 8)],
                  fill=L.DUST + (190,))
        d.text((x + 44, y - 3), "RM-%d" % (k + 1), fill=L.DUST + (170,), font=f)
    a = np.asarray(layer).astype(float)
    a[..., 3] *= wear_mask((512, 128), 21, 0.12, 24)
    p.overlay(L.DUCT, Image.fromarray(a.astype(np.uint8)), spec=90)

    # ---- frame: dark warm gunmetal carbon ----
    p.worn(L.FRAME, (44, 37, 31), 20, grime=0.4, spec=110, scratches=60, weave=True, dust=0.5)
    p.worn(L.SPARE_A, (44, 37, 31), 21, grime=0.4, spec=110, scratches=20, weave=True)

    # ---- battery: olive drab, labels on its long sides ----
    p.worn(L.BATTERY, L.OLIVE, 30, grime=0.35, spec=60, scratches=30, scratch_rgb=(150, 150, 100), dust=0.8)
    for rect, seed in ((L.BATTERY_LABEL_R, 31), (L.BATTERY_LABEL_L, 32)):
        w, h = rect[2] - rect[0], rect[3] - rect[1]
        layer = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        d = ImageDraw.Draw(layer)
        d.rectangle([10, 7, w - 11, h - 8], fill=(52, 54, 32, 235), outline=L.DUST + (200,), width=1)
        d.rectangle([12, 9, 26, h - 10], fill=L.RUST + (255,))
        d.text((31, 9), "RM-4S 1550", fill=L.DUST + (235,), font=font(FONT_SMALL, 11))
        d.text((31, 21), "14.8V  LiPo", fill=(200, 170, 110, 200), font=font(FONT_SMALL, 9))
        a = np.asarray(layer).astype(float)
        a[..., 3] *= wear_mask((w, h), seed, 0.22, 14)
        p.overlay(rect, Image.fromarray(a.astype(np.uint8)), spec=70)

    # ---- battery top: olive with a gold chevron (pointing to the front: image up) and "RM" ----
    x0, y0, x1, y1 = L.DECAL
    p.worn(L.DECAL, L.OLIVE, 40, grime=0.3, spec=60, scratches=20, scratch_rgb=(150, 150, 100), dust=1.2)
    w, h = x1 - x0, y1 - y0
    layer = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    cx = w / 2
    # The face spans x 34..94 (60 px) and y 4..124 (120 px) of this rect; the strap crosses it at y ~48..71.
    for k, top in enumerate((10, 24)):
        d.polygon([(cx, top), (cx + 24, top + 16), (cx + 24, top + 24), (cx, top + 8), (cx - 24, top + 24), (cx - 24, top + 16)],
                  fill=L.ACCENT + (255,))
    fb = font(FONT_BOLD, 30)
    tw = d.textlength("RM", font=fb)
    d.text((cx - tw / 2, 78), "RM", fill=L.ACCENT + (255,), font=fb)
    d.rectangle([cx - 27, 76, cx + 27, 116], outline=L.DUST + (150,), width=1)
    a = np.asarray(layer).astype(float)
    a[..., 3] *= wear_mask((w, h), 41, 0.2, 16)
    p.overlay(L.DECAL, Image.fromarray(a.astype(np.uint8)), spec=170)

    # ---- strap: rust webbing (x across the strap, y along it) ----
    x0, y0, x1, y1 = L.STRAP
    p.worn(L.STRAP, L.RUST, 50, grime=0.3, spec=35, scratches=0, dust=0.6)
    xx = np.arange(x1 - x0)
    lines = 1 + 0.10 * np.sign(np.sin(xx * math.pi / 2))
    edge = np.clip(np.minimum(xx - 3, (x1 - x0 - 4) - xx) / 4, 0.55, 1)
    p.rgb[y0:y1, x0:x1] *= (lines * edge)[None, :, None]

    # ---- stack (flight controller between the plates): dark board, gold pads ----
    p.worn(L.STACK, (34, 31, 24), 60, grime=0.3, spec=90, scratches=10)
    rng = np.random.default_rng(61)
    layer = Image.new("RGBA", (L.STACK[2] - L.STACK[0], L.STACK[3] - L.STACK[1]), (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    for _ in range(40):
        x, y = rng.uniform(2, 124), rng.uniform(2, 60)
        d.rectangle([x, y, x + rng.integers(2, 5), y + rng.integers(1, 3)], fill=(200, 140, 60, 220))
    for _ in range(6):
        x, y = rng.uniform(4, 110), rng.uniform(4, 48)
        d.rectangle([x, y, x + rng.integers(8, 16), y + rng.integers(6, 12)], fill=(14, 13, 12, 255))
    for _ in range(12):
        x, y = rng.uniform(2, 124), rng.uniform(2, 60)
        d.line([(x, y), (x + rng.uniform(-30, 30), y)], fill=(70, 60, 40, 160), width=1)
    p.overlay(L.STACK, layer, spec=110)

    # ---- camera housing, dark parts ----
    p.worn(L.CAMERA, (26, 24, 22), 70, grime=0.25, spec=80, scratches=15)
    cy = (L.CAMERA[1] + L.CAMERA[3]) // 2
    p.rgb[cy - 1:cy + 1, L.CAMERA[0]:L.CAMERA[2]] = np.array(L.ACCENT, float) * 0.85
    p.worn(L.DARK, (27, 25, 23), 71, grime=0.25, spec=45, scratches=8)
    p.worn(L.SPARE_B, (27, 25, 23), 72, grime=0.25, spec=45, scratches=8)

    # ---- motor bell: dark metal, cooling slots with copper showing, a gold ring at the top ----
    x0, y0, x1, y1 = L.MOTOR
    p.worn(L.MOTOR, (58, 53, 48), 80, grime=0.3, spec=150, scratches=30)
    xx = np.arange(x1 - x0)
    slot = ((xx % 21) > 14) & ((xx % 21) < 20)
    rows = slice(y0 + 14, y1 - 12)
    p.rgb[rows, x0:x1][:, slot] = p.rgb[rows, x0:x1][:, slot] * 0.25 + np.array(L.RUST, float) * 0.55
    p.rgb[y0 + 2:y0 + 9, x0:x1] = p.rgb[y0 + 2:y0 + 9, x0:x1] * 0.3 + np.array(L.ACCENT, float) * 0.6
    p.spec[y0 + 2:y0 + 9, x0:x1] = 190

    # ---- gold metal ----
    p.worn(L.GOLD, (214, 122, 34), 90, grime=0.35, spec=190, scratches=50, scratch_rgb=(250, 200, 120),
           chips=((60, 42, 26), 0.12))

    # ---- circles: motor top, lens, propeller disc ----
    def circle(rect, fn, seed):
        x0, y0, x1, y1 = rect
        h, w = y1 - y0, x1 - x0
        yy, xx = np.mgrid[0:h, 0:w]
        cxp, cyp = (w - 1) / 2, (h - 1) / 2
        r = np.hypot(xx - cxp, yy - cyp) / (min(w, h) / 2 - 3)
        th = np.arctan2(yy - cyp, xx - cxp)
        rgb, s = fn(r, th, np.random.default_rng(seed), h, w)
        p.rgb[y0:y1, x0:x1] = rgb
        p.spec[y0:y1, x0:x1] = s

    def motor_top(r, th, rng, h, w):
        n = fbm(h, w, (6, 6), 3, 101)[..., None]
        rgb = np.array([54, 50, 46], float) * (0.85 + 0.3 * n)
        ring = (r > 0.62) & (r < 0.78)
        rgb[ring] = np.array(L.ACCENT, float) * 0.8
        rgb[r < 0.16] = (150, 140, 120)
        rgb[r > 1.0] = (30, 28, 25)
        s = np.where(ring, 190, 150.0)
        return rgb, s

    def lens(r, th, rng, h, w):
        rgb = np.zeros((h, w, 3)) + np.array([9, 11, 15], float)
        glow = np.exp(-((r - 0.45) ** 2) / 0.01) * np.clip(np.cos(th + 2.3), 0, 1)
        rgb += np.array(L.DUST, float)[None, None, :] * 0.45 * glow[..., None]
        rgb[(r > 0.66) & (r < 0.72)] = (40, 38, 34)
        ring = (r >= 0.78) & (r <= 1.0)
        n = fbm(h, w, (8, 8), 3, 102)
        rgb[ring] = np.array(L.ACCENT, float)[None, :] * (0.75 + 0.3 * n[ring])[:, None]
        rgb[r > 1.0] = (24, 22, 20)
        s = np.where(r < 0.66, 235, np.where(ring, 185, 90)).astype(float)
        return rgb, s

    def prop(r, th, rng, h, w):
        # A spinning two-blade prop seen as a disc: dark hub, a smoky blur stronger where the blades sweep, faint radial
        # streaks, a dust-gold trail of the blade tips near the rim.
        streak = pnoise(h, w, 1, 1, 0)  # placeholder shape
        ang = (th + math.pi) / (2 * math.pi)
        streaks = np.interp(ang * 90 % 90, np.arange(91), np.concatenate([rng.random(90), [0]]))
        blur = 0.55 + 0.25 * np.cos(2 * th) ** 2 + 0.10 * (streaks - 0.5)
        base = np.array([58, 52, 46], float)[None, None, :] * blur[..., None]
        rgb = base * (0.7 + 0.45 * np.clip(r, 0, 1))[..., None]
        tip = np.exp(-((r - 0.9) ** 2) / 0.0025)
        rgb = rgb * (1 - 0.55 * tip[..., None]) + np.array(L.DUST, float) * 0.55 * tip[..., None]
        rgb[r < 0.2] = (26, 23, 20)
        rgb[(r >= 0.2) & (r < 0.24)] = np.array(L.ACCENT, float) * 0.7
        rgb[r > 1.0] = (30, 26, 22)
        s = 60 + 40 * tip
        del streak
        return rgb, s

    circle(L.MOTOR_TOP, motor_top, 100)
    circle(L.LENS, lens, 101)
    circle(L.PROP, prop, 102)
    return p


def main(out_dir):
    os.makedirs(out_dir, exist_ok=True)
    p = paint()
    bm = Image.fromarray(np.clip(p.rgb, 0, 255).astype(np.uint8), "RGB")
    mm_full = Image.fromarray(np.clip(p.spec, 0, 255).astype(np.uint8), "L")
    mm = mm_full.resize((256, 256), Image.LANCZOS).convert("RGB")
    nm = Image.new("RGBA", (256, 256), (255, 128, 255, 128))
    outs = {"BM": (bm, b"DXT1", 10), "NM": (nm, b"DXT5", 9), "MM": (mm, b"DXT1", 9)}
    for key, (img, fmt, mips) in outs.items():
        img.save(os.path.join(out_dir, f"drone00_{key}.png"))
        dds = tex_tool.build_dds(img, fmt, mips, flat_normal=(key == "NM"))
        with open(os.path.join(out_dir, f"drone00_{key}.dds"), "wb") as f:
            f.write(dds)
        print(f"TEXTURE drone00_{key}: {img.size[0]}x{img.size[1]} {fmt.decode()} {mips} mips, dds {len(dds)} bytes")


if __name__ == "__main__":
    main(sys.argv[1])
