#!/usr/bin/env python3
"""Adds one fight's yard of a long campaign area to configs/maps.json as a map of its own.

  python scripts/yard_maps.py [KEY ...] [--write]     the yards of YARDS below (all without a key)

The user, 2026-12-15 (the New Maps and Arenas workshop, "cut: yards"): one arena per fight. A yard has its own key (an
unused stage number of its chapter, its area number under 30: rm::MapDef::stage) and "loads" the stage it is in; its "area"
is the box a player may not leave (three seconds to turn round, then they are put back), and its points, chests and starts
lie inside. They come from the stage's AI waypoints in the box (scripts/special_points.py's reader), spread out; the points a
big enemy can walk to the players from become its special_points, as everywhere. A waypoint on a ladder (its walk mesh stands
upright there: rNavigationMesh) is left out: an enemy or a chest put on one falls, through the floor at worst (seen in game,
2026-12-15: every fall of the four yards was on one, but a walkway the game only half has: "skip"), and so is one in a
container the story alone opens (special_points.py SEALED). The roster and the archives it needs are
copied from a map made by campaign_maps.py ("like"), with single classes of other maps on top ("also").
A yard made again keeps what the map editor set by hand only if its points are not asked for again: fold the edits after.
"""
import argparse
import json
import math
import os
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import special_points as sp  # noqa: E402
from xfs_setinfo import parse_bytes  # noqa: E402

LAYOUT_TYPE = 0x15302EF4
MESH_TYPE = 0x4EF19843
UPRIGHT = 40.0         # degrees: a ladder's walk mesh, not a slope's or a stair's (28 at most in the yards)
LADDERS = {'uOmf200', 'uOmf201'}
MARGIN = 120.0         # a point this far inside the yard's edge
CHESTS = 8
CHEST_FROM_START = 700.0
LEVEL = 10.0          # degrees: a 'mesh' map's chests stand on ground no steeper
ROOM = 1500.0          # a start has the most waypoints within this
PARTNER = (150.0, 320.0)  # player 2 stands this far from player 1

# Map pack 1, Desperate Escape (2026-12-15). Boxes: x0, z0, x1, z1 from the stage's walk mesh (each a single piece of it),
# heights its floors with room under and over them. The Butcher's home is the Floodlight Yard (the workshop's p-home), so
# he is on its roster: the Executioner with his archives (research/stage_preloads.json, stage 7).
YARDS = {
    712: {'id': 'de_loading_yard', 'name': 'Loading Yard', 'loads': 702, 'pack': 1, 'box': (8800, -19500, 11950, -15000),
          'height': (-1200, 700), 'points': 18, 'like': 702, 'max_alive': 10},
    713: {'id': 'de_burning_yard', 'name': 'Burning Yard', 'loads': 702, 'pack': 1, 'box': (13300, -15700, 16600, -10800),
          'height': (-1700, 300), 'points': 16, 'like': 702, 'max_alive': 9},
    714: {'id': 'de_gorge', 'name': 'The Gorge', 'loads': 703, 'pack': 1, 'box': (-3400, 500, 4600, 8450),
          'height': (-1400, 2000), 'points': 30, 'like': 702, 'max_alive': 12, 'skip': [(-1884, 867, 4592)],
          # Its closed ways through, taken out by the user in the F8 editor (2026-12-15): two gates, two doors, one by the east path.
          'hide': ['om0216F_IDo00_U227', 'OM0215_IDo00_U003', 'OM102C_IDo00_U070', 'OM102C_IDo00_U071', 'OM0215_IDo00_U002']},
    715: {'id': 'de_floodlight_yard', 'name': 'Floodlight Yard', 'loads': 703, 'pack': 1, 'box': (-2500, -7200, 2000, -700),
          'height': (-700, 2300), 'points': 22, 'like': 702, 'max_alive': 12, 'home_of': 'uEm20',
          'also': [(7, 'uEm20', ['uEm20', 'uWp58'])]},
    # Map pack 2, Lost in Nightmares (2026-12-15). 'mesh': what is walked from one to the next is the stage's own walk mesh's
    # neighbours, so an island in the box (a balcony behind a closed door) gets nothing.
    # The hall alone, both floors and its stairs. Its doors are walls (their collision is the stage's: a player stopped at x 1282
    # in 2026-11-18's try with the models out) and the front gate shuts at z 2499, so 'edge', what is left only by getting
    # through one of them, lies past them all. Spencer Mansion (the whole house) stays as it is.
    716: {'id': 'lin_estate_hall', 'name': 'Estate Hall', 'loads': 700, 'pack': 2, 'box': (-1225, -420, 1225, 2290), 'margin': 0,
          'edge': (-1420, -620, 1420, 2620), 'height': (-300, 1100), 'points': 24, 'like': 700, 'max_alive': 10, 'mesh': True},
    # The whole level's floor; a player gets up to its walkways overhead only over the trap rooms' lowered presses (the walk mesh
    # has climbs to them, marked as the Mercenaries stages' are, so an enemy may take that way). The presses (om021d, four)
    # stand on the floor when nothing has set them: out, or enemies would walk into their sides. The alcove behind the shut gate
    # (om0875, where the level begins) is left out. THE HANGMAN's home (the workshop's p-home).
    705: {'id': 'lin_sewers', 'name': 'The Sewers', 'loads': 705, 'pack': 2, 'box': (-3200, -2600, 2900, 2700), 'margin': 0,
          'height': (-60, 110), 'points': 32, 'like': 700, 'max_alive': 10, 'mesh': True, 'home_of': 'uEm27',
          'out': [(-230, -1980, 230, -1490)], 'hide': ['om021d_IDo00']},
}


