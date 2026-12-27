#!/usr/bin/env python3
"""Makes the named guns' own item pictures (configs/guns/<picture>) from their weapon mods' models, in the manner of the
game's own item pictures (the user, 2026-12-01: "get the model on blender and make an icon out of it, in the same manner as
the base game").

  python scripts/gun_pictures/make.py [--mods DIR] [--blender EXE] [--only ID ...] [--keep DIR]

For each named gun of configs/weapons.json with a "picture": its mod's archive is found in the mods folder by name and exact
size (as the game does), Blender renders its model through Albam in its base gun's pose (poses/<base>.json) at 4x, and
the render comes down to 102 x 102 in the game's tone (tone.json). A pack that brings its own item picture sheet needs none
(its "portrait"). Nothing of a mod is kept but the picture; the mods folder is only read.

Calibration (done once a base gun, kept in poses/ and tone.json): blender_dump.py writes a base gun's geometry,
fit_pose.py finds the turn, size and place at which its silhouette covers the game's own picture of it, poses.py turns every
fit into the game's convention (the left side to the camera, the muzzle turned away from it, the top toward it: the four
handgun pictures agree on it), and tone.py learns the tone from our renders of the base guns against the game's pictures.
"""
import argparse
import json
import os
import subprocess
import sys
import tempfile

import cv2
import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
LUM = np.array([0.299, 0.587, 0.114])


def find_archive(mods, name, size):
    """The mod's archive: `name` (any case) at `size` bytes, the first in path order."""
    hits = []
    for folder, _dirs, files in os.walk(mods):
        for f in files:
            if f.lower() == name.lower():
                p = os.path.join(folder, f)
                if os.path.getsize(p) == size:
                    hits.append(p)
    return sorted(hits)[0] if hits else None


def to_item_picture(path, tone):
    """A 4x render to 102 x 102 (premultiplied area filter), the tone curve on the luminance (the colour kept), the
    saturation, then an unsharp mask: straight alpha RGBA bytes."""
    a = np.array(Image.open(path).convert('RGBA')).astype(np.float64) / 255.0
    pre = a.copy()
    pre[..., :3] *= a[..., 3:4]
    s = cv2.resize(pre, (102, 102), interpolation=cv2.INTER_AREA)
    alpha = s[..., 3:4]
    rgb = np.clip(np.where(alpha > 1e-4, s[..., :3] / np.maximum(alpha, 1e-4), 0), 0, 1)
    lum = rgb @ LUM
    lum2 = np.interp(lum, tone['curve_in'], tone['curve_out'])
    out = np.clip(rgb * np.where(lum > 1e-4, lum2 / np.maximum(lum, 1e-4), 0)[..., None], 0, 1)
    grey = (out @ LUM)[..., None]
    out = np.clip(grey + (out - grey) * tone['saturation'], 0, 1)
    if tone['unsharp'] > 0:
        out = np.clip(out + tone['unsharp'] * (out - cv2.GaussianBlur(out, (0, 0), 0.8)), 0, 1)
    return (np.concatenate([out, alpha], -1) * 255 + 0.5).astype(np.uint8)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--mods', default='G:/SteamLibrary/steamapps/common/Resident Evil 5/RogueMercenaries/mods')
    ap.add_argument('--blender', default='G:/Blender/blender.exe')
    ap.add_argument('--only', nargs='*', default=[])
    ap.add_argument('--keep', help='keep the 4x renders in this folder')
    args = ap.parse_args()
    weapons = json.load(open(os.path.join(ROOT, 'configs', 'weapons.json'), encoding='utf-8'))
    items = json.load(open(os.path.join(ROOT, 'configs', 'item_pictures.json')))
    tone = json.load(open(os.path.join(HERE, 'tone.json')))
    bases = {w['id']: w for w in weapons['weapons']}
    work = args.keep or tempfile.mkdtemp(prefix='gun_pictures_')
    os.makedirs(work, exist_ok=True)
    jobs, outputs = [], []
    for n in weapons.get('named', []):
        # A sheet gun's picture is its cut of its pack's own sheet (scripts/pack_sheet_pictures.py), never a render.
        if 'picture' not in n or n['mod'].get('portrait') or (args.only and n['id'] not in args.only):
            continue
        f = n['mod']['files'][0]
        arc = find_archive(args.mods, f['name'], f['size'])
        if arc is None:
            print(f"{n['id']}: {f['name']} at {f['size']} bytes is not in {args.mods}: skipped")
            continue
        base = bases[n['base']]
        folder = items['models'][f"0x{base['game_item']:04X}"]
        pose = os.path.join(HERE, 'poses', n['base'] + '.json')
        render = os.path.join(work, n['id'] + '.png')
        jobs.append('|'.join([arc.replace(os.sep, '/'), pose.replace(os.sep, '/'), render.replace(os.sep, '/'), '1', folder + '00.mod']))
        outputs.append((n, render))
    if not jobs:
        print('nothing to make')
        return
    r = subprocess.run([args.blender, '-b', '--python', os.path.join(HERE, 'blender_render.py'), '--',
                        os.path.join(HERE, 'style.json'), '408', *jobs], capture_output=True, text=True, encoding='utf-8', errors='replace')
    for line in r.stdout.splitlines():
        if line.startswith('RENDER') or 'Error' in line or 'Traceback' in line:
            print(line[:200])
    if r.returncode:
        print(r.stderr[-3000:])
        sys.exit(1)
    for n, render in outputs:
        dst = os.path.join(ROOT, 'configs', 'guns', n['picture'])
        Image.fromarray(to_item_picture(render, tone), 'RGBA').save(dst)
        print(f"{n['id']}: {os.path.relpath(dst, ROOT)}")


if __name__ == '__main__':
    main()
