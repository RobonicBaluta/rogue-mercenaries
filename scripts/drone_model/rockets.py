"""Build the two original Nemesis props on the drone's material atlas.

Run python scripts/drone_model/rockets.py from the repo root. Uses the same
local Blender, Albam and read-only skeleton template as the drone. The only
assets packed are the two new meshes and our own textures. Units are cm,
+Z down the barrel. Root at the centre, tube lip +52, projectile nose +32.
"""
import math
from pathlib import Path
import os
import sys

import drone_geometry as geo
import drone_layout as atlas


def lathe(mesh, name, profile, segments=24):
    """Sweep (z, radius, material to next ring) around +Z, including the bore."""
    for (z, radius, swatch), (end, other, _) in zip(profile, profile[1:]):
        x0, y0, x1, y1 = swatch
        def corner(index, front):
            a = math.tau * index / segments
            x, y = math.cos(a), math.sin(a)
            r = other if front else radius
            n = geo.norm((x * (end - z), y * (end - z), radius - other))
            uv = (x0 + 3 + (x1 - x0 - 6) * index / segments, y0 + 3 if front else y1 - 3)
            return ((x * r, y * r, end if front else z), n, uv)
        for i in range(segments):
            corners = [corner(i, False), corner(i+1, False), corner(i+1, True), corner(i, True)]
            mesh.poly(name, corners, corners[0][1])


def build(part):
    m, shadow = geo.Mesh(part), geo.Mesh("shadow")
    steel, dark, olive, gold = atlas.FRAME, atlas.DARK, atlas.BATTERY_REST, atlas.GOLD
    def band(z, end, r, swatch):
        geo.cylinder(m, "ring", (0, 0, z), (0, 0, 1), r, end - z, 24, swatch, steel, steel)
    if part == "tube":
        # Hollow muzzle and flared rear, with two broad saddles above the Gatling.
        lathe(m, part, [(-52,10,steel),(-48,10,steel),(-35,7.8,olive),(38,7.8,steel),
                        (42,9.3,steel),(51,9.3,gold),(52,8.7,steel),(52,6.65,dark),
                        (-52,6.65,steel),(-52,10,None)])
        for z in (-32, 18):
            band(z, z+6, 8.5, dark)
            geo.box(m, "saddle", (-4,-15,z), (4,-5,z+6), steel, z)
            geo.box(m, "clamp", (-7,-16,z-1), (7,-14,z+7), dark, z)
            for x in (-1, 1):
                geo.cylinder(m, "bolt", (x*4, -10, z+3), (x,0,0), 1.65, 1, 8, steel, gold)
        for z in (-45, 28, 33):
            band(z, z+2, 8.45 if z>0 else 9.8, gold)
        for z in range(-20, -4, 3):
            band(z, z+1, 8, steel)
        geo.box(m, "sight", (-1,7,37), (1,12,39), steel, 8)
        geo.box(m, "bead", (-1.1,11,36.8), (1.1,12.5,39.2), gold, 9)
        length, radius, rear = 96, 7.6, -48
    elif part == "round":
        lathe(m, part, [(-32,3.8,steel),(-27,3,steel),(-4,3,dark),(-1,5.9,olive),
                        (13,5.9,steel),(24,3,gold),(32,0.6,None)])
        band(-4, -2, 4.2, gold)
        band(8, 11, 6, gold)
        band(-32, -31, 3.9, dark)
        for j in range(4):
            a = j * math.pi / 2
            c, s = math.cos(a), math.sin(a)
            geo.box(m, "fin", (-.35,2.7,-30), (.35,6.4,-18), steel, j,
                    R=((c,-s,0),(s,c,0),(0,0,1)), pivot=(0,0,0))
        length, radius, rear = 47, 3, -31
    else:
        raise ValueError(part)
    geo.cylinder(shadow, "hull", (0,0,rear), (0,0,1), radius, length, 12, steel, steel, steel)
    shadow.tris = [(n,(a,c,b)) for n,(a,b,c) in shadow.tris]
    origin = (0,0,0)
    return {"visible": geo._index(m, origin), "shadow": geo._index(shadow, origin), "centre_before": origin}


def main():
    from build import run
    import arc_tool
    import pack
    here = Path(__file__).resolve().parent
    work = Path("build/rockets").resolve()
    game = Path(os.environ.get("RE5_GAME", "G:/SteamLibrary/steamapps/common/Resident Evil 5"))
    base = game / "nativePC_MT/Image/Archive/uWp06.arc"
    blender = os.environ.get("BLENDER", "G:/Blender/blender.exe")
    run([sys.executable, str(here / "make_textures.py"), str(work / "tex")], "textures")
    entries = []
    folder = r"pawn\wp\rm\rockets\model"
    paths = {old: folder + "\\tube_" + key for key, old in atlas.TEXTURE_PATHS.items()}
    for part in ("tube", "round"):
        out = work / part
        run([blender,"-b","--python-exit-code","2","--python",str(here / "build_export.py"),
             "--",str(base),str(work / "tex"),str(out),part], "export " + part)
        if part == "tube":
            for key, old in atlas.TEXTURE_PATHS.items():
                entries.append((paths[old],arc_tool.TYPE_TEXTURE,(out / f"drone00_{key}.tex").read_bytes()))
        model, _ = pack.finish_model((out / "drone00.mod").read_bytes())
        model, count = arc_tool.rename_model_textures(model, paths)
        assert count == 3 and set(arc_tool.model_textures(model)) == set(paths.values())
        assert pack.mod_header(model)["num_meshes"] == 2
        entries.append((folder + "\\" + part,arc_tool.TYPE_MODEL,model))
    arc = arc_tool.write_archive(entries)
    version, table = arc_tool.read_table(arc)
    assert version == 7 and len(table) == 5
    for e, (path, kind, value) in zip(table, entries):
        assert (e["path"], e["type"], arc_tool.entry_bytes(arc,e)) == (path,kind,value)
    target = work / "rmRockets.arc"
    target.write_bytes(arc)
    print("Verified", target, len(arc), "bytes")


if __name__ == "__main__":
    main()
