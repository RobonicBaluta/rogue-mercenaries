"""The stand-in FPV drone (a 2.5-inch ducted cinewhoop scaled to ~40 cm), built in the GAME's space: centimetres, Y up,
the front (camera side) toward +Z, the origin at the centre of the drone's bounding box. Pure Python (math only), so it
runs in Blender's Python and a system Python alike.

build() returns two meshes, each {"positions", "normals", "uvs" (texture pixels, y down), "triangles", "parts"}:
  "visible": what is drawn (material 0 of the base: colour, normal and mask maps);
  "shadow": a simplified hull inside the visible solids with its winding reversed and its normals outward, as the
            base model's untextured meshes are (material 1: the game's shadow casters).
Triangles wind counter-clockwise seen from their front (right-handed, as Albam imports the game's models).

  python drone_geometry.py      prints the parts, triangle counts, bounding box and any part cutting a duct's wall
"""
import math
import random

import drone_layout as L

# ---- dimensions (cm), before centring: y = 0 is the ducts' bottom edge ----
DUCT_OFFSET = 10.6          # duct centres at (+-10.6, +-10.6) in x, z
DUCT_PROFILE = [            # (radius, y) counter-clockwise around the wall's cross-section
    (8.4, 0.0), (9.0, 0.0), (9.0, 4.0), (9.4, 4.5), (9.4, 5.2), (8.4, 5.2)]
DUCT_BAND_NAMES = ["bottom", "outer", "flare", "lip", "top", "inner"]
DUCT_SEGMENTS = 32
PROP_RADIUS, PROP_Y, PROP_SEGMENTS = 8.0, 3.9, 24
MOTOR_RADIUS, MOTOR_Y0, MOTOR_Y1 = 1.6, 2.0, 3.75
ARM_Y0, ARM_Y1, ARM_WIDTH, ARM_R0, ARM_R1 = 1.2, 2.0, 2.4, 3.0, 15.4
CAMERA_TILT_DEG = 25.0
DENSITY = 10.0              # texture pixels per cm for planar-mapped faces (lowered to fit a face in its swatch)


# ---- small vector helpers ----
def add(a, b): return (a[0] + b[0], a[1] + b[1], a[2] + b[2])
def sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def mul(a, s): return (a[0] * s, a[1] * s, a[2] * s)
def dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
def cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def norm(a):
    length = math.sqrt(dot(a, a))
    return (a[0] / length, a[1] / length, a[2] / length)


def rot_x(deg):
    a = math.radians(deg)
    c, s = math.cos(a), math.sin(a)
    return ((1, 0, 0), (0, c, -s), (0, s, c))


def rot_y(deg):
    a = math.radians(deg)
    c, s = math.cos(a), math.sin(a)
    return ((c, 0, s), (0, 1, 0), (-s, 0, c))


def apply(R, v):
    return (dot(R[0], v), dot(R[1], v), dot(R[2], v))


class Mesh:
    def __init__(self, name):
        self.name = name
        self.tris = []  # (part, (corner, corner, corner)); corner = (position, normal, uv pixels)

    def tri(self, part, c0, c1, c2, outward):
        fn = cross(sub(c1[0], c0[0]), sub(c2[0], c0[0]))
        if dot(fn, outward) < 0:
            c1, c2 = c2, c1
        self.tris.append((part, (c0, c1, c2)))

    def poly(self, part, corners, outward):
        """A convex polygon (corners in order around it), fanned from its first corner."""
        for k in range(1, len(corners) - 1):
            self.tri(part, corners[0], corners[k], corners[k + 1], outward)


