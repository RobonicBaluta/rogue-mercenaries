"""Blender headless: a move clip on the real model. Albam imports the model from the player's own archive; each frame
the motion's tracks (lmt_read.py) pose its armature; Blender renders a looping MP4 and a poster JPG. Run through
scripts/move_clip.py, which writes the job file and names things (the desk card moves-previewed-on-the-real-model).

  "G:/Blender/blender.exe" -b --python scripts/workshop_pictures/move_clip_blender.py -- JOB.json

The pose: the game skins a vertex by world(bone) @ inverse_bind(bone). Albam builds each bone at its bind position in
Blender space (x, -z, y) / 100, pointing up, so a pose bone's armature-space matrix is C @ world @ inverse_bind @ C^-1
@ rest, and its matrix_basis follows from its parent's (Blender's own rule for bones that inherit rotation and scale).
Prints CLIP lines the wrapper reads: a JSON object per clip.
"""
import importlib
import json
import math
import os
import sys
import time

import bpy
import numpy as np
from mathutils import Matrix, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lmt_read as L  # noqa: E402

JOB = json.load(open(sys.argv[sys.argv.index("--") + 1], encoding="utf-8"))
panel = importlib.import_module("bl_ext.user_default.albam.blender_ui.import_panel")
scene = bpy.context.scene
scene.albam.apps.app_selected = "re5"
vfs = scene.albam.vfs

C = Matrix(((0.01, 0, 0, 0), (0, 0, -0.01, 0), (0, 0.01, 0, 0), (0, 0, 0, 1)))  # game cm, Y up -> Blender m, Z up
CI = C.inverted()
BG = JOB.get("background", [0.016, 0.012, 0.009])  # linear; about #241e19 on screen, the Kijuju Heat page's dark


def clear():
    for obj in list(bpy.data.objects):
        bpy.data.objects.remove(obj, do_unlink=True)
    for coll in (bpy.data.meshes, bpy.data.armatures, bpy.data.materials, bpy.data.images, bpy.data.lights,
                 bpy.data.cameras, bpy.data.actions, bpy.data.worlds):
        for item in list(coll):
            coll.remove(item)


def textured(mat):
    return bool(mat and mat.node_tree and any(n.type == "TEX_IMAGE" and n.image for n in mat.node_tree.nodes))


def opaque(tree):
    """Albam takes alpha from the texture, which renders RE5 models nearly invisible (enemy_render.py's trap)."""
    for n in tree.nodes:
        if n.type == "GROUP" and n.node_tree:
            opaque(n.node_tree)
        if n.type == "BSDF_PRINCIPLED" and "Alpha" in n.inputs:
            for link in list(n.inputs["Alpha"].links):
                tree.links.remove(link)
            n.inputs["Alpha"].default_value = 1.0


def import_model(arc_path, model_part):
    """Albam's import of one model of an archive: (armature object, its visible meshes, the entry's path)."""
    vfs.file_list.clear()  # Albam names a root by file name: a second archive of the same name finds the first's
    vfs.add_real_file("re5", arc_path)
    mods = [vf for vf in list(vfs.file_list) if vf.extension == "mod" and vf.relative_path.endswith(".mod")]
    want = model_part.replace("\\", "/").lower()
    hits = [vf for vf in mods if vf.relative_path.lower()[:-4].endswith(want)] or \
        [vf for vf in mods if want in vf.relative_path.lower()]
    if not hits:
        raise SystemExit(f"MODEL {model_part!r} not in {arc_path}: {[vf.relative_path for vf in mods]}")
    vf = hits[0]
    vfs.file_list_selected_index = vfs.file_list.find(vf.name)
    before = set(bpy.data.objects)
    arm = panel.ALBAM_OT_Import._execute(vf, bpy.context)
    meshes = []
    for obj in bpy.data.objects:
        if obj in before or obj.type != "MESH":
            continue
        if any(textured(m) for m in obj.data.materials):
            meshes.append(obj)
            for m in obj.data.materials:
                if m and m.node_tree:
                    opaque(m.node_tree)
        else:
            obj.hide_render = True  # collision and shadow meshes
    if arm is None or arm.type != "ARMATURE":
        raise SystemExit(f"MODEL {vf.relative_path} has no skeleton")
    return arm, meshes, vf.relative_path[:-4].replace("/", "\\")


