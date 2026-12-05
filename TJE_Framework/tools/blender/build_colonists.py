"""Build the ARKFALL colonists in Blender (background mode).

Usage (from TJE_Framework/):
    blender --background --factory-startup --python tools/blender/build_colonists.py -- \
        <models_out_dir> <blend_out_path> <renders_out_dir>

Same conventions and palette as build_base_modules.py, build_domes.py and
build_exterior.py: geometry authored in GAME coordinates (Y up, X right, +Z forward =
the way the colonist faces, metres), exported with forward = -Z, up = Y, flat Kd colours.
The pivot is between the feet, on the ground.

Dimensions: the same as the old colonist (Kenney astronautA scaled x2.269): 1.80 m tall,
1.10 m wide at the arms, from 0.45 m behind (life-support pack) to 0.30 m in front (visor).

A space suit in the base modules' language: hull-white panels, dark joints and boots,
the hazard-orange band across the chest (like the band on every wall), a big helmet with
a dark visor, an oxygen pack with two tanks in the Oxygenator colour, and a status light.
Each role has its colour on the shoulders, the helmet ring and the pack lid (seen from
the top-down camera), and its own gear:
  * colonist_engineer: orange; tool belt with pouches and a wrench in the right hand;
  * colonist_miner: yellow; helmet lamp and a rock drill held at the side;
  * colonist_farmer: green; satchel with a sprout and a seed canister.
colonist (no role colour) is the generic suit used for previews and size checks.

Animated parts (theory 18, "submesh animation"): every role is also exported in five
pieces, <name>_body, <name>_leg_l, <name>_leg_r, <name>_arm_l and <name>_arm_r ("r" is
+X, the right of this script). The pieces keep the coordinates of the whole model (pivot
between the feet), so drawn without rotation they rebuild it exactly; the game rotates
each one about its joint (HIP_JOINT / SHOULDER_JOINT, mirrored in
src/game/colonist_animation.h). The engineer carries the wrench in the right glove and the
miner the drill, so tools swing with the arm.
"""

import math
import os
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
if len(ARGS) != 3:
    raise SystemExit("expected: <models_out_dir> <blend_out_path> <renders_out_dir>")
MODELS_DIR, BLEND_PATH, RENDERS_DIR = [os.path.abspath(a) for a in ARGS]

HALF_W = 0.548        # half width at the arms (old model: 0.2416 x 2.269)
TOP = 1.80            # old model: 0.7932 x 2.269
FRONT = 0.295         # old model: 0.13 x 2.269
BACK = -0.45          # old model: -0.2 x 2.269 = -0.4538
STRIPE = (0.95, 1.03) # chest band, at the height of the base modules' orange band

PALETTE = [
    ("hull", (0.88, 0.90, 0.93)),
    ("trim", (0.6750623, 0.7100219, 0.7735849)),
    ("dark", (0.2745098, 0.2980392, 0.3411765)),
    ("accent", (1.0, 0.6285242, 0.2028302)),
    ("light", (0.45, 0.95, 0.55)),
    ("visor", (0.16, 0.22, 0.34)),
    ("glare", (0.55, 0.72, 0.90)),
    ("oxygen", (0.36, 0.82, 0.95)),
    ("engineer", (1.0, 0.50, 0.15)),
    ("miner", (0.98, 0.80, 0.20)),
    ("farmer", (0.36, 0.76, 0.32)),
    ("plant", (0.30, 0.68, 0.30)),
    ("rock", (0.46, 0.31, 0.27)),
]
MAT_INDEX = {name: i for i, (name, _) in enumerate(PALETTE)}


def g2b(x, y, z):
    return Vector((x, -z, y))


G2B = Matrix(((1, 0, 0, 0), (0, 0, -1, 0), (0, 1, 0, 0), (0, 0, 0, 1)))


def game_matrix(x, y, z, yaw_deg=0.0, scale=1.0):
    a = math.radians(yaw_deg)
    c, s = math.cos(a), math.sin(a)
    rot = Matrix(((c, 0, -s, 0), (0, 1, 0, 0), (s, 0, c, 0), (0, 0, 0, 1)))
    return Matrix.Translation((x, y, z)) @ rot @ Matrix.Scale(scale, 4)


