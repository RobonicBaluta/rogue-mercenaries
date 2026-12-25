"""Rebuild rmDrone.arc from scratch and prove it, in one command (system Python 3 with numpy and Pillow). The partner's drone
in online co-op (desk drone-flight-modes-and-a-drone-you-can-s): a stand-in cinewhoop in the mod's colours, shipped as
configs/models/rmDrone.arc (adapters/re5/src/drone_flight.h kArchive, kModel); copy WORK/out/rmDrone.arc there after a rebuild.

  python build.py [--game "G:/SteamLibrary/steamapps/common/Resident Evil 5"] [--blender G:/Blender/blender.exe]
                  [--work DIR]

Steps (each stops the build when it fails):
  1. make_textures.py   paint the colour / normal / mask maps (DDS, every mip)               -> WORK/work/tex
  2. build_export.py    Blender + Albam: import the grenade (uWp06.arc, read only), put the
                        drone's meshes and textures on its skeleton and materials, export     -> WORK/work/export
  3. pack.py            finish the model (texture fields, groups, unused UV), pack the arc,
                        read it back and check every entry                                   -> WORK/out/rmDrone.arc
  4. verify_render.py   Blender + Albam: fresh import of rmDrone.arc, checks, comparison with
                        the grenade's model, three preview renders                           -> WORK/preview/*.png,
                                                                                                WORK/work/verify_report.json
WORK defaults to build/drone_model (git-ignored). Nothing is written into the game's folder.
"""
import argparse
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def run(cmd, label):
    print(f"==== {label}: {' '.join(cmd)}", flush=True)
    res = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    keep = ("BUILD", "TEXTURE", "PACK", "VERIFY", "COMPARE", "ALBAM", "Error", "Traceback", "  File", "Saved:")
    for line in (res.stdout + res.stderr).splitlines():
        if line.strip().startswith(keep) or "Error" in line:
            print(line)
    if res.returncode != 0:
        print(res.stdout[-4000:])
        print(res.stderr[-4000:])
        raise SystemExit(f"{label} failed (exit {res.returncode})")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--game", default="G:/SteamLibrary/steamapps/common/Resident Evil 5")
    ap.add_argument("--blender", default=os.environ.get("BLENDER", "G:/Blender/blender.exe"))
    ap.add_argument("--work", default=os.path.join(os.path.dirname(os.path.dirname(HERE)), "build", "drone_model"))
    a = ap.parse_args()
    base_arc = os.path.join(a.game, "nativePC_MT", "Image", "Archive", "uWp06.arc")
    if not os.path.isfile(base_arc):
        raise SystemExit(f"no {base_arc}")
    work = os.path.abspath(a.work)
    tex_dir = os.path.join(work, "work", "tex")
    export_dir = os.path.join(work, "work", "export")
    out_arc = os.path.join(work, "out", "rmDrone.arc")
    preview = os.path.join(work, "preview")
    report = os.path.join(work, "work", "verify_report.json")
    # The user's own preferences (not --factory-startup): that is where the Albam extension is enabled.
    blender = [a.blender, "-b", "--python-exit-code", "2", "--python"]
    run([sys.executable, os.path.join(HERE, "make_textures.py"), tex_dir], "textures")
    run(blender + [os.path.join(HERE, "build_export.py"), "--", base_arc, tex_dir, export_dir], "build + Albam export")
    run([sys.executable, os.path.join(HERE, "pack.py"), export_dir, out_arc], "pack + check")
    run(blender + [os.path.join(HERE, "verify_render.py"), "--", out_arc, base_arc, preview, report],
        "Albam re-import, compare, previews")
    print(f"==== done: {out_arc} ({os.path.getsize(out_arc)} bytes); previews in {preview}; report {report}")


if __name__ == "__main__":
    main()