def fit_uvs(st, rect, density, seed, margin=3.0):
    """Face coordinates (cm, t down) -> pixels inside `rect` at `density` (less when the face would not fit), at a
    seeded place in the free room so faces sharing a swatch do not all show the same patch."""
    smin, tmin = min(s for s, _ in st), min(t for _, t in st)
    w, h = max(s for s, _ in st) - smin, max(t for _, t in st) - tmin
    aw, ah = rect[2] - rect[0] - 2 * margin, rect[3] - rect[1] - 2 * margin
    scale = density
    if w * scale > aw or h * scale > ah:
        scale = min(aw / max(w, 1e-6), ah / max(h, 1e-6))
    rng = random.Random(seed)
    x0 = rect[0] + margin + rng.random() * max(0.0, aw - w * scale)
    y0 = rect[1] + margin + rng.random() * max(0.0, ah - h * scale)
    return [(x0 + (s - smin) * scale, y0 + (t - tmin) * scale) for s, t in st]


def planar(mesh, part, points, outward, rect, seed, density=DENSITY):
    """A flat convex face mapped onto a swatch: image x is the viewer's right, image y down (world down on walls; the
    back of the drone on top faces, so the front is up in the picture)."""
    n = norm(outward)
    ref = (0.0, 1.0, 0.0) if abs(n[1]) < 0.7 else (0.0, 0.0, 1.0)
    r = norm(cross(ref, n))
    d = cross(r, n)
    uvs = fit_uvs([(dot(p, r), dot(p, d)) for p in points], rect, density, seed)
    mesh.poly(part, [(p, n, uv) for p, uv in zip(points, uvs)], n)


BOX_FACES = [  # local outward normal, four corners in order around the face (signs of the half sizes)
    ((1, 0, 0), [(1, -1, 1), (1, -1, -1), (1, 1, -1), (1, 1, 1)]),
    ((-1, 0, 0), [(-1, -1, -1), (-1, -1, 1), (-1, 1, 1), (-1, 1, -1)]),
    ((0, 1, 0), [(1, 1, -1), (-1, 1, -1), (-1, 1, 1), (1, 1, 1)]),
    ((0, -1, 0), [(-1, -1, -1), (1, -1, -1), (1, -1, 1), (-1, -1, 1)]),
    ((0, 0, 1), [(-1, -1, 1), (1, -1, 1), (1, 1, 1), (-1, 1, 1)]),
    ((0, 0, -1), [(1, -1, -1), (-1, -1, -1), (-1, 1, -1), (1, 1, -1)]),
]


def box(mesh, part, lo, hi, rect, seed, R=None, pivot=None, skip=()):
    """An axis-aligned box from `lo` to `hi`, turned by R about `pivot` (its centre by default) when R is given."""
    c = mul(add(lo, hi), 0.5)
    h = mul(sub(hi, lo), 0.5)
    pivot = pivot or c
    for k, (n, corners) in enumerate(BOX_FACES):
        if n in skip:
            continue
        pts = [add(c, (sx * h[0], sy * h[1], sz * h[2])) for sx, sy, sz in corners]
        nn = n
        if R is not None:
            pts = [add(pivot, apply(R, sub(p, pivot))) for p in pts]
            nn = apply(R, n)
        planar(mesh, part, pts, nn, rect, seed * 7 + k)


def octagon(hx, hy, cy, chamfer):
    """An octagon in x, y around (0, cy), counter-clockwise seen from +z (x right, y up)."""
    c = chamfer
    return [(-hx + c, cy - hy), (hx - c, cy - hy), (hx, cy - hy + c), (hx, cy + hy - c),
            (hx - c, cy + hy), (-hx + c, cy + hy), (-hx, cy + hy - c), (-hx, cy - hy + c)]


def prism_z(mesh, part, outline, z0, z1, rect, seed, caps=True, face_rect=None, special=None):
    """An outline (x, y; counter-clockwise from +z) pushed from z0 to z1. `special(k, a, b)` may map side k itself (it
    returns True when it did)."""
    for k in range(len(outline)):
        a, b = outline[k], outline[(k + 1) % len(outline)]
        n = norm((b[1] - a[1], -(b[0] - a[0]), 0.0))
        if special and special(k, a, b, n):
            continue
        pts = [(a[0], a[1], z1), (b[0], b[1], z1), (b[0], b[1], z0), (a[0], a[1], z0)]
        planar(mesh, part, pts, n, (face_rect or {}).get(k, rect), seed * 11 + k)
    if caps:
        planar(mesh, part, [(x, y, z1) for x, y in outline], (0, 0, 1), rect, seed * 11 + 40)
        planar(mesh, part, [(x, y, z0) for x, y in reversed(outline)], (0, 0, -1), rect, seed * 11 + 41)