PARTS = ("body", "leg_l", "leg_r", "arm_l", "arm_r")
# Joints in game coordinates (x of the +X side; the other side is mirrored).
HIP_JOINT = (0.16, 0.62, 0.0)
SHOULDER_JOINT = (0.45, 1.10, 0.0)


class Builder:
    """Collects geometry per animated part; `part` selects where the next pieces go."""

    def __init__(self):
        self.bms = {p: bmesh.new() for p in PARTS}
        self.part = "body"

    @property
    def bm(self):
        return self.bms[self.part]

    def _finish(self, faces, mat):
        for f in faces:
            f.material_index = MAT_INDEX[mat]

    def prism(self, poly, axis, a0, a1, mat):
        def point(p, a):
            if axis == "z":
                return g2b(p[0], p[1], a)
            if axis == "x":
                return g2b(a, p[1], p[0])
            return g2b(p[0], a, p[1])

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

    def mirror_box(self, x0, x1, y0, y1, z0, z1, mat):
        self.box(x0, x1, y0, y1, z0, z1, mat)
        self.box(-x1, -x0, y0, y1, z0, z1, mat)

    def cylinder(self, axis, c0, c1, a0, a1, r, mat, seg=10):
        poly = [(c0 + r * math.cos(2 * math.pi * k / seg), c1 + r * math.sin(2 * math.pi * k / seg)) for k in range(seg)]
        self.prism(poly, axis, a0, a1, mat)

    def revolve(self, profile, mat, cx=0.0, cz=0.0, seg=12, rz=1.0):
        """Surface of revolution around a vertical axis; rz squashes it along Z."""
        rings = []
        for r, y in profile:
            if r <= 1e-6:
                rings.append([self.bm.verts.new(g2b(cx, y, cz))])
            else:
                rings.append([self.bm.verts.new(g2b(cx + r * math.cos(2 * math.pi * k / seg), y,
                                                    cz + rz * r * math.sin(2 * math.pi * k / seg))) for k in range(seg)])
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

    @staticmethod
    def _object(name, bm, collection):
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        mesh = bpy.data.meshes.new(name)
        bm.to_mesh(mesh)
        mesh.uv_layers.new(name="UVMap")
        for mat_name, _ in PALETTE:
            mesh.materials.append(MATERIALS[mat_name])
        obj = bpy.data.objects.new(name, mesh)
        collection.objects.link(obj)
        return obj

    def to_object(self, name, collection):
        """The whole colonist (all parts in one mesh) plus one object per part.

        Returns the whole object; the parts are appended to PART_OBJECTS."""
        whole = bmesh.new()
        for part in PARTS:
            tmp = bpy.data.meshes.new("tmp")
            self.bms[part].to_mesh(tmp)
            whole.from_mesh(tmp)
            bpy.data.meshes.remove(tmp)
        obj = self._object(name, whole, collection)
        whole.free()
        for part in PARTS:
            PART_OBJECTS.append(self._object(name + "_" + part, self.bms[part], collection))
            self.bms[part].free()
        return obj


def make_material(name, rgb):
    mat = bpy.data.materials.new(name)
    mat.diffuse_color = (*rgb, 1.0)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes.get("Principled BSDF")
    bsdf.inputs["Base Color"].default_value = (*rgb, 1.0)
    bsdf.inputs["Roughness"].default_value = 0.6
    return mat


# ---------------------------------------------------------------------------
# The suit
# ---------------------------------------------------------------------------

HELMET_Y = 1.47       # helmet centre
HELMET_R = 0.33


