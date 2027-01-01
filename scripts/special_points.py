#!/usr/bin/env python3
"""Marks a map's points for the big enemies (maps.json "special_points") where they can walk to the player.

  python scripts/special_points.py 313 [--chests] [--rotation] [--write]
  python scripts/special_points.py --all [--write]     every map with walkways (no boss maps)

The user, 2026-12-04: "make sure that special enemy spawners are never behind walls only majini can climb". A campaign
stage's AI waypoints (rAIWayPoint "stage\\sNNN\\soft\\sNNN_g", scripts/campaign_maps.py: points on walkable ground, about
60 units apart) carry no links, so the walkable areas are worked out here: each waypoint is joined to its K nearest (height
counting HEIGHT_WEIGHT times, at most LINK apart across) when the height between them is a step or a slope (STEP + SLOPE x
the distance); a ledge (the Caves' east side is 90 cm up over 20 cm of ground) joins nothing, so what lies beyond it is the
Majini's alone. The area holding the map's start (a Mercenaries map has none: the area most of its points stand in) is
where a big enemy can reach the player; the map's points by a waypoint of that area (within NEAR) become its
special_points (the director then spawns its specials, a boss's big adds and the dogs only there, rm::MapDef); a point by
no waypoint (a Mercenaries map's climb-in on a roof) is left out. The Mercenaries maps 0-3 share their coordinates with a
campaign area's walkways (MERC_WALKWAYS); 4-7 match none (the adapter's ground check covers them, ground_reach.h).
The user, 2026-12-14 (the Enemy issues workshop, q1 B, "Worked out from the map"): every map, after "Dogs can spawn outside
the normal map where only normal majini can climb". The nearest-neighbour joining (re5mod-1d's reading) reads 27 of 28
campaign maps well where the old fixed-distance one read 12, and keeps the Caves' 129 of 187.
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
from fold_map_edits import MAPS, near, write_doc  # noqa: E402

ARCHIVES = 'G:/SteamLibrary/steamapps/common/Resident Evil 5/nativePC_MT/Image/Archive'  # as campaign_maps.py
WAYPOINT_TYPE = 0x5F36B659

NEIGHBOURS = 8      # each waypoint is joined to this many nearest ...
HEIGHT_WEIGHT = 3.0  # ... the height between counting this many times ...
LINK = 350.0        # ... at most this far apart horizontally
STEP = 30.0         # a step a big enemy takes
SLOPE = 0.6         # and a slope (about 31 degrees)
NEAR = 250.0        # a map point this close to a waypoint stands on its walkway
MERC_WALKWAYS = {0: 114, 1: 107, 2: 202, 3: 302}  # a Mercenaries map's stage -> the campaign area sharing its coordinates
CHEST_FROM_START = 800.0
# Story containers with a walk mesh inside and doors only the story opens (its conte_open script), which a run never does: a
# Majini spawned in one stays in it, two dozen metres from the player, and the arena waits for the stuck ones' rescue (Discord
# 1582702999254474824, 0.3.9c: the Burning Yard's last three behind OM092C U010; behind OM0925 U009 at 15937 -611 -13766 in
# two testers' logs). No spawn point or chest goes in: by stage, boxes x0, y0, z0, x1, y1, z1. (The Ship Deck's containers
# with the same doors, s500, do let their Majini out: 57 spawns in the kept logs, none stuck.)
SEALED = {702: [(14940, -640, -15610, 15180, -400, -15040), (15900, -680, -13870, 16510, -440, -13615)]}
# Dead ends: places a Majini spawned in never leaves, though the walk mesh runs on (its ways out are shut in a run, or climbs it
# does not make), while a player can still come in (by a ladder the run builds): no spawn point goes in, chests may stay. By
# stage, boxes as SEALED's. Discord #bug-reports "enemy spawn ship" 1584374400759627776 (God-Wesker, 0.3.9j, 2026-12-21:
# "Majini spawn outside the map and get stuck"): in that tester's arena 1 on s500 (2026-12-20 22:43:01) a Majini placed at
# 3270 0 2707 stood at 3025 0 2775 for 142 s until the last-enemy rescue. In 476 kept sessions (104 arenas on s500, 2026-12-22)
# the Majini placed in these five got stuck 87 times in 254 spawns (34 %), at the same few spots each time; on the map's other
# 558 points 37 in 3214 (1.2 %).
#   s500: the deck 17 m up at x -14 to -8 m, z 39 to 47 m (25 in 52: they walk to its end at -856 1702 3927 and stand there);
#   the walkway 2.5 m up at x -15 to -13 m past z 46 m (16 in 44, stopped at z 4641); the floor at x 29 to 36 m, z 8 to 28 m,
#   whose only ways out are ladder climbs (30 in 71, most at 3022 0 2775 by the foot of one); a nook at x 15 m, z 36 to 38 m
#   (6 in 13, at 1434 0 3502); the deck 2.5 m up at x 0 to 3 m past z 46 m (11 in 74, stopped at z 4664).
#   6 (Ship Deck, Mercenaries): the point by the container whose door (OM0925 U176) a run never opens: its Majini climb to
#   2495 519 5178 and stand there (30 in 140; the map's other 18 points 40 in 2454, 1.6 %).
DEAD_ENDS = {
    500: [(-1450, 1600, 3850, -800, 1800, 4750), (-1500, 200, 4600, -1250, 300, 5700), (2850, -50, 800, 3650, 200, 2800),
          (1450, -50, 3550, 1600, 50, 3900), (-150, 200, 4600, 450, 300, 5750)],
    6: [(2400, 150, 4800, 2600, 300, 4960)],
}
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
    adj = collections.defaultdict(set)
    for i, (x, y, z) in enumerate(points):
        cx, cz = int(x // cell), int(z // cell)
        near = []
        for dx in (-1, 0, 1):
            for dz in (-1, 0, 1):
                for j in grid[(cx + dx, cz + dz)]:
                    if j == i:
                        continue
                    X, Y, Z = points[j]
                    h = math.hypot(X - x, Z - z)
                    if h <= LINK:
                        near.append((math.hypot(h, (Y - y) * HEIGHT_WEIGHT), j, h, abs(Y - y)))
        near.sort()
        for _, j, h, dy in near[:NEIGHBOURS]:
            if dy <= STEP + SLOPE * h:
                adj[i].add(j)
                adj[j].add(i)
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


def sealed(stage, p):
    """Whether `p` is behind a door that stays closed in a run."""
    # Mkono's room (Discord 1588503679168942213): exclude the upper passages and both ground-floor corridors.
    # Stay a metre inside OM0914 U019 (z -19512.5) and OM0918 U018 (z -16485), clear of the doorways.
    # All eight Majini spawned at -10195 0 -16193, and the rescue moved Mkono to -10385 0 -16149.
    if stage == 308:
        return p[1] > 50 or not -19400 <= p[2] <= -16600
    return any(b[0] <= p[0] <= b[3] and b[1] <= p[1] <= b[4] and b[2] <= p[2] <= b[5] for b in SEALED.get(stage, []))


def dead_end(stage, p):
    """Whether `p` is in one of the stage's dead ends (DEAD_ENDS): no spawn point there."""
    return any(b[0] <= p[0] <= b[3] and b[1] <= p[1] <= b[4] and b[2] <= p[2] <= b[5] for b in DEAD_ENDS.get(stage, []))


