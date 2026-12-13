"""A move previewed on the real model: a short looping clip of an RE5 motion on a character's own model, rendered in
Blender from the player's own game files (the desk card moves-previewed-on-the-real-model; the user's pick on the Next
Improvements workshop, A2: "on the real model, moving").

    python scripts/move_clip.py wesker 0x0a                      Wesker's Panther Fang (pl03action slot 0x0A)
    python scripts/move_clip.py wesker "Cobra Strike"            by its name in research/motion-lists.md
    python scripts/move_clip.py wesker 0x16 0x17 0x18            several motions, one after another, in one clip
    python scripts/move_clip.py wesker 0x4b --list uEm80.arc@em80   a borrowed motion: the boss Wesker's, on the player
    python scripts/move_clip.py uroboros-wesker 0x04 --arm em8c_atk:0x08   with the tentacle arm linked to the body
    python scripts/move_clip.py --slots wesker [--list ARC@LIST]  a list's used slots, frames and names

Options: --model ARC@MODEL (a skin or any model), --frames A-B (part of a motion, 60 a second), --in-place (no travel),
--yaw DEG (35: from the front turned right; 90 side, 180 back), --elev DEG (10), --size PX (480), --wide (16:9),
--step N (2: 30 fps; 1 for every frame), --poster FRAME, --name TAG, --title TEXT, --out DIR (build/moves),
--sheet (a 6-still contact sheet beside it, to check a clip without playing it), --game DIR, --blender EXE.

Writes OUT/TAG.mp4 (H.264, loops on a page with <video autoplay muted loop playsinline>), OUT/TAG.jpg (its poster)
and OUT/TAG.json (what it shows: model, list, motions, names, frames, the fit, the legs' IK miss). Rogue Desk's Moves
tab lists build/moves. The clips are the player's own game files rendered: they stay on this PC and the user's private
pages, never in git or a package (build/ is git-ignored).
"""
from __future__ import annotations

import argparse
import datetime as dt
import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts" / "workshop_pictures"))
import lmt_read as L  # noqa: E402

GAME = Path(os.environ.get("RM_RE5_ARCHIVES", r"G:\SteamLibrary\steamapps\common\Resident Evil 5\nativePC_MT\Image\Archive"))
BLENDER = os.environ.get("RM_BLENDER", r"G:\Blender\blender.exe")
OUT = ROOT / "build" / "moves"

# Each character's own archive, model and action list (the base costume; --model for a skin).
CHARACTERS = {
    "chris": ("uPl00ChrisNormal.arc", "pl0000", "pl00action", "Chris"),
    "sheva": ("uPl01ShebaNormal.arc", "pl0100", "pl01action", "Sheva"),
    "jill": ("uPl02JillCos1.arc", "pl0200", "pl02action", "Jill"),
    "wesker": ("uPl03WeskerCos1.arc", "pl1500", "pl03action", "Wesker"),
    "josh": ("uPl04Josh.arc", "em8800", "pl00action", "Josh"),
    "excella": ("uPl05ExcellaNormal.arc", "pl1e00", "pl05action", "Excella"),
    "barry": ("uPl06BarryNormal.arc", "pl1c00", "pl06action", "Barry"),
    "rebecca": ("uPl07RebeccaNormal.arc", "pl1d00", "pl07action", "Rebecca"),
    "boss-wesker": ("uEm80.arc", "em8000", "em80", "Boss Wesker"),
    "uroboros-wesker": ("uEm82.arc", "em8200", "em82atk", "Uroboros Wesker"),
    "midnight-wesker": ("uPl03WeskerCos2.arc", "pl1600", "pl03action", "Midnight Wesker"),
    "boss-jill": ("uEm84.arc", "pl0800", "em84atk", "Boss Jill"),
}
# Uroboros Wesker's arm (uEm8c) takes these joints from his body each frame (motion_sheet.py's ARM_LINKS: the game's
# ConstraintJointToJoint on each, arm bone id -> body bone id).
ARM = ("uEm8c.arc", "em8c00")
ARM_LINKS = {1: 1, 2: 2, 5: 5, 6: 237, 10: 10, 11: 11, 12: 12}


