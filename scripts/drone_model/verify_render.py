"""Blender (headless) with Albam: open rmDrone.arc as a fresh import and check it, compare its model with the grenade's,
and render three previews.

  blender -b --python-exit-code 2 --python verify_render.py -- DRONE_ARC BASE_ARC PREVIEW_DIR REPORT_JSON

Checks (any failure raises, so Blender exits 2): Albam imports the model with no error lines and both meshes; the
bounding box in the game's space is ~40 x 11 x 40 cm around the origin; up is +Y (the battery's decal on top, facing up)
and the front is +Z (the lens there, looking forward and 25 degrees up); the triangle count; every texture path the
model names is the drone's own and was found in the archive; the visible mesh winds as its normals face and the shadow
hull the other way (as the grenade's casters do).
"""
import contextlib
import io
import json
import math
import os
import struct
import sys

import bpy
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import albam_util as au  # noqa: E402
import arc_tool  # noqa: E402
import drone_layout as L  # noqa: E402
import mod_dump  # noqa: E402
import tex_tool  # noqa: E402

args = sys.argv[sys.argv.index("--") + 1:]
drone_arc, base_arc, preview_dir, report_path = (os.path.abspath(a) for a in args[:4])
os.makedirs(preview_dir, exist_ok=True)
report = {"archive": drone_arc, "checks": {}, "differences_from_base": []}
failures = []


def check(name, ok, detail):
    report["checks"][name] = {"ok": bool(ok), "detail": detail}
    print(("VERIFY ok   " if ok else "VERIFY FAIL ") + name + ": " + str(detail))
    if not ok:
        failures.append(name)


# ---- 1. fresh import with Albam ----
au.clear_scene()
log = io.StringIO()
with contextlib.redirect_stdout(log):
    root, vf = au.import_model(drone_arc, "drone00.mod")
albam_lines = [line for line in log.getvalue().splitlines() if line.strip()]
for line in albam_lines:
    print("ALBAM", line)
bad = [line for line in albam_lines if "error" in line.lower() or "not found" in line.lower()]
check("albam import without errors", not bad, {"model": vf.relative_path, "albam_output": albam_lines})

objs = sorted(au.mesh_objects(root), key=lambda o: o.name)
check("both meshes imported", len(objs) == 2, [o.name for o in objs])
by_material = {}
for o in objs:
    mat = o.data.materials[0] if o.data.materials else None
    images = []
    if mat and mat.node_tree:
        for n in mat.node_tree.nodes:
            if n.type == "TEX_IMAGE" and n.image:
                images.append({"socket": n.outputs["Color"].links[0].to_socket.name if n.outputs["Color"].links else None,
                               "path": n.image.albam_asset.relative_path,
                               "found": bool(n.image.packed_file and len(n.image.packed_file.data) > 128),
                               "size": list(n.image.size)})
    by_material[o.name] = {"material": mat.name if mat else None, "images": images}
textured = [o for o in objs if by_material[o.name]["images"]]
casters = [o for o in objs if not by_material[o.name]["images"]]
check("one textured mesh and one untextured shadow hull", len(textured) == 1 and len(casters) == 1, by_material)
paths = [i["path"] for i in by_material[textured[0].name]["images"]] if textured else []
want = sorted(p + ".tex" for p in L.TEXTURE_PATHS.values())
check("textures named are the drone's own and were found in the archive",
      sorted(paths) == want and all(i["found"] for i in by_material[textured[0].name]["images"]), paths)

# ---- 2. geometry in the game's space ----
vis_game, vis_tris, vis_agree, vis_total = au.game_space_geometry(textured)
sh_game, sh_tris, sh_agree, sh_total = au.game_space_geometry(casters)
lo, hi = vis_game.min(0), vis_game.max(0)
size = hi - lo
report["bbox_game_cm"] = {"min": lo.round(3).tolist(), "max": hi.round(3).tolist(), "size": size.round(3).tolist()}
check("bounding box ~40 x 11 x 40 cm (x, y, z) around the origin",
      abs(size[0] - 40) < 1.0 and abs(size[2] - 40) < 1.0 and 10.0 <= size[1] <= 12.0 and np.all(np.abs((lo + hi) / 2) < 0.05),
      report["bbox_game_cm"])
