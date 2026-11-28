"""Build the ARKFALL exterior buildings in Blender (background mode).

Usage (from TJE_Framework/):
    blender --background --factory-startup --python tools/blender/build_exterior.py -- \
        <models_out_dir> <blend_out_path> <renders_out_dir> data/arkfall/models/colonist.obj

Same conventions and palette as tools/blender/build_base_modules.py and build_domes.py:
geometry authored in GAME coordinates (Y up, X right, +Z forward, metres, 1 m navigation
cells), exported with forward = -Z, up = Y, flat Kd colours only. The pivot is the centre of
the footprint, on the ground.

Footprints (buildings.json):
  * Iron Mine, Copper Mine, Water Extractor, Solar Panel: 4 x 4 cells (x and z in -2..+2);
  * Landing Pad: 6 x 6 cells (x and z in -3..+3);
  * Haven Beacon, the goal of the game: 10 x 10 cells (x and z in -5..+5).

Every building stands on a foundation slab with the hazard border, and uses the base
modules' language: hull panels with the dark skirt, the orange band at 0.95-1.10 m, trim
rails and ribs, green status lights, plus a colour of its own (iron, copper, water, solar,
aurite). The Water Extractor and the Solar Panel face -X (their access cells
[-1,1], [-1,2]): the console and the inverter are on that side.

Exported models: exterior_iron_mine, exterior_copper_mine, exterior_water_extractor,
exterior_solar_panel, exterior_landing_pad, exterior_haven_beacon, and the two resource
deposits deposit_iron and deposit_copper (4 x 4 cells, x and z in -2..+2: a patch of
regolith with low-poly boulders, iron ore chunks or copper and malachite crystals; laid
out on a 2 x 2 plan and scaled x2 across, x1.6 up). The
saved .blend holds the export originals (hidden collection) and a preview line-up with
astronauts for scale.
"""

import math
import os
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
if len(ARGS) != 4:
    raise SystemExit("expected: <models_out_dir> <blend_out_path> <renders_out_dir> <astronaut_obj>")
MODELS_DIR, BLEND_PATH, RENDERS_DIR, ASTRONAUT_OBJ = [os.path.abspath(a) for a in ARGS]

# ---------------------------------------------------------------------------
# Dimensions (metres), shared with build_base_modules.py / build_domes.py.
# ---------------------------------------------------------------------------
ASTRONAUT_SCALE = 1.0   # colonist.obj (build_colonists.py) is authored at true size
WALL_T = 0.12
STRIPE = (0.95, 1.10)
POST_HALF = 0.04
SLAB_TOP = 0.08

PALETTE = [  # (name, Kd) - the base module colours plus one colour per building
    ("hull", (0.88, 0.90, 0.93)),
    ("trim", (0.6750623, 0.7100219, 0.7735849)),
    ("dark", (0.2745098, 0.2980392, 0.3411765)),
    ("accent", (1.0, 0.6285242, 0.2028302)),
    ("light", (0.45, 0.95, 0.55)),
    ("glass", (0.62, 0.86, 0.80)),
    ("iron", (0.55, 0.32, 0.26)),
    ("copper", (0.86, 0.50, 0.26)),
    ("water", (0.30, 0.58, 0.92)),
    ("solar", (0.13, 0.20, 0.42)),
    ("aurite", (0.95, 0.78, 0.22)),
    ("rock", (0.46, 0.31, 0.27)),
    ("rock_dark", (0.31, 0.22, 0.20)),
    ("regolith", (0.40, 0.21, 0.15)),
    ("ore_iron", (0.30, 0.31, 0.36)),
    ("rust", (0.80, 0.40, 0.17)),
    ("malachite", (0.18, 0.62, 0.50)),
]
MAT_INDEX = {name: i for i, (name, _) in enumerate(PALETTE)}


def g2b(x, y, z):
    """Game (Y up, +Z forward) -> Blender (Z up)."""
    return Vector((x, -z, y))


G2B = Matrix(((1, 0, 0, 0), (0, 0, -1, 0), (0, 1, 0, 0), (0, 0, 0, 1)))


def game_matrix(x, y, z, yaw_deg=0.0, scale=1.0):
    a = math.radians(yaw_deg)
    c, s = math.cos(a), math.sin(a)
    rot = Matrix(((c, 0, -s, 0), (0, 1, 0, 0), (s, 0, c, 0), (0, 0, 0, 1)))
    return Matrix.Translation((x, y, z)) @ rot @ Matrix.Scale(scale, 4)


def to_blender_matrix(game_m):
    return G2B @ game_m @ G2B.inverted()


