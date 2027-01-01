#!/usr/bin/env python3
"""Checks every campaign map's chest spots against the stage's own collision and moves the ones a player cannot reach.

  python scripts/chest_spots.py [STAGE ...]          report (every campaign map in configs/maps.json, or these)
  python scripts/chest_spots.py [STAGE ...] --write  rewrite their "chests" in configs/maps.json

Discord #bug-reports "Unreachable Chests" (1583783330220871730, MrPatriot, 2026-12-19): a chest floating near the Engine
Room's big door, and one on Popokarimu's ground (the Mining Area) nobody could get to. A campaign map's chests stand on its
AI waypoints (scripts/campaign_maps.py), and the Majini's waypoints go where a player cannot: on ledges and roofs they climb
to, on a box over the floor, in the air between two floors, behind a door the story keeps shut. special_points.py --chests
judged by the waypoints alone, which join a ledge up to 2.4 m high and know no floor, and it leaves boss maps out.

Here the judge is the stage's walk mesh (the *scr SBC1 parts of sNNN.arc, what characters stand on) and the mesh one sees
(*eff, what is seen and shot), as the game itself has them:
  - a chest spot needs a floor to walk on under it (StandGlass's rule, adapters/re5/src/glass_stand.h: cast down from 60 cm
    over the spot to 120 cm under it, then up to 2 m over it) and nothing solid within 1.7 m over that floor;
  - the floor must be reached from the map's start (and player 2's): a flood over 25 cm cells of the walk mesh's floors, a
    step at most 45 cm from a cell to the next, both ways up a ladder the arena builds (maps.json "layouts"), and down (one
    way) off an edge to the floor below within 6 m (the game's jump down), and lead back to the floor holding most of the
    map's points or to a start (no chest at the bottom of a drop with no way up). A map without a start floods from that floor;
  - a map with an "area" (one yard of a stage several maps share) keeps its chests inside it, as the loader demands (a new
    one 1.5 m in), and is flooded inside it alone (the yard has no walls, but a player who leaves it is put back:
    rm/yard_watch.h).
A spot that fails is replaced by an AI waypoint that passes, 8 to 40 m from the start and 5 to 15 m from the map's nearest
point (in the arena, and off the points the hourglasses take), else by a map point that passes; the one farthest from every
chest kept each time (as special_points.py --chests and campaign_maps.py spread them). Every chest kept stands on its
floor (the higher of the two meshes' at the spot), as the Mercenaries maps' own statues do (0 to 6 cm over theirs; the
waypoints run up to 35 cm over or 15 cm under the floor one sees). The Mercenaries maps (stages 0..7: the game's own
statues) are left alone. Needs numpy and scipy, and the game's archives (ARCHIVES).
"""
import argparse
import json
import math
import os
import struct
import sys
import zlib

import numpy as np
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import breadth_first_order, connected_components

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fold_map_edits import MAPS  # noqa: E402
from special_points import ARCHIVES, sealed, waypoints, write  # noqa: E402
from xfs_setinfo import parse_bytes  # noqa: E402

COLLISION_TYPE = 0x51FC779F   # SBC1
LAYOUT_TYPE = 0x15302EF4
LADDER_CLASSES = ('uOmf200', 'uOmf201')
MASK_ALL = 0x3FFFFF00         # the stage mesh's groups a floor cast takes (prompt check: research/re5-engine-map.md)
WATER = 0xC0000               # a water surface: nothing stands on it

CELL = 25.0                   # the flood's cells across ...
HEIGHT_BIN = 15.0             # ... and in height
STEP_BINS = 3                 # a step: 45 cm from one cell to the next (stairs rise less)
DROP_BINS = 40                # a drop: 6 m at most, one way
DROP_REACH = 2                # off an edge to a floor within 50 cm across
REGION = 12000.0              # the floors flooded: within this of the start
FLOOR_UP, FLOOR_DOWN, BURIED, ROOM = 60.0, 120.0, 200.0, 170.0   # glass_stand.h kGlassFloorUp/Down, kGlassBuried, kGlassRoom
CHEST_NEAREST, CHEST_FARTHEST = 800.0, 4000.0   # from the start (special_points.py CHEST_FROM_START, campaign_maps.py CHEST_REGION)
MERGE = 150.0                 # waypoints this close count once (campaign_maps.py MERGE_DISTANCE)
FROM_POINTS, NEAR_POINTS = 500.0, 1500.0   # a new chest's waypoint from the map's nearest point (Director kFromChest)
AREA_EDGE = 150.0             # a new chest this far inside its map's area at least (the map makers' own: 1.3 m and more)
# Cells whose collision the mod changes in a run, so the stage's own is not what a player meets there: The Sewers' four
# presses are not built and the adapter takes their 1.1 m tops away (sewers_scene.h kSewersPressBases, SewersEmptyCell: the
# floor 290 round each base is open), so nothing stands over a spot in them. By stage: (x, z, half extent).
OPEN_CELLS = {705: [(1235.6, -2002.4, 290.0), (-1502.5, -1401.6, 290.0), (-998.2, 447.0, 290.0), (1199.4, 1544.5, 290.0)]}