check("triangle count under 3000", vis_total + sh_total < 3000,
      {"visible": vis_total, "shadow_hull": sh_total, "total": vis_total + sh_total})
check("visible mesh winds as its normals face", vis_agree == vis_total, f"{vis_agree} of {vis_total}")
check("shadow hull winds against its normals (as the grenade's casters)", sh_agree == 0, f"{sh_agree} of {sh_total} agree")


def loops_in_rect(obj, rect):
    """Game-space positions and normals of the loops whose UV falls in an atlas rect (image pixels)."""
    me = obj.data
    uv = me.uv_layers[0].data
    normals = np.zeros((len(me.loops), 3))
    me.corner_normals.foreach_get("vector", normals.ravel())
    pos, nor = [], []
    for li, loop in enumerate(me.loops):
        u, v = uv[li].uv
        px, py = u * L.TEX, (1.0 - v) * L.TEX
        if rect[0] <= px <= rect[2] and rect[1] <= py <= rect[3]:
            co = me.vertices[loop.vertex_index].co
            pos.append(au.to_game(co))
            n = normals[li]
            nor.append((n[0], n[2], -n[1]))
    return np.array(pos), np.array(nor)


lens_p, lens_n = loops_in_rect(textured[0], L.LENS)
decal_p, decal_n = loops_in_rect(textured[0], L.DECAL)
ant_p, _ = loops_in_rect(textured[0], L.DARK)
lens_axis = lens_n.mean(0) / np.linalg.norm(lens_n.mean(0))
tilt = math.degrees(math.atan2(lens_axis[1], lens_axis[2]))
report["axes"] = {"lens_centre": lens_p.mean(0).round(2).tolist(), "lens_facing": lens_axis.round(3).tolist(),
                  "lens_tilt_up_deg": round(tilt, 1), "decal_centre": decal_p.mean(0).round(2).tolist(),
                  "decal_facing": (decal_n.mean(0) / np.linalg.norm(decal_n.mean(0))).round(3).tolist()}
check("front is +Z: the camera pod's lens sits at +Z, faces +Z tilted ~25 degrees up",
      lens_p.mean(0)[2] > 5 and lens_axis[2] > 0.8 and 20 <= tilt <= 30, report["axes"])
check("up is +Y: the battery's top decal is the highest face and faces +Y",
      decal_p.mean(0)[1] > 4 and report["axes"]["decal_facing"][1] > 0.99, report["axes"])

# ---- 3. compare with the grenade's model ----
base_data = open(base_arc, "rb").read()
_, base_table = arc_tool.read_table(base_data)
base_mod = arc_tool.entry_bytes(base_data, next(e for e in base_table if e["path"].lower() == L.BASE_MODEL_PATH.lower()
                                                 and e["type"] == arc_tool.TYPE_MODEL))
drone_data = open(drone_arc, "rb").read()
_, drone_table = arc_tool.read_table(drone_data)
drone_mod = arc_tool.entry_bytes(drone_data, next(e for e in drone_table if e["type"] == arc_tool.TYPE_MODEL))
_, bd = mod_dump.describe(base_mod)
_, dd = mod_dump.describe(drone_mod)
comp = {}


def same(name, a, b, note=""):
    comp[name] = {"base": a, "drone": b, "same": a == b}
    if a != b:
        report["differences_from_base"].append({"what": name, "base": a, "drone": b, "note": note})