class Builder:
    """Same primitives as build_domes.py, plus a local origin (`at`), beams between two
    points and tilting of the geometry made since a mark."""

    def __init__(self):
        self.bm = bmesh.new()
        self.yaw_deg = 0.0
        self.ox = 0.0
        self.oz = 0.0

    def at(self, x=0.0, z=0.0, yaw=0.0):
        self.ox, self.oz, self.yaw_deg = x, z, yaw

    def _turn(self, x, z):
        c, s = math.cos(math.radians(self.yaw_deg)), math.sin(math.radians(self.yaw_deg))
        return x * c - z * s, x * s + z * c

    def _rotated(self, x, y, z):
        rx, rz = self._turn(x, z)
        return g2b(rx + self.ox, y, rz + self.oz)

    def _finish(self, faces, mat):
        for f in faces:
            f.material_index = MAT_INDEX[mat]

    def prism(self, poly, axis, a0, a1, mat):
        def point(p, a):
            if axis == "z":
                return self._rotated(p[0], p[1], a)
            if axis == "x":
                return self._rotated(a, p[1], p[0])
            return self._rotated(p[0], a, p[1])

        v0 = [self.bm.verts.new(point(p, a0)) for p in poly]
        v1 = [self.bm.verts.new(point(p, a1)) for p in poly]
        faces = [self.bm.faces.new(list(reversed(v0))), self.bm.faces.new(v1)]
        n = len(poly)
        for i in range(n):
            j = (i + 1) % n
            faces.append(self.bm.faces.new([v0[i], v0[j], v1[j], v1[i]]))
        self._finish(faces, mat)

    def box(self, x0, x1, y0, y1, z0, z1, mat):
        self.prism([(x0, y0), (x1, y0), (x1, y1), (x0, y1)], "z", z0, z1, mat)

    def cylinder(self, axis, c0, c1, a0, a1, r, mat, seg=12):
        poly = [(c0 + r * math.cos(2 * math.pi * k / seg), c1 + r * math.sin(2 * math.pi * k / seg)) for k in range(seg)]
        self.prism(poly, axis, a0, a1, mat)

    def arch_band(self, cx, cy, outer, inner, t0, t1, z0, z1, mat, steps=8):
        ts = [t0 + (t1 - t0) * k / steps for k in range(steps + 1)]
        out_pts = [(cx + outer[0] * math.cos(t), cy + outer[1] * math.sin(t)) for t in ts]
        in_pts = [(cx + inner[0] * math.cos(t), cy + inner[1] * math.sin(t)) for t in reversed(ts)]
        self.prism(out_pts + in_pts, "z", z0, z1, mat)

    def revolve(self, profile, mat, cx=0.0, cz=0.0, seg=16, phase=0.0):
        """Surface of revolution around the vertical axis through (cx, cz); `profile` is a
        list of (radius, y) from bottom to top, a radius of 0 closes it at a point."""
        rings = []
        for r, y in profile:
            if r <= 1e-6:
                rings.append([self.bm.verts.new(self._rotated(cx, y, cz))])
            else:
                rings.append([self.bm.verts.new(self._rotated(cx + r * math.cos(phase + 2 * math.pi * k / seg), y,
                                                              cz + r * math.sin(phase + 2 * math.pi * k / seg)))
                              for k in range(seg)])
        faces = []
        if len(rings[0]) > 1:
            faces.append(self.bm.faces.new(list(reversed(rings[0]))))
        for lower, upper in zip(rings, rings[1:]):
            for k in range(seg):
                k1 = (k + 1) % seg
                if len(upper) == 1:
                    faces.append(self.bm.faces.new([lower[k], lower[k1], upper[0]]))
                elif len(lower) == 1:
                    faces.append(self.bm.faces.new([lower[0], upper[k1], upper[k]]))
                else:
                    faces.append(self.bm.faces.new([lower[k], lower[k1], upper[k1], upper[k]]))
        if len(rings[-1]) > 1:
            faces.append(self.bm.faces.new(rings[-1]))
        self._finish(faces, mat)

    def mirror_x_box(self, x0, x1, y0, y1, z0, z1, mat):
        self.box(x0, x1, y0, y1, z0, z1, mat)
        self.box(-x1, -x0, y0, y1, z0, z1, mat)

    def ring(self, r_out, r_in, y0, y1, mat, cx=0.0, cz=0.0, seg=24):
        """Flat annulus (open in the middle) around the vertical axis through (cx, cz)."""
        def circle(r, y):
            return [self.bm.verts.new(self._rotated(cx + r * math.cos(2 * math.pi * k / seg), y,
                                                    cz + r * math.sin(2 * math.pi * k / seg))) for k in range(seg)]
        o0, o1, i0, i1 = circle(r_out, y0), circle(r_out, y1), circle(r_in, y0), circle(r_in, y1)
        faces = []
        for k in range(seg):
            k1 = (k + 1) % seg
            faces.append(self.bm.faces.new([o1[k], o1[k1], i1[k1], i1[k]]))
            faces.append(self.bm.faces.new([o0[k], o0[k1], o1[k1], o1[k]]))
            faces.append(self.bm.faces.new([i0[k1], i0[k], i1[k], i1[k1]]))
            faces.append(self.bm.faces.new([o0[k1], o0[k], i0[k], i0[k1]]))
        self._finish(faces, mat)

    def beam(self, p0, p1, w, mat):
        """Square beam of half width w between two local points."""
        a, b = Vector(p0), Vector(p1)
        d = (b - a).normalized()
        ref = Vector((0.0, 1.0, 0.0)) if abs(d.y) < 0.9 else Vector((1.0, 0.0, 0.0))
        u = d.cross(ref).normalized() * w
        v = d.cross(u).normalized() * w
        offs = [u + v, -u + v, -u - v, u - v]
        v0 = [self.bm.verts.new(self._rotated(*(a + o))) for o in offs]
        v1 = [self.bm.verts.new(self._rotated(*(b + o))) for o in offs]
        faces = [self.bm.faces.new(list(reversed(v0))), self.bm.faces.new(v1)]
        for i in range(4):
            j = (i + 1) % 4
            faces.append(self.bm.faces.new([v0[i], v0[j], v1[j], v1[i]]))
        self._finish(faces, mat)

    def boulder(self, cx, cz, rx, ry, rz, mat, seed=0, sink=0.25, cy=0.0):
        """Low-poly boulder: an icosphere stretched to (rx, ry, rz), its vertices pushed in
        and out by a fixed pseudo-random amount, with the part under the ground cut flat."""
        made = bmesh.ops.create_icosphere(self.bm, subdivisions=1, radius=1.0)
        verts = made["verts"]
        for i, v in enumerate(verts):
            x, y, z = v.co.x, v.co.y, v.co.z
            j = 1.0 + 0.22 * math.sin(12.9898 * (i + 1) + 78.233 * (seed + 1))
            gy = cy + ry * (y * j + sink)
            v.co = self._rotated(cx + rx * x * j, max(0.0, gy), cz + rz * z * j)
        faces = set()
        for v in verts:
            faces.update(v.link_faces)
        self._finish(list(faces), mat)

    def scale_all(self, sx, sy, sz):
        """Scale everything built so far about the pivot (game axes: x, y up, z)."""
        for v in self.bm.verts:
            v.co.x *= sx
            v.co.y *= sz
            v.co.z *= sy

    def mark(self):
        self.bm.verts.ensure_lookup_table()
        return len(self.bm.verts)

    def tilt_since(self, mark, pivot, axis, degrees):
        """Rotate the vertices made since `mark` around a local pivot and a local
        horizontal axis ('x' or 'z')."""
        self.bm.verts.ensure_lookup_table()
        verts = self.bm.verts[mark:]
        ax, az = (1.0, 0.0) if axis == "x" else (0.0, 1.0)
        rx, rz = self._turn(ax, az)
        axis_b = g2b(rx, 0.0, rz)
        rot = Matrix.Rotation(math.radians(degrees), 3, axis_b)
        bmesh.ops.rotate(self.bm, verts=verts, cent=self._rotated(*pivot), matrix=rot)

    def to_object(self, name, collection):
        bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces)
        mesh = bpy.data.meshes.new(name)
        self.bm.to_mesh(mesh)
        self.bm.free()
        mesh.uv_layers.new(name="UVMap")
        for mat_name, _ in PALETTE:
            mesh.materials.append(MATERIALS[mat_name])
        obj = bpy.data.objects.new(name, mesh)
        collection.objects.link(obj)
        return obj


def make_material(name, rgb, emission=False):
    mat = bpy.data.materials.new(name)
    mat.diffuse_color = (*rgb, 1.0)
    mat.use_nodes = True
    nodes = mat.node_tree.nodes
    if emission:
        nodes.clear()
        out = nodes.new("ShaderNodeOutputMaterial")
        em = nodes.new("ShaderNodeEmission")
        em.inputs["Color"].default_value = (*rgb, 1.0)
        em.inputs["Strength"].default_value = 1.0
        mat.node_tree.links.new(em.outputs["Emission"], out.inputs["Surface"])
    else:
        bsdf = nodes.get("Principled BSDF")
        bsdf.inputs["Base Color"].default_value = (*rgb, 1.0)
        bsdf.inputs["Roughness"].default_value = 0.6
    return mat


# ---------------------------------------------------------------------------
# Shared parts
# ---------------------------------------------------------------------------

def foundation(b, half, colour):
    """Slab under the whole footprint with a hazard border and a coloured corner tag."""
    b.at()
    b.box(-half, half, 0.0, 0.06, -half, half, "trim")
    b.box(-half + 0.08, half - 0.08, 0.06, SLAB_TOP, -half + 0.08, half - 0.08, "dark")
    # Hazard border: orange / dark segments along every edge.
    seg = 0.5
    n = int(round(2 * half / seg))
    for side in range(4):
        b.at(0.0, 0.0, 90.0 * side)
        for k in range(n):
            x0 = -half + k * seg
            mat = "accent" if k % 2 == 0 else "dark"
            b.box(x0 + 0.02, x0 + seg - 0.02, SLAB_TOP, SLAB_TOP + 0.02, half - 0.20, half - 0.08, mat)
    b.at()
    for sx in (-1.0, 1.0):
        for sz in (-1.0, 1.0):
            b.box(sx * (half - 0.12) - 0.10, sx * (half - 0.12) + 0.10, SLAB_TOP, SLAB_TOP + 0.04,
                  sz * (half - 0.12) - 0.10, sz * (half - 0.12) + 0.10, colour)


