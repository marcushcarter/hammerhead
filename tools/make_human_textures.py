import argparse
import os

import numpy as np
from PIL import Image
from scipy.ndimage import distance_transform_edt, gaussian_filter, label, map_coordinates
from scipy.spatial import cKDTree

from face_maps import Glb

SIZE = 1024
LINING_SIZE = 512
PORE_PATCH = 0.03
PORES = 1500
SKIN = np.array([0.80, 0.62, 0.53])


def ease(x, low, high):
    t = np.clip((x - low) / (high - low), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def mix(a, b, t):
    return a + (np.asarray(b) - a) * t[..., None]


def surface(glb, name, size):
    for mesh in glb.doc["meshes"]:
        for p in mesh["primitives"]:
            if glb.doc["materials"][p["material"]]["name"] != name:
                continue
            uv = glb.read(p["attributes"]["TEXCOORD_0"]).astype(np.float64) * size - 0.5
            v = glb.read(p["attributes"]["POSITION"]).astype(np.float64)
            faces = glb.read(p["indices"]).reshape(-1, 3)
            at = np.zeros((size, size, 3))
            seen = np.zeros((size, size), bool)
            for t in faces:
                a, b, c = uv[t]
                area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
                if abs(area) < 1e-9:
                    continue
                lo = np.maximum(np.floor(uv[t].min(0)).astype(int), 0)
                hi = np.minimum(np.ceil(uv[t].max(0)).astype(int) + 1, size)
                x, y = np.meshgrid(np.arange(lo[0], hi[0]), np.arange(lo[1], hi[1]))
                wb = ((x - a[0]) * (c[1] - a[1]) - (y - a[1]) * (c[0] - a[0])) / area
                wc = ((b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0])) / area
                wa = 1 - wb - wc
                inside = (wa >= -1e-3) & (wb >= -1e-3) & (wc >= -1e-3)
                at[y[inside], x[inside]] = wa[inside, None] * v[t[0]] + wb[inside, None] * v[t[1]] + wc[inside, None] * v[t[2]]
                seen[y[inside], x[inside]] = True
            islands, count = label(seen, np.ones((3, 3)))
            near = distance_transform_edt(~seen, return_distances=False, return_indices=True)
            print(name, "%d islands, %.0f%% covered" % (count, 100 * seen.mean()))
            return at[near[0], near[1]], seen, islands[near[0], near[1]], count
    raise SystemExit("no material " + name)


class Noise:
    def __init__(self, seed):
        self.grid = np.random.default_rng(seed).standard_normal((48, 48, 48))

    def __call__(self, at, cell):
        q = np.moveaxis(at / np.asarray(cell), -1, 0)
        return map_coordinates(self.grid, q, order=1, mode="grid-wrap")

    def layers(self, at, cell, count=3):
        return sum(self(at + 0.37 * i, np.asarray(cell) / 2 ** i) / 2 ** i for i in range(count))


def normal_map(height, at, seen, islands):
    step_x = np.maximum(np.linalg.norm(np.gradient(at, axis=1), axis=-1), 1e-6)
    step_y = np.maximum(np.linalg.norm(np.gradient(at, axis=0), axis=-1), 1e-6)
    slope = np.stack([-np.gradient(height, axis=1) / step_x, np.gradient(height, axis=0) / step_y], -1)
    inner = seen.copy()
    for axis in (0, 1):
        for step in (-1, 1):
            inner &= (np.roll(islands, step, axis) == islands) & np.roll(seen, step, axis)
    return np.clip(slope, -0.8, 0.8) * inner[..., None]


def save_normal(path, slope, alpha=None):
    xy = slope / np.sqrt(1.0 + (slope ** 2).sum(-1, keepdims=True))
    out = [xy * 0.5 + 0.5, np.ones(xy.shape[:2] + (1,))]
    if alpha is not None:
        out.append(alpha[..., None])
    save(path, np.concatenate(out, -1))


def save(path, image):
    Image.fromarray((np.clip(image, 0, 1) * 255 + 0.5).astype(np.uint8)).save(path, optimize=True)


def face_mask(glb, out):
    at, seen, _, _ = surface(glb, "Face", SIZE)
    tip = at[seen][np.argmax(at[seen][:, 2])]
    x, y, z = np.abs(at[..., 0]), at[..., 1] - tip[1], at[..., 2] - tip[2]

    def spot(sx, sy, sz, wide, tall, deep=0.03):
        return np.exp(-(((x - sx) / wide) ** 2 + ((y - sy) / tall) ** 2 + ((z - sz) / deep) ** 2))

    cheek = spot(0.041, 0.004, -0.045, 0.020, 0.015)
    apple = spot(0.055, 0.011, -0.060, 0.022, 0.016)
    nose = spot(0.0, -0.001, -0.004, 0.012, 0.009) + 0.5 * spot(0.0, 0.016, -0.008, 0.008, 0.014)
    v, u = np.mgrid[0:SIZE, 0:SIZE] / SIZE
    ear = 0.6 * (1 - ease(np.minimum(u, 1 - u), 0.05, 0.10)) * ease(v, 0.30, 0.36) * (1 - ease(v, 0.48, 0.55))
    chin = 0.25 * spot(0.0, -0.062, -0.022, 0.014, 0.010)
    noise = 1.0 + 0.10 * np.clip(Noise(3).layers(at, 0.006), -2, 2)
    red = np.clip(((1 - (1 - 0.85 * cheek) * (1 - 0.6 * apple)) + 0.55 * nose + ear + chin) * noise, 0, 1)
    mask = np.zeros((SIZE, SIZE, 4))
    mask[..., 0] = gaussian_filter(red, 3)
    save(os.path.join(out, "face_mask.png"), mask)


