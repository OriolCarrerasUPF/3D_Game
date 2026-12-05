"""Build the ARKFALL Ark shuttle (the rocket that lands on the Landing Pad) in Blender.

Usage (from TJE_Framework/):
    blender --background --factory-startup --python tools/blender/build_rocket.py -- \
        data/arkfall/models tools/blender/arkfall_rocket.blend

Same conventions as build_exterior.py: geometry authored in GAME coordinates (Y up,
X right, +Z forward, metres), exported with forward = -Z, up = Y, flat Kd colours only.

Exported models:
  * rocket: the shuttle. Pivot on the ground between the four landing feet (they touch
    y = 0), so placing it on the pad deck lands it. Main engine bell exit at
    (0, MAIN_EXIT_Y, 0) and four vernier nozzles at radius VERNIER_R, exit y VERNIER_EXIT_Y
    (mirrored in src/game/rocket_landing.h).
  * rocket_flame_outer / rocket_flame_inner: the exhaust plume, a unit flame hanging
    from its pivot (the nozzle exit, y = 0) down to y = -1 with a radius of 1 at the top.
    The game scales it per nozzle and per frame (length and width flicker) to animate it.
    Their materials have Ka = 1, so the lit shader draws them at full brightness.
"""

import math
import os
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
if len(ARGS) != 2:
    raise SystemExit("expected: <models_out_dir> <blend_out_path>")
MODELS_DIR, BLEND_PATH = [os.path.abspath(a) for a in ARGS]

BODY_R = 0.80
BODY_Y0 = 1.15
BODY_Y1 = 4.70
NOSE_TIP = 6.90
MAIN_EXIT_Y = 0.55
MAIN_EXIT_R = 0.46
VERNIER_R = 0.62
VERNIER_EXIT_Y = 0.85
VERNIER_EXIT_R = 0.15

PALETTE = [  # (name, Kd, emissive) - the exterior building colours plus the flame
    ("hull", (0.88, 0.90, 0.93), False),
    ("trim", (0.6750623, 0.7100219, 0.7735849), False),
    ("dark", (0.2745098, 0.2980392, 0.3411765), False),
    ("accent", (1.0, 0.6285242, 0.2028302), False),
    ("light", (0.45, 0.95, 0.55), False),
    ("glass", (0.42, 0.70, 0.86), False),
    ("flame_outer", (1.0, 0.42, 0.08), True),
    ("flame_inner", (1.0, 0.90, 0.55), True),
]
MAT_INDEX = {name: i for i, (name, _, _) in enumerate(PALETTE)}


def g2b(x, y, z):
    """Game (Y up, +Z forward) -> Blender (Z up)."""
    return Vector((x, -z, y))


class Builder:
    def __init__(self):
        self.bm = bmesh.new()
        self.yaw_deg = 0.0

    def at(self, yaw=0.0):
        self.yaw_deg = yaw

    def _rotated(self, x, y, z):
        c, s = math.cos(math.radians(self.yaw_deg)), math.sin(math.radians(self.yaw_deg))
        return g2b(x * c - z * s, y, x * s + z * c)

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

    def revolve(self, profile, mat, cx=0.0, cz=0.0, seg=24, phase=0.0):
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

    def beam(self, p0, p1, w, mat):
        """Square beam of half width w between two points (in the current yaw frame)."""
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

    def to_object(self, name, collection):
        bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces)
        mesh = bpy.data.meshes.new(name)
        self.bm.to_mesh(mesh)
        self.bm.free()
        mesh.uv_layers.new(name="UVMap")
        for mat_name, _, _ in PALETTE:
            mesh.materials.append(MATERIALS[mat_name])
        obj = bpy.data.objects.new(name, mesh)
        collection.objects.link(obj)
        return obj