def cabin(b, x, z, yaw, colour, w=0.55, d=0.45, h=1.9):
    """Small control module in the airlock style, its door on local +Z."""
    b.at(x, z, yaw)
    y0 = SLAB_TOP
    b.box(-w - 0.03, w + 0.03, y0, y0 + 0.16, -d - 0.03, d + 0.03, "dark")
    b.box(-w, w, y0, y0 + h, -d, d, "hull")
    b.box(-w - 0.015, w + 0.015, STRIPE[0], STRIPE[1], -d - 0.015, d + 0.015, "accent")
    b.box(-w - 0.03, w + 0.03, y0 + h - 0.10, y0 + h, -d - 0.03, d + 0.03, "trim")
    roof = [(w * math.cos(math.pi * k / 8), y0 + h + 0.28 * math.sin(math.pi * k / 8)) for k in range(9)]
    b.prism(roof, "z", -d, d, "hull")
    # Door, frame and status light on +Z; a window band on the sides.
    b.box(-0.24, 0.24, y0 + 0.02, y0 + 1.50, d, d + 0.03, "dark")
    b.box(-0.30, -0.24, y0 + 0.02, y0 + 1.56, d, d + 0.05, "accent")
    b.box(0.24, 0.30, y0 + 0.02, y0 + 1.56, d, d + 0.05, "accent")
    b.box(-0.30, 0.30, y0 + 1.50, y0 + 1.60, d, d + 0.05, "accent")
    b.box(-0.12, 0.12, y0 + 1.66, y0 + 1.74, d, d + 0.04, "light")
    for sx in (-1.0, 1.0):
        b.box(sx * w - 0.02 if sx > 0 else -w - 0.01, sx * w + 0.01 if sx > 0 else -w + 0.02,
              y0 + 1.20, y0 + 1.55, -d + 0.10, d - 0.10, "glass")
    b.box(-w + 0.10, w - 0.10, y0 + h + 0.20, y0 + h + 0.34, -0.08, 0.08, colour)
    b.at()


def lattice(b, x, z, half0, half1, y0, y1, levels, mat, w=0.035):
    """Four-legged tapered lattice tower with rings and X braces."""
    b.at(x, z)

    def corner(i, t):
        h = half0 + (half1 - half0) * t
        sx, sz = [(-1, -1), (1, -1), (1, 1), (-1, 1)][i]
        return (sx * h, y0 + (y1 - y0) * t, sz * h)

    for i in range(4):
        b.beam(corner(i, 0.0), corner(i, 1.0), w, mat)
    for k in range(levels + 1):
        t = k / levels
        for i in range(4):
            b.beam(corner(i, t), corner((i + 1) % 4, t), w * 0.8, mat)
        if k < levels:
            t1 = (k + 1) / levels
            for i in range(4):
                b.beam(corner(i, t), corner((i + 1) % 4, t1), w * 0.6, mat)
    b.at()


def light_post(b, x, z, h=2.2, lamp="light"):
    b.at(x, z)
    b.cylinder("y", 0.0, 0.0, SLAB_TOP, SLAB_TOP + 0.12, 0.12, "dark", seg=8)
    b.cylinder("y", 0.0, 0.0, SLAB_TOP + 0.12, h, 0.04, "trim", seg=8)
    b.cylinder("y", 0.0, 0.0, h, h + 0.10, 0.08, "dark", seg=8)
    b.cylinder("y", 0.0, 0.0, h + 0.10, h + 0.20, 0.06, lamp, seg=8)
    b.at()


def ore_pile(b, x, z, mat, r=0.35, h=0.30):
    b.at(x, z)
    b.revolve([(r, SLAB_TOP), (r * 0.6, SLAB_TOP + h * 0.7), (0.0, SLAB_TOP + h)], mat, seg=6)
    b.revolve([(r * 0.45, SLAB_TOP), (0.0, SLAB_TOP + h * 0.6)], mat, cx=r * 0.8, cz=-r * 0.3, seg=5, phase=0.4)
    b.at()


# ---------------------------------------------------------------------------
# The buildings
# ---------------------------------------------------------------------------

def build_iron_mine(collection):
    b = Builder()
    foundation(b, 2.0, "iron")
    # Drill collar in the middle of the footprint.
    b.revolve([(0.80, SLAB_TOP), (0.80, 0.24), (0.62, 0.24), (0.62, 0.20)], "trim", seg=12)
    b.revolve([(0.62, 0.20), (0.0, 0.20)], "dark", seg=12)
    # Derrick: tapered lattice tower, crown block, drill string and travelling motor.
    lattice(b, 0.0, 0.0, 0.70, 0.26, 0.24, 4.10, 5, "trim")
    b.box(-0.34, 0.34, 4.10, 4.36, -0.34, 0.34, "iron")
    b.box(-0.36, 0.36, 4.36, 4.42, -0.36, 0.36, "accent")
    b.cylinder("y", 0.0, 0.0, 4.42, 4.55, 0.08, "light", seg=8)
    b.cylinder("y", 0.0, 0.0, 0.10, 4.10, 0.07, "dark", seg=8)
    b.box(-0.30, 0.30, 2.10, 2.70, -0.26, 0.26, "iron")
    b.box(-0.31, 0.31, 2.36, 2.46, -0.27, 0.27, "accent")
    b.box(-0.20, 0.20, 0.24, 0.62, -0.20, 0.20, "dark")          # drill head at the collar
    # Ore conveyor from the collar to the hopper in the +X +Z corner, and the ore pile.
    b.beam((0.55, 0.45, 0.55), (1.20, 1.25, 1.20), 0.12, "dark")
    b.beam((0.55, 0.58, 0.55), (1.20, 1.38, 1.20), 0.09, "iron")
    hx, hz = 1.42, 1.42
    for dx in (-0.22, 0.22):
        for dz in (-0.22, 0.22):
            b.box(hx + dx - 0.03, hx + dx + 0.03, SLAB_TOP, 0.95, hz + dz - 0.03, hz + dz + 0.03, "dark")
    b.at(hx, hz)
    b.revolve([(0.10, 0.70), (0.34, 1.10), (0.34, 1.40)], "iron", seg=8)
    b.revolve([(0.36, 1.40), (0.36, 1.46)], "trim", seg=8)
    b.at()
    ore_pile(b, 1.30, 0.55, "iron")
    ore_pile(b, 0.60, 1.40, "iron", r=0.28, h=0.24)
    # Control cabin in the -X -Z corner, power box and a warning light.
    cabin(b, 1.35, -1.30, 0.0, "iron")
    b.box(-1.75, -1.25, SLAB_TOP, 0.85, 1.05, 1.65, "dark")
    b.box(-1.76, -1.24, 0.55, 0.65, 1.04, 1.66, "accent")
    b.box(-1.60, -1.40, 0.85, 0.95, 1.25, 1.45, "light")
    light_post(b, -1.65, -1.65, lamp="accent")
    return b.to_object("exterior_iron_mine", collection)