class Body:
    """One imported model and the motions that drive it."""

    def __init__(self, arc, model, list_arc, list_name, motions, in_place=False):
        self.arm, self.meshes, entry = import_model(arc, model)
        self.skel = L.Skeleton(L.Archive(arc).get(entry, L.KIND_MODEL))
        if self.skel.count != len(self.arm.data.bones):
            raise SystemExit(f"SKELETON {entry}: {self.skel.count} bones read, Albam built {len(self.arm.data.bones)}")
        la = L.Archive(list_arc)
        self.list_entry = la.find(list_name, L.KIND_MOTION_LIST)
        lmt = la.get(self.list_entry, L.KIND_MOTION_LIST)
        self.motions = []
        for idx in motions:
            m = L.Motion(lmt, idx)
            if in_place:
                rp = m.tracks.get((L.ROOT_ID, 4))
                if rp:
                    m.tracks[(L.ROOT_ID, 4)] = [[0.0, v[1], 0.0] for v in rp]
            self.motions.append((idx, m))
        self.entry = entry
        self.rest = [self.arm.data.bones[str(i)].matrix_local.copy() for i in range(self.skel.count)]
        self.rest_inv = [r.inverted() for r in self.rest]
        self.rel_inv = [None if p >= self.skel.count else (self.rest_inv[p] @ self.rest[i]).inverted()
                        for i, p in enumerate(self.skel.parents)]
        self.ibm = [Matrix(m) for m in self.skel.inverse_bind]
        for pb in self.arm.pose.bones:
            pb.rotation_mode = "QUATERNION"

    def pose(self, worlds, frame):
        """Key every bone at `frame` from game-space world matrices (lists of rows)."""
        n = self.skel.count
        M = [None] * n
        for i in range(n):
            M[i] = C @ Matrix(worlds[i]) @ self.ibm[i] @ CI @ self.rest[i]
            p = self.skel.parents[i]
            basis = self.rest_inv[i] @ M[i] if p >= n else self.rel_inv[i] @ M[p].inverted() @ M[i]
            pb = self.arm.pose.bones[str(i)]
            loc, rot, sca = basis.decompose()
            pb.location, pb.rotation_quaternion, pb.scale = loc, rot, sca
            for path in ("location", "rotation_quaternion", "scale"):
                pb.keyframe_insert(path, frame=frame)


def linked_worlds(arm_body, body_worlds, body, links, motion, fr):
    """The arm's world matrices with its linked joints taken from the body's (motion_sheet.py's ARM_LINKS rule:
    the game's ConstraintJointToJoint on each); their children follow."""
    sk = arm_body.skel
    over = {}
    for a_id, b_id in links.items():
        ai, bi = sk.index_of.get(int(a_id)), body.skel.index_of.get(int(b_id))
        if ai is not None and bi is not None:
            over[ai] = body_worlds[bi]
    return L.world_pose(sk, motion, fr, overrides=over)


def light(name, kind, loc, target, energy, colour, size_=1.0, rig=None):
    d = bpy.data.lights.new(name, kind)
    d.energy = energy
    d.color = colour
    if kind == "AREA":
        d.size = size_
    o = bpy.data.objects.new(name, d)
    scene.collection.objects.link(o)
    o.parent = rig
    o.location = loc
    o.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()


def posed_points(meshes, frames, every=7):
    """A thinned cloud of the posed meshes' vertices (world space) for each sampled frame: what the camera fits."""
    out = {}
    for f in frames:
        scene.frame_set(f)
        deps = bpy.context.evaluated_depsgraph_get()
        pts = []
        for obj in meshes:
            ev = obj.evaluated_get(deps)
            me = ev.to_mesh()
            co = np.empty(len(me.vertices) * 3, dtype=np.float32)
            me.vertices.foreach_get("co", co)
            ev.to_mesh_clear()
            if not len(co):
                continue
            co = co.reshape(-1, 3)[::every]
            mw = np.array(obj.matrix_world)
            pts.append(co @ mw[:3, :3].T + mw[:3, 3])
        out[f] = np.concatenate(pts) if pts else np.zeros((1, 3))
    return out


