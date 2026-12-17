"""Map pictures for a workshop page: each stage's menu picture (configs/map_pictures.json: archive, entry, rect) cut from
the player's own game files and saved as s<stage>.jpg.

    python -I scripts/workshop_pictures/map_pictures.py OUT_DIR STAGE... [--game "<RE5 folder>"] [--size 720]

Run from the repo root (it calls scripts/arc_extract.py and scripts/re5tex.py). Needs Pillow.
"""
import argparse
import json
import os
import subprocess
import sys

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("out")
    ap.add_argument("stages", nargs="+", help="stage keys as map_pictures.json has them (1, 105, 113, ...)")
    ap.add_argument("--game", default=r"G:\SteamLibrary\steamapps\common\Resident Evil 5")
    ap.add_argument("--size", type=int, default=720, help="the longest side")
    a = ap.parse_args()
    archives = os.path.join(a.game, "nativePC_MT", "Image", "Archive")
    pics = json.load(open(os.path.join(ROOT, "configs", "map_pictures.json"), encoding="utf-8"))["pictures"]
    tmp = os.path.join(a.out, "_x")
    os.makedirs(tmp, exist_ok=True)
    for s in a.stages:
        p = pics[s]
        if "file" in p:  # a picture of ours, not one of the game's
            im = Image.open(os.path.join(ROOT, "configs", "map_pictures", p["file"])).convert("RGB")
            im.thumbnail((a.size, a.size))
            im.save(os.path.join(a.out, f"s{s}.jpg"), quality=84)
            print(s, p["picture"], im.size)
            continue
        subprocess.run([sys.executable, os.path.join(ROOT, "scripts", "arc_extract.py"), os.path.join(archives, p["archive"]), "241f5deb",
                        "--out", tmp], check=True, capture_output=True)
        name = p["entry"].replace("\\", "_") + ".241f5deb"
        png = os.path.join(tmp, name + ".png")
        subprocess.run([sys.executable, os.path.join(ROOT, "scripts", "re5tex.py"), "topng", os.path.join(tmp, name), png], check=True,
                       capture_output=True)
        im = Image.open(png).convert("RGB").crop(tuple(p["rect"]))
        im.thumbnail((a.size, a.size))
        im.save(os.path.join(a.out, f"s{s}.jpg"), quality=84)
        print(s, p["picture"], im.size)


if __name__ == "__main__":
    main()
