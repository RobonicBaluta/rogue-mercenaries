"""Stick-figure contact sheets of RE5 motions on a model's skeleton (the mod's own reading of the formats, after the
Workbench's notes: LMT v51 tracks of 32 bytes: codec, usage, joint type, bone id, weight, size, offset, reference).
Usage: python motion_sheet.py ARC MODEL LIST BODY[:ARM][,BODY[:ARM]...] OUT.png [frames-per-motion] [ARM_MODEL ARM_LIST]
  e.g. python scripts/motion_sheet.py uEm82.arc "pawn\\em\\em82\\model\\em8200" "pawn\\em\\em82\\motion\\em82atk" 4:8,8:28
       sheet.png 6 "pawn\\em\\em8c\\model\\em8c00" "pawn\\em\\em8c\\motion\\em8c_atk"
Indices are the list's own (hex, the motion id's low byte); the arm's come from uEm8c.arc and are drawn in red over the
body. Reads the player's own game archives (G below), writes a picture; needs numpy and matplotlib. A developer's tool
(research/re5-engine-map.md "Uroboros Wesker on the player"): the arm's joints 1, 2, 5, 6, 10, 11, 12 take the body's
1, 2, 5, 237, 10, 11, 12 (ARM_LINKS), as the game links them.
"""
import math
import os
import struct
import sys
import zlib

import numpy as np
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt

G = r'G:\SteamLibrary\steamapps\common\Resident Evil 5\nativePC_MT\Image\Archive'


def entries(arc):
    data = open(os.path.join(G, arc), 'rb').read()
    n = struct.unpack_from('<H', data, 6)[0]
    for i in range(n):
        o = 8 + i * 80
        name = data[o:o + 64].split(b'\0')[0].decode('latin1')
        kind, packed, size, start = struct.unpack_from('<IIII', data, o + 64)
        yield name, kind, data[start:start + packed]


def find(arc, name, kind):
    for n, k, raw in entries(arc):
        if n == name and k == kind:
            return zlib.decompress(raw)
    raise SystemExit(f'{name} not in {arc}')


def skeleton(d):
    f = struct.unpack_from('<HHHHIIIIIIIIIIIIIII', d, 4)
    bones, off = f[1], f[12]
    ids, parents, locs = [], [], []
    for i in range(bones):
        bid, parent = d[off + i * 24], d[off + i * 24 + 1]
        loc = struct.unpack_from('<3f', d, off + i * 24 + 12)
        ids.append(bid); parents.append(parent); locs.append(np.array(loc))
    return ids, parents, locs


def quat_mat(q):
    x, y, z, w = q
    n = math.sqrt(x * x + y * y + z * z + w * w) or 1.0
    x, y, z, w = x / n, y / n, z / n, w / n
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def slerp(a, b, u):
    a = np.asarray(a, float); b = np.asarray(b, float)
    if a @ b < 0: b = -b
    d = min(1.0, float(a @ b))
    if d > 0.9995:
        r = a + u * (b - a)
        return r / np.linalg.norm(r)
    th = math.acos(d)
    return (math.sin((1 - u) * th) * a + math.sin(u * th) * b) / math.sin(th)


def track_values(codec, usage, data, frames):
    quat = usage in (0, 3)
    if codec in (2, 4):
        v = list(struct.unpack('<3f', data[:12]))
        if codec == 4:
            v.append(math.sqrt(max(0.0, 1 - sum(c * c for c in v))))
        return [v] * frames
    step = 8 if codec == 6 else 16
    keys, t = [], 0
    for o in range(0, len(data) - step + 1, step):
        if codec == 6:
            w = struct.unpack_from('<Q', data, o)[0]
            raw = [(w >> s) & 16383 for s in (42, 28, 14, 0)]
            v = [(x - 16384 if x >= 8192 else x) / 4096 for x in raw]
            dt = w >> 56
        elif codec == 9:
            x, y, z, dt = struct.unpack_from('<3fI', data, o)
            v = [x, y, z]
        else:
            return None
        keys.append((t, v))
        t += dt
        if dt == 0:
            break
    out = []
    k = 0
    for fr in range(frames):
        while k + 1 < len(keys) and keys[k + 1][0] <= fr:
            k += 1
        if k + 1 < len(keys) and keys[k + 1][0] > keys[k][0]:
            u = (fr - keys[k][0]) / (keys[k + 1][0] - keys[k][0])
            a, b = keys[k][1], keys[k + 1][1]
            out.append(list(slerp(a, b, u)) if quat else [a[i] + u * (b[i] - a[i]) for i in range(3)])
        else:
            out.append(keys[k][1])
    return out