def layouts(stage):
    data = open(f'{sp.ARCHIVES}/s{stage:03d}.arc', 'rb').read()
    offset = 8
    for _ in range(struct.unpack('<H', data[6:8])[0]):
        name = data[offset:offset + 64].split(b'\0')[0].decode('latin1')
        kind, packed, _size, start = struct.unpack('<IIII', data[offset + 64:offset + 80])
        offset += 80
        if kind == LAYOUT_TYPE:
            yield name.replace('/', '\\'), zlib.decompress(data[start:start + packed])


def walk_mesh(stage):
    """The stage's walk mesh (rNavigationMesh): its polygons, each a list of (x, y, z)."""
    data = open(f'{sp.ARCHIVES}/s{stage:03d}.arc', 'rb').read()
    offset = 8
    for _ in range(struct.unpack('<H', data[6:8])[0]):
        kind, packed, _size, start = struct.unpack('<IIII', data[offset + 64:offset + 80])
        offset += 80
        if kind != MESH_TYPE:
            continue
        body = zlib.decompress(data[start:start + packed])
        corners, faces = struct.unpack_from('<II', body, 12)
        points = [struct.unpack_from('<3f', body, 24 + 12 * i) for i in range(corners)]
        at, out = 24 + 12 * corners, []
        for _ in range(faces):
            n = struct.unpack_from('<4I', body, at)[3]
            out.append([points[i] for i in struct.unpack_from(f'<{n}I', body, at + 16)])
            at += 16 + 4 * n
            at += 4 + 16 * struct.unpack_from('<I', body, at)[0]  # its neighbours
        return out
    raise SystemExit(f's{stage:03d}.arc has no walk mesh')


def mesh_links(stage):
    """The walk mesh's neighbours of each polygon. A stage's AI waypoints are its polygons' middles, in the same order."""
    data = open(f'{sp.ARCHIVES}/s{stage:03d}.arc', 'rb').read()
    offset = 8
    for _ in range(struct.unpack('<H', data[6:8])[0]):
        kind, packed, _size, start = struct.unpack('<IIII', data[offset + 64:offset + 80])
        offset += 80
        if kind != MESH_TYPE:
            continue
        body = zlib.decompress(data[start:start + packed])
        corners, faces = struct.unpack_from('<II', body, 12)
        at, out = 24 + 12 * corners, []
        for _ in range(faces):
            at += 16 + 4 * struct.unpack_from('<I', body, at + 12)[0]
            links = struct.unpack_from('<I', body, at)[0]
            out.append([struct.unpack_from('<I', body, at + 4 + 16 * i)[0] for i in range(links)])
            at += 4 + 16 * links
        return out
    raise SystemExit(f's{stage:03d}.arc has no walk mesh')