def frame_camera(pts, yaw, elev, width, height, rig, lens=50.0, margin=1.08):
    """A camera from `yaw` degrees off the front (-Y) and `elev` above, as close as every point allows, centred on
    their projection. Returns the move's centre on the floor plane and its radius (for lights and the floor)."""
    a, e = math.radians(yaw), math.radians(elev)
    d = np.array([math.sin(a) * math.cos(e), -math.cos(a) * math.cos(e), math.sin(e)])
    right = np.cross(-d, [0, 0, 1.0])
    right /= np.linalg.norm(right)
    up = np.cross(right, -d)
    sensor = 36.0
    if width >= height:
        tan_h = sensor / 2 / lens
        tan_v = tan_h * height / width
    else:
        tan_v = sensor / 2 / lens
        tan_h = tan_v * width / height
    tan_h, tan_v = tan_h / margin, tan_v / margin  # the margin: a little room on every side
    x, y, z = pts @ right, pts @ up, pts @ d
    cx, cy = (x.min() + x.max()) / 2, (y.min() + y.max()) / 2
    dist = max((z + np.abs(x - cx) / tan_h).max(), (z + np.abs(y - cy) / tan_v).max())
    loc = right * cx + up * cy + d * dist
    cam_data = bpy.data.cameras.new("cam")
    cam_data.lens = lens
    cam_data.sensor_fit = "AUTO"
    cam_data.clip_start = 0.01
    cam_data.clip_end = 1000
    cam = bpy.data.objects.new("cam", cam_data)
    scene.collection.objects.link(cam)
    cam.parent = rig
    cam.location = Vector(loc.tolist())
    cam.rotation_euler = Vector((-d).tolist()).to_track_quat("-Z", "Y").to_euler()
    scene.camera = cam
    lo, hi = pts.min(axis=0), pts.max(axis=0)
    c = Vector(((lo + hi) / 2).tolist())
    return c, max(float(np.linalg.norm(hi - lo)) / 2, 0.3)


def floor(centre, radius, spot):
    """A floor under the move that fades into the background at 3x the move's radius around `spot` (which follows
    the character when the camera does): no horizon line; the shadow grounds the character and a faint half-metre
    grid that stays put shows travel."""
    me = bpy.data.meshes.new("floor")
    r = radius * 40
    me.from_pydata([(-r, -r, 0), (r, -r, 0), (r, r, 0), (-r, r, 0)], [], [(0, 1, 2, 3)])
    obj = bpy.data.objects.new("floor", me)
    obj.location = (centre.x, centre.y, 0.0)
    scene.collection.objects.link(obj)
    mat = bpy.data.materials.new("floor")
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    mix = nt.nodes.new("ShaderNodeMixShader")
    emi = nt.nodes.new("ShaderNodeEmission")
    emi.inputs["Color"].default_value = (BG[0], BG[1], BG[2], 1)
    emi.inputs["Strength"].default_value = 1.0
    dif = nt.nodes.new("ShaderNodeBsdfDiffuse")
    grid = nt.nodes.new("ShaderNodeTexChecker")
    grid.inputs["Color1"].default_value = (0.09, 0.07, 0.055, 1)
    grid.inputs["Color2"].default_value = (0.079, 0.061, 0.048, 1)
    grid.inputs["Scale"].default_value = 2.0
    own = nt.nodes.new("ShaderNodeTexCoord")
    nt.links.new(own.outputs["Object"], grid.inputs["Vector"])
    nt.links.new(grid.outputs["Color"], dif.inputs["Color"])
    tc = nt.nodes.new("ShaderNodeTexCoord")
    tc.object = spot
    mp = nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (1 / (radius * 3), 1 / (radius * 3), 1)
    grad = nt.nodes.new("ShaderNodeTexGradient")
    grad.gradient_type = "SPHERICAL"
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].position = 0.0
    ramp.color_ramp.elements[1].position = 0.7
    nt.links.new(tc.outputs["Object"], mp.inputs["Vector"])
    nt.links.new(mp.outputs["Vector"], grad.inputs["Vector"])
    nt.links.new(grad.outputs["Fac"], ramp.inputs["Fac"])
    nt.links.new(ramp.outputs["Color"], mix.inputs["Fac"])
    nt.links.new(emi.outputs["Emission"], mix.inputs[1])
    nt.links.new(dif.outputs["BSDF"], mix.inputs[2])
    nt.links.new(mix.outputs["Shader"], out.inputs["Surface"])
    me.materials.append(mat)


def world_setup():
    """The camera sees the page's dark; the model is lit by a warm ambient (enemy_render.py's), as in the renders."""
    world = bpy.data.worlds.new("w")
    world.use_nodes = True
    nt = world.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputWorld")
    mix = nt.nodes.new("ShaderNodeMixShader")
    amb = nt.nodes.new("ShaderNodeBackground")
    amb.inputs["Color"].default_value = (0.35, 0.28, 0.22, 1)
    amb.inputs["Strength"].default_value = 0.35
    seen = nt.nodes.new("ShaderNodeBackground")
    seen.inputs["Color"].default_value = (BG[0], BG[1], BG[2], 1)
    seen.inputs["Strength"].default_value = 1.0
    path = nt.nodes.new("ShaderNodeLightPath")
    nt.links.new(path.outputs["Is Camera Ray"], mix.inputs["Fac"])
    nt.links.new(amb.outputs["Background"], mix.inputs[1])
    nt.links.new(seen.outputs["Background"], mix.inputs[2])
    nt.links.new(mix.outputs["Shader"], out.inputs["Surface"])
    scene.world = world


