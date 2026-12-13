"""scripts/workshop_pictures/lmt_read.py, the move poser's reader, on archives built here (no game files needed):
the archive, a model's skeleton and bone map, the four track codecs, the rest pose, a rotation and the root's travel, two
motions one after another, the legs' IK (the toe's target reached, a target out of reach reported) and the fit rule.
With the game's archives on this PC it also poses every motion of Wesker's list and checks the legs reach their targets.

    python -I tests/check_lmt_read.py          prints each check; exit 0 when all pass
"""
import math
import os
import struct
import sys
import tempfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "scripts", "workshop_pictures"))
import lmt_read as L  # noqa: E402

FAILS = []


def check(ok, what):
    print(("ok   " if ok else "FAIL ") + what, flush=True)
    if not ok:
        FAILS.append(what)


def close(a, b, tol=1e-3):
    return all(abs(x - y) <= tol for x, y in zip(a, b))


# ---- a model: a root (index 0, id 0 but not in the map), hips (id 0) and one leg 15 > 16 > 17 > 18 > 19, an arm bone
# id 5 under the hips. Rest locals are translations (cm, Y up), as the game's are.
BONES = [  # (id, parent index, local translation)
    (0, 255, (0, 0, 0)),          # 0 root
    (0, 0, (0, 100, 0)),          # 1 hips (id 0 maps here)
    (15, 1, (0, 0, 0)),           # 2 pelvis
    (16, 2, (-10, -10, 0)),       # 3 thigh
    (17, 3, (0, -40, 0)),         # 4 knee
    (18, 4, (0, -40, 0)),         # 5 ankle
    (19, 5, (0, -6, 10)),         # 6 toe
    (5, 1, (-15, 40, 0)),         # 7 an arm
]


def translation(t):
    return [[1, 0, 0, t[0]], [0, 1, 0, t[1]], [0, 0, 1, t[2]], [0, 0, 0, 1]]


def stored(m):
    """Column-convention rows -> the game's row-major bytes (translation in the last row)."""
    return struct.pack("<16f", *[m[r][c] for c in range(4) for r in range(4)])


def rest_worlds():
    out = []
    for bid, par, t in BONES:
        out.append(translation(t) if par == 255 else L.mat_mul(out[par], translation(t)))
    return out


def inverse_rigid(m):
    r = [row[:3] for row in m[:3]]
    rt = [[r[c][k] for c in range(3)] for k in range(3)]
    t = [m[0][3], m[1][3], m[2][3]]
    nt = [-sum(rt[i][k] * t[k] for k in range(3)) for i in range(3)]
    return [rt[0] + [nt[0]], rt[1] + [nt[1]], rt[2] + [nt[2]], [0, 0, 0, 1]]


def make_mod():
    n = len(BONES)
    off = 0x40
    head = bytearray(off)
    head[0:4] = b"MOD\0"
    struct.pack_into("<H", head, 4, 156)
    struct.pack_into("<H", head, 6, n)
    struct.pack_into("<I", head, 44, off)
    body = bytearray()
    for bid, par, t in BONES:
        body += bytes([bid, par, 0, 0]) + struct.pack("<5f", 0, 0, *t[:3])
    for bid, par, t in BONES:
        body += stored(translation(t))
    for w in rest_worlds():
        body += stored(inverse_rigid(w))
    bmap = bytearray([255] * 256)
    for i, (bid, par, t) in enumerate(BONES):
        if i:  # index 0 carries id 0 too, but the map sends id 0 to the hips
            bmap[bid] = i
    return bytes(head + body + bmap)


def q14(x, y, z, w, dt):
    word = 0
    for v, shift in ((x, 42), (y, 28), (z, 14), (w, 0)):
        word |= (round(v * 4096) & 16383) << shift
    return struct.pack("<Q", word | (dt << 56))


def make_lmt(motions):
    """motions: {slot: (frames, [(codec, usage, joint type, bone, data)])}"""
    count = max(motions) + 1
    out = bytearray(b"LMT\0" + struct.pack("<HH", 51, count) + bytes(4 * count))
    for slot, (frames, tracks) in sorted(motions.items()):
        head_at = len(out)
        struct.pack_into("<I", out, 8 + 4 * slot, head_at)
        out += bytes(16)
        table = len(out)
        out += bytes(32 * len(tracks))
        for k, (codec, usage, jt, bone, data) in enumerate(tracks):
            p = len(out)
            out += data
            struct.pack_into("<BBBBfII16x", out, table + 32 * k, codec, usage, jt, bone, 1.0, len(data), p)
        struct.pack_into("<IIIi", out, head_at, table, len(tracks), frames, -1)
    return bytes(out)


