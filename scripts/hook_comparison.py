"""Two synchronised takes in one local Desk video. Requires move_clip.py's Blender setup, PyAV and Pillow.
Run after build_core.ps1. The input archive, private motion list and renders stay on the Desk PC.
"""
import argparse
import datetime
import json
from pathlib import Path
import subprocess
import tempfile

import av
from PIL import Image, ImageDraw, ImageFont

from move_clip import BLENDER, GAME, ROOT, L

OUTFITS = {
    "bsaa": ("Normal", "pl0000", "BSAA"),
    "safari": ("Cos1", "pl0000", "Safari"),
    "stars": ("Cos2", "pl1100", "S.T.A.R.S."),
    "warrior": ("Cos3", "pl0000", "Warrior"),
    "heavy_metal": ("Cos4", "pl0000", "Heavy Metal"),
    "gunslinger": ("Cos1", "pl0000", "Western Gunslinger"),
    "re6": ("Cos2", "pl1100", "RE6"),
}
SIZE = 600


def outfit_archive(outfit, suffix):
    """Use the same archive name and allowed sizes as the mod loader, including costume replacements."""
    data = json.loads((ROOT / "configs/characters.json").read_text(encoding="utf-8"))
    chris = next(c for c in data["characters"] if c["id"] == "chris")
    skin = next(s for s in chris["skins"] if s["id"] == "chris_" + outfit)
    if "mod" not in skin:
        return GAME / f"uPl00Chris{suffix}.arc"
    archive = skin["mod"]["files"][0]
    sizes = archive.get("sizes", [archive.get("size")])
    mods = GAME.parents[2] / "RogueMercenaries/mods"
    for candidate in sorted(mods.rglob(archive["name"])):
        if candidate.stat().st_size in sizes:
            return candidate
    raise SystemExit(f"{skin['name']} is not installed under {mods}")


def render(folder, archive, model, edited, entry, slot):
    job = {"out": str(folder), "size": SIZE, "step": 1, "lock_camera": True, "clips": [
        {"tag": tag, "arc": str(archive), "model": model, "list_arc": str(source), "list": name,
         "motions": [index], "poster": 37, "yaw": 40, "elev": 9}
        for tag, source, name, index in (("original", archive, "pl00action", 10), ("heavy", edited, entry, slot))
    ]}
    script = ROOT / "scripts/workshop_pictures/move_clip_blender.py"
    args = folder / "job.json"
    args.write_text(json.dumps(job), encoding="utf-8")
    result = subprocess.run([BLENDER, "-b", "--python", str(script), "--", str(args)], capture_output=True,
                            text=True, encoding="utf-8", errors="replace")
    clips = [json.loads(line[5:]) for line in result.stdout.splitlines() if line.startswith("CLIP ")]
    if result.returncode or len(clips) != 2:
        raise RuntimeError((result.stdout + result.stderr)[-3000:])
    for clip in clips:
        if clip["fit"] != [1.0] or clip["unknown_tracks"] or clip["clip_frames"] != 86 or clip["fps"] != 60:
            raise ValueError(f"Unexpected animation data {clip}")
    return clips