def set_engine():
    for name in ("BLENDER_EEVEE", "BLENDER_EEVEE_NEXT"):
        try:
            scene.render.engine = name
            scene.eevee.taa_render_samples = int(JOB.get("samples", 24))
            for attr in ("use_shadows", "use_raytracing"):
                if hasattr(scene.eevee, attr):
                    setattr(scene.eevee, attr, attr == "use_shadows")
            return name
        except (TypeError, AttributeError):
            continue
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 24
    scene.cycles.use_denoising = True
    scene.cycles.device = "CPU"
    return "CYCLES"


def video_settings(path_base):
    s = scene.render.image_settings
    if hasattr(s, "media_type"):
        s.media_type = "VIDEO"
    s.file_format = "FFMPEG"
    s.color_mode = "RGB"
    ff = scene.render.ffmpeg
    ff.format = "MPEG4"
    ff.codec = "H264"
    ff.constant_rate_factor = JOB.get("quality", "MEDIUM")
    ff.ffmpeg_preset = "GOOD"
    ff.gopsize = 12
    ff.audio_codec = "NONE"
    scene.render.use_file_extension = False
    scene.render.filepath = path_base + ".mp4"


def still_settings(path):
    s = scene.render.image_settings
    if hasattr(s, "media_type"):
        s.media_type = "IMAGE"
    s.file_format = "JPEG"
    s.color_mode = "RGB"
    s.quality = 85
    scene.render.use_file_extension = False
    scene.render.filepath = path


