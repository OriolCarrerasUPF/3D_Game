"""Generate the ARKFALL outdoor terrain images in data/arkfall/terrain/.

Theory 10 (World Rendering, "Outdoors"): the terrain is a flat grid whose vertices are
raised with a height map, the ground colour is computed in the shader, and the sky is a
cubemap drawn behind everything. This script only makes the images; the game (C++)
reads them and builds the mesh at load time (src/game/terrain_heightfield.*).

Outputs (all deterministic, fixed seed):
  heightmap.png      513 x 513 grey, 8-bit. White = high. Covers terrain.json sizeMetres.
                     The playable area is flattened in C++, not here, so this image can be
                     repainted by hand without breaking the map.
  ground_noise.png   256 x 256 grey, tileable. Multiplies the flat ground colour slightly.
  sky_*.png          6 cubemap faces, 256 x 256 RGB, in the OpenGL face order
                     +X, -X, +Y, -Y, +Z, -Z. Horizon = terrain.json fog colour, so the fog
                     melts the far mountains into the sky.

Run from TJE_Framework/:  python tools/generate_terrain.py
Needs numpy and Pillow.
"""

import json
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
DATA = ROOT / "data" / "arkfall"
OUT = DATA / "terrain"

HEIGHTMAP_SIZE = 513      # 512 quads -> 2 m per vertex on a 1024 m terrain
NOISE_SIZE = 256
SKY_SIZE = 256
SEED = 2077


# ---------------------------------------------------------------- noise helpers

def smooth(t):
    return t * t * (3.0 - 2.0 * t)


def value_noise(size, cells, rng, periodic=False):
    """Smoothly interpolated random lattice, values in [0, 1]."""
    lattice = rng.random((cells + 1, cells + 1))
    if periodic:
        lattice[-1, :] = lattice[0, :]
        lattice[:, -1] = lattice[:, 0]
    # A periodic (tileable) noise stops one sample before the wrapped lattice edge.
    coords = np.arange(size) * (cells / size) if periodic else np.linspace(0.0, cells, size)
    i = np.floor(coords).astype(int)
    i = np.clip(i, 0, cells - 1)
    f = smooth(coords - i)
    iz, ix = np.meshgrid(i, i, indexing="ij")
    fz, fx = np.meshgrid(f, f, indexing="ij")
    a = lattice[iz, ix]
    b = lattice[iz, ix + 1]
    c = lattice[iz + 1, ix]
    d = lattice[iz + 1, ix + 1]
    return (a * (1 - fx) + b * fx) * (1 - fz) + (c * (1 - fx) + d * fx) * fz


def fbm(size, base_cells, octaves, rng, periodic=False, ridged=False):
    total = np.zeros((size, size))
    amplitude, weight = 1.0, 0.0
    cells = base_cells
    for _ in range(octaves):
        n = value_noise(size, cells, rng, periodic)
        if ridged:
            n = 1.0 - np.abs(n * 2.0 - 1.0)
            n = n * n
        total += n * amplitude
        weight += amplitude
        amplitude *= 0.5
        cells *= 2
    return total / weight


# ---------------------------------------------------------------- height map

def make_heightmap(rng):
    n = HEIGHTMAP_SIZE
    # Coordinates in [-1, 1]; the map centre (the colony) is (0, 0).
    axis = np.linspace(-1.0, 1.0, n)
    z, x = np.meshgrid(axis, axis, indexing="ij")
    radius = np.sqrt(x * x + z * z)

    hills = fbm(n, 6, 6, rng)                       # rolling dunes and hills
    ridges = fbm(n, 4, 5, rng, ridged=True)         # sharp mountain crests
    # Mountains grow toward the edge, so the horizon has a tall silhouette.
    edge = np.clip((radius - 0.25) / 0.7, 0.0, 1.0)
    height = 0.35 * hills + 0.65 * ridges * (0.35 + 0.65 * smooth(edge))

    # Impact craters: a bowl with a raised rim.
    for _ in range(34):
        cx, cz = rng.uniform(-0.95, 0.95, 2)
        r = rng.uniform(0.025, 0.11)
        depth = rng.uniform(0.08, 0.2) * (r / 0.11) ** 0.5
        d = np.sqrt((x - cx) ** 2 + (z - cz) ** 2) / r
        bowl = np.where(d < 1.0, -depth * (1.0 - d * d), 0.0)
        rim = depth * 0.55 * np.exp(-((d - 1.0) / 0.22) ** 2)
        height += bowl + rim

    height -= height.min()
    height /= height.max()
    return height