def circle_uv(rect, angle, frac=1.0, margin=3.0):
    cx, cy = (rect[0] + rect[2]) / 2, (rect[1] + rect[3]) / 2
    r = min(rect[2] - rect[0], rect[3] - rect[1]) / 2 - margin
    return (cx + r * frac * math.cos(angle), cy + r * frac * math.sin(angle))


def frame_for(axis):
    """Two unit vectors perpendicular to `axis` (and to each other)."""
    a = norm(axis)
    ref = (0.0, 1.0, 0.0) if abs(a[1]) < 0.9 else (1.0, 0.0, 0.0)
    e1 = norm(cross(ref, a))
    e2 = cross(a, e1)
    return a, e1, e2


def cylinder(mesh, part, base, axis, radius, length, segments, side_rect, top=None, bottom=None, phase=0.0):
    """A cylinder from `base` along `axis`, smooth sides mapped once around `side_rect` (x) with the top end at the
    rect's top; `top` / `bottom`: a rect to map that end cap as a circle, None to leave it open."""
    a, e1, e2 = frame_for(axis)
    tip = add(base, mul(a, length))
    m = 2.0
    x0, x1 = side_rect[0] + m, side_rect[2] - m
    y_top, y_bot = side_rect[1] + m, side_rect[3] - m
    for i in range(segments):
        t0 = phase + 2 * math.pi * i / segments
        t1 = phase + 2 * math.pi * (i + 1) / segments
        d0 = add(mul(e1, math.cos(t0)), mul(e2, math.sin(t0)))
        d1 = add(mul(e1, math.cos(t1)), mul(e2, math.sin(t1)))
        u0 = x0 + (x1 - x0) * i / segments
        u1 = x0 + (x1 - x0) * (i + 1) / segments
        c = [(add(base, mul(d0, radius)), d0, (u0, y_bot)), (add(base, mul(d1, radius)), d1, (u1, y_bot)),
             (add(tip, mul(d1, radius)), d1, (u1, y_top)), (add(tip, mul(d0, radius)), d0, (u0, y_top))]
        mid = norm(add(d0, d1))
        mesh.tri(part, c[0], c[1], c[2], mid)
        mesh.tri(part, c[0], c[2], c[3], mid)
    for end, rect, n in ((tip, top, a), (base, bottom, mul(a, -1))):
        if rect is None:
            continue
        ring = []
        for i in range(segments):
            t = phase + 2 * math.pi * i / segments
            d = add(mul(e1, math.cos(t)), mul(e2, math.sin(t)))
            ring.append((add(end, mul(d, radius)), n, circle_uv(rect, t)))
        centre = (end, n, circle_uv(rect, 0.0, 0.0))
        for i in range(segments):
            mesh.tri(part, centre, ring[i], ring[(i + 1) % segments], n)