def render_clip(clip, reference=None):
    t0 = time.time()
    clear()
    world_setup()
    body = Body(clip["arc"], clip["model"], clip["list_arc"], clip["list"], clip["motions"], clip.get("in_place"))
    arm = None
    if clip.get("arm"):
        a = clip["arm"]
        arm = Body(a["arc"], a["model"], a.get("list_arc", a["arc"]), a["list"], a["motions"])
    step = int(JOB.get("step", 2))
    frame = 1
    keyed = []
    fits = []
    miss = []
    roots = {}
    base = None
    for k, (idx, m) in enumerate(body.motions):
        fits.append(round(L.fit(body.skel, m), 3))
        am = arm.motions[min(k, len(arm.motions) - 1)][1] if arm and arm.motions else None
        last = m.frames - 1
        if clip.get("frames"):
            lo_f, hi_f = clip["frames"]
            end = min(last, hi_f)
            rng = range(max(0, lo_f), end + 1, step)
        else:
            end = last
            rng = range(0, last + 1, step)
        for fr in rng:
            worlds = L.world_pose(body.skel, m, fr, root_motion=True, base=base)
            miss.append(L.world_pose.miss)
            roots[frame] = L.world_pose.root
            body.pose(worlds, frame)
            if am is not None:
                aw = linked_worlds(arm, worlds, body, clip["arm"].get("links", {}), am, min(fr, am.frames - 1))
                arm.pose(aw, frame)
            keyed.append((frame, idx, fr))
            frame += 1
        # The next motion starts where this one ends (its last frame, rendered or not: with --step 2 an odd last frame
        # is skipped): the game adds root motion up.
        L.world_pose(body.skel, m, end, base=base)
        base = L.world_pose.root
    for b in (body, arm):
        if b and b.arm.animation_data and b.arm.animation_data.action:
            for fc in getattr(b.arm.animation_data.action, "fcurves", []):
                for kp in fc.keyframe_points:
                    kp.interpolation = "CONSTANT"
    scene.frame_start, scene.frame_end = 1, frame - 1
    scene.render.fps = max(1, round(60 / step))
    # where the character is each frame, on the floor (Blender metres): the root's path, smoothed
    path = np.array([[roots[f][0][3] * 0.01, -roots[f][2][3] * 0.01] for f, _, _ in keyed])
    win = 9
    pad = np.pad(path, ((win // 2, win // 2), (0, 0)), mode="edge")
    smooth = np.array([pad[i:i + win].mean(axis=0) for i in range(len(path))])
    travel = float(np.linalg.norm(path.max(axis=0) - path.min(axis=0)))
    mode = clip.get("camera") or ("follow" if travel > 1.5 else "fixed")
    offsets = {f: (smooth[n] if mode == "follow" else np.zeros(2)) for n, (f, _, _) in enumerate(keyed)}
    meshes = body.meshes + (arm.meshes if arm else [])
    sample = [f for f, _, _ in keyed][:: max(1, len(keyed) // 12)] + [keyed[-1][0]]
    per_frame = posed_points(meshes, sample)
    pts = np.concatenate([p - np.array([offsets[f][0], offsets[f][1], 0.0]) for f, p in per_frame.items()])
    if reference is not None:  # paired takes use the original's camera, lights and floor
        pts = reference
    width = int(clip.get("width", JOB.get("size", 480)))
    height = int(clip.get("height", JOB.get("size", 480)))
    width, height = width - width % 2, height - height % 2
    scene.render.resolution_x, scene.render.resolution_y = width, height
    scene.render.resolution_percentage = 100
    scene.render.film_transparent = False
    scene.view_settings.view_transform = "Standard"
    scene.view_settings.look = "None"
    rig = bpy.data.objects.new("rig", None)  # the camera, the lights and the floor's lit spot ride on it
    scene.collection.objects.link(rig)
    c, r = frame_camera(pts, float(clip.get("yaw", 35)), float(clip.get("elev", 10)), width, height, rig)
    spot = bpy.data.objects.new("spot", None)
    scene.collection.objects.link(spot)
    spot.parent = rig
    spot.location = (c.x, c.y, 0.0)
    floor(c, r, spot)
    light("key", "AREA", c + Vector((r * 1.6, -r * 1.8, r * 1.4)), c, 55 * r * r, (1.0, 0.78, 0.52), r, rig)
    light("rim", "AREA", c + Vector((-r * 1.8, r * 1.4, r * 1.0)), c, 60 * r * r, (0.95, 0.45, 0.2), r, rig)
    light("fill", "AREA", c + Vector((-r * 1.5, -r * 1.6, r * 0.2)), c, 10 * r * r, (0.55, 0.62, 0.75), r * 2, rig)
    if mode == "follow":
        for f, _, _ in keyed:
            rig.location = (float(offsets[f][0]), float(offsets[f][1]), 0.0)
            rig.keyframe_insert("location", frame=f)
    engine = set_engine()
    out_base = os.path.join(JOB["out"], clip["tag"])
    poster_at = clip.get("poster")
    poster_frame = keyed[len(keyed) // 2][0]
    if poster_at is not None:
        poster_frame = min(keyed, key=lambda k: abs(k[2] - int(poster_at)))[0]
    scene.frame_set(poster_frame)
    still_settings(out_base + ".jpg")
    bpy.ops.render.render(write_still=True)
    checks = []
    for k in range(int(JOB.get("check", 0))):  # stills spread over the clip, for a contact sheet (move_clip.py --sheet)
        f = keyed[min(len(keyed) - 1, round(k * (len(keyed) - 1) / max(1, int(JOB["check"]) - 1)))][0]
        scene.frame_set(f)
        still_settings(f"{out_base}.check{k:02d}.jpg")
        bpy.ops.render.render(write_still=True)
        checks.append([os.path.basename(scene.render.filepath), keyed[f - 1][2]])
    video_settings(out_base)
    bpy.ops.render.render(animation=True)
    info = {
        "tag": clip["tag"], "model": body.entry, "arc": os.path.basename(clip["arc"]), "list": body.list_entry,
        "list_arc": os.path.basename(clip["list_arc"]), "motions": [i for i, _ in body.motions],
        "frames": [m.frames for _, m in body.motions], "clip_frames": len(keyed), "fps": scene.render.fps,
        "seconds": round(len(keyed) / scene.render.fps, 2), "fit": fits,
        "unknown_tracks": sum(m.unknown for _, m in body.motions), "engine": engine, "size": [width, height],
        "arm": ({"model": arm.entry, "list": arm.list_entry, "motions": [i for i, _ in arm.motions]} if arm else None),
        "render_seconds": round(time.time() - t0, 1), "poster_frame": keyed[poster_frame - 1][2], "checks": checks,
        "leg_miss_cm": round(max(miss), 1) if miss else 0.0, "camera": mode, "travel_m": round(travel, 2),
    }
    print("CLIP " + json.dumps(info), flush=True)
    return pts


reference = None
for clip in JOB["clips"]:
    points = render_clip(clip, reference)
    if JOB.get("lock_camera"):
        reference = points