def nearest(points, p):
    # Height counts three times: a point on the ledge above is not the floor's.
    return min(range(len(points)), key=lambda i: (points[i][0] - p[0]) ** 2 + ((points[i][1] - p[1]) * 3) ** 2 + (points[i][2] - p[2]) ** 2)


def mark(entry, stage, verbose=True):
    """The entry's special_points from its walkways (MERC_WALKWAYS for a Mercenaries map); False when it has none."""
    source = MERC_WALKWAYS.get(stage, stage if stage >= 100 else None)
    if source is None or not os.path.exists(f'{ARCHIVES}/s{source:03d}.arc'):
        return False
    ways = waypoints(source)
    area = areas(ways)
    sizes = collections.Counter(area)
    by = [nearest(ways, p) for p in entry['points']]
    if 'start' in entry:
        home = area[nearest(ways, entry['start'])]
        where = "the start's"
    else:
        votes = collections.Counter(area[i] for i, p in zip(by, entry['points']) if math.dist(ways[i], p) <= NEAR)
        home = votes.most_common(1)[0][0]
        where = "most points'"
    # Explicit climb-only entrances win over inferred walkways (Public Assembly's fences, scripts/write_maps.py).
    small_only = entry.get('small_only_points', [])
    inside = [p for i, p in zip(by, entry['points']) if area[i] == home and math.dist(ways[i], p) <= NEAR
              and not any(near(p, q) for q in small_only)]
    off = sum(1 for i, p in zip(by, entry['points']) if math.dist(ways[i], p) > NEAR)
    if verbose:
        print(f"{entry['name']} (s{stage}, walkways of s{source}): {len(ways)} waypoints in {len(sizes)} walkable areas; {where} has {sizes[home]}")
        for a, size in sizes.most_common(6):
            ys = [ways[i][1] for i in range(len(ways)) if area[i] == a]
            print(f"  area {a}: {size} waypoints, height {min(ys):.0f} to {max(ys):.0f}{'  <- ' + where if a == home else ''}")
    print(f"  {entry['name']}: {len(inside)} of {len(entry['points'])} points where a big enemy can walk to the player"
          f"{f' ({off} by no waypoint)' if off else ''}")
    entry['special_points'] = inside
    return True


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('stage', type=int, nargs='?')
    ap.add_argument('--all', action='store_true')
    ap.add_argument('--chests', action='store_true')
    ap.add_argument('--rotation', action='store_true')
    ap.add_argument('--write', action='store_true')
    args = ap.parse_args()
    doc = json.load(open(MAPS, encoding='utf-8'))
    if args.all:
        for entry in doc['maps']:
            if 'boss' in entry or not entry.get('points'):
                continue
            if not mark(entry, entry['stage'], verbose=False):
                print(f"  {entry['name']}: no walkways (the adapter's ground check)")
        if args.write:
            write(doc)
        return
    entry = next(m for m in doc['maps'] if m.get('stage') == args.stage)
    if not mark(entry, args.stage):
        raise SystemExit(f's{args.stage:03d} has no walkways')
    ways = waypoints(MERC_WALKWAYS.get(args.stage, args.stage))
    area = areas(ways)
    home = area[nearest(ways, entry['start'])] if 'start' in entry else None
    inside = entry['special_points']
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
        write(doc)


def write(doc):
    if True:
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