def make_arc(entries):
    """entries: [(name, kind, bytes)]"""
    out = bytearray(b"ARC\0" + struct.pack("<HH", 7, len(entries)))
    at = 8 + 80 * len(entries)
    blobs = []
    for name, kind, data in entries:
        z = zlib.compress(data)
        out += name.encode("latin1").ljust(64, b"\0") + struct.pack("<IIII", kind, len(z), len(data) | 0x40000000, at)
        blobs.append(z)
        at += len(z)
    return bytes(out + b"".join(blobs))


s = math.sqrt(0.5)
TRACKS_STAND = [  # slot 2: hips rotate 90 degrees about Y over 10 frames (keyed), the root walks 30 cm forward
    (6, 0, 0, 0, q14(0, 0, 0, 1, 10) + q14(0, s, 0, s, 0)),
    (9, 4, 0, 255, struct.pack("<3fI", 0, 0, 0, 10) + struct.pack("<3fI", 0, 0, 30, 0)),
    (2, 1, 0, 0, struct.pack("<3f", 0, 100, 0)),  # hips' constant position
    (4, 0, 0, 5, struct.pack("<3f", 0, 0, 0)),     # the arm: a constant identity quaternion, w rebuilt
    (6, 0, 26, 254, q14(0, 0, 0, 1, 0)),           # not a joint (an IK or camera track): skipped
    (7, 0, 0, 5, b"\0" * 8),                       # a codec the reader does not know: counted, not used
]
TOE_TARGET = (-10, 6, 25)  # the toe on the ground, 15 cm forward of its rest spot: the knee must bend
TRACKS_STEP = [  # slot 3: the leg's IK target, the thighs' plane track (joint type 42)
    (2, 1, 0, 19, struct.pack("<3f", *TOE_TARGET)),
    (4, 0, 0, 19, struct.pack("<3f", 0, 0, 0)),
    (6, 0, 42, 16, q14(0, 0, 0, 1, 0)),
]
TRACKS_REACH = [(2, 1, 0, 19, struct.pack("<3f", -10, 6, 200))]  # slot 4: 2 m away, out of the leg's reach

tmp = tempfile.mkdtemp(prefix="rm-lmt-test-")
arc_path = os.path.join(tmp, "uTest.arc")
open(arc_path, "wb").write(make_arc([
    ("pawn\\pl\\pl99\\model\\pl9900", L.KIND_MODEL, make_mod()),
    ("pawn\\pl\\pl99\\motion\\pl99action", L.KIND_MOTION_LIST,
     make_lmt({2: (11, TRACKS_STAND), 3: (1, TRACKS_STEP), 4: (1, TRACKS_REACH)})),
]))

# ---- the archive and the skeleton
a = L.Archive(arc_path)
check(a.find("pl9900", L.KIND_MODEL) == "pawn\\pl\\pl99\\model\\pl9900", "the archive finds a model by the end of its path")
check(a.find("pawn/pl/pl99/motion/pl99action", L.KIND_MOTION_LIST).endswith("pl99action"), "and a list by its path with /")
try:
    a.find("pl9800", L.KIND_MODEL)
    check(False, "an entry that is not there is refused")
except KeyError:
    check(True, "an entry that is not there is refused")
sk = L.Skeleton(a.get(a.find("pl9900", L.KIND_MODEL), L.KIND_MODEL))
check(sk.count == len(BONES) and sk.parents[6] == 5, "the skeleton's bones and parents")
check(sk.index_of.get(0) == 1 and 0 not in [sk.index_of[k] for k in sk.index_of],
      "the bone map sends id 0 to the hips, not to the root that also carries id 0")
lmt = a.get(a.find("pl99action", L.KIND_MOTION_LIST), L.KIND_MOTION_LIST)
check(L.list_slots(lmt) == [(2, 11), (3, 1), (4, 1)], "the list's used slots and their frames")
for bad, err in ((0, LookupError), (9, IndexError)):
    try:
        L.Motion(lmt, bad)
        check(False, f"slot {bad} is refused ({err.__name__})")
    except err:
        check(True, f"slot {bad} is refused ({err.__name__})")

# ---- the rest pose: no tracks = the model as bound (world @ inverse bind = identity)
empty = L.Motion(make_lmt({0: (1, [])}), 0)
w = L.world_pose(sk, empty, 0)
worst = max(abs(v - (1 if r == c else 0)) for i in range(sk.count)
            for r, row in enumerate(L.mat_mul(w[i], sk.inverse_bind[i])) for c, v in enumerate(row))
check(worst < 1e-4, f"with no tracks every bone sits at its bind pose (worst {worst:.2g})")

