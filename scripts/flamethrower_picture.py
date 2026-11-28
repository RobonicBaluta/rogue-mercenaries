"""Renders the flamethrower's item picture (configs/charms/flamethrower.png, 102x102 RGBA): the game has none of its own (its
Organize table and the match's rings drew the Gatling's; the user, 2026-11-28: "use the actual flamethrower icon instead of the
gatling"). A small model built here from primitives (a wand with a heat shield and nozzle, a fuel canister under it, a hose, two
grips), lit and turned like the game's gun pictures (the muzzle up and to the left), rendered with Cycles at 4x and scaled down.

  "G:\\Blender\\blender.exe" -b --factory-startup --python scripts/flamethrower_picture.py -- <out.png>

Then scripts/flamethrower_picture_finish.py (Pillow) scales it to 102x102 into configs/charms/flamethrower.png.
"""
import math
import sys

import bpy
from mathutils import Vector

out = sys.argv[sys.argv.index('--') + 1] if '--' in sys.argv else 'flamethrower_big.png'

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene


def material(name, colour, metallic, roughness, specular=0.5):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    p = m.node_tree.nodes['Principled BSDF']
    p.inputs['Base Color'].default_value = (*colour, 1.0)
    p.inputs['Metallic'].default_value = metallic
    p.inputs['Roughness'].default_value = roughness
    if 'Specular IOR Level' in p.inputs:
        p.inputs['Specular IOR Level'].default_value = specular
    return m


GUNMETAL = material('gunmetal', (0.045, 0.047, 0.05), 0.85, 0.32)
STEEL = material('steel', (0.32, 0.32, 0.33), 1.0, 0.22)
POLYMER = material('polymer', (0.025, 0.025, 0.027), 0.0, 0.55)
OLIVE = material('olive', (0.16, 0.15, 0.08), 0.35, 0.5)
RUBBER = material('rubber', (0.018, 0.018, 0.018), 0.0, 0.75)
BRASS = material('brass', (0.55, 0.38, 0.12), 1.0, 0.3)
SHIELD = material('shield', (0.08, 0.08, 0.085), 0.9, 0.45)

parts = []


def keep(obj, mat):
    obj.data.materials.append(mat)
    bpy.ops.object.shade_smooth()
    parts.append(obj)
    return obj


def cylinder(x0, x1, r, mat, y=0.0, z=0.0, verts=48):
    """A cylinder along X from x0 to x1."""
    bpy.ops.mesh.primitive_cylinder_add(vertices=verts, radius=r, depth=x1 - x0, location=((x0 + x1) / 2, y, z), rotation=(0, math.pi / 2, 0))
    return keep(bpy.context.object, mat)


def cone(x0, x1, r0, r1, mat, y=0.0, z=0.0):
    bpy.ops.mesh.primitive_cone_add(vertices=48, radius1=r0, radius2=r1, depth=x1 - x0, location=((x0 + x1) / 2, y, z), rotation=(0, math.pi / 2, 0))
    return keep(bpy.context.object, mat)


def box(center, size, mat, rot=(0, 0, 0), bevel=0.006):
    bpy.ops.mesh.primitive_cube_add(size=1, location=center, rotation=rot)
    o = bpy.context.object
    o.scale = size
    bpy.ops.object.transform_apply(scale=True)
    if bevel > 0:
        b = o.modifiers.new('bevel', 'BEVEL')
        b.width = bevel
        b.segments = 3
    return keep(o, mat)


# The wand: the barrel, a perforated-looking heat shield over its front half, the nozzle and the igniter.
cylinder(-0.30, 0.62, 0.028, GUNMETAL)
cylinder(0.10, 0.52, 0.046, SHIELD, verts=12)                    # the heat shield (flat-sided)
for x in (0.14, 0.22, 0.30, 0.38, 0.46):
    cylinder(x, x + 0.018, 0.049, GUNMETAL, verts=12)              # its rings
cone(0.62, 0.70, 0.036, 0.026, STEEL)                             # the nozzle
cylinder(0.70, 0.72, 0.03, BRASS)                                 # the tip
box((0.60, 0, -0.055), (0.07, 0.035, 0.045), GUNMETAL)            # the igniter
cylinder(0.56, 0.60, 0.012, BRASS, z=-0.055)
# The receiver at the back of the wand, the valve and the rear cap.
box((-0.16, 0, 0.0), (0.30, 0.07, 0.085), GUNMETAL, bevel=0.012)
cylinder(-0.36, -0.30, 0.036, STEEL)
cylinder(0.02, 0.06, 0.04, STEEL)                                  # a valve collar
bpy.ops.mesh.primitive_cylinder_add(vertices=32, radius=0.022, depth=0.05, location=(0.04, 0, 0.065))
keep(bpy.context.object, BRASS)                                    # the valve knob
# The grips: the pistol grip with its trigger guard, and the front grip under the shield.
box((-0.20, 0, -0.11), (0.06, 0.05, 0.16), POLYMER, rot=(0, math.radians(-14), 0), bevel=0.012)
box((-0.12, 0, -0.065), (0.09, 0.012, 0.012), GUNMETAL, bevel=0.003)
box((-0.075, 0, -0.095), (0.012, 0.012, 0.06), GUNMETAL, bevel=0.003)
box((0.20, 0, -0.10), (0.045, 0.045, 0.12), POLYMER, rot=(0, math.radians(8), 0), bevel=0.01)
# The fuel canister under the wand, its straps, cap and the hose back to the receiver.
cylinder(-0.08, 0.30, 0.075, OLIVE, z=-0.20)
for x in (-0.04, 0.26):
    cylinder(x, x + 0.03, 0.079, GUNMETAL, z=-0.20)               # the straps