def mesh_areas(ways, inside, stage):
    """The area of each waypoint, over the walk mesh's own links between those of `inside` (-1 for the others)."""
    mesh, links = walk_mesh(stage), mesh_links(stage)
    middles = [[sum(c[k] for c in face) / len(face) for k in range(3)] for face in mesh]
    if len(middles) != len(ways) or any(math.dist(a, b) > 1.0 for a, b in zip(middles, ways)):
        raise SystemExit(f's{stage:03d}: its waypoints are not its walk mesh')
    area, within, count = [-1] * len(ways), set(inside), 0
    for i in inside:
        if area[i] >= 0:
            continue
        area[i], stack = count, [i]
        while stack:
            for j in links[stack.pop()]:
                if j in within and area[j] < 0:
                    area[j] = count
                    stack.append(j)
        count += 1
    return area


def steepness(p, mesh):
    """How steep the walk mesh is at `p`, in degrees (90: a ladder; None: no mesh within 40 of its height)."""
    best = None
    for face in mesh:
        if not (min(c[0] for c in face) - 1 <= p[0] <= max(c[0] for c in face) + 1 and min(c[2] for c in face) - 1 <= p[2] <= max(c[2] for c in face) + 1):
            continue
        for k in range(1, len(face) - 1):
            a, b, c = face[0], face[k], face[k + 1]
            d = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2])
            if abs(d) < 1e-6:
                continue
            u = ((b[2] - c[2]) * (p[0] - c[0]) + (c[0] - b[0]) * (p[2] - c[2])) / d
            v = ((c[2] - a[2]) * (p[0] - c[0]) + (a[0] - c[0]) * (p[2] - c[2])) / d
            if u < -0.001 or v < -0.001 or u + v > 1.001:
                continue
            e, f = [b[i] - a[i] for i in range(3)], [c[i] - a[i] for i in range(3)]
            n = (e[1] * f[2] - e[2] * f[1], e[2] * f[0] - e[0] * f[2], e[0] * f[1] - e[1] * f[0])
            off = abs(u * a[1] + v * b[1] + (1 - u - v) * c[1] - p[1])
            if best is None or off < best[0]:
                best = (off, math.degrees(math.acos(min(1.0, abs(n[1]) / math.sqrt(sum(x * x for x in n))))))
    return best[1] if best and best[0] < 40.0 else None


def area_weapons(stage):
    """As campaign_maps.py's: archives of the arms its own story enemies hold (a weapon can take the area's model)."""
    present = {f[:-4].lower() for f in os.listdir(sp.ARCHIVES) if f.lower().endswith('.arc')}
    found = set()
    for _, body in layouts(stage):
        for at in range(len(body) - 3):
            value = struct.unpack_from('<I', body, at)[0]
            if value & 0xFFFFFF00 == 0x70100 and value != 0x70100 and f'uwp{value & 0xFF:02x}' in present:
                found.add(f'uWp{value & 0xFF:02x}')
    return sorted(found)


def ladder_layouts(stage):
    """As campaign_maps.py's: the area's own layouts holding a ladder, which the adapter builds."""
    names = []
    for path, body in layouts(stage):
        low = path.lower()
        if '\\soft\\' not in low or '\\merce' in low or not low.endswith('_ins'):
            continue
        if any(isinstance(si, dict) and si.get('mUnitClass') in LADDERS for si in parse_bytes(body)):
            names.append(path.split('\\')[-1])
    return sorted(names)


def rounded(p):
    return [round(float(v), 1) for v in p]


def flat(a, b):
    return math.hypot(a[0] - b[0], a[2] - b[2])


def spread(points, count, chosen):
    """Farthest-point sample (height counts): `chosen` first, then each next point the one farthest from them."""
    def far(p):
        return min(math.dist(p, c) for c in chosen)
    taken, pool = [], [p for p in points if p not in chosen]
    while pool and len(taken) < count:
        best = max(pool, key=far)
        taken.append(best)
        chosen = chosen + [best]
        pool.remove(best)
    return taken


