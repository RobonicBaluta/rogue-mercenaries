"""Blender (headless): renders RE5 gun models, imported with Albam, in the pose of their base gun's own item picture.

  blender -b --python scripts/gun_pictures/blender_render.py -- STYLE_JSON SIZE JOB [JOB ...]

A JOB is ARC|POSE_JSON|OUT_PNG|FRAME[|MODEL]: the archive (read only), the base gun's pose (poses/<base>.json, from
fit_pose.py and poses.py), the PNG to write, FRAME 1 to keep the pose's turn but frame this model to fill the base picture's
box (a mod gun is not its base gun's size), and the model's file name when the archive holds more than one ("wp2000.mod").
SIZE x SIZE, a transparent background; make.py brings it down to the item picture's 102 x 102 in the game's tone.

The untextured meshes (the game's shadow casters) are left out. Albam must be installed in this Blender (an extension in
user_default: Blender 4.2 or later).
"""
import importlib
import json
import math
import sys

import bpy
import numpy as np
from mathutils import Matrix, Vector

args = sys.argv[sys.argv.index("--") + 1:]
style = json.load(open(args[0]))
size = int(args[1])
jobs = [a.split("|") for a in args[2:]]

panel = importlib.import_module("bl_ext.user_default.albam.blender_ui.import_panel")
scene = bpy.context.scene
scene.albam.apps.app_selected = "re5"
vfs = scene.albam.vfs


def textured(mat):
    return bool(mat and mat.node_tree and any(n.type == "TEX_IMAGE" and n.image for n in mat.node_tree.nodes))


def clear():
    for obj in list(bpy.data.objects):
        bpy.data.objects.remove(obj, do_unlink=True)
    for coll in (bpy.data.meshes, bpy.data.armatures, bpy.data.materials, bpy.data.images, bpy.data.lights, bpy.data.cameras):
        for item in list(coll):
            coll.remove(item)


def sun(name, direction, strength, angle_deg=8.0, colour=(1, 1, 1)):
    d = bpy.data.lights.new(name, "SUN")
    d.energy = strength
    d.color = colour
    d.angle = math.radians(angle_deg)
    o = bpy.data.objects.new(name, d)
    scene.collection.objects.link(o)
    o.rotation_euler = Vector(direction).normalized().to_track_quat("-Z", "Y").to_euler()


def tweak_materials(meshes):
    for obj in meshes:
        for mat in obj.data.materials:
            if not mat or not mat.node_tree:
                continue
            for node in mat.node_tree.nodes:
                if node.type == "GROUP" and node.node_tree:
                    for inner in node.node_tree.nodes:
                        if inner.type == "BSDF_PRINCIPLED":
                            for key, value in style.get("bsdf", {}).items():
                                if key in inner.inputs:
                                    inner.inputs[key].default_value = value


world = bpy.data.worlds.new("w")
world.use_nodes = True
bg = world.node_tree.nodes["Background"]
scene.world = world
scene.render.engine = "CYCLES"
scene.cycles.samples = style.get("samples", 64)
scene.cycles.use_denoising = False
scene.cycles.device = "CPU"
scene.render.film_transparent = True
scene.render.resolution_x = size
scene.render.resolution_y = size
scene.render.resolution_percentage = 100
scene.view_settings.view_transform = "Standard"
scene.view_settings.look = style.get("look", "None")
scene.view_settings.exposure = style.get("exposure", 0.0)
scene.render.image_settings.file_format = "PNG"
scene.render.image_settings.color_mode = "RGBA"

for job in jobs:
    arc, pose_file, out, frame = job[:4]
    model_name = job[4].lower() if len(job) > 4 else ""
    clear()
    pose = json.load(open(pose_file))
    vfs.file_list.clear()  # Albam names a root by its file name: a second uWp02.arc would find the first one's entries
    vfs.add_real_file("re5", arc)
    models = [vf for vf in list(vfs.file_list) if vf.extension == "mod"]
    if model_name:
        models = [vf for vf in models if vf.relative_path.lower().rsplit("/", 1)[-1] == model_name] or models
    vfs.file_list_selected_index = vfs.file_list.find(models[0].name)
    root = panel.ALBAM_OT_Import._execute(models[0], bpy.context)
    meshes = []
    for obj in bpy.data.objects:
        if obj.type != "MESH":
            continue
        if any(textured(m) for m in obj.data.materials):
            meshes.append(obj)
        else:
            obj.hide_render = True
    tweak_materials(meshes)
    # The pose: a point v of the model goes to R (v - centre), seen from +z with x right and y up (fit_pose.py).
    if "matrix" in pose:
        R = Matrix(pose["matrix"]).to_4x4()
    else:
        R = Matrix.Rotation(pose["roll"], 4, "Z") @ Matrix.Rotation(pose["pitch"], 4, "X") @ Matrix.Rotation(pose["yaw"], 4, "Y")
    bpy.context.view_layer.update()
    root.matrix_world = R @ Matrix.Translation(-Vector(pose["centre"])) @ root.matrix_world
    bpy.context.view_layer.update()
    radius, s, tx, ty = pose["radius"], pose["s"], pose["tx"], pose["ty"]
    ortho = 2.0 * radius / s
    cx = -tx / (51.0 * s) * radius
    cy = ty / (51.0 * s) * radius
    if frame == "1":
        deps = bpy.context.evaluated_depsgraph_get()
        pts = []
        for obj in meshes:
            ev = obj.evaluated_get(deps)
            m = ev.to_mesh()
            mw = obj.matrix_world
            pts.extend((mw @ v.co)[:2] for v in m.vertices)
            ev.to_mesh_clear()
        pts = np.array(pts)
        lo, hi = pts.min(0), pts.max(0)
        w, h = hi - lo
        x0, y0, x1, y1 = pose["tbox"]
        tw, th = (x1 - x0) / 102.0, (y1 - y0) / 102.0
        ortho = max(w / tw, h / th)
        bcx, bcy = (x0 + x1) / 2 / 102.0 - 0.5, 0.5 - (y0 + y1) / 2 / 102.0
        cx = (lo[0] + hi[0]) / 2 - bcx * ortho
        cy = (lo[1] + hi[1]) / 2 - bcy * ortho
    cam_data = bpy.data.cameras.new("icon")
    cam_data.type = "ORTHO"
    cam_data.ortho_scale = ortho
    cam_data.clip_start = 0.001
    cam_data.clip_end = 100
    cam = bpy.data.objects.new("icon", cam_data)
    scene.collection.objects.link(cam)
    cam.location = (cx, cy, 5.0)
    scene.camera = cam
    for light in style["lights"]:
        sun(light["name"], light["dir"], light["strength"], light.get("angle", 8.0), light.get("colour", (1, 1, 1)))
    bg.inputs[0].default_value = (*style.get("world_colour", (0.25, 0.25, 0.25)), 1)
    bg.inputs[1].default_value = style.get("world_strength", 0.6)
    scene.render.filepath = out
    bpy.ops.render.render(write_still=True)
    print("RENDER wrote", out, "model", models[0].relative_path, "ortho", round(ortho, 4))