def build_copper_mine(collection):
    b = Builder()
    foundation(b, 2.0, "copper")
    # Open cutting pit: octagonal rim with copper crystals inside.
    b.revolve([(1.05, SLAB_TOP), (1.05, 0.40), (0.92, 0.40), (0.92, 0.12)], "trim", seg=8, phase=math.pi / 8)
    b.revolve([(0.92, 0.12), (0.0, 0.12)], "dark", seg=8, phase=math.pi / 8)
    b.revolve([(1.07, 0.30), (1.07, 0.36)], "accent", seg=8, phase=math.pi / 8)
    for i, (x, z, h) in enumerate(((0.35, 0.20, 0.75), (-0.30, 0.35, 0.55), (0.05, -0.40, 0.65), (-0.40, -0.25, 0.45), (0.45, -0.35, 0.40))):
        b.at(x, z)
        b.revolve([(0.12, 0.12), (0.10, 0.12 + h * 0.7), (0.0, 0.12 + h)], "copper", seg=5, phase=0.3 * i)
    b.at()
    # Gantry over the pit: two A-frames on X, a beam, a trolley and the cutter head.
    for sx in (-1.0, 1.0):
        x = sx * 1.55
        b.beam((x, SLAB_TOP, -1.25), (x, 3.10, 0.0), 0.05, "trim")
        b.beam((x, SLAB_TOP, 1.25), (x, 3.10, 0.0), 0.05, "trim")
        b.beam((x, 1.2, -0.75), (x, 1.2, 0.75), 0.035, "trim")
        b.box(x - 0.10, x + 0.10, SLAB_TOP, SLAB_TOP + 0.10, -1.40, -1.10, "dark")
        b.box(x - 0.10, x + 0.10, SLAB_TOP, SLAB_TOP + 0.10, 1.10, 1.40, "dark")
    b.box(-1.70, 1.70, 3.05, 3.30, -0.14, 0.14, "copper")
    b.box(-1.72, 1.72, 3.30, 3.34, -0.16, 0.16, "trim")
    b.box(-0.30, 0.30, 2.80, 3.05, -0.24, 0.24, "dark")
    b.box(-0.31, 0.31, 2.88, 2.94, -0.25, 0.25, "accent")
    b.cylinder("y", 0.0, 0.0, 1.30, 2.80, 0.03, "dark", seg=6)
    b.cylinder("z", 0.0, 1.05, -0.20, 0.20, 0.26, "copper", seg=10)   # cutter wheel
    b.cylinder("z", 0.0, 1.05, -0.24, 0.24, 0.10, "dark", seg=8)
    b.box(-0.12, 0.12, 1.05, 1.35, -0.12, 0.12, "dark")
    # Ore cart on rails along the -Z edge.
    for z in (-1.62, -1.38):
        b.box(-1.75, 1.75, SLAB_TOP, SLAB_TOP + 0.05, z - 0.03, z + 0.03, "dark")
    b.box(0.35, 1.15, 0.22, 0.58, -1.70, -1.30, "trim")
    b.box(0.34, 1.16, 0.40, 0.46, -1.71, -1.29, "copper")
    for x in (0.50, 1.00):
        b.cylinder("z", x, 0.18, -1.68, -1.32, 0.08, "dark", seg=8)
    for x, h in ((0.55, 0.30), (0.80, 0.38), (1.00, 0.26)):
        b.at(x, -1.50)
        b.revolve([(0.10, 0.58), (0.0, 0.58 + h)], "copper", seg=5)
    b.at()
    cabin(b, 1.35, 1.30, 180.0, "copper")
    light_post(b, -1.65, 1.65, lamp="accent")
    return b.to_object("exterior_copper_mine", collection)


def build_water_extractor(collection):
    b = Builder()
    foundation(b, 2.0, "water")
    # Main water tank (+X half).
    tx, tz = 0.75, 0.0
    b.at(tx, tz)
    b.revolve([(1.02, SLAB_TOP), (1.02, 0.24)], "dark", seg=16)
    b.revolve([(0.98, SLAB_TOP), (0.98, 2.30)], "hull", seg=16)
    b.revolve([(0.995, STRIPE[0]), (0.995, STRIPE[1])], "accent", seg=16)
    b.revolve([(0.995, 1.55), (0.995, 1.75)], "water", seg=16)
    b.revolve([(1.01, 2.22), (1.01, 2.34)], "trim", seg=16)
    b.revolve([(0.98, 2.34), (0.80, 2.62), (0.40, 2.80), (0.0, 2.84)], "hull", seg=16)
    b.cylinder("y", 0.0, 0.0, 2.80, 2.98, 0.16, "trim", seg=10)
    b.cylinder("y", 0.0, 0.0, 2.98, 3.06, 0.08, "water", seg=10)
    for k in range(8):
        b.yaw_deg = 22.5 + 45.0 * k
        b.box(0.96, 1.03, 0.24, 2.22, -POST_HALF, POST_HALF, "trim")
    b.yaw_deg = 0.0
    # Ladder up the tank's -Z side.
    for x in (-0.14, 0.14):
        b.box(x - 0.02, x + 0.02, 0.20, 2.40, -1.10, -1.06, "dark")
    for k in range(9):
        y = 0.40 + 0.22 * k
        b.box(-0.14, 0.14, y, y + 0.03, -1.10, -1.06, "dark")
    b.at()
    # Ice drill and pump in the -X +Z corner.
    px, pz = -1.05, 1.05
    lattice(b, px, pz, 0.45, 0.18, SLAB_TOP, 2.70, 4, "trim")
    b.at(px, pz)
    b.box(-0.22, 0.22, 2.70, 2.92, -0.22, 0.22, "water")
    b.cylinder("y", 0.0, 0.0, 0.0, 2.70, 0.06, "dark", seg=8)
    b.box(-0.35, 0.35, SLAB_TOP, 0.70, -0.35, 0.35, "dark")
    b.box(-0.36, 0.36, 0.45, 0.55, -0.36, 0.36, "water")
    b.at()
    # Melter with radiator fins in the -X -Z corner.
    mx, mz = -1.05, -1.05
    b.box(mx - 0.60, mx + 0.60, SLAB_TOP, 1.35, mz - 0.55, mz + 0.55, "hull")
    b.box(mx - 0.62, mx + 0.62, SLAB_TOP, SLAB_TOP + 0.16, mz - 0.57, mz + 0.57, "dark")
    b.box(mx - 0.615, mx + 0.615, STRIPE[0], STRIPE[1], mz - 0.565, mz + 0.565, "accent")
    b.box(mx - 0.62, mx + 0.62, 1.30, 1.40, mz - 0.57, mz + 0.57, "trim")
    for k in range(6):
        x = mx - 0.45 + 0.18 * k
        b.box(x - 0.03, x + 0.03, 1.40, 1.85, mz - 0.45, mz + 0.45, "dark")
    # Pipes from the pump and the melter to the tank.
    b.cylinder("x", pz, 0.55, px + 0.35, tx - 0.90, 0.09, "water", seg=10)
    b.cylinder("x", mz + 0.30, 0.80, mx + 0.60, tx - 0.95, 0.08, "water", seg=10)
    b.cylinder("z", px, 0.55, mz + 0.55, pz - 0.35, 0.08, "trim", seg=10)
    # Console on the -X side (the access side).
    b.box(-1.95, -1.65, SLAB_TOP, 1.05, -0.25, 0.25, "dark")
    b.box(-1.96, -1.64, 0.62, 0.70, -0.26, 0.26, "accent")
    b.box(-1.97, -1.95, 0.75, 1.00, -0.20, 0.20, "glass")
    b.box(-1.85, -1.75, 1.05, 1.13, -0.06, 0.06, "light")
    return b.to_object("exterior_water_extractor", collection)