def make(key, doc):
    y = YARDS[key]
    x0, z0, x1, z1 = y['box']
    low, high = y['height']
    ways = sp.waypoints(y['loads'])
    margin = y.get('margin', MARGIN)  # none where walls are the edge
    inside = [i for i, p in enumerate(ways) if x0 + margin <= p[0] <= x1 - margin and z0 + margin <= p[2] <= z1 - margin and low < p[1] < high
              and not any(o[0] <= p[0] <= o[2] and o[1] <= p[2] <= o[3] for o in y.get('out', []))]
    if not inside:
        raise SystemExit(f's{y["loads"]} has no waypoints in {y["name"]}')
    mesh = walk_mesh(y['loads'])
    steep = {i: steepness(ways[i], mesh) for i in inside}
    skip = y.get('skip', [])
    inside = [i for i in inside if steep[i] is not None and steep[i] < UPRIGHT and not any(math.dist(ways[i], s) < 60 for s in skip)]
    area = mesh_areas(ways, inside, y['loads']) if y.get('mesh') else sp.areas(ways)
    # Its floor: the walkable area (the big ones' too) with the most waypoints in the yard.
    counts = {}
    for i in inside:
        counts[area[i]] = counts.get(area[i], 0) + 1
    home = max(counts, key=counts.get)
    floor = [ways[i] for i in inside if area[i] == home]
    middle = ((x0 + x1) / 2, 0.0, (z0 + z1) / 2)
    crowd = {tuple(p): sum(1 for q in floor if flat(p, q) <= ROOM) for p in floor}
    most = max(crowd.values())
    start = min((p for p in floor if crowd[tuple(p)] >= 0.9 * most), key=lambda p: flat(p, middle))
    beside = [p for p in floor if PARTNER[0] <= flat(p, start) <= PARTNER[1] and abs(p[1] - start[1]) < 30]
    start2 = min(beside, key=lambda p: abs(flat(p, start) - 200)) if beside else start
    every = floor if y.get('mesh') else [ways[i] for i in inside]
    # Sampled first, then the shut containers' taken out: the points that stay are the ones seen in game.
    points = [p for p in spread(every, y['points'], [start]) if not sp.sealed(y['loads'], p)]
    level = {tuple(ways[i]) for i in inside if not y.get('mesh') or steep[i] <= LEVEL}
    chests = spread([p for p in floor if flat(p, start) >= CHEST_FROM_START and tuple(p) in level and not sp.sealed(y['loads'], p)], CHESTS, [start])
    like = next(m for m in doc['maps'] if m['stage'] == y['like'])
    roster = [json.loads(json.dumps(r)) for r in like['roster']]
    preload = [a for a in like['preload']]
    for stage, unit, archives in y.get('also', []):
        roster.append(json.loads(json.dumps(next(r for r in next(m for m in doc['maps'] if m['stage'] == stage)['roster'] if r['class'] == unit))))
        preload += [a for a in archives if a not in preload]
    preload += [w for w in area_weapons(y['loads']) if w not in preload]
    names = ladder_layouts(y['loads'])
    ex0, ez0, ex1, ez1 = y.get('edge', y['box'])
    entry = {
        'id': y['id'], 'name': y['name'], 'stage': key, **({'loads': y['loads']} if y['loads'] != key else {}), 'pack': y['pack'],
        # A whole stage is its own edge.
        **({'area': [float(ex0), float(low), float(ez0), float(ex1), float(high), float(ez1)]} if y['loads'] != key else {}),
        **({'home_of': y['home_of']} if 'home_of' in y else {}),
        'start': rounded(start), 'start2': rounded(start2),
        'max_alive': y['max_alive'], 'min_player_distance': 800, 'max_player_distance': 3500,
        'points': [rounded(p) for p in points], 'chests': [rounded(p) for p in chests],
        'preload': preload, **({'layouts': names} if names else {}),
        **({'hide_models': y['hide']} if 'hide' in y else {}), 'roster': roster,
        'special_points': [rounded(p) for p in points if area[ways.index(p)] == home],
    }
    heights = sorted({round(p[1] / 100) for p in points})
    print(f'{y["name"]} ({key}, in s{y["loads"]}): {len(inside)} waypoints in the yard ({len(steep) - len(inside)} on ladders or skipped), {len(floor)} on its floor; start {entry["start"]}, '
          f'{len(points)} points ({len(entry["special_points"])} for big ones) {heights} m, {len(chests)} chests, layouts {names or "none"}, '
          f'{len(preload)} archives, {len(roster)} classes')
    return entry


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('keys', type=int, nargs='*')
    ap.add_argument('--write', action='store_true')
    args = ap.parse_args()
    doc = json.load(open(sp.MAPS, encoding='utf-8'))
    for key in args.keys or YARDS:
        entry = make(key, doc)
        at = next((i for i, m in enumerate(doc['maps']) if m['stage'] == key), None)
        if at is None:
            doc['maps'].append(entry)
        else:
            doc['maps'][at] = entry
    if args.write:
        sp.write(doc)


if __name__ == '__main__':
    main()