# Doors the story keeps shut and a run never opens, that the walk mesh runs on through: by stage, (x, z, radius) of the
# doorway the flood does not pass. Monarch Room: OM0928 with OM0929 over it, at 1230 0 -171, on the hall's east side; the
# passage round the hall is only reached through it. Six of the arena's eight chest spots and 85 of its 235 points lay there
# (the user, 2026-12-21, on Jill online: "the door behind should be open so you can take supplies or the supplies should
# not leave the main arena, they can't be grabbed as they are"; the host's supply crates at 1345 400 -1287 and 267 400 -2590).
SHUT_DOORS = {309: [(1230.0, -171.0, 110.0)]}


def resources(stage, kind):
    data = open(f'{ARCHIVES}/s{stage:03d}.arc', 'rb').read()
    offset = 8
    for _ in range(struct.unpack('<H', data[6:8])[0]):
        name = data[offset:offset + 64].split(b'\0')[0].decode('latin1')
        k, packed, _size, start = struct.unpack('<IIII', data[offset + 64:offset + 80])
        offset += 80
        if k == kind:
            yield name.replace('/', '\\'), zlib.decompress(data[start:start + packed])


def collision(stage):
    """{'scr': (triangles, attributes), 'eff': ...}: the stage's two collision meshes (SBC1 parts named *scr and *eff)."""
    parts = {'scr': [], 'eff': []}
    for name, b in resources(stage, COLLISION_TYPE):
        kind = name.lower()[-3:]
        if b[:4] != b'SBC1' or kind not in parts:
            continue
        objects = struct.unpack_from('<H', b, 6)[0]
        boxes, faces, verts = struct.unpack_from('<III', b, 12)
        at_objects = 48 + boxes * 80
        at_faces = at_objects + objects * 96
        at_verts = at_faces + faces * 28
        V = np.frombuffer(b, dtype='<f4', count=verts * 4, offset=at_verts).reshape(-1, 4)[:, :3].astype(float)
        F = np.frombuffer(b, dtype='<u2', count=faces * 14, offset=at_faces).reshape(-1, 14)[:, :3].astype(int)
        firsts = sorted((struct.unpack_from('<I', b, at_objects + i * 96 + 4)[0], struct.unpack_from('<I', b, at_objects + i * 96 + 12)[0])
                        for i in range(objects))
        base = np.zeros(faces, int)
        for first_face, first_vert in firsts:
            base[first_face:] = first_vert
        attributes = np.frombuffer(b, dtype='<u4', count=faces * 7, offset=at_faces).reshape(-1, 7)
        parts[kind].append((V[F + base[:, None]], attributes))
    return {k: Mesh(v) for k, v in parts.items()}