def build_solar_panel(collection):
    b = Builder()
    foundation(b, 2.0, "solar")
    # One large panel (3.1 x 3.3 m) tilted 25 deg, high edge on +Z, over most of the
    # footprint; the -X strip stays free for the inverter (the access side).
    cx, w, d, h, tilt = 0.25, 1.55, 1.65, 1.30, 25.0
    s_t, c_t = math.sin(math.radians(tilt)), math.cos(math.radians(tilt))
    for x in (cx - 1.20, cx, cx + 1.20):
        b.box(x - 0.10, x + 0.10, SLAB_TOP, SLAB_TOP + 0.10, -0.10, 0.10, "dark")
        b.box(x - 0.045, x + 0.045, SLAB_TOP + 0.10, h - 0.06, -0.045, 0.045, "trim")
        for sz in (-1.0, 1.0):
            b.box(x - 0.08, x + 0.08, SLAB_TOP, SLAB_TOP + 0.08, sz * 1.15 - 0.08, sz * 1.15 + 0.08, "dark")
            b.beam((x, SLAB_TOP + 0.08, sz * 1.15), (x, h + sz * s_t - 0.08, sz * c_t), 0.03, "trim")
    b.beam((cx - 1.45, h - 0.10, 0.0), (cx + 1.45, h - 0.10, 0.0), 0.04, "trim")
    m = b.mark()
    b.box(cx - w, cx + w, h, h + 0.06, -d, d, "trim")
    b.box(cx - w + 0.06, cx + w - 0.06, h + 0.06, h + 0.08, -d + 0.06, d - 0.06, "solar")
    cols, rows = 6, 5
    for k in range(1, cols):
        x = cx - w + 2 * w * k / cols
        b.box(x - 0.014, x + 0.014, h + 0.08, h + 0.09, -d + 0.06, d - 0.06, "trim")
    for k in range(1, rows):
        z = -d + 2 * d * k / rows
        b.box(cx - w + 0.06, cx + w - 0.06, h + 0.08, h + 0.09, z - 0.014, z + 0.014, "trim")
    b.box(cx - w, cx + w, h + 0.06, h + 0.10, d - 0.10, d, "accent")      # top edge trim
    b.tilt_since(m, (cx, h, 0.0), "x", -tilt)
    # Inverter on the -X side (the access side), cable tray to the panel posts.
    b.box(-1.60, cx + 1.20, SLAB_TOP, SLAB_TOP + 0.06, -0.06, 0.06, "dark")
    b.box(-1.95, -1.55, SLAB_TOP, 1.00, -0.30, 0.30, "hull")
    b.box(-1.96, -1.54, SLAB_TOP, SLAB_TOP + 0.14, -0.31, 0.31, "dark")
    b.box(-1.96, -1.54, STRIPE[0] - 0.25, STRIPE[1] - 0.25, -0.31, 0.31, "accent")
    b.box(-1.97, -1.53, 0.96, 1.04, -0.32, 0.32, "trim")
    b.box(-1.97, -1.95, 0.45, 0.65, -0.18, 0.18, "solar")
    b.box(-1.80, -1.70, 1.04, 1.12, -0.06, 0.06, "light")
    # Sensor mast beside the inverter.
    b.cylinder("y", -1.75, 1.40, SLAB_TOP, 1.90, 0.035, "trim", seg=8)
    b.box(-1.85, -1.65, 1.90, 1.98, 1.30, 1.50, "dark")
    b.cylinder("y", -1.75, 1.40, 1.98, 2.05, 0.05, "light", seg=8)
    return b.to_object("exterior_solar_panel", collection)


def build_landing_pad(collection):
    b = Builder()
    half = 3.0
    top = 0.28
    c = 0.55   # chamfer
    octagon = [(-half + c, -half), (half - c, -half), (half, -half + c), (half, half - c),
               (half - c, half), (-half + c, half), (-half, half - c), (-half, -half + c)]
    # Raised deck: trim sides, dark skirt, dark deck.
    b.prism([(x * 0.995, z * 0.995) for x, z in octagon], "y", 0.08, top - 0.04, "trim")
    inset = [(x * 0.985, z * 0.985) for x, z in octagon]
    b.prism(inset, "y", top - 0.04, top, "dark")
    b.prism([(x, z) for x, z in octagon], "y", 0.0, 0.08, "dark")
    b.prism([(x * 0.99, z * 0.99) for x, z in octagon], "y", 0.0, top - 0.04, "trim")
    # Hazard stripes along the four straight edges, chevrons on the chamfers.
    seg = 0.5
    for side in range(4):
        b.at(0.0, 0.0, 90.0 * side)
        n = int(round((2 * (half - c)) / seg))
        for k in range(n):
            x0 = -half + c + k * seg
            b.box(x0 + 0.03, x0 + seg - 0.03, top, top + 0.015, half - 0.30, half - 0.10, "accent" if k % 2 == 0 else "trim")
    b.at()
    # Landing target: two rings and four ticks, a cross in the middle.
    b.ring(1.75, 1.55, top - 0.01, top + 0.02, "accent", seg=24)
    b.ring(0.85, 0.75, top - 0.01, top + 0.02, "hull", seg=20)
    for k in range(4):
        b.at(0.0, 0.0, 90.0 * k)
        b.box(-0.08, 0.08, top, top + 0.02, 1.85, 2.35, "accent")
    b.at()
    b.box(-0.45, 0.45, top, top + 0.025, -0.08, 0.08, "hull")
    b.box(-0.08, 0.08, top, top + 0.025, -0.45, 0.45, "hull")
    # Edge lights in the middle of every side and lamp posts on the chamfers.
    for k in range(4):
        b.at(0.0, 0.0, 90.0 * k)
        for x in (-0.6, 0.6):
            b.box(x - 0.10, x + 0.10, top, top + 0.08, half - 0.10, half - 0.01, "dark")
            b.box(x - 0.06, x + 0.06, top + 0.08, top + 0.13, half - 0.08, half - 0.03, "light")
    b.at()
    for sx in (-1.0, 1.0):
        for sz in (-1.0, 1.0):
            x, z = sx * (half - 0.42), sz * (half - 0.42)
            b.at(x, z)
            b.cylinder("y", 0.0, 0.0, top, top + 0.14, 0.13, "dark", seg=8)
            b.cylinder("y", 0.0, 0.0, top + 0.14, 1.55, 0.045, "trim", seg=8)
            b.cylinder("y", 0.0, 0.0, 1.55, 1.65, 0.09, "dark", seg=8)
            b.cylinder("y", 0.0, 0.0, 1.65, 1.78, 0.07, "accent" if sx * sz > 0 else "light", seg=8)
    b.at()
    # Fuel / cargo connector on the -X side of the deck.
    b.box(-2.70, -2.25, top, top + 0.55, -0.35, 0.35, "hull")
    b.box(-2.71, -2.24, top + 0.20, top + 0.28, -0.36, 0.36, "accent")
    b.box(-2.72, -2.23, top + 0.55, top + 0.62, -0.37, 0.37, "trim")
    b.cylinder("x", 0.0, top + 0.40, -2.25, -2.05, 0.06, "dark", seg=8)
    return b.to_object("exterior_landing_pad", collection)


