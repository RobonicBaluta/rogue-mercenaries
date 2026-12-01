"""Blender (headless): import an RE5 weapon archive's model with Albam and write its visible geometry for the pose fit.

  blender -b --python scripts/gun_pictures/blender_dump.py -- OUT_DIR TAG=ARC [TAG=ARC ...]

Visible: meshes whose material has an image texture (the untextured ones are the game's shadow casters). Writes world
space vertices (N x 3), triangles (M x 3) and, per triangle, its mesh's index; prints each mesh it kept or dropped.
"""
import importlib
import sys

import bpy
import numpy as np

args = sys.argv[sys.argv.index("--") + 1:]
out_dir, pairs = args[0], [a.split("=", 1) for a in args[1:]]
import os

panel = importlib.import_module("bl_ext.user_default.albam.blender_ui.import_panel")


def textured(mat):
    if not mat or not mat.node_tree:
        return False
    return any(n.type == "TEX_IMAGE" and n.image for n in mat.node_tree.nodes)


scene = bpy.context.scene
scene.albam.apps.app_selected = "re5"
vfs = scene.albam.vfs
for tag, arc in pairs:
    for obj in list(bpy.data.objects):
        bpy.data.objects.remove(obj, do_unlink=True)
    for coll in (bpy.data.meshes, bpy.data.armatures, bpy.data.materials, bpy.data.images):
        for item in list(coll):
            coll.remove(item)
    before = len(vfs.file_list)
    vfs.add_real_file("re5", arc)
    models = [vf for vf in list(vfs.file_list)[before:] if vf.extension == "mod"]
    print("DUMP", tag, "models:", [vf.relative_path for vf in models])
    vf = models[0]
    vfs.file_list_selected_index = vfs.file_list.find(vf.name)
    panel.ALBAM_OT_Import._execute(vf, bpy.context)
    verts, tris, owner = [], [], []
    base = 0
    deps = bpy.context.evaluated_depsgraph_get()
    for k, obj in enumerate(o for o in bpy.data.objects if o.type == "MESH"):
        me = obj.data
        if not any(textured(m) for m in me.materials):
            continue
        ev = obj.evaluated_get(deps)
        m = ev.to_mesh()
        m.calc_loop_triangles()
        mw = obj.matrix_world
        v = np.array([tuple(mw @ p.co) for p in m.vertices], dtype=np.float32)
        t = np.array([tuple(lt.vertices) for lt in m.loop_triangles], dtype=np.int32)
        ev.to_mesh_clear()
        if len(t) == 0:
            continue
        verts.append(v)
        tris.append(t + base)
        owner.append(np.full(len(t), k, dtype=np.int32))
        base += len(v)
    np.savez(os.path.join(out_dir, tag + ".npz"), verts=np.concatenate(verts), tris=np.concatenate(tris), owner=np.concatenate(owner))
    allv = np.concatenate(verts)
    print("DUMP", tag, "wrote", base, "verts", sum(len(t) for t in tris), "tris; box", allv.min(0).round(3), allv.max(0).round(3))