def duct(mesh, part, cx, cz, segments=DUCT_SEGMENTS, profile=DUCT_PROFILE, bands=DUCT_BAND_NAMES, strip=True):
    """One duct ring: the profile turned about the vertical axis at (cx, cz). Sides are smooth around and hard between
    the profile's faces. Mapped once around the full width of the duct strip (clockwise seen from above, so the strip
    reads left to right from outside), each face on its own rows."""
    for k in range(len(profile)):
        (ra, ya), (rb, yb) = profile[k], profile[(k + 1) % len(profile)]
        dr, dy = rb - ra, yb - ya
        length = math.hypot(dr, dy)
        nr, ny = dy / length, -dr / length
        if strip:
            r0, r1 = L.DUCT_BANDS[bands[k]]
            ya_row, yb_row = (r1, r0) if bands[k] in ("outer", "flare", "lip") else (r0, r1)
        else:
            ya_row, yb_row = L.FRAME[1] + 4, L.FRAME[1] + 40
        for i in range(segments):
            t0, t1 = -2 * math.pi * i / segments, -2 * math.pi * (i + 1) / segments
            u0 = L.DUCT[0] + (L.DUCT[2] - L.DUCT[0]) * i / segments
            u1 = L.DUCT[0] + (L.DUCT[2] - L.DUCT[0]) * (i + 1) / segments
            if not strip:
                u0, u1 = L.FRAME[0] + 4 + 200 * i / segments, L.FRAME[0] + 4 + 200 * (i + 1) / segments
            n0 = (nr * math.cos(t0), ny, nr * math.sin(t0))
            n1 = (nr * math.cos(t1), ny, nr * math.sin(t1))
            c = [((cx + ra * math.cos(t0), ya, cz + ra * math.sin(t0)), n0, (u0, ya_row)),
                 ((cx + ra * math.cos(t1), ya, cz + ra * math.sin(t1)), n1, (u1, ya_row)),
                 ((cx + rb * math.cos(t1), yb, cz + rb * math.sin(t1)), n1, (u1, yb_row)),
                 ((cx + rb * math.cos(t0), yb, cz + rb * math.sin(t0)), n0, (u0, yb_row))]
            mid = norm(add(n0, n1)) if abs(nr) > 1e-6 else (0.0, ny, 0.0)
            mesh.tri(part, c[0], c[1], c[2], mid)
            mesh.tri(part, c[0], c[2], c[3], mid)


def disc(mesh, part, cx, y, cz, radius, segments, up, rect, phase=0.0):
    n = (0.0, 1.0 if up else -1.0, 0.0)
    centre = ((cx, y, cz), n, circle_uv(rect, 0.0, 0.0))
    ring = []
    for i in range(segments):
        t = phase + 2 * math.pi * i / segments
        ring.append(((cx + radius * math.cos(t), y, cz + radius * math.sin(t)), n, circle_uv(rect, t)))
    for i in range(segments):
        mesh.tri(part, centre, ring[i], ring[(i + 1) % segments], n)


DUCT_CENTRES = [(sx * DUCT_OFFSET, sz * DUCT_OFFSET) for sx, sz in ((1, 1), (-1, 1), (-1, -1), (1, -1))]

# Camera: its housing's centre, size, and the tilt (front up) about its centre.
CAM_CENTRE, CAM_HALF = (0.0, 6.9, 6.7), (1.35, 1.35, 1.15)  # in front of the battery, above the ducts
LENS_RADIUS, LENS_LENGTH = 0.95, 0.9
# Battery and strap (octagonal sections in x, y, pushed along z).
BATT_HX, BATT_Y0, BATT_Y1, BATT_CHAMFER, BATT_Z0, BATT_Z1 = 3.3, 5.8, 10.6, 0.6, -6.0, 4.8
STRAP_Z0, STRAP_Z1, STRAP_GROW = -1.2, 0.8, 0.15