class Mesh:
    """A collision mesh answering vertical casts (the first face met going down, water passed through)."""

    def __init__(self, parts):
        T = np.concatenate([t for t, _ in parts]) if parts else np.zeros((0, 3, 3))
        A = np.concatenate([a for _, a in parts]) if parts else np.zeros((0, 7), np.uint32)
        self.tris = T
        self.a = T[:, 0]
        self.e1 = T[:, 1] - T[:, 0]
        self.e2 = T[:, 2] - T[:, 0]
        self.n = np.cross(self.e1, self.e2)
        self.group = A[:, 2].astype(np.int64)
        self.water = (A[:, 3].astype(np.int64) & WATER) != 0
        self.lo = T.min(1)
        self.hi = T.max(1)

    def down(self, x, z, top, bottom):
        """(height, water) of the first front face a cast from `top` down to `bottom` at (x, z) meets, or None."""
        i = np.where(((self.group & MASK_ALL) != 0) & (self.lo[:, 0] <= x + 1) & (self.hi[:, 0] >= x - 1) &
                     (self.lo[:, 2] <= z + 1) & (self.hi[:, 2] >= z - 1) & (self.hi[:, 1] >= bottom - 1) & (self.lo[:, 1] <= top + 1))[0]
        i = i[self.n[i, 1] > 1e-9]   # front faces only (facing up, so a downward cast meets them)
        if not len(i):
            return None
        best = None
        for k in i:
            a, e1, e2 = self.a[k], self.e1[k], self.e2[k]
            d = e1[0] * e2[2] - e1[2] * e2[0]
            if abs(d) < 1e-9:
                continue
            px, pz = x - a[0], z - a[2]
            u = (px * e2[2] - pz * e2[0]) / d
            v = (e1[0] * pz - e1[2] * px) / d
            if u < -1e-5 or v < -1e-5 or u + v > 1 + 1e-5:
                continue
            y = a[1] + u * e1[1] + v * e2[1]
            if bottom <= y <= top and (best is None or y > best[0]):
                best = (y, bool(self.water[k]))
        return best

    def floor(self, x, z, top, bottom):
        """What a cast from `top` down to `bottom` stands on, water left out (glass_stand.h StandFloor)."""
        for _ in range(4):
            if top - bottom <= 1.0:
                return None
            hit = self.down(x, z, top, bottom)
            if hit is None:
                return None
            if not hit[1]:
                return hit[0]
            top = hit[0] - 1.0
        return None


def stand(meshes, p, stage=None):
    """glass_stand.h StandGlass for a chest: (floor, walked floor, None) where it can stand, (None, None, why) where it cannot."""
    x, y, z = p
    top = y + FLOOR_UP
    walked = meshes['scr'].floor(x, z, top, y - FLOOR_DOWN)
    seen = meshes['eff'].floor(x, z, top, y - FLOOR_DOWN)
    if walked is None and seen is None:
        low, top = top, y + BURIED
        walked = meshes['scr'].floor(x, z, top, low)
        seen = meshes['eff'].floor(x, z, top, low)
    if walked is None:
        return None, None, 'no floor to walk on'
    floor = max(walked, seen if seen is not None else walked)
    over = [o for o in (meshes['scr'].floor(x, z, floor + ROOM, top), meshes['eff'].floor(x, z, floor + ROOM, top)) if o is not None]
    if any(abs(x - cx) <= half and abs(z - cz) <= half for cx, cz, half in OPEN_CELLS.get(stage, [])):
        over = []
    if over:
        return None, None, f'something {max(over) - floor:.0f} over its floor'
    return floor, walked, None


def ladders(stage, names):
    out = []
    for name, body in resources(stage, LAYOUT_TYPE):
        if name.split('\\')[-1] not in names:
            continue
        for info in parse_bytes(body):
            if isinstance(info, dict) and info.get('mUnitClass') in LADDER_CLASSES:
                at = info['mpInfo']
                out.append((at['mPosition'][:3], at['mHeight']))
    return out


