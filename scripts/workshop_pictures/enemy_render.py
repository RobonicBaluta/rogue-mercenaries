"""Blender headless: an RE5 model (an enemy, a boss, a character) rendered from the player's own game files with Albam, in
its rest pose, a 3/4 view, warm key and rim lights, on a transparent background (the Next Improvements workshop's enemies).

  "G:/Blender/blender.exe" -b --python scripts/workshop_pictures/enemy_render.py -- OUT_DIR SIZE TAG=ARC[@MODEL][#YAW] ...

  TAG    the PNG's name (OUT_DIR/TAG.png)
  ARC    the archive, e.g. "<game>/nativePC_MT/Image/Archive/uEm34.arc" (the Reaper)
  MODEL  part of the model's path when the archive holds several (default: the first under pawn/)
  YAW    degrees the camera turns from the front (default 35)

Albam's materials take their alpha from the texture, which renders most RE5 models nearly invisible: every Principled
BSDF's Alpha is forced to 1 here. Meshes with no texture (collision, shadow) are hidden. Albam 0.5.0 as a Blender
extension (memory: blender-albam-gun-pictures).
"""
import importlib, math, sys, os
import bpy
from mathutils import Vector

args = sys.argv[sys.argv.index("--") + 1:]
out_dir, size, jobs = os.path.abspath(args[0]), int(args[1]), args[2:]  # Blender writes a relative path under C:\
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

def light(name, kind, loc, target, energy, colour, size_=1.0):
    d = bpy.data.lights.new(name, kind)
    d.energy = energy; d.color = colour
    if kind == "AREA": d.size = size_
    o = bpy.data.objects.new(name, d)
    scene.collection.objects.link(o)
    o.location = loc
    o.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()

world = bpy.data.worlds.new("w"); world.use_nodes = True
bg = world.node_tree.nodes["Background"]; scene.world = world
scene.render.engine = "CYCLES"; scene.cycles.samples = 48; scene.cycles.use_denoising = True; scene.cycles.device = "CPU"
scene.render.film_transparent = True
scene.render.resolution_x = size; scene.render.resolution_y = size; scene.render.resolution_percentage = 100
scene.view_settings.view_transform = "Standard"; scene.view_settings.look = "None"
scene.render.image_settings.file_format = "PNG"; scene.render.image_settings.color_mode = "RGBA"

for job in jobs:
    yaw = 35.0
    if "#" in job:
        job, y = job.split("#"); yaw = float(y)
    tag, arc = job.split("=", 1)
    model_name = ""
    if "@" in arc:
        arc, model_name = arc.split("@")
    clear()
    vfs.file_list.clear()
    vfs.add_real_file("re5", arc)
    models = [vf for vf in list(vfs.file_list) if vf.extension == "mod" and vf.relative_path.endswith(".mod")]
    models = [vf for vf in models if vf.relative_path.startswith("pawn/")] or models
    print("MODELS", tag, [vf.relative_path for vf in models])
    if model_name:
        models = [vf for vf in models if model_name.lower() in vf.relative_path.lower()] or models
    vfs.file_list_selected_index = vfs.file_list.find(models[0].name)
    root = panel.ALBAM_OT_Import._execute(models[0], bpy.context)
    meshes = []
    for obj in bpy.data.objects:
        if obj.type != "MESH": continue
        if any(textured(m) for m in obj.data.materials): meshes.append(obj)
        else: obj.hide_render = True
    def opaque(tree):
        for n in tree.nodes:
            if n.type == "GROUP" and n.node_tree:
                opaque(n.node_tree)
            if n.type == "BSDF_PRINCIPLED" and "Alpha" in n.inputs:
                for l in list(n.inputs["Alpha"].links):
                    tree.links.remove(l)
                n.inputs["Alpha"].default_value = 1.0
    for obj in meshes:
        for mat in obj.data.materials:
            if mat and mat.node_tree:
                opaque(mat.node_tree)
    bpy.context.view_layer.update()
    deps = bpy.context.evaluated_depsgraph_get()
    lo = Vector((1e9, 1e9, 1e9)); hi = Vector((-1e9, -1e9, -1e9))
    for obj in meshes:
        ev = obj.evaluated_get(deps); m = ev.to_mesh(); mw = obj.matrix_world
        for v in m.vertices:
            p = mw @ v.co
            lo = Vector(map(min, lo, p)); hi = Vector(map(max, hi, p))
        ev.to_mesh_clear()
    c = (lo + hi) / 2; ext = hi - lo
    print("BBOX", tag, tuple(round(x, 3) for x in lo), tuple(round(x, 3) for x in hi))
    radius = max(ext.x, ext.y, ext.z) / 2 * 1.08
    # camera: front is -Y in Blender after Albam's axis swap (checked by eye); yaw turns it toward +X, a bit above.
    a = math.radians(yaw); el = math.radians(12)
    d = Vector((math.sin(a) * math.cos(el), -math.cos(a) * math.cos(el), math.sin(el)))
    cam_data = bpy.data.cameras.new("cam"); cam_data.lens = 50; cam_data.clip_start = 0.01; cam_data.clip_end = 1000
    cam = bpy.data.objects.new("cam", cam_data); scene.collection.objects.link(cam)
    dist = radius / math.tan(math.radians(36.0) / 2) * 1.02
    cam.location = c + d * dist
    cam.rotation_euler = (c - cam.location).to_track_quat("-Z", "Y").to_euler()
    scene.camera = cam
    r = radius
    light("key", "AREA", c + Vector((r * 1.6, -r * 1.8, r * 1.4)), c, 55 * r * r, (1.0, 0.78, 0.52), r)
    light("rim", "AREA", c + Vector((-r * 1.8, r * 1.4, r * 1.0)), c, 60 * r * r, (0.95, 0.45, 0.2), r)
    light("fill", "AREA", c + Vector((-r * 1.5, -r * 1.6, r * 0.2)), c, 10 * r * r, (0.55, 0.62, 0.75), r * 2)
    bg.inputs[0].default_value = (0.35, 0.28, 0.22, 1); bg.inputs[1].default_value = 0.25
    scene.render.filepath = os.path.join(out_dir, tag + ".png")
    bpy.ops.render.render(write_still=True)
    print("RENDER wrote", scene.render.filepath)