def motion(b, index):
    ver, count = struct.unpack_from('<HH', b, 4)
    h = struct.unpack_from('<I', b, 8 + 4 * index)[0]
    if not h:
        return None
    table, tracks, frames, loop = struct.unpack_from('<IIIi', b, h)
    out = {}
    for t in range(tracks):
        d = b[table + 32 * t: table + 32 * t + 32]
        codec, usage, jt, role = d[0], d[1], d[2], d[3]
        size, p = struct.unpack_from('<II', d, 8)
        vals = track_values(codec, usage, b[p:p + size], frames)
        if vals is not None:
            out[(role, usage)] = vals
    return frames, out


# Uroboros Wesker's arm (uEm8c) takes these joints from his body each frame (its start, 0x0094FED0: a
# ConstraintJointToJoint on each, arm bone id -> body bone id; table 0x0111C3A0).
ARM_LINKS = {1: 1, 2: 2, 5: 5, 6: 237, 10: 10, 11: 11, 12: 12}


def pose(skel, tracks, fr, linked=None):
    """World positions by bone index; `linked` (bone id -> (rotation, position)) replaces those bones' world transforms.
    With `rots`, also returns the world rotation and position by bone id."""
    ids, parents, locs = skel
    n = len(ids)
    world_r = [None] * n
    world_p = [None] * n
    root_p = np.zeros(3)
    root_r = np.eye(3)
    for (role, usage), vals in tracks.items():
        if usage == 4:
            root_p = np.array(vals[fr][:3])
        if usage == 3:
            root_r = quat_mat(vals[fr])
    for i in range(n):
        bid = ids[i]
        lr = quat_mat(tracks[(bid, 0)][fr]) if (bid, 0) in tracks else np.eye(3)
        lp = np.array(tracks[(bid, 1)][fr][:3]) if (bid, 1) in tracks else locs[i]
        par = parents[i]
        if linked is not None and bid in linked:
            world_r[i], world_p[i] = linked[bid]
        elif par == 255 or par >= n or world_r[par] is None:
            world_r[i] = root_r @ lr
            world_p[i] = root_p + root_r @ lp
        else:
            world_r[i] = world_r[par] @ lr
            world_p[i] = world_p[par] + world_r[par] @ lp
    pose.last = {ids[i]: (world_r[i], world_p[i]) for i in range(n)}
    return world_p


def draw(ax, skel, tracks, fr, colour, view, linked=None):
    pts = pose(skel, tracks, fr, linked)
    ids, parents, _ = skel
    for i, p in enumerate(pts):
        par = parents[i]
        if par != 255 and par < len(pts):
            q = pts[par]
            a, b = (2, 1) if view == 'side' else (0, 1)
            ax.plot([q[a], p[a]], [q[b], p[b]], color=colour, lw=1.0)


def main():
    # pairs "BODY[:ARM]" in hex; the body list/model from ARC, the arm's from uEm8c.arc
    arc, model, lst, idx = sys.argv[1:5]
    out = sys.argv[5]
    per = int(sys.argv[6]) if len(sys.argv) > 6 else 6
    arm_model, arm_list = (sys.argv[7], sys.argv[8]) if len(sys.argv) > 8 else (None, None)
    skel = skeleton(find(arc, model, 0x58A15856))
    lmt = find(arc, lst, 0x76820D81)
    askel = skeleton(find('uEm8c.arc', arm_model, 0x58A15856)) if arm_model else None
    almt = find('uEm8c.arc', arm_list, 0x76820D81) if arm_list else None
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
                frames, tracks = m
                fr = min(frames - 1, round(c * (frames - 1) / max(1, per - 1)))
                draw(ax, skel, tracks, fr, 'tab:blue', view)
                body = pose.last
                if am is not None:
                    af, at = am
                    links = {a: body[b] for a, b in ARM_LINKS.items() if b in body}
                    draw(ax, askel, at, min(af - 1, fr), 'tab:red', view, links)
                ax.set_xlim(-320, 420); ax.set_ylim(-40, 420)
                ax.set_aspect('equal')
                ax.set_title(f'{view} {mi:#05x}' + (f'+{ai:#05x}' if ai is not None else '') + f' f{fr}/{frames}', fontsize=7)
    fig.suptitle(f'{lst} on {model}; arm {arm_list or "-"} (blue body, red arm)', fontsize=9)
    fig.tight_layout()
    fig.savefig(out, dpi=70)
    print('wrote', out)


main()