def beacon_vestibule(b, r_in, half, colour):
    """Airlock-profile wing on local +Z, from the station wall to the footprint edge."""
    z0, z1 = r_in - 0.30, half
    w_in, w_wall = 1.0 - WALL_T, 0.97
    top = 2.42
    b.box(-w_in, w_in, 0.0, 0.10, z0, z1, "trim")
    b.mirror_x_box(w_in, w_wall, 0.0, top, z0, z1 - 0.06, "hull")
    b.mirror_x_box(w_wall, 1.0, 0.0, 0.16, z0, z1 - 0.06, "dark")
    b.mirror_x_box(w_wall, 1.0, STRIPE[0], STRIPE[1], z0, z1 - 0.06, "accent")
    roof = [(w_wall * math.cos(math.pi * k / 10), top + 0.55 * math.sin(math.pi * k / 10)) for k in range(11)]
    b.prism(roof, "z", z0, z1 - 0.06, "hull")
    for zr in (z0 + 0.9, z1 - 0.20):
        b.mirror_x_box(w_wall, 1.0, 0.0, top, zr, zr + 0.14, "trim")
        b.arch_band(0.0, top, (1.0, 0.59), (0.9, 0.49), 0.0, math.pi, zr, zr + 0.14, "trim", steps=10)
    zf = z1 - 0.06 - WALL_T
    b.mirror_x_box(0.70, w_in, 0.0, top, zf, z1 - 0.06, "hull")
    b.box(-0.70, 0.70, 2.20, top, zf, z1 - 0.06, "hull")
    b.box(-0.70, 0.70, 0.10, 2.20, zf + 0.02, zf + 0.06, "dark")
    b.box(-0.03, 0.03, 0.10, 2.20, zf + 0.06, zf + 0.08, "trim")
    b.mirror_x_box(0.70, 0.84, 0.10, 2.20, z1 - 0.06, z1, "accent")
    b.box(-0.84, 0.84, 2.20, 2.36, z1 - 0.06, z1, "accent")
    b.box(-0.26, 0.26, 2.40, 2.50, z1 - 0.06, z1, colour)


def beacon_dish(b, x, z, yaw, radius=1.35, dy=2.60):
    """Ground dish on a pylon, tilted to the sky away from the station."""
    b.at(x, z, yaw)
    b.cylinder("y", 0.0, 0.0, SLAB_TOP, SLAB_TOP + 0.25, 0.55, "dark", seg=8)
    b.cylinder("y", 0.0, 0.0, SLAB_TOP + 0.25, dy - 0.05, 0.16, "trim", seg=10)
    b.box(-0.30, 0.30, 1.0, 1.6, -0.30, 0.30, "hull")
    b.box(-0.31, 0.31, STRIPE[0] + 0.1, STRIPE[1] + 0.1, -0.31, 0.31, "accent")
    m = b.mark()
    b.revolve([(0.20, dy - 0.12), (0.20, dy)], "dark", seg=10)
    b.revolve([(0.20, dy), (radius * 0.5, dy + 0.10), (radius * 0.85, dy + 0.32), (radius, dy + 0.50)], "hull", seg=18)
    b.ring(radius + 0.03, radius - 0.08, dy + 0.46, dy + 0.55, "trim", seg=18)
    for k in range(3):
        a = 2 * math.pi * k / 3 + math.pi / 2
        b.beam(((radius - 0.05) * math.cos(a), dy + 0.50, (radius - 0.05) * math.sin(a)), (0.0, dy + 1.30, 0.0), 0.022, "trim")
    b.cylinder("y", 0.0, 0.0, dy + 1.24, dy + 1.42, 0.10, "aurite", seg=8)
    b.tilt_since(m, (0.0, dy, 0.0), "x", 35.0)
    b.at()


def aurite_cells(b, x, z):
    """Cluster of three Aurite power cells with glowing rings."""
    for k in range(3):
        a = 2 * math.pi * k / 3 + 0.3
        px, pz = x + 0.55 * math.cos(a), z + 0.55 * math.sin(a)
        b.cylinder("y", px, pz, SLAB_TOP, SLAB_TOP + 0.15, 0.36, "dark", seg=10)
        b.cylinder("y", px, pz, SLAB_TOP + 0.15, 1.90, 0.30, "hull", seg=10)
        for y in (0.70, 1.20):
            b.cylinder("y", px, pz, y, y + 0.10, 0.31, "aurite", seg=10)
        b.cylinder("y", px, pz, 1.90, 2.00, 0.22, "trim", seg=10)
        b.cylinder("y", px, pz, 2.00, 2.10, 0.08, "light", seg=6)


def build_haven_beacon(collection):
    b = Builder()
    half = 5.0
    foundation(b, half, "aurite")
    b.ring(4.0, 3.70, SLAB_TOP, SLAB_TOP + 0.03, "accent", seg=32)
    # Octagonal main station in the corridor wall style.
    r = 2.60
    ph = math.pi / 8
    top = 3.20
    b.revolve([(r + 0.05, SLAB_TOP), (r + 0.05, 0.24)], "dark", seg=8, phase=ph)
    b.revolve([(r, SLAB_TOP), (r, top)], "hull", seg=8, phase=ph)
    b.revolve([(r + 0.015, STRIPE[0]), (r + 0.015, STRIPE[1])], "accent", seg=8, phase=ph)
    b.revolve([(r + 0.015, 2.55), (r + 0.015, 2.75)], "aurite", seg=8, phase=ph)
    b.revolve([(r + 0.04, top), (r + 0.04, top + 0.14)], "trim", seg=8, phase=ph)
    b.revolve([(r - 0.05, top + 0.14), (r - 0.80, top + 0.55), (1.30, top + 0.70), (0.0, top + 0.72)], "hull", seg=8, phase=ph)
    for k in range(8):
        b.yaw_deg = 45.0 * k
        b.box(r * math.cos(ph) - 0.02, r * math.cos(ph) + 0.08, 0.24, top, -POST_HALF * 1.5, POST_HALF * 1.5, "trim")
    b.yaw_deg = 0.0
    # Window band on the four diagonal faces.
    for k in range(4):
        b.at(0.0, 0.0, 45.0 + 90.0 * k)
        zf = r * math.cos(ph)
        b.box(-0.60, 0.60, 1.55, 2.15, zf - 0.02, zf + 0.03, "glass")
    b.at()
    # Wings with doors to the two access sides (-X and +X, the middle of the side).
    for yaw in (90.0, 270.0):
        b.at(0.0, 0.0, yaw)
        beacon_vestibule(b, r, half, "aurite")
    b.at()
    # The beacon mast: tall tapered lattice, a service ring and the Aurite beacon on top.
    y0 = top + 0.70
    y1 = 14.0
    lattice(b, 0.0, 0.0, 1.00, 0.32, y0, y1, 9, "trim", w=0.06)
    t_ring = 0.45
    hr = 1.00 + (0.32 - 1.00) * t_ring
    ring_y = y0 + (y1 - y0) * t_ring
    b.ring(hr + 0.55, hr - 0.05, ring_y, ring_y + 0.10, "dark", seg=16)
    b.ring(hr + 0.57, hr + 0.47, ring_y + 0.10, ring_y + 0.40, "accent", seg=16)
    for yy, lamp in ((y0 + 2.5, "accent"), (y1 - 2.0, "light")):
        h = 1.00 + (0.32 - 1.00) * (yy - y0) / (y1 - y0)
        for k in range(4):
            b.at(0.0, 0.0, 90.0 * k)
            b.box(-0.12, 0.12, yy, yy + 0.18, h, h + 0.10, lamp)
        b.at()
    b.cylinder("y", 0.0, 0.0, y1, y1 + 0.20, 0.55, "dark", seg=12)
    b.cylinder("y", 0.0, 0.0, y1 + 0.20, y1 + 0.32, 0.60, "trim", seg=12)
    b.revolve([(0.30, y1 + 0.32), (0.42, y1 + 0.90), (0.30, y1 + 1.60), (0.0, y1 + 2.30)], "aurite", seg=6)
    b.cylinder("y", 0.0, 0.0, y1 + 2.30, y1 + 2.60, 0.04, "trim", seg=6)
    b.cylinder("y", 0.0, 0.0, y1 + 2.60, y1 + 2.72, 0.09, "light", seg=8)
    # Struts from the station roof to the mast foot.
    for k in range(4):
        a = math.pi / 4 + math.pi / 2 * k
        b.beam((1.9 * math.cos(a), top + 0.40, 1.9 * math.sin(a)), (0.85 * math.cos(a), y0 + 1.6, 0.85 * math.sin(a)), 0.05, "dark")
    # Two big dishes and two Aurite power banks in the corners, conduits to the station.
    beacon_dish(b, 3.45, -3.45, 45.0)
    beacon_dish(b, -3.45, 3.45, 225.0)
    for x, z in ((3.55, 3.55), (-3.55, -3.55)):
        aurite_cells(b, x, z)
        b.beam((x * 0.78, 0.30, z * 0.78), (x * 0.58, 0.30, z * 0.58), 0.08, "aurite")
    # Lamp posts in the middle of the -Z and +Z edges.
    for z in (-4.55, 4.55):
        for x in (-1.2, 1.2):
            light_post(b, x, z, h=2.8, lamp="aurite")
    return b.to_object("exterior_haven_beacon", collection)


