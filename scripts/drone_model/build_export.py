"""Blender (headless) with Albam: build the drone on the hand grenade's skeleton and materials and export its .mod and
.tex files with Albam's own exporter.

  blender -b --python-exit-code 2 --python build_export.py -- BASE_ARC TEX_DIR OUT_DIR

BASE_ARC: the game's uWp06.arc (read only). TEX_DIR: make_textures.py's DDS files. OUT_DIR gets drone00.mod,
drone00_BM.tex, drone00_NM.tex, drone00_MM.tex and export.json (what was built).

Route: Albam imports pawn\\wp\\wp06\\model\\wp0600 (the object keeps the original bytes Albam's export starts from: its
three bones, two groups, model info); its meshes are deleted; the drone's two meshes are made from drone_geometry.py
(game space -> Blender space as Albam converts: (x, y, z) cm -> (x, -z, y) / 100), weighted fully to bone "1" (the
bone the grenade's body is weighted to: a child of the root at the origin, identity bind pose); the visible mesh wears
the grenade's textured material (material 0) with the drone's textures swapped in (named under pawn\\wp\\rm\\drone\\model),
the shadow hull its untextured material (material 1). Each mesh copies the mesh settings of the grenade mesh of the same
material (flags, vertex declaration), with level of detail 255 (drawn at every distance).
"""
import json
import os
import sys

import bpy

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import albam_util as au  # noqa: E402
import drone_geometry as G  # noqa: E402
import drone_layout as L  # noqa: E402

args = sys.argv[sys.argv.index("--") + 1:]
base_arc, tex_dir, out_dir = (os.path.abspath(a) for a in args[:3])
os.makedirs(out_dir, exist_ok=True)

SOCKET_KEYS = {"Diffuse BM": "BM", "Normal NM": "NM", "Specular MM": "MM"}
TEX_SIZES = {"BM": 512, "NM": 256, "MM": 256}


def props_dict(pg):
    return {k: getattr(pg, k) for k in pg.__annotations__}


au.clear_scene()
root, vf = au.import_model(base_arc, L.BASE_MODEL_PATH.split("\\")[-1] + ".mod")
print("BUILD imported", vf.relative_path, "root", root.name, root.type, "bones", [b.name for b in root.data.bones])
base_meshes = {o.name: o for o in au.mesh_objects(root)}
print("BUILD base meshes", sorted(base_meshes))

# Material 0 (textured) and 1 (untextured shadow caster), and the mesh settings of a grenade mesh wearing each.
textured_src = base_meshes[f"{root.name}_0002"]
caster_src = base_meshes[f"{root.name}_0000"]
mat_tex = textured_src.data.materials[0]
mat_cast = caster_src.data.materials[0]
mesh_props_tex = props_dict(textured_src.data.albam_custom_properties.get_custom_properties_for_appid("re5"))
mesh_props_cast = props_dict(caster_src.data.albam_custom_properties.get_custom_properties_for_appid("re5"))
print("BUILD materials", mat_tex.name, mat_cast.name)
print("BUILD mesh settings (textured)", mesh_props_tex)
print("BUILD mesh settings (caster)", mesh_props_cast)
for o in list(base_meshes.values()):
    me = o.data
    bpy.data.objects.remove(o, do_unlink=True)
    bpy.data.meshes.remove(me)

# The drone's textures in place of the grenade's, same nodes and settings, new paths.
swapped = {}
for node in mat_tex.node_tree.nodes:
    if node.type != "TEX_IMAGE" or not node.outputs["Color"].links:
        continue
    key = SOCKET_KEYS.get(node.outputs["Color"].links[0].to_socket.name)
    if key is None:
        raise RuntimeError(f"unexpected texture socket {node.outputs['Color'].links[0].to_socket.name}")
    old = node.image
    data = open(os.path.join(tex_dir, f"drone00_{key}.dds"), "rb").read()
    size = TEX_SIZES[key]
    new = bpy.data.images.new(f"drone00_{key}.dds", size, size)
    new.source = "FILE"
    new.pack(data=data, data_len=len(data))
    new.albam_asset.app_id = "re5"
    new.albam_asset.relative_path = L.TEXTURE_PATHS[key] + ".tex"
    new.albam_asset.extension = "tex"
    src_props = old.albam_custom_properties.get_custom_properties_for_appid("re5")
    dst_props = new.albam_custom_properties.get_custom_properties_for_appid("re5")
    for k in src_props.__annotations__:
        setattr(dst_props, k, getattr(src_props, k))
    new.colorspace_settings.name = old.colorspace_settings.name
    node.image = new
    swapped[key] = {"from": old.albam_asset.relative_path, "to": new.albam_asset.relative_path,
                    "props": props_dict(dst_props)}
    bpy.data.images.remove(old)
