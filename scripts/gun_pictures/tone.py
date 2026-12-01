"""Turns 4x renders into item pictures in the game's manner: 102x102, the game's tone and sharpness.

  python scripts/gun_pictures/tone.py RENDER_DIR OUT_DIR   (in the work folder holding cuts/)

RENDER_DIR holds base_<gun>.png, our 4x renders of the base guns' own models (blender_render.py in poses/<gun>.json,
FRAME 1); OUT_DIR gets every render there in the learned tone and _tone.json (scripts/gun_pictures/tone.json is that).

The tone is learned from the base guns: our render of each base gun's own model against the game's picture of it. One
curve for all (luminance, pooled histogram match over the opaque pixels, so a silver gun stays brighter than a black one),
the colour kept by scaling RGB with the luminance, the saturation scaled by the pooled ratio; then an unsharp mask whose
amount gives our pictures the game's fine detail (the variance of the Laplacian).
"""
import json
import os
import sys

import cv2
import numpy as np
from PIL import Image

LUM = np.array([0.299, 0.587, 0.114])
TRAIN = {'m92f': '0x0102', 'sig_p226': '0x0111', 'h_and_k_p8': '0x0110', 'm29': '0x010B', 'h_and_k_mp5': '0x0113',
         'psg1': '0x011C', 'l_hawk': '0x011A', 'ak74': '0x011D', 'hydra': '0x0119', 's75': '0x0105', 'ithaca_m37': '0x0104',
         'jail_breaker': '0x0117', 'dragunov': '0x0120'}


def small(path):
    """The 4x render down to 102 (premultiplied, area filter), straight alpha floats 0..1."""
    a = np.array(Image.open(path).convert('RGBA')).astype(np.float64) / 255.0
    pre = a.copy()
    pre[..., :3] *= a[..., 3:4]
    s = cv2.resize(pre, (102, 102), interpolation=cv2.INTER_AREA)
    alpha = s[..., 3:4]
    rgb = np.where(alpha > 1e-4, s[..., :3] / np.maximum(alpha, 1e-4), 0)
    return np.concatenate([np.clip(rgb, 0, 1), alpha], -1)


def lum(rgb):
    return rgb @ LUM


def saturation(rgb):
    mx, mn = rgb.max(-1), rgb.min(-1)
    return np.where(mx > 1e-4, (mx - mn) / np.maximum(mx, 1e-4), 0)


def learn(render_dir):
    ours, games, sat_o, sat_g, lap_o, lap_g = [], [], [], [], [], []
    for tag, item in TRAIN.items():
        r = small(os.path.join(render_dir, f'base_{tag}.png'))
        g = np.array(Image.open(f'cuts/{item}_game.png').convert('RGBA')).astype(np.float64) / 255.0
        mr, mg = r[..., 3] > 0.9, g[..., 3] > 0.9
        ours.append(lum(r[..., :3])[mr])
        games.append(lum(g[..., :3])[mg])
        sat_o.append(saturation(r[..., :3])[mr].mean())
        sat_g.append(saturation(g[..., :3])[mg].mean())
        lap_g.append(cv2.Laplacian(lum(g[..., :3]), cv2.CV_64F)[cv2.erode(mg.astype(np.uint8), np.ones((3, 3))) > 0].var())
        lap_o.append((r, mr))
    o, g = np.concatenate(ours), np.concatenate(games)
    qs = np.linspace(0, 1, 257)
    curve = (np.quantile(o, qs), np.quantile(g, qs))
    sat = min(1.4, float(np.mean(sat_g) / max(np.mean(sat_o), 1e-6)))
    target = float(np.mean(lap_g))
    best = None
    for amount in np.arange(0.0, 3.01, 0.1):
        v = []
        for r, mr in lap_o:
            t = tone(r, curve, sat, amount)
            v.append(cv2.Laplacian(lum(t[..., :3]), cv2.CV_64F)[cv2.erode(mr.astype(np.uint8), np.ones((3, 3))) > 0].var())
        err = abs(np.mean(v) - target)
        if best is None or err < best[0]:
            best = (err, amount)
    return curve, sat, float(best[1])


def tone(r, curve, sat, amount):
    rgb = r[..., :3]
    L = lum(rgb)
    L2 = np.interp(L, curve[0], curve[1])
    scale = np.where(L > 1e-4, L2 / np.maximum(L, 1e-4), 0)
    out = np.clip(rgb * scale[..., None], 0, 1)
    grey = lum(out)[..., None]
    out = np.clip(grey + (out - grey) * sat, 0, 1)
    if amount > 0:
        blur = cv2.GaussianBlur(out, (0, 0), 0.8)
        out = np.clip(out + amount * (out - blur), 0, 1)
    return np.concatenate([out, r[..., 3:4]], -1)


def main():
    src, dst = sys.argv[1], sys.argv[2]
    os.makedirs(dst, exist_ok=True)
    curve, sat, amount = learn(src)
    print(f'saturation x{sat:.2f}, unsharp {amount:.1f}; tone curve at 10/50/90%:',
          [f'{np.interp(q, np.linspace(0, 1, 257), curve[0]):.2f}->{np.interp(q, np.linspace(0, 1, 257), curve[1]):.2f}' for q in (0.1, 0.5, 0.9)])
    json.dump({'curve_in': curve[0].tolist(), 'curve_out': curve[1].tolist(), 'saturation': sat, 'unsharp': amount},
              open(os.path.join(dst, '_tone.json'), 'w'))
    for name in sorted(os.listdir(src)):
        if not name.endswith('.png'):
            continue
        t = tone(small(os.path.join(src, name)), curve, sat, amount)
        Image.fromarray((t * 255 + 0.5).astype(np.uint8), 'RGBA').save(os.path.join(dst, name))
    print('wrote', dst)


main()