cone(0.30, 0.34, 0.075, 0.045, OLIVE, z=-0.20)
cylinder(0.34, 0.37, 0.03, STEEL, z=-0.20)                         # the cap
cone(-0.12, -0.08, 0.05, 0.075, OLIVE, z=-0.20)
curve = bpy.data.curves.new('hose', 'CURVE')
curve.dimensions = '3D'
curve.bevel_depth = 0.014
curve.bevel_resolution = 6
spline = curve.splines.new('BEZIER')
pts = [(-0.12, 0.0, -0.20), (-0.30, 0.03, -0.24), (-0.38, 0.03, -0.10), (-0.30, 0.0, -0.02)]
spline.bezier_points.add(len(pts) - 1)
for bp, co in zip(spline.bezier_points, pts):
    bp.co = co
    bp.handle_left_type = bp.handle_right_type = 'AUTO'
hose = bpy.data.objects.new('hose', curve)
scene.collection.objects.link(hose)
hose.data.materials.append(RUBBER)
parts.append(hose)

# All of it turned like the game's guns: seen from its left side, the muzzle up and to the left, its top a little toward the
# camera.
root = bpy.data.objects.new('root', None)
scene.collection.objects.link(root)
for p in parts:
    p.parent = root
root.rotation_euler = (math.radians(-14), math.radians(-32), 0)
bpy.context.view_layer.update()

# The camera: orthographic, looking along -Y at the model, framed on its bounds.
lo, hi = Vector((1e9, 1e9, 1e9)), Vector((-1e9, -1e9, -1e9))
depsgraph = bpy.context.evaluated_depsgraph_get()
for p in parts:
    ev = p.evaluated_get(depsgraph)
    mesh = ev.to_mesh()
    for v in mesh.vertices:
        w = ev.matrix_world @ v.co
        lo = Vector(map(min, lo, w))
        hi = Vector(map(max, hi, w))
    ev.to_mesh_clear()
centre = (lo + hi) / 2
cam_data = bpy.data.cameras.new('cam')
cam_data.type = 'ORTHO'
cam_data.ortho_scale = max(hi.x - lo.x, hi.z - lo.z) * 1.1
cam = bpy.data.objects.new('cam', cam_data)
scene.collection.objects.link(cam)
cam.location = (centre.x, 3.0, centre.z)
cam.rotation_euler = (math.radians(90), 0, math.radians(180))
scene.camera = cam

# The light: a key from the upper left, a fill from the right, a rim behind; a grey world.
def light(kind, loc, energy, size, colour=(1, 1, 1)):
    d = bpy.data.lights.new(kind + str(len(bpy.data.lights)), kind)
    d.energy = energy
    d.color = colour
    if kind == 'AREA':
        d.size = size
    o = bpy.data.objects.new(d.name, d)
    o.location = loc
    direction = Vector((0, 0, 0)) - Vector(loc)
    o.rotation_euler = direction.to_track_quat('-Z', 'Y').to_euler()
    scene.collection.objects.link(o)


light('AREA', (1.6, 2.2, 1.8), 260, 1.6)
light('AREA', (-2.0, 1.6, 0.3), 70, 2.0, (0.92, 0.95, 1.0))
light('AREA', (-0.3, -2.0, 1.4), 140, 1.2)
world = bpy.data.worlds.new('world')
world.use_nodes = True
world.node_tree.nodes['Background'].inputs['Color'].default_value = (0.18, 0.18, 0.19, 1)
world.node_tree.nodes['Background'].inputs['Strength'].default_value = 0.6
scene.world = world

scene.render.engine = 'CYCLES'
scene.cycles.samples = 96
scene.cycles.device = 'CPU'
scene.render.film_transparent = True
scene.render.resolution_x = scene.render.resolution_y = 408
scene.render.image_settings.file_format = 'PNG'
scene.render.image_settings.color_mode = 'RGBA'
scene.view_settings.view_transform = 'Standard'
scene.render.filepath = out
bpy.ops.render.render(write_still=True)
print('rendered', out)