# ---- the codecs, a rotation, the root's travel
m = L.Motion(lmt, 2)
check(m.unknown == 1 and (254, 0) not in m.tracks, "a joint-less track (254) is skipped, an unknown codec counted")
half = m.tracks[(0, 0)][5]
check(close(half, [0, math.sin(math.pi / 8), 0, math.cos(math.pi / 8)], 2e-3),
      f"codec 6 keys slerp between their frames (frame 5 of 10: 45 degrees, got {[round(x, 3) for x in half]})")
check(close(m.tracks[(255, 4)][5], [0, 0, 15]), "codec 9 keys interpolate (the root halfway: 15 cm)")
check(close(m.tracks[(5, 0)][0], [0, 0, 0, 1]), "codec 4 rebuilds w")
w = L.world_pose(sk, m, 10)
arm = [w[7][r][3] for r in range(3)]
check(close(arm, [0, 140, 30 + 15], 1e-2), f"the hips' 90 degree turn swings the arm to the front, the root moved 30 cm ({[round(x, 1) for x in arm]})")
w0 = L.world_pose(sk, m, 10, root_motion=False)
check(close([w0[1][r][3] for r in range(3)], [0, 100, 0]), "root_motion=False keeps the character on its spot")
L.world_pose(sk, m, 10)
end = L.world_pose.root
w2 = L.world_pose(sk, m, 0, base=end)
check(close([w2[1][r][3] for r in range(3)], [0, 100, 30]), "a second motion starts where the first one ended (base)")

# ---- the legs' IK
check(L.leg_chains(sk) == [(19, 6, 5, 4, 3)], "the leg chain is found from its ids (toe, ankle, knee, thigh)")
step = L.Motion(lmt, 3)
w = L.world_pose(sk, step, 0)
toe = [w[6][r][3] for r in range(3)]
knee = [w[4][r][3] for r in range(3)]
hip = [w[3][r][3] for r in range(3)]
check(close(toe, TOE_TARGET, 0.05) and L.world_pose.miss == 0, f"the toe lands on its ground target ({[round(x, 2) for x in toe]})")
check(knee[2] > hip[2] + 1, f"the knee bends forward, toward the thigh's front (knee z {knee[2]:.1f})")
lens = (math.dist(hip, knee), math.dist(knee, [w[5][r][3] for r in range(3)]))
check(close(lens, (40, 40), 0.05), f"the IK keeps the thigh and shin lengths ({[round(x, 2) for x in lens]})")
no_ik = L.world_pose(sk, step, 0, ik=False)
check(not close([no_ik[6][r][3] for r in range(3)], TOE_TARGET, 1), "without the IK the target would be read as a local offset (the fins)")
L.world_pose(sk, L.Motion(lmt, 4), 0)
check(L.world_pose.miss > 100, f"a target out of reach is reported ({L.world_pose.miss:.0f} cm)")

# ---- the fit rule
check(L.fit(sk, m) == 1.0, "every body track of the motion reaches a joint: fit 100%")
alien = L.Motion(make_lmt({0: (1, [(4, 0, 0, 0, b"\0" * 12), (4, 0, 0, 40, b"\0" * 12)])}), 0)
check(L.fit(sk, alien) == 0.5, "a body track for a joint the model lacks lowers the fit (50%)")

# ---- the game's own files, when this PC has them
game = os.environ.get("RM_RE5_ARCHIVES", r"G:\SteamLibrary\steamapps\common\Resident Evil 5\nativePC_MT\Image\Archive")
wesker = os.path.join(game, "uPl03WeskerCos1.arc")
if os.path.exists(wesker):
    ga = L.Archive(wesker)
    gsk = L.Skeleton(ga.get(ga.find("pl1500", L.KIND_MODEL), L.KIND_MODEL))
    glmt = ga.get(ga.find("pl03action", L.KIND_MOTION_LIST), L.KIND_MOTION_LIST)
    check(len(L.leg_chains(gsk)) == 2, "Wesker's model has two IK legs")
    total = missed = 0
    for idx, frames in L.list_slots(glmt):
        mo = L.Motion(glmt, idx)
        for fr in range(0, mo.frames, max(1, mo.frames // 4)):
            L.world_pose(gsk, mo, fr)
            total += 1
            missed += L.world_pose.miss > 2
    check(total > 400 and missed / total < 0.02,
          f"Wesker's {len(L.list_slots(glmt))} motions: the feet reach their targets ({missed} of {total} frames miss by over 2 cm)")
else:
    print("skip the game's files (not on this PC)")

print(f"{len(FAILS)} failed" if FAILS else "all passed")
sys.exit(1 if FAILS else 0)
