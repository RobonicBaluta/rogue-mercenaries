"""Finds the pose the game drew a gun's item picture in: the rotation, perspective, scale and place at which the model's
silhouette best covers the picture's (soft IoU of the alphas).

  python scripts/gun_pictures/fit_pose.py GEO_NPZ ICON_PNG OUT_JSON [PREVIEW_PNG]

GEO_NPZ from blender_dump.py (the base gun's model), ICON_PNG from game_picture.py (the game's own picture of it).

The model's points are rotated (R = Rz(roll) Rx(pitch) Ry(yaw)), seen from +z with perspective k (x' = x / (1 - k z),
k = 0 orthographic), scaled by s about the picture's centre and moved by (tx, ty) pixels; y up in the model is up in the
picture.
"""
import json
import sys

import cv2
import numpy as np
from PIL import Image
from scipy.optimize import minimize

SS = 4          # supersampling of the silhouette
SIZE = 102


def rot(yaw, pitch, roll):
    cy, sy = np.cos(yaw), np.sin(yaw)
    cp, sp = np.cos(pitch), np.sin(pitch)
    cr, sr = np.cos(roll), np.sin(roll)
    ry = np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]])
    rx = np.array([[1, 0, 0], [0, cp, -sp], [0, sp, cp]])
    rz = np.array([[cr, -sr, 0], [sr, cr, 0], [0, 0, 1]])
    return rz @ rx @ ry


class Model:
    def __init__(self, npz):
        d = np.load(npz)
        v = d["verts"].astype(np.float64)
        self.centre = (v.min(0) + v.max(0)) / 2
        self.radius = np.linalg.norm(v - self.centre, axis=1).max()
        self.v = (v - self.centre) / self.radius   # unit sphere
        self.t = d["tris"]

    def project(self, p):
        yaw, pitch, roll, s, tx, ty, k = p
        q = self.v @ rot(yaw, pitch, roll).T
        w = 1.0 / np.maximum(1.0 - k * q[:, 2], 0.05)
        x = q[:, 0] * w
        y = q[:, 1] * w
        px = SIZE / 2 + tx + s * x * SIZE / 2
        py = SIZE / 2 + ty - s * y * SIZE / 2
        return np.stack([px, py], 1)

    def mask(self, p):
        pts = self.project(p)
        img = np.zeros((SIZE * SS, SIZE * SS), np.uint8)
        fixed = np.round(pts * SS * 16).astype(np.int32)   # 4 fractional bits
        for tri in fixed[self.t]:
            cv2.fillConvexPoly(img, tri, 255, lineType=cv2.LINE_8, shift=4)
        small = cv2.resize(img, (SIZE, SIZE), interpolation=cv2.INTER_AREA)
        return small.astype(np.float64) / 255.0


def soft_iou(a, b):
    return np.minimum(a, b).sum() / max(np.maximum(a, b).sum(), 1e-9)


def autofit(model, angles, k, target, tbox):
    """Scale and place for a rotation: the silhouette's box onto the picture's."""
    p = [*angles, 1.0, 0.0, 0.0, k]
    pts = model.project(p)
    lo, hi = pts.min(0), pts.max(0)
    w, h = hi - lo
    tw, th = tbox[2] - tbox[0], tbox[3] - tbox[1]
    s = np.sqrt((tw * th) / max(w * h, 1e-9))
    p[3] = s
    pts = model.project(p)
    lo, hi = pts.min(0), pts.max(0)
    c = (lo + hi) / 2
    tc = np.array([(tbox[0] + tbox[2]) / 2, (tbox[1] + tbox[3]) / 2])
    p[4] += tc[0] - c[0]
    p[5] += tc[1] - c[1]
    return p


def main():
    model = Model(sys.argv[1])
    icon = np.array(Image.open(sys.argv[2]).convert("RGBA")).astype(np.float64)
    target = icon[..., 3] / 255.0
    ys, xs = np.nonzero(target > 0.5)
    tbox = (xs.min(), ys.min(), xs.max() + 1, ys.max() + 1)

    best = []
    step = np.radians(15)
    for yaw in np.arange(0, 2 * np.pi, step):
        for pitch in np.arange(-np.pi / 2, np.pi / 2 + 1e-6, step):
            for roll in np.arange(0, 2 * np.pi, step):
                p = autofit(model, (yaw, pitch, roll), 0.0, target, tbox)
                best.append((soft_iou(model.mask(p), target), p))
    best.sort(key=lambda b: -b[0])
    print("coarse best:", [(round(b[0], 3), [round(np.degrees(a)) for a in b[1][:3]]) for b in best[:5]])

    def cost(p):
        return -soft_iou(model.mask(p), target)

    results = []
    for score, p in best[:8]:
        r = minimize(cost, p, method="Nelder-Mead", options={"maxiter": 2500, "xatol": 1e-4, "fatol": 1e-5})
        results.append((-r.fun, r.x))
    results.sort(key=lambda b: -b[0])
    score, p = results[0]
    print("refined:", round(score, 4), "angles", [round(np.degrees(a), 2) for a in p[:3]], "s", round(p[3], 4),
          "t", round(p[4], 2), round(p[5], 2), "k", round(p[6], 4))
    out = {"score": score, "yaw": p[0], "pitch": p[1], "roll": p[2], "s": p[3], "tx": p[4], "ty": p[5], "k": p[6],
           "centre": model.centre.tolist(), "radius": model.radius, "tbox": [int(x) for x in tbox]}
    json.dump(out, open(sys.argv[3], "w"), indent=1)
    if len(sys.argv) > 4:
        m = model.mask(p)
        prev = np.zeros((SIZE, SIZE * 3, 3), np.uint8)
        prev[:, :SIZE, 0] = (target * 255).astype(np.uint8)
        prev[:, SIZE:2 * SIZE, 1] = (m * 255).astype(np.uint8)
        prev[:, 2 * SIZE:, 0] = (target * 255).astype(np.uint8)
        prev[:, 2 * SIZE:, 1] = (m * 255).astype(np.uint8)
        Image.fromarray(prev).resize((SIZE * 9, SIZE * 3), Image.NEAREST).save(sys.argv[4])


main()