def build_visible():
    m = Mesh("visible")
    for k, (cx, cz) in enumerate(DUCT_CENTRES):
        duct(m, "duct", cx, cz)
        disc(m, "prop", cx, PROP_Y + 0.05, cz, PROP_RADIUS, PROP_SEGMENTS, True, L.PROP, phase=k * 0.7)
        disc(m, "prop", cx, PROP_Y - 0.05, cz, PROP_RADIUS, PROP_SEGMENTS, False, L.PROP, phase=k * 0.7)
        cylinder(m, "motor", (cx, MOTOR_Y0, cz), (0, 1, 0), MOTOR_RADIUS, MOTOR_Y1 - MOTOR_Y0, 12, L.MOTOR, top=L.MOTOR_TOP)
        cylinder(m, "nut", (cx, PROP_Y + 0.05, cz), (0, 1, 0), 0.55, 0.5, 8, (L.GOLD[0], L.GOLD[1], L.GOLD[0] + 64, L.GOLD[1] + 24),
                 top=(L.GOLD[0] + 64, L.GOLD[1], L.GOLD[0] + 96, L.GOLD[1] + 32))
        # The arm out to the motor: a plate along the diagonal.
        ang = math.degrees(math.atan2(cx, cz))  # turn +z onto the diagonal
        box(m, "arm", (-ARM_WIDTH / 2, ARM_Y0, ARM_R0), (ARM_WIDTH / 2, ARM_Y1, ARM_R1), L.FRAME, 100 + k,
            R=rot_y(ang), pivot=(0.0, 0.0, 0.0))
    # Frame plates, the stack between them, its gold standoffs.
    box(m, "plate", (-3.6, 1.2, -4.6), (3.6, 2.0, 4.6), L.FRAME, 1)
    box(m, "stack", (-2.2, 2.0, -4.0), (2.2, 5.2, 4.0), L.STACK, 2, skip=((0, 1, 0), (0, -1, 0)))
    for k, (sx, sz) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))):
        cylinder(m, "standoff", (sx * 2.6, 2.0, sz * 4.6), (0, 1, 0), 0.35, 3.2, 6,
                 (L.GOLD[0] + 4, L.GOLD[1] + 40, L.GOLD[0] + 60, L.GOLD[1] + 100), phase=0.3 * k)
    box(m, "plate", (-3.8, 5.2, -6.0), (3.8, 5.8, 5.4), L.FRAME, 3)
    # Battery: olive drab, the decal on its top face (image up = the drone's front, image x = the drone's left-to-right
    # as seen from above with the front up, i.e. -x).
    outline = octagon(BATT_HX, (BATT_Y1 - BATT_Y0) / 2, (BATT_Y0 + BATT_Y1) / 2, BATT_CHAMFER)

    def battery_top(k, a, b, n):
        if n[1] < 0.99:
            return False
        dx0, dx1 = L.DECAL[0] + 4, L.DECAL[2] - 4
        dy0, dy1 = L.DECAL[1] + 4, L.DECAL[3] - 4
        width, length = abs(b[0] - a[0]), BATT_Z1 - BATT_Z0
        scale = min((dx1 - dx0) / width, (dy1 - dy0) / length)
        ox = (dx0 + dx1) / 2 - width * scale / 2
        oy = (dy0 + dy1) / 2 - length * scale / 2
        half = width / 2
        pts = [(a[0], a[1], BATT_Z1), (b[0], b[1], BATT_Z1), (b[0], b[1], BATT_Z0), (a[0], a[1], BATT_Z0)]
        corners = [(p, n, (ox + (half - p[0]) * scale, oy + (BATT_Z1 - p[2]) * scale)) for p in pts]
        m.poly("battery", corners, n)
        return True

    prism_z(m, "battery", outline, BATT_Z0, BATT_Z1, L.BATTERY_REST, 5, special=battery_top,
            face_rect={2: L.BATTERY_LABEL_R, 6: L.BATTERY_LABEL_L})
    # The strap around battery and top plate (rust webbing; x across it, y along its loop), its buckle, the plug.
    strap = octagon(BATT_HX + STRAP_GROW, (BATT_Y1 - BATT_Y0) / 2 + STRAP_GROW + 0.3, (BATT_Y0 + BATT_Y1) / 2 - 0.15,
                    BATT_CHAMFER + 0.1)
    perimeter = sum(math.dist(strap[k], strap[(k + 1) % len(strap)]) for k in range(len(strap)))
    run = 0.0
    sx0, sx1, sy0, sy1 = L.STRAP[0] + 4, L.STRAP[2] - 4, L.STRAP[1] + 3, L.STRAP[3] - 3
    for k in range(len(strap)):
        a, b = strap[k], strap[(k + 1) % len(strap)]
        seg = math.dist(a, b)
        n = norm((b[1] - a[1], -(b[0] - a[0]), 0.0))
        va, vb = sy0 + (sy1 - sy0) * run / perimeter, sy0 + (sy1 - sy0) * (run + seg) / perimeter
        run += seg
        corners = [((a[0], a[1], STRAP_Z1), n, (sx1, va)), ((b[0], b[1], STRAP_Z1), n, (sx1, vb)),
                   ((b[0], b[1], STRAP_Z0), n, (sx0, vb)), ((a[0], a[1], STRAP_Z0), n, (sx0, va))]
        m.poly("strap", corners, n)
    strap_top = (BATT_Y0 + BATT_Y1) / 2 - 0.15 + (BATT_Y1 - BATT_Y0) / 2 + STRAP_GROW + 0.3
    box(m, "buckle", (0.6, strap_top - 0.05, STRAP_Z0 - 0.15), (2.4, strap_top + 0.25, STRAP_Z1 + 0.15), L.FRAME, 6)
    box(m, "plug", (-0.9, 6.2, BATT_Z0 - 1.4), (0.9, 7.2, BATT_Z0 + 0.05), L.GOLD, 7)
    # Camera: cage plates either side, the housing tilted up 25 degrees, its lens.
    for k, sx in enumerate((1, -1)):
        x0, x1 = sorted((sx * 1.55, sx * 1.9))
        box(m, "camera_cage", (x0, 5.8, 4.8), (x1, 8.1, 7.6), L.FRAME, 8 + k)
    R = rot_x(-CAMERA_TILT_DEG)
    lo = sub(CAM_CENTRE, CAM_HALF)
    hi = add(CAM_CENTRE, CAM_HALF)
    box(m, "camera", lo, hi, L.CAMERA, 10, R=R)
    forward = apply(R, (0.0, 0.0, 1.0))
    lens_base = add(CAM_CENTRE, mul(forward, CAM_HALF[2] - 0.05))
    cylinder(m, "lens", lens_base, forward, LENS_RADIUS, LENS_LENGTH, 12, L.DARK, top=L.LENS)
    # Antenna: a stub out the back between the rear ducts, a gold cap on it.
    a_dir = norm((0.0, 0.5, -0.866))
    a_base = (1.6, 3.6, -3.8)
    cylinder(m, "antenna", a_base, a_dir, 0.3, 5.0, 6, L.DARK)
    cylinder(m, "antenna", add(a_base, mul(a_dir, 4.9)), a_dir, 0.55, 1.4, 8,
             (L.GOLD[0] + 70, L.GOLD[1] + 40, L.GOLD[0] + 124, L.GOLD[1] + 100),
             top=(L.GOLD[0] + 96, L.GOLD[1] + 4, L.GOLD[0] + 124, L.GOLD[1] + 32),
             bottom=(L.GOLD[0] + 96, L.GOLD[1] + 4, L.GOLD[0] + 124, L.GOLD[1] + 32))
    return m