same("version", bd["header"]["version"], dd["header"]["version"])
same("revision", bd["header"]["revision"], dd["header"]["revision"])
same("bone count", bd["header"]["num_bones"], dd["header"]["num_bones"])
same("bones (hierarchy)", bd["bones"], dd["bones"])
same("bones (parent-space matrices)", bd["parent_space_matrices"], dd["parent_space_matrices"])
same("bones (inverse bind matrices)", bd["inverse_bind_matrices"], dd["inverse_bind_matrices"])
same("bone map", bd["bone_map_nonff"], dd["bone_map_nonff"])
same("bone palettes", bd["bone_palettes"], dd["bone_palettes"], "the drone is weighted to bone 1 only (the grenade's lever used bone 2)")
same("material count", bd["header"]["num_materials"], dd["header"]["num_materials"])
for i, (mb, md) in enumerate(zip(bd["materials"], dd["materials"])):
    same(f"material {i} (every field: shader technique, pipeline, flags, map slots, factors)", mb, md)
same("texture count", bd["header"]["num_textures"], dd["header"]["num_textures"])
same("texture suffixes (slots 1-3)", [t.rsplit("_", 1)[-1] for t in bd["textures"]], [t.rsplit("_", 1)[-1] for t in dd["textures"]])
same("texture paths", bd["textures"], dd["textures"], "renamed under pawn\\wp\\rm\\drone\\model (intended)")
same("model info (LOD distances, light group, strip type)", bd["model_info"], dd["model_info"])
same("group count", bd["header"]["num_groups"], dd["header"]["num_groups"])
same("group spheres", [(g["pos"], g["radius"]) for g in bd["groups"]], [(g["pos"], g["radius"]) for g in dd["groups"]],
     "set to the drone's bounding sphere (Albam copies the grenade's 11 cm and 5 cm spheres)")
mesh_keys = ("vertex_stride", "vertex_stride_2", "vdeclbase", "vdecl", "max_bones_per_vertex")
same("vertex formats used (stride, stride 2, vdeclbase, vdecl, weights per vertex)",
     sorted({tuple(m[k] for k in mesh_keys) for m in bd["meshes"]}), sorted({tuple(m[k] for k in mesh_keys) for m in dd["meshes"]}))
same("vertex type per material (vtype, skin function)", [(m["vtype"], m["func_skin"]) for m in bd["materials"]],
     [(m["vtype"], m["func_skin"]) for m in dd["materials"]])
same("mesh count", bd["header"]["num_meshes"], dd["header"]["num_meshes"],
     "the grenade has 3 levels of detail x (casters + textured parts); the drone one textured mesh and one caster")
same("levels of detail", sorted({m["level_of_detail"] for m in bd["meshes"]}), sorted({m["level_of_detail"] for m in dd["meshes"]}),
     "255 = drawn at every distance (the grenade's own LOD 1 meshes vanish past its middist 300)")
same("connective field", sorted({m["connective"] for m in bd["meshes"]}), sorted({m["connective"] for m in dd["meshes"]}),
     "Albam's exporter writes 0")
same("num_edges (header)", bd["header"]["num_edges"], dd["header"]["num_edges"], "Albam's exporter writes 0")
same("mesh flags (shadow cast/receive, env, reflect, sort)",
     sorted({(m["shadow_cast"], m["shadow_receive"], m["env"], m["refrect"], m["sort"]) for m in bd["meshes"]}),
     sorted({(m["shadow_cast"], m["shadow_receive"], m["env"], m["refrect"], m["sort"]) for m in dd["meshes"]}))