def archive_path(name: str, game: Path) -> Path:
    p = Path(name)
    return p if p.is_absolute() else game / name


def split_ref(ref: str, default_arc: str) -> tuple[str, str]:
    """'ARC@ENTRY' or 'ENTRY' (in the default archive)."""
    if "@" in ref:
        arc, entry = ref.rsplit("@", 1)
        return arc, entry
    if ref.lower().endswith(".arc"):
        return ref, ""
    return default_arc, ref


def motion_names() -> dict[str, dict[int, str]]:
    """research/motion-lists.md's names: list short name -> {slot: name}."""
    path = ROOT / "research" / "motion-lists.md"
    out: dict[str, dict[int, str]] = {}
    if not path.exists():
        return out
    current = None
    for line in path.read_text(encoding="utf-8").splitlines():
        m = re.match(r"^## (\S+):", line)
        if m:
            current = out.setdefault(m.group(1).lower(), {})
            continue
        m = re.match(r"^\|\s*\d+\s*\|\s*(0x[0-9A-Fa-f]+)\s*\|\s*\d+\s*\|\s*([^|]*)\|", line)
        if m and current is not None and m.group(2).strip():
            current[int(m.group(1), 16)] = m.group(2).strip()
    return out


def short(entry: str) -> str:
    return entry.replace("/", "\\").rsplit("\\", 1)[-1].lower()


def parse_motion(text: str, names: dict[int, str]) -> int:
    t = text.strip()
    if re.fullmatch(r"(0x)?[0-9a-fA-F]{1,3}", t):
        return int(t, 16)
    hits = [i for i, n in names.items() if n.lower() == t.lower()] or \
        [i for i, n in names.items() if t.lower() in n.lower()]
    if len(hits) == 1:
        return hits[0]
    if not hits:
        raise SystemExit(f"no motion named {text!r} in this list (hex slots work too: --slots lists them)")
    raise SystemExit(f"{text!r} names {len(hits)} motions: " + ", ".join(f"{i:#04x} {names[i]}" for i in hits))


def slug(text: str) -> str:
    return re.sub(r"[^a-z0-9]+", "-", text.lower()).strip("-")[:60] or "clip"


def resolve(args) -> dict:
    game = Path(args.game) if args.game else GAME
    who = args.character.lower()
    if who in CHARACTERS:
        arc, model, lst, label = CHARACTERS[who]
    else:
        arc, model, lst, label = who if who.endswith(".arc") else who + ".arc", "", "", Path(who).stem
    if args.model:
        arc, model = split_ref(args.model, arc)
    list_arc, lst = split_ref(args.list, arc) if args.list else (arc, lst)
    a = L.Archive(str(archive_path(arc, game)))
    if not model:
        # An archive by name: its character is the pawn model with the most bones (uEm82.arc's first is em4001, a prop).
        models = [n for n in a.names(L.KIND_MODEL) if n.lower().startswith("pawn\\")]
        if not models:
            raise SystemExit(f"{arc} holds no pawn model: name one with --model {arc}@MODEL")
        model = max(models, key=lambda n: L.Skeleton(a.get(n, L.KIND_MODEL)).count)
        if len(models) > 1:
            print(f"model: {short(model)}, the most bones of {arc}'s {len(models)} (another: --model {arc}@MODEL)")
    model_entry = a.find(model, L.KIND_MODEL)
    la = L.Archive(str(archive_path(list_arc, game)))
    if not lst:
        lists = la.names(L.KIND_MOTION_LIST)
        raise SystemExit(f"name the motion list with --list {list_arc}@LIST: {', '.join(short(n) for n in lists)}")
    list_entry = la.find(lst, L.KIND_MOTION_LIST)
    return {"game": game, "arc": arc, "model": model_entry, "list_arc": list_arc, "list": list_entry, "label": label,
            "skel": L.Skeleton(a.get(model_entry, L.KIND_MODEL)), "lmt": la.get(list_entry, L.KIND_MOTION_LIST)}