def compose(folder, output, label):
    # A single video clock. All frames are seekable keyframes, including in the Desk's standalone player.
    bold = ImageFont.truetype("arialbd.ttf", 24)
    small = ImageFont.truetype("arialbd.ttf", 18)
    mono = ImageFont.truetype("consolab.ttf", 22)
    width, height = SIZE * 2, SIZE + 132
    ink, sand, gold = "#141513", "#f0e9d8", "#f0b755"
    with av.open(str(folder / "original.mp4")) as a, av.open(str(folder / "heavy.mp4")) as b, \
            av.open(str(output.with_suffix(".mp4")), "w", options={"movflags": "+faststart"}) as video:
        stream = video.add_stream("libx264", rate=60)
        stream.width, stream.height, stream.pix_fmt = width, height, "yuv420p"
        stream.options = {"crf": "17", "g": "1"}
        count = 0
        for i, (left, right) in enumerate(zip(a.decode(video=0), b.decode(video=0), strict=True)):
            frame = Image.new("RGB", (width, height), ink)
            frame.paste(left.to_image(), (0, 54))
            frame.paste(right.to_image(), (SIZE, 54))
            draw = ImageDraw.Draw(frame)
            draw.line((SIZE, 0, SIZE, 54 + SIZE), fill="#494539", width=2)
            for x, name, colour in ((0, "ORIGINAL", sand), (SIZE, "HEAVY CONTACT", gold)):
                draw.text((x + 25, 27), name, fill=colour, font=bold, anchor="lm")
                draw.text((x + SIZE - 24, 27), "CHRIS   /   " + label.upper(), fill="#b9b5a9", font=small, anchor="rm")
            y = height - 23
            phase = "COIL" if i < 24 else "DRIVE" if i < 34 else "CONTACT" if i <= 40 else "RETURN TO GUARD"
            draw.text((25, y - 28), phase, fill=gold, font=small, anchor="lm")
            draw.text((width - 25, y - 28), f"F {i:02} / 85", fill=sand, font=mono, anchor="rm")
            def x_at(n):
                return 26 + round((width - 52) * n / 85)
            draw.line((26, y, width - 26, y), fill="#4e4c44", width=4)
            draw.line((x_at(34), y, x_at(40), y), fill="#93652c", width=8)
            draw.line((26, y, x_at(i), y), fill=gold, width=4)
            for n in (24, 34, 40):
                draw.line((x_at(n), y - 6, x_at(n), y + 6), fill=sand, width=2)
            draw.ellipse((x_at(i) - 7, y - 7, x_at(i) + 7, y + 7), fill=sand)
            if i == 38:
                frame.save(output.with_suffix(".jpg"), quality=95)
            for packet in stream.encode(av.VideoFrame.from_image(frame)):
                video.mux(packet)
            count += 1
        for packet in stream.encode():
            video.mux(packet)
        if count != 86:
            raise ValueError(f"Only {count} frames rendered")
    return [width, height]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("outfit", choices=OUTFITS, default="bsaa", nargs="?")
    parser.add_argument("--out", type=Path, default=ROOT / "build/moves")
    parser.add_argument("--edit", type=Path, help="include the optional Hook/Straight swap")
    args = parser.parse_args()
    args.out.mkdir(exist_ok=True, parents=True)
    tag = "chris-hook-comparison-" + args.outfit.replace("_", "-")
    output = args.out / tag
    suffix, model, label = OUTFITS[args.outfit]
    archive = outfit_archive(args.outfit, suffix)
    tool = ROOT / "build/x64/Release/rm_motionedit.exe"
    with tempfile.TemporaryDirectory() as work:
        folder = Path(work)
        edited = folder / "hook.arc"
        cmd = [tool, "hook", archive, "chris_" + args.outfit, edited]
        subprocess.run(cmd + ([args.edit] if args.edit else []), check=True)
        entries = L.Archive(edited).names(L.KIND_MOTION_LIST)
        entry, = [e for e in entries if e.endswith(("_hook0a", "_hook12"))]
        slot = int(entry[-2:], 16)
        original, heavy = render(folder, archive, model, edited, entry, slot)
        size = compose(folder, output, label)
    info = dict(heavy, tag=tag, title="Hook  /  Original and heavy contact", character="Chris • " + label,
                size=size, poster_frame=38, original=original, names=["Hook"], made=datetime.datetime.now().isoformat(timespec="seconds"),
                command=f"python scripts/hook_comparison.py {args.outfit}" + (f' --edit "{args.edit}"' if args.edit else ""),
                video=tag + ".mp4", poster_file=tag + ".jpg")
    output.with_suffix(".json").write_text(json.dumps(info, indent=1), encoding="utf-8")
    print(f"{output}.mp4, fit {heavy['fit']}, max leg miss {original['leg_miss_cm']} -> {heavy['leg_miss_cm']} cm")


if __name__ == "__main__":
    main()