def build_shadow():
    """Shadow casters: simple solids inside the visible ones (so in the main pass they stay hidden behind them)."""
    m = Mesh("shadow")
    inner = [(8.5, 0.05), (8.9, 0.05), (8.9, 5.1), (8.5, 5.1)]
    for cx, cz in DUCT_CENTRES:
        duct(m, "shadow_duct", cx, cz, segments=12, profile=inner, bands=None, strip=False)
    for k, (cx, cz) in enumerate(DUCT_CENTRES):
        ang = math.degrees(math.atan2(cx, cz))
        box(m, "shadow_arm", (-ARM_WIDTH / 2 + 0.05, ARM_Y0 + 0.05, ARM_R0), (ARM_WIDTH / 2 - 0.05, ARM_Y1 - 0.05, ARM_R1 - 0.05),
            L.FRAME, 200 + k, R=rot_y(ang), pivot=(0.0, 0.0, 0.0))
    box(m, "shadow_body", (-3.55, 1.25, -4.55), (3.55, 1.95, 4.55), L.FRAME, 210)
    box(m, "shadow_body", (-2.15, 2.0, -3.95), (2.15, 5.2, 3.95), L.FRAME, 211)
    box(m, "shadow_body", (-3.75, 5.25, -5.95), (3.75, 5.75, 5.35), L.FRAME, 212)
    shrink = 0.05
    outline = octagon(BATT_HX - shrink, (BATT_Y1 - BATT_Y0) / 2 - shrink, (BATT_Y0 + BATT_Y1) / 2, BATT_CHAMFER)
    prism_z(m, "shadow_battery", outline, BATT_Z0 + shrink, BATT_Z1 - shrink, L.FRAME, 213)
    lo = add(sub(CAM_CENTRE, CAM_HALF), (0.05, 0.05, 0.05))
    hi = sub(add(CAM_CENTRE, CAM_HALF), (0.05, 0.05, 0.05))
    box(m, "shadow_camera", lo, hi, L.FRAME, 214, R=rot_x(-CAMERA_TILT_DEG))
    # Reverse every triangle (normals stay outward), as the base model's casters are.
    m.tris = [(part, (c0, c2, c1)) for part, (c0, c1, c2) in m.tris]
    return m