class Reach:
    """The walk mesh's floors in 25 cm cells and which of them a player gets to from given floors."""

    def __init__(self, mesh, centre, ladder_list, area=None, shut=()):
        T = mesh.tris
        up = mesh.n[:, 1] / np.maximum(np.linalg.norm(mesh.n, axis=1), 1e-9)
        T = T[(up >= 0.5) & (np.linalg.norm(mesh.n, axis=1) > 1e-6)]
        P = self.sample(T, centre)
        if area:  # a yard has no walls, but a player who leaves it is put back (yard_watch.h): no way round through the rest
            P = P[(P[:, 0] >= area[0]) & (P[:, 0] <= area[3]) & (P[:, 2] >= area[2]) & (P[:, 2] <= area[5])]
        for x, z, radius in shut:
            P = P[np.hypot(P[:, 0] - x, P[:, 2] - z) > radius]
        ix = np.floor(P[:, 0] / CELL).astype(np.int64)
        iz = np.floor(P[:, 2] / CELL).astype(np.int64)
        ih = np.round(P[:, 1] / HEIGHT_BIN).astype(np.int64)
        self.off = np.array([ix.min() - 4, iz.min() - 4, ih.min() - DROP_BINS - 4])
        self.dim = np.array([ix.max() - ix.min() + 9, iz.max() - iz.min() + 9, ih.max() - ih.min() + 2 * DROP_BINS + 9])
        keys = np.unique(self.key(ix, iz, ih))
        self.keys = keys
        n = len(keys)
        X, Z, H = self.cell(keys)
        rows, cols = [], []
        for dx in (-1, 0, 1):
            for dz in (-1, 0, 1):
                for dh in range(-STEP_BINS, STEP_BINS + 1):
                    if dx == 0 and dz == 0 and dh <= 0:
                        continue
                    q = self.key(X + dx, Z + dz, H + dh)
                    at = np.minimum(np.searchsorted(keys, q), n - 1)
                    hit = keys[at] == q
                    rows.append(np.where(hit)[0])
                    cols.append(at[hit])
        self.ladders = 0
        for (lx, ly, lz), height in ladder_list:
            foot, top = self.near(lx, ly, lz), self.near(lx, ly + height, lz)
            if len(foot) and len(top):
                both = np.concatenate([foot, top])
                rows.append(np.full(len(both) - 1, both[0]))
                cols.append(both[1:])
                self.ladders += 1
        r, c = np.concatenate(rows), np.concatenate(cols)
        _, self.label = connected_components(coo_matrix((np.ones(len(r), np.int8), (r, c)), shape=(n, n)), directed=False)
        # Drops, one way: off a floor to the first floor under it in a column within DROP_REACH cells, at most DROP_BINS down.
        a, b = [], []
        for dx in range(-DROP_REACH, DROP_REACH + 1):
            for dz in range(-DROP_REACH, DROP_REACH + 1):
                if dx == 0 and dz == 0:
                    continue
                lo = np.searchsorted(keys, self.key(X + dx, Z + dz, H - DROP_BINS))
                hi = np.searchsorted(keys, self.key(X + dx, Z + dz, H - STEP_BINS))
                ok = hi > lo
                a.append(self.label[np.where(ok)[0]])
                b.append(self.label[hi[ok] - 1])
        a, b = np.concatenate(a), np.concatenate(b)
        apart = a != b
        count = int(self.label.max()) + 1
        self.drops = coo_matrix((np.ones(int(apart.sum()), np.int8), (a[apart], b[apart])), shape=(count, count)).tocsr()

    @staticmethod
    def sample(T, centre):
        """Floor points every half cell inside each triangle and along its edges, within REGION of `centre`."""
        cx, cz = centre[0], centre[2]
        step = CELL / 2
        pts = []
        for a, b, c in T:
            x0, x1 = max(min(a[0], b[0], c[0]), cx - REGION), min(max(a[0], b[0], c[0]), cx + REGION)
            z0, z1 = max(min(a[2], b[2], c[2]), cz - REGION), min(max(a[2], b[2], c[2]), cz + REGION)
            if x0 > x1 or z0 > z1:
                continue
            d = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2])
            if abs(d) < 1e-6:
                continue
            X, Z = np.meshgrid(np.arange(math.floor(x0 / step) * step, x1 + step, step),
                               np.arange(math.floor(z0 / step) * step, z1 + step, step), indexing='ij')
            X, Z = X.ravel(), Z.ravel()
            l1 = ((b[2] - c[2]) * (X - c[0]) + (c[0] - b[0]) * (Z - c[2])) / d
            l2 = ((c[2] - a[2]) * (X - c[0]) + (a[0] - c[0]) * (Z - c[2])) / d
            inside = (l1 >= -1e-6) & (l2 >= -1e-6) & (1 - l1 - l2 >= -1e-6)
            if inside.any():
                pts.append(np.stack([X[inside], l1[inside] * a[1] + l2[inside] * b[1] + (1 - l1[inside] - l2[inside]) * c[1], Z[inside]], 1))
            for p, q in ((a, b), (b, c), (c, a)):
                t = np.linspace(0.0, 1.0, max(1, int(math.hypot(q[0] - p[0], q[2] - p[2]) / step)) + 1)[:, None]
                pts.append(p + t * (q - p))
        P = np.concatenate(pts)
        return P[(np.abs(P[:, 0] - cx) <= REGION) & (np.abs(P[:, 2] - cz) <= REGION)]

    def key(self, x, z, h):
        return ((x - self.off[0]) * self.dim[1] + (z - self.off[1])) * self.dim[2] + (h - self.off[2])

    def cell(self, k):
        h = k % self.dim[2]
        k = k // self.dim[2]
        return k // self.dim[1] + self.off[0], k % self.dim[1] + self.off[1], h + self.off[2]

    def near(self, x, y, z, across=150.0, height=60.0):
        X, Z, H = self.cell(self.keys)
        return np.where((np.hypot((X + 0.5) * CELL - x, (Z + 0.5) * CELL - z) <= across) & (np.abs(H * HEIGHT_BIN - y) <= height))[0]

    def floor_at(self, x, y, z, up=FLOOR_UP, down=FLOOR_DOWN):
        """The label of the floor cell at (x, z) (or a neighbour) nearest in height to y within up/down, or None."""
        ix, iz = int(math.floor(x / CELL)), int(math.floor(z / CELL))
        best = None
        for dx in (0, -1, 1):
            for dz in (0, -1, 1):
                for hb in range(int(math.floor((y - down) / HEIGHT_BIN)), int(math.ceil((y + up) / HEIGHT_BIN)) + 1):
                    q = self.key(ix + dx, iz + dz, hb)
                    at = int(np.searchsorted(self.keys, q))
                    if at < len(self.keys) and self.keys[at] == q:
                        rank = abs(hb * HEIGHT_BIN - y) + 30.0 * (abs(dx) + abs(dz))
                        if best is None or rank < best[0]:
                            best = (rank, int(self.label[at]))
        return None if best is None else best[1]

    def reached(self, roots):
        got = set()
        for r in roots:
            got.update(int(v) for v in breadth_first_order(self.drops, r, directed=True, return_predecessors=False))
        return got

    def back_to(self, home):
        """The floors from which `home` is reached (drops taken backwards)."""
        return {int(v) for v in breadth_first_order(self.drops.T.tocsr(), home, directed=True, return_predecessors=False)}