def teeth(glb, out):
    at, seen, islands, count = surface(glb, "Teeth", SIZE)
    noise = Noise(11)
    rng = np.random.default_rng(5)
    color = np.zeros((SIZE, SIZE, 3))
    height = np.zeros((SIZE, SIZE))
    middle = np.median(at[seen][:, 1])
    for i in range(1, count + 1):
        here = islands == i
        solid = here & seen
        if solid.sum() < 50:
            continue
        p = at[here]
        low, high = at[solid].min(0), at[solid].max(0)
        upper = (low[1] + high[1]) * 0.5 > middle
        crown = (p[:, 1] - low[1]) / (high[1] - low[1])
        crown = crown if upper else 1.0 - crown
        front = ease(np.full(1, high[2]), 0.128, 0.146)[0]
        shade = rng.normal(0, 0.012)
        base = np.tile(np.array([0.90, 0.865, 0.785]) + shade, (len(p), 1))
        base = mix(base, [0.80, 0.70, 0.52], ease(crown, 0.35, 0.85) * 0.75)
        base = mix(base, [0.77, 0.79, 0.80], (1 - ease(crown, 0.02, 0.17)) * 0.6 * front)
        cusp = (1 - ease(crown, 0.10, 0.28)) * (1 - front)
        pits = np.clip(1 - np.abs(noise.layers(p, 0.0030)) / 0.22, 0, 1) ** 2 * cusp
        base = mix(base, [0.66, 0.50, 0.34], pits * 0.35)
        streak = noise(p, [0.0007, 0.006, 0.0007])
        base *= (1 + 0.018 * streak + 0.015 * noise.layers(p, 0.003))[:, None]
        base = base * (1 - (1 - ease(p[:, 2], 0.098, 0.142))[:, None] * [0.40, 0.48, 0.54])
        base = mix(base, [0.62, 0.36, 0.30], ease(crown, 0.66, 0.92) * 0.55)
        color[here] = base
        lobes = noise(p, [0.0022, 0.02, 0.0022]) * 0.00006 * front
        lines = np.sin(p[:, 1] / 0.00035 + noise(p, 0.002)) * 0.0000022 * front
        height[here] = lobes + lines + noise.layers(p, 0.0012) * 0.000012 - pits * 0.0001
    save(os.path.join(out, "teeth_color.png"), color)
    save_normal(os.path.join(out, "teeth_normal.png"), normal_map(gaussian_filter(height, 0.7), at, seen, islands))


def mouth(glb, out):
    at, seen, islands, count = surface(glb, "Mouth", SIZE)
    noise = Noise(21)
    color = np.zeros((SIZE, SIZE, 3))
    height = np.zeros((SIZE, SIZE))
    cells = np.random.default_rng(9).random((160000, 3)) * [0.05, 0.05, 0.10] + [-0.025, 1.62, 0.055]
    bumps = cKDTree(cells)
    for i in range(1, count + 1):
        here = islands == i
        solid = here & seen
        if solid.sum() < 50:
            continue
        p = at[here]
        low, high = at[solid].min(0), at[solid].max(0)
        tongue = np.abs([low[0], high[0]]).max() < 0.0225 and np.abs([low[0], high[0]]).min() > 0.017 and high[1] < 1.658
        soft = noise.layers(p, 0.004)
        fine = noise.layers(p, 0.0010)
        if tongue:
            top = ease(p[:, 1], low[1] + 0.35 * (high[1] - low[1]), high[1]) if high[1] > 1.65 else np.zeros(len(p))
            base = np.tile([0.74, 0.38, 0.37], (len(p), 1))
            coat = top * ease(0.016 - np.abs(p[:, 0]), 0.0, 0.009) * np.clip(0.7 + 0.25 * soft, 0, 1)
            base = mix(base, [0.82, 0.60, 0.56], coat * 0.7)
            near, _ = bumps.query(p, k=1)
            dome = np.exp(-(near / 0.00035) ** 2)
            base *= (0.95 + 0.10 * dome * top)[:, None]
            groove = np.exp(-(p[:, 0] / 0.0009) ** 2) * top
            base *= (1 - 0.16 * groove)[:, None]
            height[here] = dome * 0.00010 * (0.25 + 0.75 * top) - groove * 0.0004 + soft * 0.00004
        else:
            roof = high[1] - low[1] > 0.035 and high[0] - low[0] > 0.04
            base = np.tile([0.78, 0.44, 0.43], (len(p), 1))
            base = mix(base, [0.66, 0.27, 0.28], ease(soft, -0.4, 1.6) * 0.55)
            vessel = np.clip(1 - np.abs(noise.layers(p, 0.0030)) / 0.07, 0, 1) * 0.28
            base = mix(base, [0.56, 0.15, 0.17], vessel)
            stipple = np.clip(noise(p, 0.0006), -2, 2)
            height[here] = stipple * 0.000028 + soft * 0.00007
            if roof:
                ridge = np.sin((p[:, 2] + np.abs(p[:, 0]) * 0.35) / 0.00075 + soft) * ease(p[:, 2], 0.115, 0.130)
                height[here] += ridge * 0.00010
        base *= (1 + 0.03 * fine)[:, None]
        base *= (0.34 + 0.66 * ease(p[:, 2], 0.070, 0.138))[:, None]
        color[here] = base
    save(os.path.join(out, "mouth_color.png"), color)
    save_normal(os.path.join(out, "mouth_normal.png"), normal_map(gaussian_filter(height, 0.7), at, seen, islands))


