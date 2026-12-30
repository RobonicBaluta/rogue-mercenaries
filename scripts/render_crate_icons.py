"""Build the Credits cases and render transparent shop and opening icons in Blender 5.
blender -b --factory-startup --python-exit-code 1 --python scripts/render_crate_icons.py
Use a fresh background session. The model, materials and lighting are original geometry.
"""
import math
import sys
from pathlib import Path

import bpy
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "configs" / "icons"
if not bpy.app.background:
    raise RuntimeError("Run as a separate background process")
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.render.engine = "CYCLES"
scene.cycles.samples = 20
scene.cycles.max_bounces = 4
scene.cycles.use_denoising = True
scene.render.film_transparent = True
scene.render.image_settings.file_format = "PNG"
scene.render.image_settings.color_mode = "RGBA"
scene.render.resolution_x = scene.render.resolution_y = 384
scene.render.resolution_percentage = 100
scene.view_settings.look = "AgX - Medium High Contrast"
scene.world = bpy.data.worlds.new("Softbox")
scene.world.color = (.19, .22, .29)


def material(name, color, metal, rough, patina=False):
    mat = bpy.data.materials.new(name)
    mat.diffuse_color = (*color, 1)
    if bpy.app.version < (5, 0, 0):
        mat.use_nodes = True
    tree = mat.node_tree
    surface = tree.nodes.get("Principled BSDF")
    surface.inputs["Base Color"].default_value = (*color, 1)
    surface.inputs["Metallic"].default_value = metal
    surface.inputs["Roughness"].default_value = rough
    if patina:
        grain = tree.nodes.new("ShaderNodeTexNoise")
        grain.inputs["Scale"].default_value = 57
        grain.inputs["Detail"].default_value = 3.2
        bump = tree.nodes.new("ShaderNodeBump")
        bump.inputs["Strength"].default_value = .25
        bump.inputs["Distance"].default_value = .009
        tree.links.new(grain.outputs["Fac"], bump.inputs["Height"])
        tree.links.new(bump.outputs["Normal"], surface.inputs["Normal"])
    return mat


shell = material("Enameled alloy", (.9, .34, .009), .4, .37, True)
rim = material("Powder coat", (.046, .054, .066), .57, .33, True)
rubber = material("Vulcanised rubber", (.01, .012, .015), .15, .55)
steel = material("Spring steel", (.38, .43, .47), .89, .26)
white = material("Ivory stencil", (.82, .78, .68), .18, .44)
red = material("Security seal", (.75, .022, .006), .3, .32)
foam = material("Moulded insert", (.035, .031, .026), .07, .72, True)
light = material("Interior light", (1, .49, .03), .08, .5)
emitter = light.node_tree.nodes.get("Principled BSDF")
emitter.inputs["Emission Strength"].default_value = 4.5

parts = {}
lid = bpy.data.objects.new("Lid pivot", None)
scene.collection.objects.link(lid)
lid.location = (0, 1.51, 1.57)


def place(ob, pos, on_lid):
    scene.collection.objects.link(ob)
    ob.location = Vector(pos)
    if on_lid:
        ob.parent = lid
        ob.location -= lid.location
    return ob


def box(mat, pos, size, bevel=.036, on_lid=False, angle=0):
    # Reuse the same base mesh and modifier stack on repeated ribs and fittings.
    key = mat, size, bevel
    if key in parts:
        obj = parts[key].copy()
    else:
        x, y, z = (s / 2 for s in size)
        verts = [(-x,-y,-z),(x,-y,-z),(x,y,-z),(-x,y,-z),(-x,-y,z),(x,-y,z),(x,y,z),(-x,y,z)]
        faces = [(3,2,1,0),(4,5,6,7),(0,1,5,4),(1,2,6,5),(2,3,7,6),(3,0,4,7)]
        mesh = bpy.data.meshes.new(mat.name)
        mesh.from_pydata(verts, [], faces)
        mesh.materials.append(mat)
        obj = bpy.data.objects.new(mat.name, mesh)
        if bevel:
            b = obj.modifiers.new("Edge", "BEVEL")
            b.width = min(bevel, min(size) * .49)
            b.segments = 3
            b.harden_normals = True
            obj.modifiers.new("Normals", "WEIGHTED_NORMAL")
        parts[key] = obj
    obj.rotation_euler.z = math.radians(angle)
    return place(obj, pos, on_lid)