def spread(kept, pool, count):
    """Adds the pool's spots farthest from every chest so far until there are `count`."""
    kept, pool = list(kept), list(pool)
    while len(kept) < count and pool:
        best = max(pool, key=lambda p: min([math.dist(p, c) for c in kept] or [math.inf]))
        kept.append(best)
        pool.remove(best)
    return kept


def check(entry):
    """(chests, lines): the entry's chests with each bad one replaced, and the report."""
    stage = entry['stage']
    source = entry.get('loads') or stage
    meshes = collision(source)
    start = entry.get('start')
    centre = start or entry['points'][0]
    area = entry.get('area')  # the yard of a stage shared by several maps (MapDef::Area::Holds): the player stays in it
    reach = Reach(meshes['scr'], centre, ladders(source, set(entry.get('layouts', []))), area, SHUT_DOORS.get(source, ()))
    roots = {r for r in (reach.floor_at(*entry[k], up=200.0, down=300.0) for k in ('start', 'start2') if entry.get(k)) if r is not None}
    lines = []
    if not roots:
        votes = {}
        for p in entry['points']:
            r = reach.floor_at(*p)
            if r is not None:
                votes[r] = votes.get(r, 0) + 1
        roots = {max(votes, key=votes.get)} if votes else set()
        lines.append('  no floor at the start: flooded from the floor holding most points')
    reached = reach.reached(roots)
    if source in SHUT_DOORS:  # the map's points behind the shut door: nothing that spawns there is met, nothing there is taken
        whole = Reach(meshes['scr'], centre, ladders(source, set(entry.get('layouts', []))), area)
        beyond = whole.reached({r for r in (whole.floor_at(*entry[k], up=200.0, down=300.0) for k in ('start', 'start2') if entry.get(k))
                                if r is not None})
        kept_points = [p for p in entry['points'] if reach.floor_at(*p) in reached or whole.floor_at(*p) not in beyond]
        if len(kept_points) != len(entry['points']):
            lines.append(f"  {len(entry['points']) - len(kept_points)} of its {len(entry['points'])} points are behind its shut door: dropped")
            entry['points'] = kept_points
    # The floor the fight is on: the reached one holding most of the map's points (else the start's). A chest must lead back
    # to it or to a player's start: one only a drop reaches, with no way back up, would leave the player out of the arena.
    votes = {}
    for p in entry['points']:
        r = reach.floor_at(*p)
        if r is not None and r in reached:
            votes[r] = votes.get(r, 0) + 1
    home = max(votes, key=votes.get) if votes else min(roots)
    back = set().union(*(reach.back_to(r) for r in roots | {home}))  # or to a player's start

    def judge(p):
        if sealed(stage, p):
            return None, 'behind a shut door'
        if area and not (area[0] <= p[0] <= area[3] and area[2] <= p[2] <= area[5]):
            return None, "outside the map's area (the next map's yard on the same stage)"
        floor, walked, why = stand(meshes, p, stage)
        if floor is None:
            return None, why
        label = reach.floor_at(p[0], walked, p[2], up=30.0, down=30.0)
        if label is None or label not in reached:
            return None, 'not reached from the start (a ledge, a roof, a box or behind a shut door)'
        if label not in back:
            return None, "a drop away, with no way back to the arena's floor"
        return [round(float(p[0]), 1), round(float(floor), 1), round(float(p[2]), 1)], None

    kept, moved = [], []
    for p in entry['chests']:
        spot, why = judge(p)
        if spot is None:
            moved.append((p, why))
        else:
            kept.append(spot)
            if abs(spot[1] - p[1]) >= 0.05:
                lines.append(f'  {p}: stands on its floor {spot[1] - p[1]:+.1f}')
    count = len(entry['chests'])
    if moved:
        def good(spots):
            out = []
            for p in spots:
                if any(math.dist(p, c) < MERGE for c in kept):
                    continue
                if area and min(p[0] - area[0], area[3] - p[0], p[2] - area[2], area[5] - p[2]) < AREA_EDGE:
                    continue  # walking round it would start the yard's count (LEAVING THE YARD)
                if start and not CHEST_NEAREST <= math.hypot(p[0] - start[0], p[2] - start[2]) <= CHEST_FARTHEST:
                    continue
                spot, _ = judge(p)
                if spot is not None:
                    out.append(spot)
            return out
        # The stage's waypoints (as campaign_maps.py's chests) between FROM_POINTS and NEAR_POINTS of the map's points first: in
        # the arena the points cover, and leaving them to the hourglasses (Director::PickHourglasses takes no point within 5 m
        # of a chest spot; one on a point took two of the Drilling Facilities' three). Then the points themselves.
        ways = []
        for x, y, z in waypoints(source):
            if not any(math.hypot(x - q[0], z - q[2]) < MERGE and abs(y - q[1]) < 200 for q in ways):
                ways.append([x, y, z])
        apart = [w for w in ways if FROM_POINTS <= min((math.dist(w, q) for q in entry['points']), default=0.0) <= NEAR_POINTS]
        chests = spread(kept, good(apart), count)
        if len(chests) < count:
            chests = spread(chests, good(entry['points']), count)
    else:
        chests = kept
    for p, why in moved:
        lines.append(f'  {p}: {why}')
    new = chests[len(kept):]
    for p in new:
        lines.append(f'  -> {p}' + (f', {math.hypot(p[0] - start[0], p[2] - start[2]) / 100:.0f} m from the start' if start else ''))
    head = (f"{entry['name']} (s{stage}): {len(entry['chests'])} chests, {len(moved)} moved" +
            (f' ({len(new)} new spots)' if moved else '') + f', {reach.ladders} ladders joined')
    return chests, [head] + lines


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('stages', type=int, nargs='*')
    ap.add_argument('--write', action='store_true')
    args = ap.parse_args()
    doc = json.load(open(MAPS, encoding='utf-8'))
    total = 0
    for entry in doc['maps']:
        stage = entry['stage']
        if stage < 100 or not entry.get('chests') or (args.stages and stage not in args.stages):
            continue
        chests, lines = check(entry)
        total += sum(1 for p in entry['chests'] if not any(abs(p[0] - c[0]) < 0.05 and abs(p[2] - c[2]) < 0.05 for c in chests))
        print('\n'.join(lines))
        entry['chests'] = chests
    print(f'{total} chest spots moved')
    if args.write:
        write(doc)


if __name__ == '__main__':
    main()
