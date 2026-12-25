"""Helpers for Blender (headless) with Albam 0.5.0 (bl_ext.user_default.albam): import a model from an RE5 archive, read
its meshes back in the game's space, render views. Imported by build_export.py and verify_render.py."""
import importlib
import math

import bpy
import numpy as np
from mathutils import Vector

ALBAM = "bl_ext.user_default.albam"
panel = importlib.import_module(ALBAM + ".blender_ui.import_panel")
registry = importlib.import_module(ALBAM + ".registry").blender_registry


def clear_scene():
    for obj in list(bpy.data.objects):
        bpy.data.objects.remove(obj, do_unlink=True)
    for coll in (bpy.data.meshes, bpy.data.armatures, bpy.data.materials, bpy.data.images, bpy.data.lights,
                 bpy.data.cameras, bpy.data.worlds):
        for item in list(coll):
            coll.remove(item)


def import_model(arc_path, model_relative_path=None):
    """Import the model (`...\\wp0600.mod`, any case; the archive's first .mod when None) from `arc_path` the way the
    import operator does (albam_asset set, so Albam can export it). Returns (root object, vfile)."""
    scene = bpy.context.scene
    scene.albam.apps.app_selected = "re5"
    vfs = scene.albam.vfs
    vfs.file_list.clear()  # Albam names a root by its file name
    vfs.add_real_file("re5", arc_path)
    models = [vf for vf in list(vfs.file_list) if vf.extension == "mod"]
    if model_relative_path:
        want = model_relative_path.replace("\\", "/").lower()
        models = [vf for vf in models if vf.relative_path.replace("\\", "/").lower().endswith(want)]
    if not models:
        raise RuntimeError(f"no model {model_relative_path} in {arc_path}")
    vf = models[0]
    vfs.file_list_selected_index = vfs.file_list.find(vf.name)
    root = panel.ALBAM_OT_Import._execute(vf, bpy.context)
    root.albam_asset.original_bytes = vf.get_bytes()
    root.albam_asset.app_id = vf.app_id
    root.albam_asset.relative_path = vf.relative_path
    root.albam_asset.extension = vf.extension
    root.albam_asset.asset_type = registry.albam_asset_types.get((vf.app_id, vf.extension), "")
    return root, vf


def to_game(v):
    """Blender (x, y, z) in metres -> game (x, y, z) in cm (Albam: game (x, y, z) -> Blender (x, -z, y) / 100)."""
    return (v[0] * 100.0, v[2] * 100.0, -v[1] * 100.0)


def mesh_objects(root):
    return [c for c in root.children_recursive if c.type == "MESH"]


def game_space_geometry(objs):
    """Vertices (game cm, after modifiers) and triangles of the given mesh objects, plus winding agreement: the share of
    triangles whose winding normal agrees with their stored (custom split) normals."""
    deps = bpy.context.evaluated_depsgraph_get()
    verts, tris, agree, total = [], [], 0, 0
    base = 0
    for obj in objs:
        ev = obj.evaluated_get(deps)
        me = ev.to_mesh()
        me.calc_loop_triangles()
        mw = obj.matrix_world
        co = np.array([tuple(mw @ v.co) for v in me.vertices], dtype=np.float64)
        corner_normals = np.zeros((len(me.loops), 3))
        try:
            me.corner_normals.foreach_get("vector", corner_normals.ravel())
        except AttributeError:
            corner_normals = np.array([tuple(l.normal) for l in me.loops])
        for lt in me.loop_triangles:
            a, b, c = (co[i] for i in lt.vertices)
            fn = np.cross(b - a, c - a)
            sn = sum(corner_normals[l] for l in lt.loops)
            total += 1
            if np.dot(fn, sn) > 0:
                agree += 1
            tris.append(tuple(i + base for i in lt.vertices))
        verts.append(co)
        base += len(co)
        ev.to_mesh_clear()
    allv = np.concatenate(verts) if verts else np.zeros((0, 3))
    game = np.stack([allv[:, 0] * 100, allv[:, 2] * 100, -allv[:, 1] * 100], axis=1) if len(allv) else allv
    return game, tris, agree, total


def setup_render(width, height, samples=48):
    scene = bpy.context.scene
    world = bpy.data.worlds.new("w")
    world.use_nodes = True
    bg = world.node_tree.nodes["Background"]
    bg.inputs[0].default_value = (0.045, 0.042, 0.040, 1)
    bg.inputs[1].default_value = 1.0
    scene.world = world
    scene.render.engine = "CYCLES"
    scene.cycles.samples = samples
    scene.cycles.use_denoising = False
    scene.cycles.device = "CPU"
    scene.render.film_transparent = False
    scene.render.resolution_x = width
    scene.render.resolution_y = height
    scene.render.resolution_percentage = 100
    scene.view_settings.view_transform = "Standard"
    scene.view_settings.look = "None"
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGB"


def add_sun(name, direction, strength, colour=(1, 1, 1), angle_deg=10.0):
    d = bpy.data.lights.new(name, "SUN")
    d.energy = strength
    d.color = colour
    d.angle = math.radians(angle_deg)
    o = bpy.data.objects.new(name, d)
    bpy.context.scene.collection.objects.link(o)
    o.rotation_euler = Vector(direction).normalized().to_track_quat("-Z", "Y").to_euler()
    return o


def add_camera(location, target, ortho_scale=None, lens=50.0, up_hint="Y"):
    cam_data = bpy.data.cameras.new("cam")
    if ortho_scale:
        cam_data.type = "ORTHO"
        cam_data.ortho_scale = ortho_scale
    else:
        cam_data.lens = lens
    cam_data.clip_start = 0.001
    cam_data.clip_end = 100
    cam = bpy.data.objects.new("cam", cam_data)
    bpy.context.scene.collection.objects.link(cam)
    cam.location = location
    direction = Vector(target) - Vector(location)
    cam.rotation_euler = direction.to_track_quat("-Z", up_hint).to_euler()
    bpy.context.scene.camera = cam
    return cam


def render(path):
    bpy.context.scene.render.filepath = path
    bpy.ops.render.render(write_still=True)
