"""Export local Skin Studio previews from the player's RE5 installation.

Run in a fresh Blender with Albam enabled:
  blender -b --python-exit-code 1 --python scripts/gun_pictures/export_studio.py -- "G:/SteamLibrary/steamapps/common/Resident Evil 5"

Only writes to the ignored build/skin-models folder. Keep these assets local.
The viewer looks down -Z, with the muzzle to the right (+X) and top up (+Y).
UVs use Blender's lower-left origin. Flip the PNG vertically on GPU upload.
"""
import argparse
import importlib
import json
from pathlib import Path
import sys

import bpy
from mathutils import Matrix, Vector


ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "build" / "skin-models"
# RE5 weapon poses in Albam's world point down -X with -Y up (see poses.py).
TO_VIEWER = Matrix.Diagonal((-1.0, -1.0, 1.0, 1.0))


def import_weapon(archive, model):
    """Read exactly the requested base model, leaving shadow casters for filtering below."""
    for obj in list(bpy.data.objects):
        bpy.data.objects.remove(obj, do_unlink=True)
    for collection in (bpy.data.meshes, bpy.data.armatures, bpy.data.materials, bpy.data.images):
        for item in list(collection):
            collection.remove(item)

    scene = bpy.context.scene
    panel = importlib.import_module("bl_ext.user_default.albam.blender_ui.import_panel")
    scene.albam.apps.app_selected = "re5"
    scene.albam.import_settings.import_only_main_lods = True
    vfs = scene.albam.vfs
    vfs.file_list.clear()
    vfs.add_real_file("re5", str(archive))
    matches = [vf for vf in vfs.file_list if vf.extension == "mod"
               and Path(vf.relative_path).name.lower() == model + "00.mod"]
    if len(matches) != 1:
        raise ValueError(f"{archive.name}: expected one {model}00.mod, got {len(matches)}")
    vf = matches[0]
    vfs.file_list_selected_index = vfs.file_list.find(vf.name)
    panel.ALBAM_OT_Import._execute(vf, bpy.context)
    bpy.context.view_layer.update()
    return vf


def diffuse_map(material):
    if material and material.node_tree:
        for node in material.node_tree.nodes:
            if node.type == "TEX_IMAGE" and node.image and "_BM." in node.image.name.upper():
                return node.image
    return None


def write_diffuse(image, filename):
    # Save the original colour map, without a render view transform or scene lighting.
    if not all(image.size):
        raise ValueError(f"Missing image data for {image.name}")
    image.file_format = "PNG"
    image.save(filepath=str(OUT / filename), save_copy=True)


def source_normals(model_file, obj):
    # Blender can't build a split normal on a zero-area face (three corners
    # of the AK-74). Recover the authored normals for these from the MOD.
    mtfw = importlib.import_module("bl_ext.user_default.albam.engines.mtfw.mesh")
    raw = model_file.get_bytes()
    model = mtfw.MOD_CLASS_MAPPER[raw[4]].from_bytes(raw)
    model._read()
    source = model.meshes_data.meshes[int(obj.name.rsplit("_", 1)[1])]
    result = []
    for vertex in source.vertices:
        n = vertex.normal
        result.append(Vector((n.x - 127.5, 127.5 - n.z, n.y - 127.5)).normalized())
    return result


def material_mesh(obj, mesh, slot, filename, model_file):
    """Index by corner attributes so hard edges and UV seams survive export."""
    world = TO_VIEWER @ obj.matrix_world
    normals = world.to_3x3().inverted().transposed()
    mirrored = world.to_3x3().determinant() < 0
    layer = mesh.uv_layers[0].data
    corner_normals = mesh.corner_normals
    original = None
    position, normal, uv, indices = [], [], [], []
    seen = {}
    for tri in mesh.loop_triangles:
        if tri.material_index != slot:
            continue
        for loop in reversed(tri.loops) if mirrored else tri.loops:
            vertex = mesh.loops[loop].vertex_index
            n = corner_normals[loop].vector
            if not n.length_squared:
                if original is None:
                    original = source_normals(model_file, obj)
                n = original[vertex]
            st = layer[loop].uv
            key = (vertex, tuple(n), tuple(st))
            if key not in seen:
                seen[key] = len(seen)
                position.append(world @ mesh.vertices[vertex].co)
                normal.extend(round(v, 7) for v in (normals @ n).normalized())
                uv.extend(st)
            indices.append(seen[key])
    return {"name": obj.name, "position": position, "normal": normal, "uv": uv,
            "index": indices, "diffuse": filename}


def normalize(meshes):
    points = [p for part in meshes for p in part["position"]]
    if not points:
        raise ValueError("No visible triangles")
    lo = Vector(min(axis) for axis in zip(*points))
    hi = Vector(max(axis) for axis in zip(*points))
    center = (lo + hi) / 2
    scale = 2 / max(hi - lo)
    for part in meshes:
        part["position"] = [round(v, 7) for p in part["position"] for v in (p - center) * scale]


def export_weapon(folder, gun):
    ident, model = gun["id"], gun["model"]
    archive = folder / f"uWp{model[2:]}.arc"
    model_file = import_weapon(archive, model)
    meshes, images = [], {}
    deps = bpy.context.evaluated_depsgraph_get()
    for obj in bpy.context.scene.objects:
        if obj.type != "MESH" or obj.hide_render:
            continue
        evaluated = obj.evaluated_get(deps)
        mesh = evaluated.to_mesh()
        try:
            mesh.calc_loop_triangles()
            for slot, material in enumerate(mesh.materials):
                image = diffuse_map(material)
                if image is None:  # shadow geometry has no colour map
                    continue
                if image.name not in images:
                    filename = f"{ident}-{len(images)}.png"
                    write_diffuse(image, filename)
                    images[image.name] = filename
                part = material_mesh(evaluated, mesh, slot, images[image.name], model_file)
                if part["index"]:
                    meshes.append(part)
        finally:
            evaluated.to_mesh_clear()
    normalize(meshes)
    data = {"id": ident, "source": archive.name, "model": model_file.relative_path, "meshes": meshes}
    path = OUT / f"{ident}.json"
    path.write_text(json.dumps(data, separators=(",", ":"), allow_nan=False), encoding="utf-8")
    triangles = sum(len(part["index"]) // 3 for part in meshes)
    print(f"STUDIO {ident}: {len(meshes)} meshes, {triangles} triangles, {len(images)} colour maps")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path, help="Resident Evil 5 installation directory")
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
    if bpy.data.filepath or not bpy.app.background:
        parser.error("Use a fresh Blender background session without an open file")
    folder = args.game / "nativePC_MT" / "Image" / "Archive"
    if not folder.is_dir():
        parser.error(f"Cannot find {folder}")
    guns = json.loads((ROOT / "configs" / "crates.json").read_text(encoding="utf-8"))["guns"]
    OUT.mkdir(parents=True, exist_ok=True)
    for gun in guns:
        export_weapon(folder, gun)


if __name__ == "__main__":
    main()