def _index(mesh, offset):
    positions, normals, uvs, triangles, parts, seen = [], [], [], [], {}, {}
    for part, corners in mesh.tris:
        ids = []
        for p, n, uv in corners:
            p = sub(p, offset)
            key = tuple(round(v, 5) for v in (*p, *n, *uv))
            if key not in seen:
                seen[key] = len(positions)
                positions.append(p)
                normals.append(norm(n))
                uvs.append(uv)
            ids.append(seen[key])
        triangles.append(tuple(ids))
        parts[part] = parts.get(part, 0) + 1
    return {"name": mesh.name, "positions": positions, "normals": normals, "uvs": uvs, "triangles": triangles,
            "parts": parts}


def bbox(points):
    lo = tuple(min(p[i] for p in points) for i in range(3))
    hi = tuple(max(p[i] for p in points) for i in range(3))
    return lo, hi


def build():
    vis, shadow = build_visible(), build_shadow()
    lo, hi = bbox([c[0] for _, cs in vis.tris for c in cs])
    centre = mul(add(lo, hi), 0.5)
    return {"visible": _index(vis, centre), "shadow": _index(shadow, centre), "centre_before": centre}


def duct_cuts(mesh):
    """Vertices of non-duct visible parts inside a duct's wall (radius 8.3-9.5 from its axis, at its height)."""
    out = []
    for part, corners in mesh.tris:
        if part in ("duct", "prop", "motor", "nut", "arm"):
            continue
        for p, _, _ in corners:
            if not (0.0 <= p[1] <= 5.2):
                continue
            for cx, cz in DUCT_CENTRES:
                r = math.hypot(p[0] - cx, p[2] - cz)
                if 8.3 <= r <= 9.5:
                    out.append((part, tuple(round(v, 2) for v in p), round(r, 2)))
    return out


if __name__ == "__main__":
    vis = build_visible()
    cuts = duct_cuts(vis)
    d = build()
    for name in ("visible", "shadow"):
        m = d[name]
        lo, hi = bbox(m["positions"])
        print(name, "triangles", len(m["triangles"]), "vertices", len(m["positions"]), "parts", m["parts"])
        print("  bbox", tuple(round(v, 2) for v in lo), tuple(round(v, 2) for v in hi))
    print("total triangles", len(d["visible"]["triangles"]) + len(d["shadow"]["triangles"]))
    print("centre moved by", tuple(round(-v, 3) for v in d["centre_before"]))
    print("vertices of other parts inside a duct wall:", len(cuts), sorted(set(c[0] for c in cuts)), cuts[:6])