def suit(b, role):
    """The shared space suit; `role` is the colour name of the role (or "trim")."""
    # Boots and legs.
    for sx in (-1.0, 1.0):
        b.part = "leg_r" if sx > 0 else "leg_l"
        x = sx * 0.16
        b.box(x - 0.12, x + 0.12, 0.0, 0.07, -0.15, 0.22, "dark")
        b.box(x - 0.115, x + 0.115, 0.07, 0.18, -0.13, 0.17, "dark")
        b.box(x - 0.115, x + 0.115, 0.18, 0.62, -0.11, 0.11, "hull")
        b.box(x - 0.12, x + 0.12, 0.34, 0.44, -0.08, 0.125, "trim")        # knee pad
    # Hips and belt.
    b.part = "body"
    b.box(-0.30, 0.30, 0.56, 0.72, -0.15, 0.15, "hull")
    b.box(-0.31, 0.31, 0.60, 0.68, -0.16, 0.16, "dark")
    b.box(-0.07, 0.07, 0.605, 0.675, 0.16, 0.18, "accent")                # buckle
    # Torso with the orange chest band and a chest unit.
    b.box(-0.34, 0.34, 0.70, 1.18, -0.19, 0.19, "hull")
    b.box(-0.345, 0.345, STRIPE[0], STRIPE[1], -0.195, 0.195, "accent")
    b.box(-0.16, 0.16, 0.76, 0.92, 0.19, 0.23, "trim")
    b.box(-0.12, -0.04, 0.82, 0.88, 0.23, 0.245, "light")                 # status light
    b.box(0.02, 0.12, 0.81, 0.89, 0.23, 0.24, role)
    # Shoulders (role colour, seen from above), arms and gloves.
    b.mirror_box(0.30, 0.52, 1.04, 1.20, -0.15, 0.15, role)
    for sx in (-1.0, 1.0):
        b.part = "arm_r" if sx > 0 else "arm_l"
        x0, x1 = (0.36, HALF_W) if sx > 0 else (-HALF_W, -0.36)
        b.box(x0, x1, 0.70, 1.06, -0.10, 0.10, "hull")
        b.box(x0, x1, 0.82, 0.88, -0.105, 0.105, "trim")                  # elbow ring
        b.box(x0 + 0.01, x1 - 0.01, 0.56, 0.70, -0.09, 0.09, "dark")      # glove
    # Neck ring and the helmet (squashed front to back so the visor stays at FRONT).
    b.part = "body"
    b.revolve([(0.22, 1.16), (0.22, 1.21)], "trim", seg=12)
    steps = 8
    profile = []
    for k in range(steps + 1):
        a = -math.pi / 2 + math.pi * k / steps
        profile.append((HELMET_R * math.cos(a), HELMET_Y + HELMET_R * math.sin(a)))
    profile[0] = (0.20, 1.20)
    profile[-1] = (0.0, TOP)
    b.revolve(profile, "hull", seg=12, rz=0.88)
    # Role crest stripe over the helmet (top-down readability).
    b.box(-0.05, 0.05, TOP - 0.07, TOP - 0.005, -0.22, 0.18, role)
    b.box(-0.05, 0.05, HELMET_Y + 0.05, TOP - 0.07, -0.29, -0.22, role)
    # Visor: dark glass on the front with a glare strip.
    b.box(-0.22, 0.22, HELMET_Y - 0.12, HELMET_Y + 0.11, 0.20, FRONT - 0.005, "visor")
    b.box(-0.235, 0.235, HELMET_Y + 0.11, HELMET_Y + 0.14, 0.18, FRONT - 0.01, "trim")
    b.box(0.08, 0.16, HELMET_Y + 0.02, HELMET_Y + 0.08, FRONT - 0.005, FRONT, "glare")
    # Antenna with a status light on the left side of the helmet.
    b.cylinder("y", -0.27, -0.05, HELMET_Y + 0.10, TOP - 0.06, 0.018, "dark", seg=6)
    b.cylinder("y", -0.27, -0.05, TOP - 0.06, TOP - 0.02, 0.035, "light", seg=6)
    # Life-support pack on the back: shell, orange band, two oxygen tanks, role lid.
    b.box(-0.28, 0.28, 0.74, 1.20, -0.34, -0.19, "hull")
    b.box(-0.285, 0.285, STRIPE[0], STRIPE[1], -0.345, -0.19, "accent")
    b.box(-0.29, 0.29, 1.20, 1.25, -0.35, -0.18, role)
    for x in (-0.14, 0.14):
        b.cylinder("y", x, BACK + 0.09, 0.78, 1.18, 0.09, "oxygen", seg=10)
        b.cylinder("y", x, BACK + 0.09, 1.18, 1.22, 0.05, "trim", seg=8)
    b.box(-0.04, 0.04, 0.82, 1.10, BACK, BACK + 0.04, "dark")             # pack spine