def lining(glb, out):
    at, seen, islands, count = surface(glb, "Head", LINING_SIZE)
    edge = distance_transform_edt(seen)
    noise = Noise(31)
    color = np.ones((LINING_SIZE, LINING_SIZE, 3))
    for i in range(1, count + 1):
        here = islands == i
        p = at[here & seen]
        size = p.max(0) - p.min(0)
        if p[:, 2].max() < 0.13 or size[1] > 0.06:
            continue
        q = at[here]
        wet = np.tile([0.50, 0.21, 0.20], (len(q), 1)) * (1 + 0.06 * noise.layers(q, 0.004))[:, None]
        wet *= (0.30 + 0.70 * ease(q[:, 2], 0.085, 0.145))[:, None]
        color[here] = mix(np.ones((len(q), 3)), wet / SKIN, ease(edge[here], 0.0, 5.0))
    save(os.path.join(out, "mouth_lining.png"), color)


def pores(out):
    rng = np.random.default_rng(17)
    grid = (np.arange(SIZE) + 0.5) / SIZE
    x, y = np.meshgrid(grid, grid)
    points = np.stack([x.ravel(), y.ravel()], 1)

    def spread(count):
        spots = rng.random((count, 2))
        for _ in range(6):
            pairs, near = cKDTree(spots, boxsize=1.0).query(spots, k=5)
            away = spots[:, None] - spots[near[:, 1:]]
            away -= np.round(away)
            push = np.clip(0.85 / np.sqrt(count) - pairs[:, 1:], 0, None)
            spots = (spots + (away / np.maximum(pairs[:, 1:, None], 1e-9) * push[..., None]).sum(1) * 0.35) % 1.0
        return spots

    def soft(cells):
        wave = rng.standard_normal((cells, cells))
        return map_coordinates(wave, [y * cells, x * cells], order=3, mode="grid-wrap")

    warped = (points + np.stack([soft(24).ravel(), soft(24).ravel()], 1) * 0.004) % 1.0

    def cracks(count, width):
        d, _ = cKDTree(spread(count), boxsize=1.0).query(warped, k=2)
        return np.exp(-(((d[:, 1] - d[:, 0]) * np.sqrt(count) / width) ** 2)).reshape(SIZE, SIZE)

    spots = spread(PORES)
    wide = rng.uniform(0.10, 0.21, PORES) / np.sqrt(PORES)
    deep = rng.uniform(0.35, 1.0, PORES)
    d, near = cKDTree(spots, boxsize=1.0).query(points, k=3)
    hole = (deep[near] * np.exp(-((d / wide[near]) ** 2))).max(1).reshape(SIZE, SIZE)
    lines = cracks(2600, 0.16) * (0.75 + 0.25 * soft(9)) + 0.5 * cracks(9000, 0.20)
    grain = gaussian_filter(rng.standard_normal((SIZE, SIZE)), 1.6, mode="wrap") * 3.0
    height = -85e-6 * hole - 33e-6 * lines + 3.2e-6 * grain + 13e-6 * soft(40)
    height = gaussian_filter(height, 0.9, mode="wrap")
    step = PORE_PATCH / SIZE * 2
    slope = np.stack([-(np.roll(height, -1, 1) - np.roll(height, 1, 1)) / step, (np.roll(height, -1, 0) - np.roll(height, 1, 0)) / step], -1)
    print("pores rms slope %.3f, max %.3f" % (np.sqrt((slope ** 2).mean()), np.abs(slope).max()))
    save_normal(os.path.join(out, "pores.png"), np.clip(slope, -1.2, 1.2), 1 - 0.45 * np.clip(hole, 0, 1) - 0.12 * np.clip(lines, 0, 1))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("human", help="default_human.glb")
    parser.add_argument("out", help="output folder")
    args = parser.parse_args()
    human = Glb(args.human)
    face_mask(human, args.out)
    teeth(human, args.out)
    mouth(human, args.out)
    lining(human, args.out)
    pores(args.out)