def make_material(name, rgb, emission):
    mat = bpy.data.materials.new(name)
    mat.diffuse_color = (*rgb, 1.0)
    mat.use_nodes = True
    nodes = mat.node_tree.nodes
    if emission:
        nodes.clear()
        out = nodes.new("ShaderNodeOutputMaterial")
        em = nodes.new("ShaderNodeEmission")
        em.inputs["Color"].default_value = (*rgb, 1.0)
        em.inputs["Strength"].default_value = 2.0
        mat.node_tree.links.new(em.outputs["Emission"], out.inputs["Surface"])
    else:
        bsdf = nodes.get("Principled BSDF")
        bsdf.inputs["Base Color"].default_value = (*rgb, 1.0)
        bsdf.inputs["Roughness"].default_value = 0.6
    return mat


# ---------------------------------------------------------------------------
# Models
# ---------------------------------------------------------------------------

def build_rocket(collection):
    b = Builder()
    # Hull: a short tapered skirt, the cylinder and an ogive nose with an orange tip.
    b.revolve([(0.62, BODY_Y0 - 0.15), (BODY_R, BODY_Y0 + 0.10), (BODY_R, 2.05)], "hull")
    b.revolve([(BODY_R + 0.015, 2.05), (BODY_R + 0.015, 2.35)], "accent")
    b.revolve([(BODY_R, 2.35), (BODY_R, 4.30)], "hull")
    b.revolve([(BODY_R + 0.015, 4.30), (BODY_R + 0.015, 4.42)], "dark")
    b.revolve([(BODY_R, 4.42), (BODY_R, BODY_Y1)], "hull")
    nose = []
    for k in range(9):
        t = k / 8.0
        nose.append((BODY_R * math.sqrt(max(0.0, 1.0 - t * t)) * (1.0 - 0.15 * t), BODY_Y1 + (NOSE_TIP - 0.55 - BODY_Y1) * t))
    nose[-1] = (0.16, NOSE_TIP - 0.55)
    b.revolve(nose, "hull")
    b.revolve([(0.16, NOSE_TIP - 0.55), (0.10, NOSE_TIP - 0.25), (0.0, NOSE_TIP)], "accent", seg=12)
    # Engine section: thrust plate, main bell, four verniers.
    b.revolve([(0.66, BODY_Y0 - 0.25), (0.66, BODY_Y0 - 0.15)], "dark")
    b.revolve([(MAIN_EXIT_R, MAIN_EXIT_Y), (0.40, MAIN_EXIT_Y + 0.18), (0.30, MAIN_EXIT_Y + 0.38),
               (0.22, BODY_Y0 - 0.25)], "dark", seg=20)
    b.revolve([(MAIN_EXIT_R + 0.02, MAIN_EXIT_Y), (MAIN_EXIT_R + 0.02, MAIN_EXIT_Y + 0.06)], "trim", seg=20)
    for k in range(4):
        a = math.radians(45.0 + 90.0 * k)
        cx, cz = VERNIER_R * math.cos(a), VERNIER_R * math.sin(a)
        b.revolve([(VERNIER_EXIT_R, VERNIER_EXIT_Y), (0.10, VERNIER_EXIT_Y + 0.12), (0.07, BODY_Y0 - 0.15)],
                  "dark", cx=cx, cz=cz, seg=10)
    # Four fins (on the axes) and four landing legs (on the diagonals, under the verniers).
    for k in range(4):
        b.at(90.0 * k)
        b.prism([(BODY_R - 0.02, 1.05), (1.45, 0.70), (1.50, 1.35), (BODY_R - 0.02, 2.55)], "z", -0.05, 0.05, "hull")
        b.prism([(1.42, 0.68), (1.52, 0.66), (1.56, 1.36), (1.46, 1.38)], "z", -0.06, 0.06, "accent")
        b.at(45.0 + 90.0 * k)
        foot = (1.55, 0.06, 0.0)
        b.beam((BODY_R - 0.05, 2.0, 0.0), foot, 0.055, "trim")
        b.beam((BODY_R - 0.05, 1.05, 0.0), (1.30, 0.30, 0.0), 0.045, "dark")
        b.cylinder("y", 1.55, 0.0, 0.0, 0.06, 0.22, "dark", seg=10)
        b.cylinder("y", 1.55, 0.0, 0.06, 0.11, 0.14, "trim", seg=10)
    b.at()
    # Portholes and the passenger hatch on +Z, a status light on each side.
    for y in (3.05, 3.75):
        b.cylinder("z", 0.0, y, BODY_R - 0.05, BODY_R + 0.05, 0.22, "trim", seg=16)
        b.cylinder("z", 0.0, y, BODY_R + 0.05, BODY_R + 0.07, 0.16, "glass", seg=16)
    b.box(-0.36, 0.36, 1.35, 2.45 - 0.45, BODY_R - 0.10, BODY_R + 0.03, "dark")
    b.box(-0.30, 0.30, 1.40, 1.95, BODY_R + 0.03, BODY_R + 0.05, "trim")
    b.box(-0.30, 0.30, 1.62, 1.68, BODY_R + 0.05, BODY_R + 0.06, "accent")
    for k in range(4):
        b.at(90.0 * k + 45.0)
        b.box(BODY_R - 0.04, BODY_R + 0.06, 4.33, 4.39, -0.06, 0.06, "light")
    b.at()
    return b.to_object("rocket", collection)