DEPOSIT_SCALE = (2.0, 1.6, 2.0)   # the 2 x 2 layouts below become 4 x 4 deposits


def regolith_patch(b, radius, seed):
    """Irregular flat patch of darker ground under a deposit (inside the 2 x 2 cells)."""
    n = 10
    poly = []
    for k in range(n):
        a = 2 * math.pi * k / n
        r = radius * (0.86 + 0.12 * math.sin(7.0 * k + seed))
        poly.append((r * math.cos(a), r * math.sin(a)))
    b.prism(poly, "y", 0.0, 0.025, "regolith")


def crystal(b, x, z, h, r, mat, lean_x=0.0, lean_z=0.0, seg=5):
    """Prism crystal with a pointed tip, leaning by (lean_x, lean_z) at the top."""
    base = [(x + r * math.cos(2 * math.pi * k / seg), z + r * math.sin(2 * math.pi * k / seg)) for k in range(seg)]
    mid_y = h * 0.72
    bottom = [b.bm.verts.new(b._rotated(px, 0.0, pz)) for px, pz in base]
    middle = [b.bm.verts.new(b._rotated(px + lean_x * 0.72, mid_y, pz + lean_z * 0.72)) for px, pz in base]
    tip = b.bm.verts.new(b._rotated(x + lean_x, h, z + lean_z))
    faces = [b.bm.faces.new(list(reversed(bottom)))]
    for k in range(seg):
        k1 = (k + 1) % seg
        faces.append(b.bm.faces.new([bottom[k], bottom[k1], middle[k1], middle[k]]))
        faces.append(b.bm.faces.new([middle[k], middle[k1], tip]))
    b._finish(faces, mat)


def build_deposit_iron(collection):
    b = Builder()
    regolith_patch(b, 0.98, 1.0)
    # A big split boulder, two smaller ones and loose chunks of iron ore with rust.
    b.boulder(-0.15, 0.05, 0.62, 0.78, 0.55, "rock", seed=1)
    b.boulder(0.40, -0.35, 0.40, 0.55, 0.38, "rock_dark", seed=2)
    b.boulder(0.45, 0.45, 0.34, 0.42, 0.30, "rock", seed=3)
    b.boulder(-0.55, -0.55, 0.30, 0.32, 0.26, "rock_dark", seed=4)
    for i, (x, z, r) in enumerate(((-0.05, -0.62, 0.20), (0.75, 0.05, 0.18), (-0.70, 0.40, 0.19),
                                    (0.10, 0.75, 0.16), (-0.42, 0.75, 0.13), (0.75, -0.72, 0.14),
                                    (-0.78, -0.15, 0.14))):
        b.boulder(x, z, r, r * 0.9, r, "ore_iron" if i % 2 == 0 else "rust", seed=10 + i, sink=0.1)
    # Ore veins: dark metallic and rusty patches breaking through the big boulders.
    b.boulder(-0.20, -0.20, 0.30, 0.12, 0.26, "ore_iron", seed=20, cy=0.78)
    b.boulder(-0.45, 0.25, 0.18, 0.16, 0.22, "rust", seed=21, cy=0.45)
    b.boulder(0.05, 0.30, 0.22, 0.12, 0.18, "rust", seed=22, cy=0.70)
    b.boulder(0.45, -0.38, 0.20, 0.10, 0.18, "ore_iron", seed=23, cy=0.50)
    b.scale_all(*DEPOSIT_SCALE)
    return b.to_object("deposit_iron", collection)


def build_deposit_copper(collection):
    b = Builder()
    regolith_patch(b, 0.98, 2.0)
    b.boulder(-0.30, 0.20, 0.55, 0.55, 0.50, "rock", seed=5)
    b.boulder(0.45, -0.30, 0.42, 0.42, 0.40, "rock_dark", seed=6)
    b.boulder(-0.50, -0.55, 0.28, 0.28, 0.26, "rock", seed=7)
    # Copper and malachite crystals breaking out of the rock.
    for i, (x, z, h, r, lx, lz) in enumerate((
            (0.05, 0.05, 1.25, 0.15, 0.10, 0.06), (0.30, 0.30, 0.95, 0.12, 0.22, 0.18),
            (-0.15, -0.20, 0.85, 0.11, -0.18, -0.16), (0.20, -0.05, 0.70, 0.09, 0.20, -0.10),
            (-0.05, 0.40, 0.75, 0.10, -0.08, 0.22), (0.60, 0.40, 0.60, 0.09, 0.15, 0.10),
            (-0.60, 0.55, 0.55, 0.08, -0.15, 0.12), (0.65, -0.65, 0.50, 0.08, 0.12, -0.15))):
        crystal(b, x, z, h, r, "copper" if i % 3 != 1 else "malachite", lx, lz)
    for i, (x, z, r) in enumerate(((0.70, 0.05, 0.14), (-0.70, -0.10, 0.15), (0.05, -0.72, 0.13))):
        b.boulder(x, z, r, r * 0.8, r, "malachite" if i == 1 else "copper", seed=30 + i, sink=0.1)
    b.scale_all(*DEPOSIT_SCALE)
    return b.to_object("deposit_copper", collection)


# ---------------------------------------------------------------------------
# Scene, export, previews
# ---------------------------------------------------------------------------

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
MATERIALS = {name: make_material(name, rgb) for name, rgb in PALETTE}

export_col = bpy.data.collections.new("ARKFALL_export")
preview_col = bpy.data.collections.new("Preview_lineup")
scene.collection.children.link(export_col)
scene.collection.children.link(preview_col)

deposits = [build_deposit_iron(export_col), build_deposit_copper(export_col)]
buildings = [build_iron_mine(export_col), build_copper_mine(export_col), build_water_extractor(export_col),
             build_solar_panel(export_col), build_landing_pad(export_col), build_haven_beacon(export_col)]

