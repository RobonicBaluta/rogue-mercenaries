"""Stick-figure contact sheets of RE5 motions on a model's skeleton (the mod's own reading of the formats, after the
Workbench's notes: LMT v51 tracks of 32 bytes: codec, usage, joint type, bone id, weight, size, offset, reference).
Usage: python motion_sheet.py ARC MODEL LIST BODY[:ARM][,BODY[:ARM]...] OUT.png [frames-per-motion] [ARM_MODEL ARM_LIST]
  e.g. python scripts/motion_sheet.py uEm82.arc "pawn\\em\\em82\\model\\em8200" "pawn\\em\\em82\\motion\\em82atk" 4:8,8:28
       sheet.png 6 "pawn\\em\\em8c\\model\\em8c00" "pawn\\em\\em8c\\motion\\em8c_atk"
Indices are the list's own (hex, the motion id's low byte); the arm's come from uEm8c.arc and are drawn in red over the
body. Reads the player's own game archives (G below), writes a picture; needs numpy and matplotlib. A developer's tool
(research/re5-engine-map.md "Uroboros Wesker on the player"): the arm's joints 1, 2, 5, 6, 10, 11, 12 take the body's
1, 2, 5, 237, 10, 11, 12 (ARM_LINKS), as the game links them. The pose is workshop_pictures/lmt_read.py's (the model's
bone map, the legs' IK); scripts/move_clip.py renders the same pose on the real model as a looping clip.
"""
import os
import sys

import numpy as np
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'workshop_pictures'))
import lmt_read as L  # noqa: E402  (the reader scripts/move_clip.py poses the real model with: bone map, leg IK)

G = r'G:\SteamLibrary\steamapps\common\Resident Evil 5\nativePC_MT\Image\Archive'


def find(arc, name, kind):
    try:
        return L.Archive(os.path.join(G, arc)).get(name, kind)
    except KeyError:
        raise SystemExit(f'{name} not in {arc}') from None


def motion(lmt, index):
    try:
        return L.Motion(lmt, index)
    except (LookupError, IndexError):
        return None


# Uroboros Wesker's arm (uEm8c) takes these joints from his body each frame (its start, 0x0094FED0: a
# ConstraintJointToJoint on each, arm bone id -> body bone id; table 0x0111C3A0).
ARM_LINKS = {1: 1, 2: 2, 5: 5, 6: 237, 10: 10, 11: 11, 12: 12}


def draw(ax, skel, worlds, colour, view):
    pts = [np.array([w[0][3], w[1][3], w[2][3]]) for w in worlds]
    for i, p in enumerate(pts):
        par = skel.parents[i]
        if par < len(pts):
            q = pts[par]
            a, b = (2, 1) if view == 'side' else (0, 1)
            ax.plot([q[a], p[a]], [q[b], p[b]], color=colour, lw=1.0)


def main():
    # pairs "BODY[:ARM]" in hex; the body list/model from ARC, the arm's from uEm8c.arc
    arc, model, lst, idx = sys.argv[1:5]
    out = sys.argv[5]
    per = int(sys.argv[6]) if len(sys.argv) > 6 else 6
    arm_model, arm_list = (sys.argv[7], sys.argv[8]) if len(sys.argv) > 8 else (None, None)
    skel = L.Skeleton(find(arc, model, L.KIND_MODEL))
    lmt = find(arc, lst, L.KIND_MOTION_LIST)
    askel = L.Skeleton(find('uEm8c.arc', arm_model, L.KIND_MODEL)) if arm_model else None
    almt = find('uEm8c.arc', arm_list, L.KIND_MOTION_LIST) if arm_list else None
    pairs = []
    for x in idx.split(','):
        b, _, a = x.partition(':')
        pairs.append((int(b, 16), int(a, 16) if a else None))
    rows = len(pairs) * 2
    fig, axes = plt.subplots(rows, per, figsize=(per * 2.6, rows * 2.6), squeeze=False)
    for r, (mi, ai) in enumerate(pairs):
        m = motion(lmt, mi)
        am = motion(almt, ai) if ai is not None else None
        for v, view in enumerate(('side', 'front')):
            for c in range(per):
                ax = axes[r * 2 + v][c]
                ax.set_xticks([]); ax.set_yticks([])
                if m is None:
                    continue
                fr = min(m.frames - 1, round(c * (m.frames - 1) / max(1, per - 1)))
                body = L.world_pose(skel, m, fr)
                draw(ax, skel, body, 'tab:blue', view)
                if am is not None:
                    links = {askel.index_of[a]: body[skel.index_of[b]] for a, b in ARM_LINKS.items()
                             if a in askel.index_of and b in skel.index_of}
                    draw(ax, askel, L.world_pose(askel, am, min(am.frames - 1, fr), overrides=links), 'tab:red', view)
                ax.set_xlim(-320, 420); ax.set_ylim(-40, 420)
                ax.set_aspect('equal')
                ax.set_title(f'{view} {mi:#05x}' + (f'+{ai:#05x}' if ai is not None else '') + f' f{fr}/{m.frames}', fontsize=7)
    fig.suptitle(f'{lst} on {model}; arm {arm_list or "-"} (blue body, red arm)', fontsize=9)
    fig.tight_layout()
    fig.savefig(out, dpi=70)
    print('wrote', out)


main()