def build_colonist(collection):
    b = Builder()
    suit(b, "trim")
    return b.to_object("colonist", collection)


def build_engineer(collection):
    b = Builder()
    suit(b, "engineer")
    # Tool belt: pouches on both hips.
    for x in (-0.24, 0.24):
        b.box(x - 0.07, x + 0.07, 0.50, 0.66, 0.10, 0.20, "dark")
        b.box(x - 0.075, x + 0.075, 0.62, 0.67, 0.095, 0.205, "engineer")
    # A big wrench held in the right glove, pointing forward with the open jaw up: it
    # swings with the arm when the engineer builds (the hammering animation).
    b.part = "arm_r"
    # Kept inside FRONT so the whole model keeps the catalog's picking box.
    b.box(0.435, 0.475, 0.605, 0.645, 0.03, 0.22, "trim")                # handle
    b.box(0.425, 0.485, 0.59, 0.66, 0.06, 0.11, "engineer")              # grip band
    b.box(0.42, 0.49, 0.58, 0.68, 0.20, 0.29, "trim")                     # head
    b.box(0.42, 0.49, 0.68, 0.76, 0.20, 0.22, "trim")                     # jaw (back)
    b.box(0.42, 0.49, 0.68, 0.76, 0.27, 0.29, "trim")                     # jaw (front)
    b.part = "body"
    return b.to_object("colonist_engineer", collection)


def build_miner(collection):
    b = Builder()
    suit(b, "miner")
    # Helmet lamp above the visor.
    b.box(-0.09, 0.09, HELMET_Y + 0.15, HELMET_Y + 0.24, 0.20, FRONT - 0.02, "dark")
    b.box(-0.065, 0.065, HELMET_Y + 0.165, HELMET_Y + 0.225, FRONT - 0.02, FRONT, "miner")
    # Rock drill held at the right side, bit pointing down (it swings with the arm).
    b.part = "arm_r"
    b.box(0.40, 0.52, 0.62, 0.86, 0.10, 0.22, "dark")
    b.box(0.405, 0.515, 0.70, 0.76, 0.095, 0.225, "miner")
    b.cylinder("y", 0.46, 0.16, 0.36, 0.62, 0.035, "trim", seg=6)
    b.revolve([(0.035, 0.36), (0.0, 0.26)], "trim", cx=0.46, cz=0.16, seg=6)
    # A rock sample in a belt pouch.
    b.part = "body"
    b.box(-0.31, -0.17, 0.48, 0.64, 0.10, 0.20, "dark")
    b.box(-0.27, -0.21, 0.64, 0.69, 0.13, 0.17, "rock")
    return b.to_object("colonist_miner", collection)


def build_farmer(collection):
    b = Builder()
    suit(b, "farmer")
    # Satchel on the left hip with a sprout, a seed canister on the right.
    b.box(-0.34, -0.14, 0.42, 0.66, 0.08, 0.24, "farmer")
    b.box(-0.345, -0.135, 0.60, 0.66, 0.075, 0.245, "dark")
    for dx, h in ((-0.27, 0.16), (-0.21, 0.12)):
        b.cylinder("y", dx, 0.16, 0.66, 0.66 + h, 0.012, "plant", seg=5)
        b.box(dx - 0.04, dx + 0.04, 0.64 + h, 0.66 + h, 0.12, 0.20, "plant")
    b.cylinder("y", 0.24, 0.15, 0.44, 0.64, 0.06, "glare", seg=8)
    b.cylinder("y", 0.24, 0.15, 0.64, 0.68, 0.065, "farmer", seg=8)
    return b.to_object("colonist_farmer", collection)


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

