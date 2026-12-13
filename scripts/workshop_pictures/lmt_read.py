"""RE5 archives, model skeletons and LMT v51 motions, read in plain Python (no numpy): the poser's reader
(move_clip_blender.py runs it inside Blender; tests/test_lmt_read.py runs it outside).

The mod's own reading of the formats, as scripts/motion_sheet.py's (the Workbench's notes):
- .arc: entries of 80 bytes from offset 8 (name 64, type, packed size, size, offset), zlib-packed. rModel 0x58A15856,
  rMotionList 0x76820D81.
- rModel (version 156): bone count at +6, bone table offset at +0x34 (the 13th field of the header's run). Bones are 24
  bytes (anim id, parent index, mirror, ..., then floats), then one 4x4 parent-space matrix each, one inverse bind
  matrix each (row-major, DirectX: translation in the last row), then a 256-byte map from anim id to bone index (255:
  none). The map is what motions drive: index 0 is a root that also carries anim id 0, but id 0 maps to index 1.
- LMT v51: a table of motion offsets from +8; a motion is (track table, track count, frames, loop frame); a track is 32
  bytes: codec, usage, joint type, bone id, weight, data size, data offset, reference. Usage 0 local rotation, 1 local
  position, 2 local scale, 3 root rotation, 4 root position (bone id 255). Codecs: 2 constant vec3, 4 constant
  quaternion (w rebuilt), 6 keyed quaternion (14 bits a part, 8-bit duration), 9 keyed vec3 (floats + u32 duration).
  Bone id 254 tracks (joint types 23-34) are not joints (IK targets, the camera): skipped. 60 frames a second.
"""
import math
import os
import struct
import zlib

KIND_MODEL = 0x58A15856
KIND_MOTION_LIST = 0x76820D81
ROOT_ID = 255
NOT_A_JOINT = 254


class Archive:
    def __init__(self, path):
        self.path = path
        self.data = open(path, 'rb').read()
        if self.data[:4] != b'ARC\0':
            raise ValueError(f'{path}: not an RE5 archive')
        n = struct.unpack_from('<H', self.data, 6)[0]
        self.entries = []
        for i in range(n):
            o = 8 + i * 80
            name = self.data[o:o + 64].split(b'\0')[0].decode('latin1')
            kind, packed, size, start = struct.unpack_from('<IIII', self.data, o + 64)
            self.entries.append((name, kind, packed, start))

    def names(self, kind):
        return [e[0] for e in self.entries if e[1] == kind]

    def find(self, part, kind):
        """The one entry of `kind` whose path is `part` or ends with it (case ignored, / or \\)."""
        want = part.replace('/', '\\').lower()
        names = self.names(kind)
        exact = [n for n in names if n.lower() == want]
        hits = exact or [n for n in names if n.lower().endswith('\\' + want) or n.lower().endswith(want)]
        if len(hits) != 1:
            raise KeyError(f'{part!r} in {os.path.basename(self.path)}: {len(hits)} matches among {names}')
        return hits[0]

    def get(self, name, kind):
        for n, k, packed, start in self.entries:
            if n == name and k == kind:
                return zlib.decompress(self.data[start:start + packed])
        raise KeyError(f'{name} not in {self.path}')


def mat_rows(d, o):
    """A stored matrix (row-major, translation in the last row) as column-convention rows."""
    m = struct.unpack_from('<16f', d, o)
    return [[m[c * 4 + r] for c in range(4)] for r in range(4)]


class Skeleton:
    def __init__(self, mod):
        if mod[:4] != b'MOD\0':
            raise ValueError('not a model')
        count = struct.unpack_from('<H', mod, 6)[0]
        off = struct.unpack_from('<I', mod, 4 + 2 * 4 + 4 * 8)[0]
        self.count = count
        self.ids = [mod[off + i * 24] for i in range(count)]
        self.parents = [mod[off + i * 24 + 1] for i in range(count)]
        self.local = [mat_rows(mod, off + count * 24 + i * 64) for i in range(count)]
        self.inverse_bind = [mat_rows(mod, off + count * 88 + i * 64) for i in range(count)]
        bmap = mod[off + count * 152: off + count * 152 + 256]
        self.index_of = {k: bmap[k] for k in range(256) if bmap[k] != 255 and bmap[k] < count}


def _quat_from_14(word):
    raw = [(word >> s) & 16383 for s in (42, 28, 14, 0)]
    return [(x - 16384 if x >= 8192 else x) / 4096 for x in raw]