def show_slots(r: dict) -> None:
    names = motion_names().get(short(r["list"]), {})
    print(f"{r['list']} in {r['list_arc']} (model {r['model']}): slot, frames, fit on the model, name")
    for idx, frames in L.list_slots(r["lmt"]):
        fit = L.fit(r["skel"], L.Motion(r["lmt"], idx))
        print(f"  {idx:#04x}  {frames:4d}  {fit:4.0%}  {names.get(idx, '')}")


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0], formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("character", help="chris, sheva, jill, wesker, josh, excella, barry, rebecca, boss-wesker, "
                                      "uroboros-wesker, midnight-wesker, boss-jill, or an archive name")
    ap.add_argument("motions", nargs="*", help="slots in hex (0x0a) or names from research/motion-lists.md")
    ap.add_argument("--slots", action="store_true", help="list the list's used slots and stop")
    ap.add_argument("--list", help="ARC@LIST: a list from another archive (a borrowed motion)")
    ap.add_argument("--model", help="ARC@MODEL: another model (a skin, an enemy)")
    ap.add_argument("--arm", help="LIST:SLOT[,SLOT]: Uroboros Wesker's arm (uEm8c.arc) linked to the body")
    ap.add_argument("--frames", help="A-B: only these frames of each motion")
    ap.add_argument("--in-place", action="store_true", help="no travel: the root motion's sideways part dropped")
    ap.add_argument("--yaw", type=float, default=35.0)
    ap.add_argument("--elev", type=float, default=10.0)
    ap.add_argument("--size", type=int, default=480)
    ap.add_argument("--wide", action="store_true", help="16:9, --size high")
    ap.add_argument("--step", type=int, default=2, help="render every Nth frame (2: 30 fps)")
    ap.add_argument("--poster", type=int, help="the poster's frame (default: the clip's middle)")
    ap.add_argument("--name", help="the files' name (default: character-list-slots)")
    ap.add_argument("--title", help="what the desk and pages call it (default: the motion's name)")
    ap.add_argument("--out", default=str(OUT))
    ap.add_argument("--sheet", action="store_true", help="also a 6-still contact sheet, TAG.sheet.jpg")
    ap.add_argument("--game", help="the game's nativePC_MT\\Image\\Archive folder")
    ap.add_argument("--blender", default=BLENDER)
    args = ap.parse_args(argv)
    try:
        r = resolve(args)
    except (KeyError, ValueError, LookupError, OSError) as e:
        raise SystemExit(f"move_clip: {e.args[0] if e.args else e}")
    if args.slots:
        show_slots(r)
        return 0
    if not args.motions:
        ap.error("name at least one motion (or --slots to list them)")
    names = motion_names().get(short(r["list"]), {})
    motions = [parse_motion(m, names) for m in args.motions]
    for idx in motions:
        try:
            m = L.Motion(r["lmt"], idx)  # an empty slot or a wrong list stops here, before Blender starts
        except (LookupError, ValueError) as e:
            raise SystemExit(f"move_clip: {e}")
        fit = L.fit(r["skel"], m)
        if fit < 0.95 and args.list:  # a model's own lists need no fit (the game checks borrowed ones)
            print(f"warning: {idx:#04x} reaches {fit:.0%} of its body joints on {short(r['model'])}: the game refuses "
                  f"a borrowed motion under 95% (re5-new-move), and the clip will tear where joints are missing")
    out = Path(os.path.abspath(args.out))  # Blender puts a relative path on C:\'s root; abspath, not resolve: G: is a subst
    out.mkdir(parents=True, exist_ok=True)
    tag = slug(args.name) if args.name else slug(f"{args.character}-{short(r['list'])}-" + "-".join(f"{i:02x}" for i in motions))
    clip = {"tag": tag, "arc": str(archive_path(r["arc"], r["game"])), "model": r["model"],
            "list_arc": str(archive_path(r["list_arc"], r["game"])), "list": r["list"], "motions": motions,
            "in_place": args.in_place, "yaw": args.yaw, "elev": args.elev}
    if args.frames:
        a, _, b = args.frames.partition("-")
        try:
            lo, hi = int(a), int(b or a)
        except ValueError:
            raise SystemExit(f"move_clip: --frames {args.frames}: two frame numbers, A-B")
        for idx in motions:
            n = L.Motion(r["lmt"], idx).frames
            if not 0 <= lo <= hi or lo >= n:
                raise SystemExit(f"move_clip: --frames {args.frames}: {idx:#04x} has frames 0-{n - 1}")
        clip["frames"] = [lo, hi]
    if args.poster is not None:
        clip["poster"] = args.poster
    if args.wide:
        clip["height"] = args.size - args.size % 2
        clip["width"] = round(args.size * 16 / 9 / 2) * 2
    arm_names = {}
    if args.arm:
        lst, _, slots = args.arm.partition(":")
        arm_arc = L.Archive(str(archive_path(ARM[0], r["game"])))
        arm_list = arm_arc.find(lst, L.KIND_MOTION_LIST)
        arm_names = motion_names().get(short(arm_list), {})
        clip["arm"] = {"arc": str(archive_path(ARM[0], r["game"])), "model": ARM[1], "list": arm_list,
                       "motions": [parse_motion(s, arm_names) for s in slots.split(",") if s.strip()],
                       "links": {str(k): v for k, v in ARM_LINKS.items()}}
    job = {"out": str(out), "size": args.size, "step": max(1, args.step), "check": 6 if args.sheet else 0,
           "clips": [clip]}
    with tempfile.NamedTemporaryFile("w", suffix=".json", delete=False, encoding="utf-8") as f:
        json.dump(job, f)
        job_path = f.name
    script = ROOT / "scripts" / "workshop_pictures" / "move_clip_blender.py"
    try:
        p = subprocess.run([args.blender, "-b", "--python", str(script), "--",
                            job_path], capture_output=True, text=True, encoding="utf-8", errors="replace")
    finally:
        os.unlink(job_path)
    infos = [json.loads(line[5:]) for line in p.stdout.splitlines() if line.startswith("CLIP ")]
    if p.returncode != 0 or not infos:
        tail = "\n".join((p.stdout + p.stderr).splitlines()[-30:])
        print(tail)
        print(f"Blender failed (exit {p.returncode})")
        return 1
    info = infos[0]
    info["names"] = [names.get(i, "") for i in motions]
    if clip.get("arm"):
        info["arm"]["names"] = [arm_names.get(i, "") for i in clip["arm"]["motions"]]
    info["character"] = r["label"]
    info["title"] = args.title or " + ".join(n or f"{i:#04x}" for n, i in zip(info["names"], motions))
    info["made"] = dt.datetime.now().isoformat(timespec="seconds")
    info["command"] = "python scripts/move_clip.py " + " ".join(
        f'"{a}"' if (" " in a or not a) else a for a in (argv if argv is not None else sys.argv[1:]))
    info["video"], info["poster_file"] = tag + ".mp4", tag + ".jpg"
    (out / f"{tag}.json").write_text(json.dumps(info, indent=1), encoding="utf-8")
    if args.sheet:
        make_sheet(out, tag, info)
    mp4 = out / f"{tag}.mp4"
    print(f"wrote {mp4} ({mp4.stat().st_size // 1024} KB, {info['seconds']} s, {info['clip_frames']} frames, "
          f"rendered in {info['render_seconds']} s), {tag}.jpg, {tag}.json")
    print(f"  {info['character']}: {info['title']}; fit {info['fit']}; legs' IK miss {info['leg_miss_cm']} cm")
    return 0


def make_sheet(out: Path, tag: str, info: dict) -> None:
    from PIL import Image
    files = [out / name for name, _ in info.get("checks", [])]
    ims = [Image.open(f) for f in files if f.exists()]
    if not ims:
        return
    w, h = ims[0].size
    cols = 3
    rows = (len(ims) + cols - 1) // cols
    sheet = Image.new("RGB", (w * cols, h * rows))
    for k, im in enumerate(ims):
        sheet.paste(im, ((k % cols) * w, (k // cols) * h))
    sheet.thumbnail((1200, 1200))
    sheet.save(out / f"{tag}.sheet.jpg", quality=85)
    for f in files:
        f.unlink(missing_ok=True)
    print(f"  sheet: {out / (tag + '.sheet.jpg')} (frames {', '.join(str(fr) for _, fr in info['checks'])})")


if __name__ == "__main__":
    sys.exit(main())