# The black seal is also the datum for the open and closed halves of the icon.
box(rim, (0,0,.78), (5.18,3.04,1.52), .18)
box(shell, (0,0,.87), (5.24,3.11,1.16), .13)
box(rubber, (0,0,1.505), (5.31,3.19,.14), .055)
box(rim, (0,0,1.78), (5.30,3.18,.4), .11, True)
box(shell, (0,0,1.99), (5.19,3.08,.44), .15, True)
box(rim, (0,0,2.2), (2.76,2.44,.08), .04, True)
box(rubber, (0,0,2.235), (2.58,2.27,.04), .02, True)
box(foam, (0,0,1.54), (4.9,2.83,.13), .06, True)
box(rim, (0,0,1.46), (4.4,2.34,.04), .02, True)
box(foam, (0,0,1.575), (4.92,2.79,.04))
box(light, (0,0,1.598), (4.62,2.51,.02))
box(rim, (0,0,1.61), (4.39,2.28,.02))
box(rubber, (0,0,1.626), (1.87,1.98,.035))
for i in range(-2,3):
    box(light, (0,.29*i,1.649), (1.35-.13*abs(i),.107,.018))

for sign in (-1, 1):
    for end in (-1, 1):
        # Sacrificial boots and corner shoulders.
        x, y = 2.37*sign, 1.31*end
        box(rim, (x,y,.77), (.67,.68,1.57), .13)
        box(rubber, (x,y,.18), (.74,.73,.39), .085)
        box(rim, (x,y,1.91), (.69,.7,.62), .1, True)
        box(steel, (2.405*sign,1.655*end,.86), (.16,.035,.16), .017)
    for x in (1.59, 2.25):
        box(rim, (sign*x,0,2.23), (.26,3.05,.21), .065, True)
        box(steel, (sign*x,0,2.327), (.125,2.43,.022), .01, True)
    # Handle well on either end, with moulded ribs and two steel pins.
    box(rim, (sign*2.612,0,.91), (.11,1.56,.74), .05)
    box(rubber, (sign*2.669,0,.91), (.03,1.28,.47), .015)
    box(steel, (sign*2.69,0,1.08), (.06,1.13,.098), .03)
    for y in (-.77,0,.77):
        box(rim, (sign*2.55,y,.39), (.23,.18,.62), .04)
    # Twin over-centre catches. The metal clasps lift with the lid.
    x = sign*1.53
    box(rim, (x,-1.575,.93), (.71,.22,1.28), .08)
    box(steel, (x,-1.688,1.18), (.5,.128,.54), .045)
    box(rubber, (x,-1.755,1.235), (.32,.022,.23), .01)
    box(rim, (x,-1.616,1.88), (.71,.16,.58), .055, True)
    box(steel, (x,-1.718,1.655), (.5,.14,.53), .045, True)
    box(rim, (x,-1.795,1.66), (.34,.04,.255), .015, True)
    box(steel, (x,-1.816,1.57), (.44,.065,.09), .03, True)
    box(rubber, (sign*.84,-1.628,1.055), (.34,.22,.52), .065)
    box(steel, (sign*.84,-1.733,1.07), (.17,.058,.17), .029)
    box(steel, (sign*.84,-1.727,.813), (.16,.16,.51), .042)
    box(rim, (sign*1.59,1.54,1.57), (.7,.3,.3), .13)
    for j in range(4):
        box(shell, (sign*(1.18+.26*j),0,1.62), (.14,1.75,.035), .01, angle=-14)

box(rim, (0,-1.576,.859), (2.25,.079,.88))
box(rubber, (0,-1.747,.586), (1.85,.25,.27), .08)
box(rim, (0,-1.793,.573), (1.11,.18,.234), .055)
box(red, (.94,-1.801,1.088), (.175,.079,.45), .035)
box(white, (.94,-1.845,1.16), (.104,.014,.055), .005)
for i in range(-4, 5):
    box(shell, (.21*i,-1.6,1.742), (.111,.03,.254), .005, True).rotation_euler.y = .48