def build_flame(name, collection, profile, mat):
    b = Builder()
    b.revolve(profile, mat, seg=12)
    return b.to_object(name, collection)


# ---------------------------------------------------------------------------
# Scene and export
# ---------------------------------------------------------------------------

bpy.ops.wm.read_factory_settings(use_empty=True)
MATERIALS = {name: make_material(name, rgb, em) for name, rgb, em in PALETTE}
export_col = bpy.data.collections.new("ARKFALL_export")
bpy.context.scene.collection.children.link(export_col)

objects = [
    build_rocket(export_col),
    # Unit plume: radius 1 at the nozzle (y = 0), tip at y = -1, widest a little below.
    build_flame("rocket_flame_outer", export_col,
                [(0.0, -1.0), (0.30, -0.78), (0.62, -0.50), (0.88, -0.24), (1.0, -0.08), (0.92, 0.0)], "flame_outer"),
    build_flame("rocket_flame_inner", export_col,
                [(0.0, -1.0), (0.28, -0.72), (0.55, -0.40), (0.68, -0.15), (0.62, 0.0)], "flame_inner"),
]

os.makedirs(MODELS_DIR, exist_ok=True)
for obj in objects:
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    obj_path = os.path.join(MODELS_DIR, obj.name + ".obj")
    bpy.ops.wm.obj_export(filepath=obj_path, export_selected_objects=True, export_uv=True,
                          export_normals=True, export_materials=True, export_triangulated_mesh=True,
                          export_smooth_groups=False, export_colors=False, apply_modifiers=True,
                          forward_axis="NEGATIVE_Z", up_axis="Y", path_mode="AUTO")
    with open(obj_path, encoding="utf-8") as fh:
        lines = fh.read().splitlines()
    used = []
    for line in lines:
        if line.startswith("usemtl "):
            name = line.split()[1]
            if name not in used:
                used.append(name)
    header = "# ARKFALL rocket, generated by tools/blender/build_rocket.py\n"
    with open(obj_path, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(header)
        fh.write("\n".join(l for l in lines if not l.startswith("#")) + "\n")
    colours = {name: (rgb, em) for name, rgb, em in PALETTE}
    with open(os.path.join(MODELS_DIR, obj.name + ".mtl"), "w", encoding="utf-8", newline="\n") as fh:
        fh.write(header)
        for name in used:
            rgb, em = colours[name]
            fh.write(f"\nnewmtl {name}\nKd {rgb[0]:.7g} {rgb[1]:.7g} {rgb[2]:.7g}\n")
            if em:
                fh.write("Ka 1 1 1\n")   # full ambient: drawn unshaded by arkfall_lit.fs
    xs = [v.co.x for v in obj.data.vertices]
    ys = [v.co.z for v in obj.data.vertices]
    zs = [-v.co.y for v in obj.data.vertices]
    print(f"{obj.name}: {len(obj.data.vertices)} verts, x {min(xs):.3f}..{max(xs):.3f}, "
          f"y {min(ys):.3f}..{max(ys):.3f}, z {min(zs):.3f}..{max(zs):.3f}")

os.makedirs(os.path.dirname(BLEND_PATH), exist_ok=True)
bpy.ops.wm.save_as_mainfile(filepath=BLEND_PATH)