PART_OBJECTS = []
colonists = [build_colonist(export_col), build_engineer(export_col), build_miner(export_col), build_farmer(export_col)]
# The generic suit is only for previews and size checks: its parts are not exported.
for obj in [o for o in PART_OBJECTS if o.name.startswith("colonist_body") or o.name.startswith("colonist_leg")
            or o.name.startswith("colonist_arm")]:
    PART_OBJECTS.remove(obj)
    bpy.data.objects.remove(obj)

os.makedirs(MODELS_DIR, exist_ok=True)
report = {}
for obj in colonists + PART_OBJECTS:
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
        fh.write("# ARKFALL colonist, generated by tools/blender/build_colonists.py\n")
        fh.write("\n".join(l for l in lines if not l.startswith("#")) + "\n")
    with open(os.path.join(MODELS_DIR, obj.name + ".mtl"), "w", encoding="utf-8", newline="\n") as fh:
        fh.write("# ARKFALL colonist, generated by tools/blender/build_colonists.py\n")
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


def place(mesh_obj, name, game_m):
    inst = bpy.data.objects.new(name, mesh_obj.data)
    inst.matrix_world = G2B @ game_m @ G2B.inverted()
    preview_col.objects.link(inst)
    return inst


export_col.hide_render = True
# Line-up facing the camera (-Z): the generic suit and the three roles.
SPACING = 1.5
for i, obj in enumerate(colonists):
    place(obj, obj.name + "_preview", game_matrix(-i * SPACING, 0.0, 0.0, 180.0))

ground_mat = make_material("mars_ground", (0.72, 0.38, 0.24))
bpy.ops.mesh.primitive_plane_add(size=80, location=g2b(-4.0, -0.002, 0.0))
ground = bpy.context.active_object
ground.data.materials.append(ground_mat)
for c in ground.users_collection:
    c.objects.unlink(ground)
preview_col.objects.link(ground)
sun_data = bpy.data.lights.new("sun", "SUN")
sun_data.energy = 3.2
sun_data.angle = math.radians(8)
sun = bpy.data.objects.new("sun", sun_data)
sun.rotation_euler = (math.radians(50), math.radians(10), math.radians(-35))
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


def make_camera(name, location, target, lens=35):
    cam_data = bpy.data.cameras.new(name)
    cam_data.clip_start = 0.05
    cam_data.lens = lens
    cam = bpy.data.objects.new(name, cam_data)
    loc, tgt = g2b(*location), g2b(*target)
    cam.location = loc
    cam.rotation_euler = (tgt - loc).to_track_quat("-Z", "Y").to_euler()
    preview_col.objects.link(cam)
    return cam


renders = {}
os.makedirs(RENDERS_DIR, exist_ok=True)


def render(cam, filename, rx, ry):
    scene.render.resolution_x, scene.render.resolution_y = rx, ry
    scene.camera = cam
    path = os.path.join(RENDERS_DIR, filename)
    scene.render.filepath = path
    bpy.ops.render.render(write_still=True)
    renders[filename] = path


mid = -1.5 * SPACING
render(make_camera("cam_front", (mid, 1.7, -8.5), (mid, 0.9, 0.0), lens=40), "colonists_front.png", 1600, 700)
render(make_camera("cam_back", (mid, 1.9, 8.5), (mid, 0.9, 0.0), lens=40), "colonists_back.png", 1600, 700)
render(make_camera("cam_top", (mid, 10.0, -6.0), (mid, 0.6, 0.0), lens=40), "colonists_top.png", 1600, 700)

export_col.hide_viewport = True
os.makedirs(os.path.dirname(BLEND_PATH), exist_ok=True)
bpy.ops.wm.save_as_mainfile(filepath=BLEND_PATH)
import json
with open(os.path.join(RENDERS_DIR, "colonist_bounds.json"), "w", encoding="utf-8") as fh:
    json.dump(report, fh, indent=1)
print("ARKFALL_REPORT", report)