os.makedirs(MODELS_DIR, exist_ok=True)
report = {}
for obj in buildings + deposits:
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    obj_path = os.path.join(MODELS_DIR, obj.name + ".obj")
    bpy.ops.wm.obj_export(filepath=obj_path, export_selected_objects=True, export_uv=True,
                          export_normals=True, export_materials=True, export_triangulated_mesh=True,
                          export_smooth_groups=False, export_colors=False, apply_modifiers=True,
                          forward_axis="NEGATIVE_Z", up_axis="Y", path_mode="AUTO")
    used = []
    with open(obj_path, encoding="utf-8") as fh:
        lines = fh.read().splitlines()
    for line in lines:
        if line.startswith("usemtl "):
            name = line.split()[1]
            if name not in used:
                used.append(name)
    with open(obj_path, "w", encoding="utf-8", newline="\n") as fh:
        fh.write("# ARKFALL exterior building, generated by tools/blender/build_exterior.py\n")
        fh.write("\n".join(l for l in lines if not l.startswith("#")) + "\n")
    with open(os.path.join(MODELS_DIR, obj.name + ".mtl"), "w", encoding="utf-8", newline="\n") as fh:
        fh.write("# ARKFALL exterior building, generated by tools/blender/build_exterior.py\n")
        for name in used:
            rgb = dict(PALETTE)[name]
            fh.write(f"\nnewmtl {name}\nKd {rgb[0]:.7g} {rgb[1]:.7g} {rgb[2]:.7g}\n")
    xs, ys, zs = [], [], []
    for v in obj.data.vertices:
        xs.append(v.co.x); ys.append(v.co.z); zs.append(-v.co.y)
    report[obj.name] = {
        "bounds_min": [round(min(xs), 6), round(min(ys), 6), round(min(zs), 6)],
        "bounds_max": [round(max(xs), 6), round(max(ys), 6), round(max(zs), 6)],
        "triangles": sum(len(p.vertices) - 2 for p in obj.data.polygons),
    }

# ---- preview line-up --------------------------------------------------------
SPACING = 10.0


def place(mesh_obj, name, game_m):
    inst = bpy.data.objects.new(name, mesh_obj.data)
    inst.matrix_world = to_blender_matrix(game_m)
    preview_col.objects.link(inst)
    return inst


export_col.hide_render = True
OFFSETS = [0.0, 0.0, 0.0, 0.0, 0.0, -5.0]   # the 10 x 10 Haven Beacon needs more room
for i, obj in enumerate(buildings):
    place(obj, obj.name + "_preview", game_matrix(-i * SPACING + OFFSETS[i], 0.0, 0.0))

ground_mat = make_material("mars_ground", (0.72, 0.38, 0.24))
bpy.ops.mesh.primitive_plane_add(size=260, location=g2b(-22.0, -0.002, 0.0))
ground = bpy.context.active_object
ground.name = "ground"
ground.data.materials.append(ground_mat)
for c in ground.users_collection:
    c.objects.unlink(ground)
preview_col.objects.link(ground)

bpy.ops.object.select_all(action="DESELECT")
bpy.ops.wm.obj_import(filepath=ASTRONAUT_OBJ, forward_axis="NEGATIVE_Z", up_axis="Y")
parts = list(bpy.context.selected_objects)
bpy.context.view_layer.objects.active = parts[0]
if len(parts) > 1:
    bpy.ops.object.join()
astro_src = bpy.context.active_object
astro_src.name = "astronaut_source"
bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
for c in astro_src.users_collection:
    c.objects.unlink(astro_src)
export_col.objects.link(astro_src)
HALVES = [2.0, 2.0, 2.0, 2.0, 3.0, 5.0]
for i, half in enumerate(HALVES):
    # On an access cell of the -X side (the camera side), one cell out of the footprint.
    place(astro_src, f"astronaut_{i}", game_matrix(-i * SPACING + OFFSETS[i] - half - 0.5, 0.0, -0.5, 110.0, ASTRONAUT_SCALE))

sun_data = bpy.data.lights.new("sun", "SUN")
sun_data.energy = 3.2
sun_data.angle = math.radians(8)
sun = bpy.data.objects.new("sun", sun_data)
sun.rotation_euler = (math.radians(50), math.radians(10), math.radians(35))
preview_col.objects.link(sun)
world = bpy.data.worlds.new("world")
world.use_nodes = True
world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.55, 0.47, 0.42, 1.0)
world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.9
scene.world = world
scene.view_settings.view_transform = "Standard"
try:
    scene.render.engine = "BLENDER_EEVEE"
except TypeError:
    scene.render.engine = "BLENDER_EEVEE_NEXT"
scene.render.resolution_x, scene.render.resolution_y = 1200, 900


def make_camera(name, location, target, lens=35):
    cam_data = bpy.data.cameras.new(name)
    cam_data.clip_start = 0.05
    cam_data.clip_end = 300
    cam_data.lens = lens
    cam = bpy.data.objects.new(name, cam_data)
    loc, tgt = g2b(*location), g2b(*target)
    cam.location = loc
    cam.rotation_euler = (tgt - loc).to_track_quat("-Z", "Y").to_euler()
    preview_col.objects.link(cam)
    return cam


renders = {}
os.makedirs(RENDERS_DIR, exist_ok=True)


def render(cam, filename):
    scene.camera = cam
    path = os.path.join(RENDERS_DIR, filename)
    scene.render.filepath = path
    bpy.ops.render.render(write_still=True)
    renders[filename] = path


# One three-quarter view per building from the south-west (-X, -Z): the -X side is the
# access side of the Water Extractor and the Solar Panel. Then the whole line-up.
CAMS = [  # (offset from the model, target height, lens)
    ((-5.8, 4.8, -6.6), 1.6, 32),
    ((-5.8, 4.8, -6.6), 1.5, 32),
    ((-5.8, 4.8, -6.6), 1.4, 32),
    ((-5.6, 4.6, -6.4), 0.9, 32),
    ((-7.6, 6.2, -8.6), 0.4, 32),
    ((-18.0, 12.0, -20.0), 7.0, 26),
]
for i, obj in enumerate(buildings):
    cx = -i * SPACING + OFFSETS[i]
    off, ty, lens = CAMS[i]
    cam = make_camera(f"cam_{obj.name}", (cx + off[0], off[1], off[2]), (cx, ty, 0.0), lens=lens)
    render(cam, f"{obj.name}.png")
DEPOSIT_X = 14.0
for i, obj in enumerate(deposits):
    place(obj, obj.name + "_preview", game_matrix(DEPOSIT_X + i * 6.0, 0.0, 0.0))
place(astro_src, "astronaut_deposits", game_matrix(DEPOSIT_X + 3.0, 0.0, -2.2, 180.0, ASTRONAUT_SCALE))
cam_dep = make_camera("cam_deposits", (DEPOSIT_X + 3.0 - 4.0, 6.2, -8.4), (DEPOSIT_X + 3.0, 0.6, 0.2), lens=30)
render(cam_dep, "deposits.png")
scene.render.resolution_x, scene.render.resolution_y = 1800, 800
cam_all = make_camera("cam_lineup", (-27.0, 20.0, -44.0), (-27.0, 3.0, 0.0), lens=26)
render(cam_all, "exterior_lineup.png")

export_col.hide_viewport = True
export_col.hide_render = True
scene.camera = cam_all
os.makedirs(os.path.dirname(BLEND_PATH), exist_ok=True)
bpy.ops.wm.save_as_mainfile(filepath=BLEND_PATH)

import json
with open(os.path.join(RENDERS_DIR, "exterior_bounds.json"), "w", encoding="utf-8") as fh:
    json.dump({k: v for k, v in report.items()}, fh, indent=1)
report["renders"] = renders
report["engine"] = scene.render.engine
print("ARKFALL_REPORT", report)
