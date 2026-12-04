#!/usr/bin/env python3
"""Marks a map's points for the big enemies (maps.json "special_points") where they can walk to the player.

  python scripts/special_points.py 313 [--chests] [--rotation] [--write]

The user, 2026-12-04: "make sure that special enemy spawners are never behind walls only majini can climb". A campaign
stage's AI waypoints (rAIWayPoint "stage\\sNNN\\soft\\sNNN_g", scripts/campaign_maps.py: points on walkable ground, about
60 units apart) carry no links, so the walkable areas are worked out here: two waypoints are joined when they are within
LINK horizontally and the height between them is a step or a slope (STEP + SLOPE x the distance); a ledge (the Caves'
east side is 90 cm up over 20 cm of ground) joins nothing, so what lies beyond it is the Majini's alone. The area holding
the map's start is where a big enemy can reach the player; the map's points nearest a waypoint of that area become its
special_points (the director then spawns its specials, a boss's big adds and the dogs only there, rm::MapDef).
--chests moves the map's chests standing outside that area onto points in it (spread out, away from the start);
--rotation puts the map in the rotation; --write writes configs/maps.json (else it only reports).
"""
import argparse
import collections
import json
import math
import os
import re
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fold_map_edits import MAPS, write_doc  # noqa: E402

ARCHIVES = 'G:/SteamLibrary/steamapps/common/Resident Evil 5/nativePC_MT/Image/Archive'  # as campaign_maps.py
WAYPOINT_TYPE = 0x5F36B659

LINK = 160.0   # waypoints this far apart horizontally can be joined (a cave tunnel's are up to 158 apart)
STEP = 30.0    # a step a big enemy takes
SLOPE = 0.6    # and a slope (about 31 degrees)
CHEST_FROM_START = 800.0
CHEST_APART = 1500.0


def waypoints(stage):
    """The stage's AI waypoints (campaign_maps.py's reader; that script parses its arguments when imported)."""
    data = open(f'{ARCHIVES}/s{stage:03d}.arc', 'rb').read()
    count = struct.unpack('<H', data[6:8])[0]
    offset = 8
    for _ in range(count):
        kind, packed, _size, start = struct.unpack('<IIII', data[offset + 64:offset + 80])
        offset += 80
        if kind != WAYPOINT_TYPE:
            continue
        body = zlib.decompress(data[start:start + packed])
        assert body[:4] == b'WAY\0'
        n = struct.unpack('<I', body[8:12])[0]
        # 16-byte header, then 28-byte points: x, y, z, flags, two zeros, index (then a spatial grid, no links).
        return [list(struct.unpack('<3f', body[16 + i * 28:28 + i * 28])) for i in range(n)]
    raise SystemExit(f's{stage:03d}.arc has no AI waypoints')


def areas(points):
    n = len(points)
    cell = LINK
    grid = collections.defaultdict(list)
    for i, (x, _, z) in enumerate(points):
        grid[(int(x // cell), int(z // cell))].append(i)
    adj = collections.defaultdict(list)
    for i, (x, y, z) in enumerate(points):
        cx, cz = int(x // cell), int(z // cell)
        for dx in (-1, 0, 1):
            for dz in (-1, 0, 1):
                for j in grid[(cx + dx, cz + dz)]:
                    if j <= i:
                        continue
                    X, Y, Z = points[j]
                    h = math.hypot(X - x, Z - z)
                    if h <= LINK and abs(Y - y) <= STEP + SLOPE * h:
                        adj[i].append(j)
                        adj[j].append(i)
    area = [-1] * n
    count = 0
    for i in range(n):
        if area[i] >= 0:
            continue
        stack = [i]
        area[i] = count
        while stack:
            k = stack.pop()
            for j in adj[k]:
                if area[j] < 0:
                    area[j] = count
                    stack.append(j)
        count += 1
    return area


def nearest(points, p):
    # Height counts three times: a point on the ledge above is not the floor's.
    return min(range(len(points)), key=lambda i: (points[i][0] - p[0]) ** 2 + ((points[i][1] - p[1]) * 3) ** 2 + (points[i][2] - p[2]) ** 2)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('stage', type=int)
    ap.add_argument('--chests', action='store_true')
    ap.add_argument('--rotation', action='store_true')
    ap.add_argument('--write', action='store_true')
    args = ap.parse_args()
    doc = json.load(open(MAPS, encoding='utf-8'))
    entry = next(m for m in doc['maps'] if m.get('stage') == args.stage)
    ways = waypoints(args.stage)
    area = areas(ways)
    home = area[nearest(ways, entry['start'])]
    sizes = collections.Counter(area)
    print(f"{entry['name']} (s{args.stage}): {len(ways)} waypoints in {len(sizes)} walkable areas; the start's has {sizes[home]}")
    for a, size in sizes.most_common(6):
        ys = [ways[i][1] for i in range(len(ways)) if area[i] == a]
        print(f"  area {a}: {size} waypoints, height {min(ys):.0f} to {max(ys):.0f}{'  <- the start' if a == home else ''}")
    inside = [p for p in entry['points'] if area[nearest(ways, p)] == home]
    print(f"points: {len(inside)} of {len(entry['points'])} where a big enemy can walk to the player")
    entry['special_points'] = inside
    if args.chests:
        kept = [c for c in entry['chests'] if area[nearest(ways, c)] == home]
        moved = len(entry['chests']) - len(kept)
        pool = [p for p in inside if math.dist(p, entry['start']) >= CHEST_FROM_START]
        while len(kept) < len(entry['chests']) and pool:
            # The point farthest from every chest so far (spread out like campaign_maps.py's chests).
            best = max(pool, key=lambda p: min([math.dist(p, c) for c in kept] or [math.inf]))
            kept.append(best)
            pool.remove(best)
        near = min((math.dist(a, b) for i, a in enumerate(kept) for b in kept[i + 1:]), default=0.0)
        print(f"  the closest two chests now {near:.0f} apart (aim: {CHEST_APART:.0f})")
        print(f"chests: {moved} of {len(entry['chests'])} stood outside the start's area, moved onto its points")
        entry['chests'] = kept
    if args.rotation:
        entry.pop('rotation', None)
        print('rotation: in')
    if args.write:
        text = write_doc(doc)
        # A boss's tuning written on one line by hand stays so (write_doc spreads objects it does not know).
        original = open(MAPS, encoding='utf-8').read()
        for line in re.findall(r'"tuning": [{][^{}\n]*[}]', original):
            obj = json.loads('{' + line + '}')['tuning']

            def keep(m, obj=obj, line=line):
                try:
                    return line if json.loads('{' + m.group(0) + '}')['tuning'] == obj else m.group(0)
                except ValueError:
                    return m.group(0)
            text = re.sub(r'"tuning": [{][^{}]*[}]', keep, text)
        open(MAPS, 'w', encoding='utf-8', newline='\n').write(text)
        print(f'wrote {MAPS}')


if __name__ == '__main__':
    main()