def _norm(q):
    n = math.sqrt(sum(c * c for c in q)) or 1.0
    return [c / n for c in q]


def slerp(a, b, u):
    if sum(x * y for x, y in zip(a, b)) < 0:
        b = [-x for x in b]
    d = min(1.0, sum(x * y for x, y in zip(a, b)))
    if d > 0.9995:
        return _norm([x + u * (y - x) for x, y in zip(a, b)])
    th = math.acos(d)
    s = math.sin(th)
    return [(math.sin((1 - u) * th) * x + math.sin(u * th) * y) / s for x, y in zip(a, b)]


def _keys(codec, data):
    step = 8 if codec == 6 else 16
    keys, t = [], 0
    for o in range(0, len(data) - step + 1, step):
        if codec == 6:
            w = struct.unpack_from('<Q', data, o)[0]
            v, dt = _quat_from_14(w), w >> 56
        else:
            x, y, z, dt = struct.unpack_from('<3fI', data, o)
            v = [x, y, z]
        keys.append((t, v))
        t += dt
        if dt == 0:
            break
    return keys


def track_values(codec, usage, data, frames):
    """One value a frame (a quaternion x, y, z, w or a vec3), or None for a codec this reader does not know."""
    if codec in (2, 4):
        v = list(struct.unpack('<3f', data[:12]))
        if codec == 4:
            v.append(math.sqrt(max(0.0, 1 - sum(c * c for c in v))))
        return [v] * frames
    if codec not in (6, 9):
        return None
    quat = codec == 6
    keys = _keys(codec, data)
    out, k = [], 0
    for fr in range(frames):
        while k + 1 < len(keys) and keys[k + 1][0] <= fr:
            k += 1
        if k + 1 < len(keys) and keys[k + 1][0] > keys[k][0]:
            u = (fr - keys[k][0]) / (keys[k + 1][0] - keys[k][0])
            a, b = keys[k][1], keys[k + 1][1]
            out.append(slerp(a, b, u) if quat else [a[i] + u * (b[i] - a[i]) for i in range(3)])
        else:
            out.append(_norm(keys[k][1]) if quat else keys[k][1])
    return out


class Motion:
    """`tracks[(bone id, usage)]` = a value a frame; `unknown` counts tracks skipped for their codec."""

    def __init__(self, lmt, index):
        ver, count = struct.unpack_from('<HH', lmt, 4)
        if lmt[:4] != b'LMT\0' or ver != 51:
            raise ValueError(f'not an LMT v51 list (version {ver})')
        if not 0 <= index < count:
            raise IndexError(f'motion {index:#x}: the list has {count} slots')
        h = struct.unpack_from('<I', lmt, 8 + 4 * index)[0]
        if not h:
            raise LookupError(f'motion {index:#x}: an empty slot')
        table, ntracks, self.frames, self.loop = struct.unpack_from('<IIIi', lmt, h)
        self.tracks = {}
        self.unknown = 0
        for t in range(ntracks):
            d = lmt[table + 32 * t: table + 32 * t + 32]
            codec, usage, jt, bone = d[0], d[1], d[2], d[3]
            if bone == NOT_A_JOINT:
                continue
            size, p = struct.unpack_from('<II', d, 8)
            vals = track_values(codec, usage, lmt[p:p + size], self.frames)
            if vals is None:
                self.unknown += 1
                continue
            if (bone, usage) in self.tracks and jt != 0:
                continue  # a plain track already drives it
            self.tracks[(bone, usage)] = vals


def list_slots(lmt):
    """Every used slot of a list: (index, frames)."""
    count = struct.unpack_from('<H', lmt, 6)[0]
    out = []
    for i in range(count):
        h = struct.unpack_from('<I', lmt, 8 + 4 * i)[0]
        if h:
            out.append((i, struct.unpack_from('<I', lmt, h + 8)[0]))
    return out


def fit(skel, motion):
    """The share of the motion's body tracks (bone ids under 64) that reach a joint of the model: the game's
    CheckMotion rule (kBossMotionMinFit 0.95, re5-new-move)."""
    body = {b for (b, u) in motion.tracks if b < 64}
    return (sum(1 for b in body if b in skel.index_of) / len(body)) if body else 1.0


# --- column-convention 4x4 maths in lists, enough for the pose (Blender's mathutils does the rest) ---

def mat_mul(a, b):
    return [[sum(a[r][k] * b[k][c] for k in range(4)) for c in range(4)] for r in range(4)]


