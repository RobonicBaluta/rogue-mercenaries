"""Offline integration check on the PC's stock costumes and the walkthrough swap. No game process required."""
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from move_clip import GAME, ROOT, L  # noqa: E402


def measure(skeleton, motion):
    foot, fist, errors = [], [], []
    for frame in range(motion.frames):
        joints = L.world_pose(skeleton, motion, frame)
        foot.append(tuple(joints[skeleton.index_of[23]][axis][3] for axis in (0, 2)))
        fist.append(tuple(row[3] for row in joints[skeleton.index_of[31]][:3]))
        errors.append(L.world_pose.miss)
    drift = max(math.dist(p, foot[34]) for p in foot[29:40])
    return max(errors), drift, fist


def check(tool, work, outfit, suffix, swapped=False):
    archive = GAME / f"uPl00Chris{suffix}.arc"
    a = L.Archive(archive)
    skin = "chris_" + outfit
    skel = L.Skeleton(a.get(a.find("pl1100" if suffix == "Cos2" else "pl0000", L.KIND_MODEL), L.KIND_MODEL))
    path = a.find("pl00action", L.KIND_MOTION_LIST)
    before = bytearray(a.get(path, L.KIND_MOTION_LIST))
    out = work / "hook.arc"
    command = [tool, "hook", archive, skin, out]
    index = 10
    if swapped:
        index = 18
        before[48:52], before[80:84] = before[80:84], before[48:52]
        edit = work / "swap.rmedit"
        source = work / "swap.lmt"
        source.write_bytes(before)
        subprocess.run([tool, "make", archive, path, source, edit], check=True, stdout=subprocess.PIPE)
        command.append(edit)
    subprocess.run(command, check=True, stdout=subprocess.PIPE)
    e = L.Archive(out)
    name = e.find(f"pl00action_hook{index:02x}", L.KIND_MOTION_LIST)
    edited = e.get(name, L.KIND_MOTION_LIST)
    assert len(before) == len(edited) and L.list_slots(before) == L.list_slots(edited)
    # Whitelist the rotation payloads and the two horizontal toe coordinates only. No duration, root,
    # hit event, camera, scale, other motion or table byte may change.
    header, = struct.unpack_from("<I", before, 8 + index * 4)
    table, count = struct.unpack_from("<II", before, header)
    changed = {i for i, (p, q) in enumerate(zip(before, edited)) if p != q}
    for j in range(count):
        codec, usage, _, bone, _, size, at = struct.unpack_from("<4BfII", before, table + 32 * j)
        if codec == 6 and usage == 0 and 1 <= bone <= 15:
            for p in range(at, at + size, 8):
                changed.difference_update(range(p, p + 7))
        if codec == 9 and usage == 1 and bone == 23:
            for p in range(at, at + size, 16):
                changed.difference_update(range(p, p + 4), range(p + 8, p + 12))
    assert not changed, changed
    original, heavy = L.Motion(before, index), L.Motion(edited, index)
    assert L.fit(skel, heavy) == 1 and not heavy.unknown and heavy.frames == 86
    old_error, old_slide, first = measure(skel, original)
    error, slide, second = measure(skel, heavy)
    print(f"{skin} slot {index:02X}   toe drift {old_slide:.2f} -> {slide:.2f} cm   leg miss {old_error:.2f} -> {error:.2f} cm"
          f"   fist travel F34-40 {math.dist(first[34], first[40]):.1f} -> {math.dist(second[34], second[40]):.1f} cm")
    assert slide < 0.5 and error <= old_error + 0.1
    assert math.dist(first[34], second[34]) < 0.1 and math.dist(second[34], second[40]) < 35
    assert first[0] == second[0] and first[-1] == second[-1]


if __name__ == "__main__":
    tool = ROOT / "build/x64/Release/rm_motionedit.exe"
    with tempfile.TemporaryDirectory() as temp:
        for skin, arc in (("bsaa", "Normal"), ("safari", "Cos1"), ("stars", "Cos2"),
                          ("warrior", "Cos3"), ("heavy_metal", "Cos4")):
            check(tool, Path(temp), skin, arc)
            if arc in ("Normal", "Cos3"):
                check(tool, Path(temp), skin, arc, swapped=True)