print("BUILD textures", json.dumps(swapped))
if sorted(swapped) != ["BM", "MM", "NM"]:
    raise RuntimeError(f"material 0 should have BM, NM and MM; found {sorted(swapped)}")

if len(args) > 3:
    import rockets
    geo = rockets.build(args[3])
else:
    geo = G.build()


def make_object(name, mesh_geo, material, props):
    me = bpy.data.meshes.new(name)
    verts = [(x / 100.0, -z / 100.0, y / 100.0) for x, y, z in mesh_geo["positions"]]
    me.from_pydata(verts, [], [list(t) for t in mesh_geo["triangles"]])
    me.update()
    uv = me.uv_layers.new(name="uv1")
    per_loop = []
    for loop in me.loops:
        px, py = mesh_geo["uvs"][loop.vertex_index]
        per_loop.extend((px / L.TEX, 1.0 - py / L.TEX))
    uv.data.foreach_set("uv", per_loop)
    me.normals_split_custom_set_from_vertices([(nx, -nz, ny) for nx, ny, nz in mesh_geo["normals"]])
    me.materials.append(material)
    obj = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(obj)
    obj.parent = root
    arm = obj.modifiers.new(type="ARMATURE", name="armature")
    arm.object = root
    arm.use_vertex_groups = True
    vg = obj.vertex_groups.new(name="1")
    vg.add(list(range(len(verts))), 1.0, "REPLACE")
    cp = me.albam_custom_properties.get_custom_properties_for_appid("re5")
    for k, v in props.items():
        setattr(cp, k, v)
    cp.level_of_detail = 255
    return obj


# Casters first, as the grenade lists them.
shadow_obj = make_object("drone00_0_shadow", geo["shadow"], mat_cast, mesh_props_cast)
body_obj = make_object("drone00_1_body", geo["visible"], mat_tex, mesh_props_tex)
root.albam_asset.relative_path = L.MODEL_PATH + ".mod"
bpy.context.view_layer.update()
print("BUILD export order", [c.name for c in root.children_recursive if c.type == "MESH"])

export = au.registry.export_registry[("re5", "mod")]
vfiles = export(root)
written = {}
for v in vfiles:
    leaf = v.relative_path.replace("\\", "/").split("/")[-1]
    path = os.path.join(out_dir, leaf)
    with open(path, "wb") as f:
        f.write(v.data_bytes)
    written[leaf] = {"relative_path": v.relative_path, "bytes": len(v.data_bytes)}
    print("BUILD wrote", path, len(v.data_bytes), "bytes  (", v.relative_path, ")")
info = {
    "base_model": vf.relative_path,
    "written": written,
    "textures": swapped,
    "mesh_settings": {"textured": mesh_props_tex, "caster": mesh_props_cast},
    "triangles": {"visible": len(geo["visible"]["triangles"]), "shadow": len(geo["shadow"]["triangles"])},
    "vertices": {"visible": len(geo["visible"]["positions"]), "shadow": len(geo["shadow"]["positions"])},
    "parts": {"visible": geo["visible"]["parts"], "shadow": geo["shadow"]["parts"]},
    "origin_shift_cm": [-v for v in geo["centre_before"]],
}
with open(os.path.join(out_dir, "export.json"), "w") as f:
    json.dump(info, f, indent=1, default=str)
print("BUILD done")