def quat_rows(q):
    x, y, z, w = _norm(q)
    return [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
            [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
            [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]


def compose(rot3, pos, scale=(1.0, 1.0, 1.0)):
    return [[rot3[r][0] * scale[0], rot3[r][1] * scale[1], rot3[r][2] * scale[2], pos[r]] for r in range(3)] + \
        [[0.0, 0.0, 0.0, 1.0]]


# The legs are IK: the toe bone (19, 23) carries a ground-space target (its position track sits at the toe's rest
# height, 4-5 cm), the knees (17, 21) have no track, and the thighs' tracks (16, 20, joint type 42) give the bend's
# plane. Albam's importer knows the same two toe ids (HACKY_BONE_INDICES_IK_FOOT). (toe, ankle, knee, thigh) ids:
LEGS = ((19, 18, 17, 16), (23, 22, 21, 20))


def _sub(a, b):
    return [a[0] - b[0], a[1] - b[1], a[2] - b[2]]


def _dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _cross(a, b):
    return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]


def _unit(a):
    n = math.sqrt(_dot(a, a)) or 1.0
    return [a[0] / n, a[1] / n, a[2] / n]


def _rot_of(m):
    return [row[:3] for row in m[:3]]


def _pos_of(m):
    return [m[0][3], m[1][3], m[2][3]]


def _r_mul(a, b):
    return [[sum(a[r][k] * b[k][c] for k in range(3)) for c in range(3)] for r in range(3)]


def _r_apply(r, v):
    return [_dot(r[0], v), _dot(r[1], v), _dot(r[2], v)]


def _align(a, b):
    """The smallest rotation taking unit vector a to unit vector b."""
    v = _cross(a, b)
    c = _dot(a, b)
    if c < -0.999999:
        axis = _unit(_cross(a, [1, 0, 0] if abs(a[0]) < 0.9 else [0, 1, 0]))
        x, y, z = axis
        return [[2 * x * x - 1, 2 * x * y, 2 * x * z], [2 * x * y, 2 * y * y - 1, 2 * y * z],
                [2 * x * z, 2 * y * z, 2 * z * z - 1]]
    k = 1 / (1 + c)
    vx = [[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]]
    vx2 = _r_mul(vx, vx)
    return [[(1 if r == c_ else 0) + vx[r][c_] + vx2[r][c_] * k for c_ in range(3)] for r in range(3)]


def leg_chains(skel):
    """The model's IK legs as bone indices (toe, ankle, knee, thigh), where its ids chain as LEGS says."""
    out = []
    for ids in LEGS:
        idx = [skel.index_of.get(b) for b in ids]
        if None in idx:
            continue
        toe, ankle, knee, thigh = idx
        if skel.parents[toe] == ankle and skel.parents[ankle] == knee and skel.parents[knee] == thigh:
            out.append((ids[0], toe, ankle, knee, thigh))
    return out


def solve_leg(world, local, skel, chain, target):
    """Two-bone IK: thigh and knee bend so the ankle reaches the toe target less the toe's offset; the foot takes the
    target's rotation. Returns the new world matrices {index: matrix} and the miss (cm) when out of reach."""
    _, toe, ankle, knee, thigh = chain
    t_rot, t_pos = _rot_of(target), _pos_of(target)
    toe_off = _pos_of(local[toe])
    foot_rot = _r_mul(t_rot, _transpose3(_rot_of(local[toe])))  # the toe's own rest turn undone
    goal = _sub(t_pos, _r_apply(foot_rot, toe_off))
    hip = _pos_of(world[thigh])
    l1 = math.sqrt(_dot(_pos_of(local[knee]), _pos_of(local[knee])))
    l2 = math.sqrt(_dot(_pos_of(local[ankle]), _pos_of(local[ankle])))
    to_goal = _sub(goal, hip)
    dist = math.sqrt(_dot(to_goal, to_goal))
    u = _unit(to_goal)
    d = min(max(dist, abs(l1 - l2) + 1e-3), l1 + l2 - 1e-3)
    miss = max(0.0, dist - (l1 + l2))
    # the bend's plane: the thigh's own forward (its +Z), as the motion turns it
    thigh_rot = _rot_of(world[thigh])
    pole = _r_apply(thigh_rot, [0.0, 0.0, 1.0])
    v = _sub(pole, [u[i] * _dot(pole, u) for i in range(3)])
    if _dot(v, v) < 1e-8:
        v = _r_apply(thigh_rot, [1.0, 0.0, 0.0])
    v = _unit(v)
    cos_a = max(-1.0, min(1.0, (l1 * l1 + d * d - l2 * l2) / (2 * l1 * d)))
    sin_a = math.sqrt(max(0.0, 1 - cos_a * cos_a))
    knee_pos = [hip[i] + l1 * (cos_a * u[i] + sin_a * v[i]) for i in range(3)]
    ankle_pos = [hip[i] + d * u[i] for i in range(3)]
    # turn the thigh so its knee lands on knee_pos, then the knee so its ankle lands on ankle_pos
    cur = _unit(_r_apply(thigh_rot, _pos_of(local[knee])))
    new_thigh = _r_mul(_align(cur, _unit(_sub(knee_pos, hip))), thigh_rot)
    knee_rot = _r_mul(new_thigh, _rot_of(local[knee]))
    cur = _unit(_r_apply(knee_rot, _pos_of(local[ankle])))
    new_knee = _r_mul(_align(cur, _unit(_sub(ankle_pos, knee_pos))), knee_rot)
    out = {
        thigh: compose(new_thigh, hip),
        knee: compose(new_knee, knee_pos),
        ankle: compose(foot_rot, ankle_pos),
    }
    return out, miss


def _transpose3(r):
    return [[r[c][k] for c in range(3)] for k in range(3)]


def world_pose(skel, motion, fr, root_motion=True, ik=True, overrides=None, base=None):
    """Each bone's world matrix (game space, centimetres, Y up) at frame `fr`: the motion's tracks where it has them,
    the model's rest pose where it does not, the legs by IK. `overrides` (index -> world matrix) replaces bones (and
    moves their children): an arm linked to a body. `base` is where the motion starts (the last one's end root, when
    motions play one after another: a motion's root track starts from its own origin). Sets world_pose.miss to the
    legs' worst miss in cm and world_pose.root to the root's matrix."""
    driven = {}
    for (bone, usage), vals in motion.tracks.items():
        idx = skel.index_of.get(bone)
        if idx is not None and usage in (0, 1, 2):
            driven.setdefault(idx, {})[usage] = vals[min(fr, len(vals) - 1)]
    root = [[1.0, 0, 0, 0], [0, 1.0, 0, 0], [0, 0, 1.0, 0], [0, 0, 0, 1.0]]
    if root_motion:
        rr = motion.tracks.get((ROOT_ID, 3))
        rp = motion.tracks.get((ROOT_ID, 4))
        if rr or rp:
            rot = quat_rows(rr[min(fr, len(rr) - 1)]) if rr else [[1, 0, 0], [0, 1, 0], [0, 0, 1]]
            pos = rp[min(fr, len(rp) - 1)][:3] if rp else [0.0, 0.0, 0.0]
            root = compose(rot, pos)
    if base is not None:
        root = mat_mul(base, root)
    world_pose.root = root
    legs = [c for c in leg_chains(skel) if (c[0], 1) in motion.tracks] if ik else []
    targets = {}
    for chain in legs:
        toe = chain[1]
        tr = driven.pop(toe, {})
        rot = quat_rows(tr[0]) if 0 in tr else [[1, 0, 0], [0, 1, 0], [0, 0, 1]]
        targets[chain] = mat_mul(root, compose(rot, tr[1][:3]))
    local = []
    for i in range(skel.count):
        rest = skel.local[i]
        tr = driven.get(i, {})
        rot = quat_rows(tr[0]) if 0 in tr else [row[:3] for row in rest[:3]]
        pos = tr[1][:3] if 1 in tr else [rest[0][3], rest[1][3], rest[2][3]]
        scale = tr[2][:3] if 2 in tr else (1.0, 1.0, 1.0)
        local.append(compose(rot, pos, scale))

    def chain_worlds(over):
        world = []
        for i in range(skel.count):
            if over and i in over:
                world.append(over[i])
                continue
            par = skel.parents[i]
            world.append(mat_mul(root if par >= skel.count else world[par], local[i]))
        return world

    over = dict(overrides or {})
    world = chain_worlds(over)
    worst = 0.0
    if targets:
        for chain, target in targets.items():
            fixed, miss = solve_leg(world, local, skel, chain, target)
            over.update(fixed)
            worst = max(worst, miss)
        world = chain_worlds(over)
    world_pose.miss = worst
    return world


world_pose.miss = 0.0
world_pose.root = None