def emblem(mat, z, flip):
    # Slashed R, cut from one plate. Also stamp it inside the lid.
    points = [(-1,-.77),(-.58,.78),(.76,.78),(1,.49),(.82,-.02),(.4,-.23),
              (.79,-.77),(.18,-.77),(-.26,-.1),(-.2,.11),(.34,.11),(.43,.39),
              (-.21,.39),(-.51,-.77)]
    mesh = bpy.data.meshes.new("R")
    mesh.from_pydata([(x, y*flip, 0) for x,y in points], [], [list(reversed(range(len(points))))])
    mesh.materials.append(mat)
    place(bpy.data.objects.new("R",mesh), (0,0,z), True)


emblem(shell, 2.26, 1)
emblem(shell, 1.43, -1)

font = bpy.data.fonts.load(str(ROOT / "configs/fonts/Anton-Regular.ttf"))
lettering = bpy.data.curves.new("Type", "FONT")
lettering.font = font
lettering.align_x, lettering.align_y = "CENTER", "CENTER"
lettering.size = .295
lettering.space_character = 1.17
lettering.materials.append(white)
place(bpy.data.objects.new("Stencil",lettering), (0,-1.63,1.067), False).rotation_euler.x = math.pi/2


def lamp(pos, energy, size, tint):
    source = bpy.data.lights.new("Softbox", "AREA")
    source.energy, source.shape, source.size, source.color = energy, "DISK", size, tint
    ob = place(bpy.data.objects.new("Softbox",source), pos, False)
    ob.rotation_euler = (Vector((0,0,1.35))-ob.location).to_track_quat("-Z","Y").to_euler()
    return source


lamp((-4,-5,7), 820, 4.5, (1,.87,.7))
lamp((5,2,5), 1220, 3, (.75,.9,1))
lamp((-4,4,3), 660, 3, (1,.83,.62))
lamp((1,-6,1), 230, 3, (.84,.89,1))
spark = bpy.data.lights.new("Reveal", "POINT")
spark.shadow_soft_size = .85
place(bpy.data.objects.new("Reveal",spark), (0,.05,1.99), False)
camera = bpy.data.cameras.new("Crate")
camera.type = "ORTHO"
scene.camera = place(bpy.data.objects.new("Crate",camera), (0,0,0), False)
direction = Vector((5.65,-11,6.65))
scene.camera.rotation_euler = (-direction).to_track_quat("-Z","Y").to_euler()
styles = {"field": ((1,.436,.009), (1,.44,.038)), "taunt": ((.025,.48,.54), (.06,.87,1))}
for case, (paint, glow) in styles.items():
    if "--field-only" in sys.argv and case != "field":
        continue
    lettering.body = case.upper()
    shell.node_tree.nodes.get("Principled BSDF").inputs["Base Color"].default_value = (*paint,1)
    emitter.inputs["Emission Color"].default_value = (*glow,1)
    spark.color = glow
    for opened in (False, True):
        spark.energy = 280 if opened else 0
        lid.rotation_euler.x = math.radians(-80 if opened else 0)
        # Frame the full projected silhouette, including the raised locking clips.
        bpy.context.view_layer.update()
        rotation = scene.camera.rotation_euler.to_matrix()
        vertices = [rotation.transposed() @ (ob.matrix_world @ Vector(v))
                    for ob in scene.objects if ob.type == "MESH" for v in ob.bound_box]
        left, right = min(v.x for v in vertices), max(v.x for v in vertices)
        bottom, top = min(v.y for v in vertices), max(v.y for v in vertices)
        camera.ortho_scale = max(right-left, top-bottom) * 1.065
        scene.camera.location = direction + rotation @ Vector(((left+right)/2, (top+bottom)/2, 0))
        scene.render.filepath = str(OUT / (case + "_case" + ("_open" if opened else "") + ".png"))
        bpy.ops.render.render(write_still=True)
