"""Build the ARKFALL dome buildings in Blender (background mode).

Usage (from TJE_Framework/):
    blender --background --factory-startup --python tools/blender/build_domes.py -- \
        <models_out_dir> <blend_out_path> <renders_out_dir> data/arkfall/models/colonist.obj

Same conventions and palette as tools/blender/build_base_modules.py (airlock and
corridor modules): geometry authored in GAME coordinates (Y up, X right, +Z forward,
metres, 1 m navigation cells), exported with forward = -Z, up = Y, flat Kd colours only.

Every interior building is a closed dome on a 4 x 4 cell footprint (pivot at the
footprint centre, x and z in -2..+2):
  * a round drum (radius 1.82 m) with the corridor wall profile: dark skirt, hull
    panels, the orange band at 0.95-1.10 m and a rail at 2.42 m, vertical ribs;
  * a dome roof up to 3.97 m with crossing ribs;
  * a 2 m wide vestibule in the middle of each side, with the airlock profile and a
    closed 1.40 x 2.10 m door in a hazard-orange frame. Each vestibule ends on the
    footprint edge between cells 1 and 2 of that side: the dome's entrance candidates
    ([-1,1], [-1,2], [4,1], [4,2], [1,-1], [2,-1], [1,4], [2,4] in buildings.json), where
    a 2-cell corridor meets it;
  * a colour of its own (ring under the roof, door lights, equipment) and its own
    equipment on the roof and in the four corners of the footprint.

Exported models: dome_storage, dome_oxygenator, dome_greenhouse, dome_iron_processor,
dome_copper_processor, dome_aurite_processor. The saved .blend holds the export
originals (hidden collection) and a preview line-up with astronauts for scale.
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
# Dimensions (metres), shared with build_base_modules.py.
# ---------------------------------------------------------------------------
ASTRONAUT_SCALE = 1.0   # colonist.obj (build_colonists.py) is authored at true size
FLOOR_TOP = 0.10
WALL_T = 0.12
WALL_TOP = 2.42
STRIPE = (0.95, 1.10)
DOOR_HALF = 0.70
DOOR_TOP = 2.20
ROOF_RISE = 0.55
POST_HALF = 0.04

HALF = 2.0              # 4 x 4 footprint
DRUM_R = 1.82           # drum radius (the vestibules reach the footprint edge)
DOME_RISE = 1.55        # roof from the rail to the apex
DOME_TOP = WALL_TOP + DOME_RISE
SEG = 24                # facets around the drum (low-poly, like the Kenney kit)

PALETTE = [  # (name, Kd) - the base module colours plus one colour per dome type
    ("hull", (0.88, 0.90, 0.93)),
    ("trim", (0.6750623, 0.7100219, 0.7735849)),
    ("dark", (0.2745098, 0.2980392, 0.3411765)),
    ("accent", (1.0, 0.6285242, 0.2028302)),
    ("light", (0.45, 0.95, 0.55)),
    ("glass", (0.62, 0.86, 0.80)),
    ("plant", (0.30, 0.68, 0.30)),
    ("storage", (0.33, 0.52, 0.82)),
    ("oxygen", (0.36, 0.82, 0.95)),
    ("iron", (0.55, 0.32, 0.26)),
    ("copper", (0.86, 0.50, 0.26)),
    ("aurite", (0.95, 0.78, 0.22)),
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


def roof_y(r):
    """Height of the dome roof at radius r from the centre."""
    return WALL_TOP + DOME_RISE * math.sqrt(max(0.0, 1.0 - (r / DRUM_R) ** 2))


class Builder:
    """Same primitives as build_base_modules.py, plus a surface of revolution."""

    def __init__(self):
        self.bm = bmesh.new()
        self.yaw_deg = 0.0

    def _rotated(self, x, y, z):
        c, s = math.cos(math.radians(self.yaw_deg)), math.sin(math.radians(self.yaw_deg))
        return g2b(x * c - z * s, y, x * s + z * c)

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
        for f in faces:
            f.material_index = MAT_INDEX[mat]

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

    def mirror_x_box(self, x0, x1, y0, y1, z0, z1, mat):
        self.box(x0, x1, y0, y1, z0, z1, mat)
        self.box(-x1, -x0, y0, y1, z0, z1, mat)

    def revolve(self, profile, mat, cx=0.0, cz=0.0, seg=SEG):
        """Surface of revolution around the vertical axis through (cx, cz). `profile` is a
        list of (radius, y) from bottom to top; a radius of 0 closes it at a point. The
        bottom ring is capped."""
        rings = []
        for r, y in profile:
            if r <= 1e-6:
                rings.append([self.bm.verts.new(self._rotated(cx, y, cz))])
            else:
                rings.append([self.bm.verts.new(self._rotated(cx + r * math.cos(2 * math.pi * k / seg), y,
                                                              cz + r * math.sin(2 * math.pi * k / seg)))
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
        for f in faces:
            f.material_index = MAT_INDEX[mat]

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
# The shared dome body
# ---------------------------------------------------------------------------

def dome_body(b, colour, roof_mat="hull", roof_ribs=4):
    # Foundation slab under the whole footprint (corners stay visible around the drum).
    b.box(-HALF, HALF, 0.0, 0.06, -HALF, HALF, "trim")
    b.box(-HALF + 0.08, HALF - 0.08, 0.06, 0.08, -HALF + 0.08, HALF - 0.08, "dark")
    # Drum: dark skirt, hull wall, orange band, rail and a coloured ring under the roof.
    b.revolve([(DRUM_R + 0.04, 0.0), (DRUM_R + 0.04, 0.16)], "dark")
    b.revolve([(DRUM_R, 0.0), (DRUM_R, WALL_TOP - 0.12)], "hull")
    b.revolve([(DRUM_R + 0.015, STRIPE[0]), (DRUM_R + 0.015, STRIPE[1])], "accent")
    b.revolve([(DRUM_R + 0.03, WALL_TOP - 0.12), (DRUM_R + 0.03, WALL_TOP)], "trim")
    b.revolve([(DRUM_R + 0.01, WALL_TOP), (DRUM_R + 0.01, WALL_TOP + 0.14)], colour)
    # Roof: elliptic dome from the rail to the apex.
    steps = 9
    profile = [(DRUM_R * math.cos(0.5 * math.pi * k / steps), WALL_TOP + 0.14 + (DOME_RISE - 0.14) * math.sin(0.5 * math.pi * k / steps))
               for k in range(steps + 1)]
    profile[-1] = (0.0, DOME_TOP)
    b.revolve(profile, roof_mat)
    # Vertical ribs on the drum between the vestibules, roof ribs crossing at the apex.
    for k in range(8):
        b.yaw_deg = 22.5 + 45.0 * k
        b.box(DRUM_R - 0.02, DRUM_R + 0.06, 0.16, WALL_TOP, -POST_HALF, POST_HALF, "trim")
    for k in range(roof_ribs):
        b.yaw_deg = 180.0 * k / roof_ribs
        b.arch_band(0.0, WALL_TOP, (DRUM_R + 0.05, DOME_RISE + 0.05), (DRUM_R - 0.06, DOME_RISE - 0.06),
                    0.0, math.pi, -POST_HALF, POST_HALF, "trim", steps=14)
    b.yaw_deg = 0.0
    # Apex cap with a light in the dome's colour.
    b.cylinder("y", 0.0, 0.0, DOME_TOP - 0.06, DOME_TOP + 0.08, 0.22, "trim", seg=12)
    b.cylinder("y", 0.0, 0.0, DOME_TOP + 0.08, DOME_TOP + 0.14, 0.10, colour, seg=12)
    # One vestibule per side.
    for yaw in (0.0, 90.0, 180.0, 270.0):
        b.yaw_deg = yaw
        vestibule(b, colour)
    b.yaw_deg = 0.0


def vestibule(b, colour):
    """Airlock-profile entrance on the +Z side, from inside the drum to the footprint edge."""
    z0, z1 = 1.20, HALF
    w_in, w_wall = 1.0 - WALL_T, 0.97
    b.box(-w_in, w_in, 0.0, FLOOR_TOP, z0, z1, "trim")
    b.mirror_x_box(w_in, w_wall, 0.0, WALL_TOP, z0, z1 - 0.06, "hull")
    b.mirror_x_box(w_wall, 1.0, 0.0, 0.16, z0, z1 - 0.06, "dark")
    b.mirror_x_box(w_wall, 1.0, STRIPE[0], STRIPE[1], z0, z1 - 0.06, "accent")
    roof = [(w_wall * math.cos(math.pi * k / 10), WALL_TOP + ROOF_RISE * math.sin(math.pi * k / 10)) for k in range(11)]
    b.prism(roof, "z", z0, z1 - 0.06, "hull")
    # Rib at the outer end, like the airlock front.
    b.mirror_x_box(w_wall, 1.0, 0.0, WALL_TOP, z1 - 0.20, z1 - 0.06, "trim")
    b.arch_band(0.0, WALL_TOP, (1.0, ROOF_RISE + 0.04), (0.9, ROOF_RISE - 0.06), 0.0, math.pi, z1 - 0.20, z1 - 0.06, "trim", steps=10)
    # Front wall with the closed door (1.40 x 2.10 m), its orange frame and a status light.
    zf = z1 - 0.06 - WALL_T
    b.mirror_x_box(DOOR_HALF, w_in, 0.0, WALL_TOP, zf, z1 - 0.06, "hull")
    b.box(-DOOR_HALF, DOOR_HALF, DOOR_TOP, WALL_TOP, zf, z1 - 0.06, "hull")
    b.box(-DOOR_HALF, DOOR_HALF, FLOOR_TOP, DOOR_TOP, zf + 0.02, zf + 0.06, "dark")
    b.box(-0.03, 0.03, FLOOR_TOP, DOOR_TOP, zf + 0.06, zf + 0.08, "trim")          # door split
    b.mirror_x_box(DOOR_HALF, DOOR_HALF + 0.14, FLOOR_TOP, DOOR_TOP, z1 - 0.06, z1, "accent")
    b.box(-(DOOR_HALF + 0.14), DOOR_HALF + 0.14, DOOR_TOP, DOOR_TOP + 0.16, z1 - 0.06, z1, "accent")
    b.box(-0.26, 0.26, DOOR_TOP + 0.20, DOOR_TOP + 0.30, z1 - 0.06, z1, colour)


CORNERS = [(sx * 1.55, sz * 1.55) for sx in (-1.0, 1.0) for sz in (-1.0, 1.0)]


# ---------------------------------------------------------------------------
# The six domes
# ---------------------------------------------------------------------------

def build_storage(collection):
    b = Builder()
    dome_body(b, "storage")
    # Stacked cargo crates in the corners.
    for i, (x, z) in enumerate(CORNERS):
        b.box(x - 0.30, x + 0.30, 0.08, 0.62, z - 0.30, z + 0.30, "storage" if i % 2 else "trim")
        b.box(x - 0.31, x + 0.31, 0.30, 0.36, z - 0.31, z + 0.31, "dark")
        b.box(x - 0.20, x + 0.18, 0.62, 1.00, z - 0.18, z + 0.20, "trim" if i % 2 else "storage")
    # Roof cargo hatch and a small crane.
    y = roof_y(0.75)
    b.box(-0.55, 0.55, y - 0.30, y + 0.10, 0.35, 1.05, "dark")
    b.box(-0.45, 0.45, y + 0.10, y + 0.16, 0.45, 0.95, "storage")
    b.cylinder("y", -0.55, -0.55, roof_y(0.8) - 0.2, DOME_TOP + 0.25, 0.08, "accent", seg=10)
    b.box(-0.60, 0.40, DOME_TOP + 0.18, DOME_TOP + 0.30, -0.60, -0.48, "accent")
    b.box(0.32, 0.40, DOME_TOP - 0.25, DOME_TOP + 0.18, -0.58, -0.50, "dark")
    return b.to_object("dome_storage", collection)


def build_oxygenator(collection):
    b = Builder()
    dome_body(b, "oxygen")
    # Oxygen tanks in the corners.
    for x, z in CORNERS:
        b.cylinder("y", x, z, 0.08, 0.18, 0.30, "dark", seg=14)
        b.cylinder("y", x, z, 0.18, 1.45, 0.26, "oxygen", seg=14)
        b.cylinder("y", x, z, 0.70, 0.80, 0.27, "trim", seg=14)
        b.cylinder("y", x, z, 1.45, 1.55, 0.18, "trim", seg=12)
        b.cylinder("y", x, z, 1.55, 1.68, 0.05, "accent", seg=8)
    # Roof air intake: fan housing with blades and two vent stacks.
    y = roof_y(0.0)
    b.cylinder("y", 0.0, 0.0, y - 0.20, y + 0.30, 0.55, "trim", seg=16)
    b.cylinder("y", 0.0, 0.0, y + 0.30, y + 0.34, 0.47, "dark", seg=16)
    for yaw in (0.0, 60.0, 120.0):
        b.yaw_deg = yaw
        b.box(-0.45, 0.45, y + 0.34, y + 0.38, -0.07, 0.07, "oxygen")
    b.yaw_deg = 0.0
    for x in (-1.0, 1.0):
        b.cylinder("y", x, -0.6, roof_y(math.hypot(x, 0.6)) - 0.2, roof_y(math.hypot(x, 0.6)) + 0.45, 0.10, "trim", seg=10)
        b.cylinder("y", x, -0.6, roof_y(math.hypot(x, 0.6)) + 0.45, roof_y(math.hypot(x, 0.6)) + 0.52, 0.13, "oxygen", seg=10)
    return b.to_object("dome_oxygenator", collection)


def build_greenhouse(collection):
    b = Builder()
    dome_body(b, "plant", roof_mat="glass", roof_ribs=8)
    # Planters with crops in the corners.
    for x, z in CORNERS:
        b.box(x - 0.34, x + 0.34, 0.08, 0.40, z - 0.34, z + 0.34, "dark")
        b.box(x - 0.30, x + 0.30, 0.40, 0.44, z - 0.30, z + 0.30, "iron")
        for dx in (-0.15, 0.15):
            for dz in (-0.15, 0.15):
                b.cylinder("y", x + dx, z + dz, 0.44, 0.70, 0.09, "plant", seg=6)
    # Ring of horizontal glazing bars across the glass roof.
    for k in (2, 4, 6):
        y = WALL_TOP + 0.14 + (DOME_RISE - 0.14) * math.sin(0.5 * math.pi * k / 9)
        r = DRUM_R * math.cos(0.5 * math.pi * k / 9)
        b.revolve([(r + 0.03, y - 0.03), (r + 0.03, y + 0.03)], "trim")
    # Grow-light mast at the apex.
    b.cylinder("y", 0.0, 0.0, DOME_TOP + 0.14, DOME_TOP + 0.45, 0.05, "trim", seg=8)
    b.cylinder("y", 0.0, 0.0, DOME_TOP + 0.45, DOME_TOP + 0.55, 0.12, "light", seg=10)
    return b.to_object("dome_greenhouse", collection)


def processor_stacks(b, colour):
    """Two chimneys and a furnace housing on the roof (shared by the three processors)."""
    for x, z in ((-0.75, -0.45), (-0.30, -0.95)):
        base = roof_y(math.hypot(x, z)) - 0.2
        b.cylinder("y", x, z, base, DOME_TOP + 0.65, 0.17, "dark", seg=12)
        b.cylinder("y", x, z, DOME_TOP + 0.20, DOME_TOP + 0.32, 0.19, colour, seg=12)
        b.cylinder("y", x, z, DOME_TOP + 0.65, DOME_TOP + 0.72, 0.21, "trim", seg=12)
    y = roof_y(0.9)
    b.box(0.35, 1.15, y - 0.35, y + 0.30, 0.10, 0.80, "trim")
    b.box(0.40, 1.10, y + 0.30, y + 0.36, 0.15, 0.75, colour)
    b.box(1.15, 1.20, y - 0.10, y + 0.20, 0.25, 0.65, "accent")


def build_iron_processor(collection):
    b = Builder()
    dome_body(b, "iron")
    processor_stacks(b, "iron")
    # Ore hoppers in the corners: funnel on legs over an ingot pile.
    for x, z in CORNERS:
        for dx in (-0.22, 0.22):
            for dz in (-0.22, 0.22):
                b.box(x + dx - 0.03, x + dx + 0.03, 0.08, 0.80, z + dz - 0.03, z + dz + 0.03, "dark")
        b.revolve([(0.10, 0.55), (0.32, 0.95), (0.32, 1.20)], "iron", cx=x, cz=z, seg=8)
        b.box(x - 0.18, x + 0.18, 0.08, 0.20, z - 0.10, z + 0.10, "trim")
    return b.to_object("dome_iron_processor", collection)


def build_copper_processor(collection):
    b = Builder()
    dome_body(b, "copper")
    processor_stacks(b, "copper")
    # Copper wire spools on cradles in the corners.
    for i, (x, z) in enumerate(CORNERS):
        axis = "x" if i % 2 else "z"
        b.box(x - 0.30, x + 0.30, 0.08, 0.20, z - 0.30, z + 0.30, "dark")
        if axis == "x":
            b.cylinder("x", z, 0.55, x - 0.28, x + 0.28, 0.34, "trim", seg=14)
            b.cylinder("x", z, 0.55, x - 0.22, x + 0.22, 0.30, "copper", seg=14)
        else:
            b.cylinder("z", x, 0.55, z - 0.28, z + 0.28, 0.34, "trim", seg=14)
            b.cylinder("z", x, 0.55, z - 0.22, z + 0.22, 0.30, "copper", seg=14)
    return b.to_object("dome_copper_processor", collection)


def build_aurite_processor(collection):
    b = Builder()
    dome_body(b, "aurite")
    processor_stacks(b, "aurite")
    # Conductor pylons in the corners with glowing tips.
    for x, z in CORNERS:
        b.cylinder("y", x, z, 0.08, 0.22, 0.26, "dark", seg=8)
        b.cylinder("y", x, z, 0.22, 1.65, 0.07, "trim", seg=8)
        for y in (0.60, 1.00, 1.40):
            b.cylinder("y", x, z, y, y + 0.06, 0.16, "aurite", seg=8)
        b.revolve([(0.10, 1.65), (0.0, 1.90)], "light", cx=x, cz=z, seg=6)
    # Aurite crystal on the roof.
    y = roof_y(0.0) + 0.14
    b.revolve([(0.32, y), (0.32, y + 0.10)], "dark", seg=6)
    b.revolve([(0.16, y + 0.10), (0.24, y + 0.55), (0.0, y + 1.05)], "aurite", seg=6)
    return b.to_object("dome_aurite_processor", collection)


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

domes = [build_storage(export_col), build_oxygenator(export_col), build_greenhouse(export_col),
         build_iron_processor(export_col), build_copper_processor(export_col), build_aurite_processor(export_col)]

os.makedirs(MODELS_DIR, exist_ok=True)
report = {}
for obj in domes:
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
        fh.write("# ARKFALL dome, generated by tools/blender/build_domes.py\n")
        fh.write("\n".join(l for l in lines if not l.startswith("#")) + "\n")
    with open(os.path.join(MODELS_DIR, obj.name + ".mtl"), "w", encoding="utf-8", newline="\n") as fh:
        fh.write("# ARKFALL dome, generated by tools/blender/build_domes.py\n")
        for name in used:
            rgb = dict(PALETTE)[name]
            fh.write(f"\nnewmtl {name}\nKd {rgb[0]:.7g} {rgb[1]:.7g} {rgb[2]:.7g}\n")
    xs, ys, zs = [], [], []
    for v in obj.data.vertices:
        xs.append(v.co.x); ys.append(v.co.z); zs.append(-v.co.y)
    report[obj.name] = {
        "bounds_min": [round(min(xs), 3), round(min(ys), 3), round(min(zs), 3)],
        "bounds_max": [round(max(xs), 3), round(max(ys), 3), round(max(zs), 3)],
        "triangles": sum(len(p.vertices) - 2 for p in obj.data.polygons),
    }

# ---- preview line-up --------------------------------------------------------
LABELS = ["Storage", "Oxygenator", "Greenhouse", "Iron Processor", "Copper Processor", "Aurite Processor"]
SPACING = 8.0


def place(mesh_obj, name, game_m):
    inst = bpy.data.objects.new(name, mesh_obj.data)
    inst.matrix_world = to_blender_matrix(game_m)
    preview_col.objects.link(inst)
    return inst


# The export originals stay at the origin, hidden; the preview uses linked copies placed
# west to east (camera-right is -X when looking north), so they read left to right.
export_col.hide_render = True
for i, dome in enumerate(domes):
    place(dome, dome.name + "_preview", game_matrix(-i * SPACING, 0.0, 0.0))

ground_mat = make_material("mars_ground", (0.72, 0.38, 0.24))
bpy.ops.mesh.primitive_plane_add(size=240, location=g2b(-20.0, -0.002, 0.0))
ground = bpy.context.active_object
ground.name = "ground"
ground.data.materials.append(ground_mat)
for c in ground.users_collection:
    c.objects.unlink(ground)
preview_col.objects.link(ground)

# Astronauts for scale: one at the south door of every dome.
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
for i in range(len(domes)):
    place(astro_src, f"astronaut_{i}", game_matrix(-i * SPACING - 0.9, 0.0, -2.6, 200.0, ASTRONAUT_SCALE))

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
label_mat = make_material("label", (1.0, 0.93, 0.25), emission=True)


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


# One three-quarter view per dome (from the south-west, looking at its south door) ...
for i, dome in enumerate(domes):
    cx = -i * SPACING
    cam = make_camera(f"cam_{dome.name}", (cx + 5.6, 4.8, -6.8), (cx, 1.7, 0.0), lens=32)
    render(cam, f"{dome.name}.png")
# ... and the whole line-up.
scene.render.resolution_x, scene.render.resolution_y = 1800, 800
cam_all = make_camera("cam_lineup", (-20.0, 15.0, -33.0), (-20.0, 1.0, 0.0), lens=26)
render(cam_all, "domes_lineup.png")

export_col.hide_viewport = True
export_col.hide_render = True
scene.camera = cam_all
os.makedirs(os.path.dirname(BLEND_PATH), exist_ok=True)
bpy.ops.wm.save_as_mainfile(filepath=BLEND_PATH)

report["renders"] = renders
report["engine"] = scene.render.engine
print("ARKFALL_REPORT", report)