# ---------------------------------------------------------------- ground noise

def make_ground_noise(rng):
    fine = fbm(NOISE_SIZE, 16, 4, rng, periodic=True)
    coarse = fbm(NOISE_SIZE, 4, 3, rng, periodic=True)
    noise = 0.55 * fine + 0.45 * coarse
    noise = (noise - noise.mean()) / (np.abs(noise - noise.mean()).max() + 1e-6)
    return np.clip(0.5 + 0.5 * noise, 0.0, 1.0)


# ---------------------------------------------------------------- sky cubemap

def face_directions(face, size):
    """World direction of every pixel of one cubemap face, as the game loads it.

    Texture::loadCubemap reads PNGs with flip_y, so PNG row p is texture row size-1-p.
    The direction of a texel follows the OpenGL cubemap rule (sc, tc per face).
    """
    s = (np.arange(size) + 0.5) / size * 2.0 - 1.0
    t = ((size - 1 - np.arange(size)) + 0.5) / size * 2.0 - 1.0
    tc, sc = np.meshgrid(t, s, indexing="ij")    # rows = PNG rows, cols = PNG cols
    one = np.ones_like(sc)
    if face == "px":
        d = (one, -tc, -sc)
    elif face == "nx":
        d = (-one, -tc, sc)
    elif face == "py":
        d = (sc, one, tc)
    elif face == "ny":
        d = (sc, -one, -tc)
    elif face == "pz":
        d = (sc, -tc, one)
    else:  # nz
        d = (-sc, -tc, -one)
    d = np.stack(d, axis=-1)
    return d / np.linalg.norm(d, axis=-1, keepdims=True)


def sky_color(directions, horizon, zenith, sun):
    y = directions[..., 1]
    t = np.clip(y, 0.0, 1.0) ** 0.55
    color = horizon[None, None, :] * (1.0 - t[..., None]) + zenith[None, None, :] * t[..., None]
    cos_sun = np.clip(directions @ sun, -1.0, 1.0)
    glow = np.exp((cos_sun - 1.0) * 7.0) * 0.12                  # warm haze around the sun
    halo = np.exp((cos_sun - 1.0) * 90.0) * 0.45                 # Martian blue halo
    disk = (cos_sun > 0.9993).astype(float)
    color = color + glow[..., None] * np.array([1.0, 0.85, 0.7])
    color = color + halo[..., None] * np.array([0.55, 0.68, 0.9])
    color = color * (1.0 - disk[..., None]) + disk[..., None] * np.array([1.0, 0.98, 0.95])
    return np.clip(color, 0.0, 1.0)


# ---------------------------------------------------------------- output

def save_grey(path, values):
    Image.fromarray(np.round(values * 255.0).astype(np.uint8), mode="L").save(path)


def save_rgb(path, values, rng):
    dither = (rng.random(values.shape) - 0.5) / 255.0               # hides gradient banding
    Image.fromarray(np.round(np.clip(values + dither, 0, 1) * 255.0).astype(np.uint8), mode="RGB").save(path)


def main():
    config = json.loads((DATA / "terrain.json").read_text(encoding="utf-8"))
    OUT.mkdir(parents=True, exist_ok=True)
    rng = np.random.default_rng(SEED)

    save_grey(DATA / config["heightmap"], make_heightmap(rng))
    save_grey(DATA / config["noise"]["texture"], make_ground_noise(rng))

    horizon = np.array(config["fog"]["color"], dtype=float)
    zenith = np.array(config["sky"]["zenithColor"], dtype=float)
    sun = np.array(config["sky"]["sunDirection"], dtype=float)
    sun /= np.linalg.norm(sun)
    for face, relative in zip(("px", "nx", "py", "ny", "pz", "nz"), config["sky"]["faces"]):
        save_rgb(DATA / relative, sky_color(face_directions(face, SKY_SIZE), horizon, zenith, sun), rng)

    print(f"Wrote heightmap, ground noise and 6 sky faces to {OUT}")


if __name__ == "__main__":
    main()