def vertex_constants(mod_bytes, d):
    """The per-vertex fields that are constant in the grenade: position w, bone indices, weights, normal w,
    tangent w, second UV."""
    h = d["header"]
    off_vb, = struct.unpack_from("<I", mod_bytes, 0x3C)
    dt = np.dtype([("pos", "<i2", 4), ("bi", "u1", 4), ("bw", "u1", 4), ("n", "u1", 4), ("t", "u1", 4), ("uv", "<u2", 2),
                   ("uv2", "<u2", 2)])
    v = np.frombuffer(mod_bytes, dt, count=h["size_vertex_buffer"] // 32, offset=off_vb)
    return {"pos_w": sorted(set(v["pos"][:, 3].tolist())), "bone_indices": sorted({tuple(x) for x in v["bi"].tolist()}),
            "weights": sorted({tuple(x) for x in v["bw"].tolist()}), "normal_w": sorted(set(v["n"][:, 3].tolist())),
            "tangent_w": sorted(set(v["t"][:, 3].tolist())), "uv2": sorted({tuple(x) for x in v["uv2"].tolist()})}


vb, vd = vertex_constants(base_mod, bd), vertex_constants(drone_mod, dd)
for k in vb:
    note = {"tangent_w": "Albam writes 254 (the grenade 255): both +1 as a sign",
            "bone_indices": "palette slot 0 only (= bone 1)"}.get(k, "")
    same(f"vertex field {k}", vb[k], vd[k], note)
base_tex = {e["path"].rsplit("_", 1)[-1]: tex_tool.read_header(arc_tool.entry_bytes(base_data, e))
            for e in base_table if e["type"] == arc_tool.TYPE_TEXTURE}
drone_tex = {e["path"].rsplit("_", 1)[-1]: tex_tool.read_header(arc_tool.entry_bytes(drone_data, e))
             for e in drone_table if e["type"] == arc_tool.TYPE_TEXTURE}
for key in ("BM", "NM", "MM"):
    for f in ("version", "type", "encoded_type", "attr", "format", "rgba", "images"):
        a, b = base_tex[key][f], drone_tex[key][f]
        same(f"texture {key} {f}", a.decode() if isinstance(a, bytes) else a, b.decode() if isinstance(b, bytes) else b)
    same(f"texture {key} size / mips", (base_tex[key]["width"], base_tex[key]["height"], base_tex[key]["mips"]),
         (drone_tex[key]["width"], drone_tex[key]["height"], drone_tex[key]["mips"]),
         "own size, full mip chain like the grenade's")
report["comparison"] = comp
for name, c in comp.items():
    print("COMPARE", "same " if c["same"] else "DIFF ", name, "" if c["same"] else f"base={c['base']} drone={c['drone']}")

# ---- 4. previews ----
for o in casters:
    o.hide_render = True  # inside the visible solids anyway; Cycles draws back faces, so keep it out of the pictures
au.setup_render(800, 600, samples=64)
au.add_sun("key", (-0.5, 0.35, -0.8), 3.2, colour=(1.0, 0.95, 0.88))
au.add_sun("fill", (0.7, 0.2, -0.45), 0.9, colour=(0.85, 0.9, 1.0))
au.add_sun("rim", (0.1, -0.9, -0.3), 1.6)
views = [
    # name, camera location (Blender m), target, ortho scale (None: perspective), size, roll
    ("drone_3q_front", (0.36, -0.70, 0.36), (0, 0, -0.01), None, (800, 600), None),
    ("drone_top", (0, 0, 1.0), (0, 0, 0), 0.45, (800, 800), "top"),
    ("drone_side", (-1.0, 0, 0.0), (0, 0, 0), 0.46, (800, 360), None),
]
pictures = []
for name, loc, target, ortho, (w, h), roll in views:
    bpy.context.scene.render.resolution_x, bpy.context.scene.render.resolution_y = w, h
    cam = au.add_camera(loc, target, ortho_scale=ortho, lens=55)
    if roll == "top":
        cam.rotation_euler = (0.0, 0.0, math.pi)  # looking down, the drone's front (-Y in Blender = game +Z) at the top
    path = os.path.join(preview_dir, name + ".png")
    au.render(path)
    pictures.append(path)
    bpy.data.objects.remove(cam, do_unlink=True)
report["previews"] = pictures
report["failures"] = failures
with open(report_path, "w") as f:
    json.dump(report, f, indent=1, default=str)
print("VERIFY report", report_path)
if failures:
    raise RuntimeError(f"checks failed: {failures}")
print("VERIFY all checks passed")
