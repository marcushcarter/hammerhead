import argparse

import numpy as np
from PIL import Image
from scipy.ndimage import distance_transform_edt, gaussian_filter
from scipy.spatial import cKDTree

from face_maps import Glb
from make_human_textures import Noise, ease, normal_map, save, save_normal, surface

EYE_SPACING = 0.0626
PLAIN = np.array([0.283, 0.5, 0.5, 0.5])
LIP_DEPTH = 0.00030
LID_DEPTH = 0.00010
FRECKLES = 260


def primitives(glb, name):
    for mesh in glb.doc["meshes"]:
        for p in mesh["primitives"]:
            if glb.doc["materials"][p["material"]]["name"].lower() == name:
                yield mesh, p


def landmarks(glb, skin):
    eyes = np.concatenate([glb.read(p["attributes"]["POSITION"]) for n in ("eye", "eyes") for _, p in primitives(glb, n)])
    left = eyes[eyes[:, 0] > 0]
    eye = (left.min(0) + left.max(0)) / 2
    eye[2] = left[:, 2].max()
    mesh, p = next(primitives(glb, skin))
    v = glb.read(p["attributes"]["POSITION"]).astype(np.float64)
    names = mesh["extras"]["targetNames"]

    def moved(name):
        return np.linalg.norm(glb.read(p["targets"][names.index(name)]["POSITION"]), axis=1)

    front = v[(np.abs(v[:, 0]) < 0.01) & (v[:, 1] < eye[1] - 0.01) & (v[:, 1] > eye[1] - 0.06)]
    nose = front[front[:, 2].argmax()]
    corner = v[moved("mouthSmileLeft").argmax()]
    upper = moved("mouthUpperUp") if "mouthUpperUp" in names else moved("mouthUpperUpLeft") + moved("mouthUpperUpRight")
    lower = moved("mouthLowerDown") if "mouthLowerDown" in names else moved("mouthLowerDownLeft") + moved("mouthLowerDownRight")
    near = (np.abs(v[:, 0]) < 0.012) & (np.abs(v[:, 1] - corner[1]) < 0.025) & (v[:, 2] > nose[2] - 0.03)
    up = near & (upper / upper.max() > lower / lower.max()) & (upper > upper.max() * 0.3)
    down = near & (lower / lower.max() > upper / upper.max()) & (lower > lower.max() * 0.3)
    mouth = np.array([0.0, (v[up][:, 1].min() + v[down][:, 1].max()) / 2, v[near][:, 2].max()])
    print("eye", eye.round(4), "nose", nose.round(4), "corner", corner.round(4), "mouth", mouth.round(4))
    return eye, nose, corner, mouth


def build(args):
    glb = Glb(args.glb)
    eye, nose, corner, mouth = landmarks(glb, args.material.lower())
    at, seen, islands, _ = surface(glb, args.material, args.size)
    use = seen & (at[..., 1] > mouth[1] - 0.10)
    q = at[use]
    painted = None
    if args.color:
        tone = np.asarray(Image.open(args.color).convert("RGB").resize((args.size, args.size), Image.BOX), np.float32)[use]
        tone = tone[:, 2] - tone[:, 1]
        close = (np.abs(q[:, 0]) < np.abs(corner[0]) * 1.25) & (np.abs(q[:, 1] - corner[1]) < 0.022) & (q[:, 2] > nose[2] - 0.045)
        painted = ease(tone, -20.0, -8.0) * close
        mouth[1] = (q[:, 1] * painted).sum() / painted.sum()
        print("painted mouth", mouth.round(4))
    unit = eye[0] * 2 / EYE_SPACING
    signed, x, y, z = q[:, 0], np.abs(q[:, 0]), q[:, 1], q[:, 2]

    def spot(sx, sy, wide, tall, sz=None, deep=0.03):
        d = ((x - sx) / (wide * unit)) ** 2 + ((y - sy) / (tall * unit)) ** 2
        return np.exp(-(d if sz is None else d + ((z - sz) / (deep * unit)) ** 2))

    def noise(seed, cell, count=3):
        return np.clip(Noise(seed).layers(q, cell, count), -2.5, 2.5) / 2.5

    front = ease(z, eye[2] - 0.075 * unit, eye[2] - 0.035 * unit)
    half = np.abs(corner[0]) * 0.92
    across = np.clip(x / half, 0, 1.2)
    bow = 1 - across ** 2
    dy = y - mouth[1] - (corner[1] - mouth[1]) * across ** 2
    top = half * 0.36 * np.clip(bow, 0, 1) ** 0.75 * (1 - 0.16 * np.exp(-((x / (0.0035 * unit)) ** 2)))
    bottom = half * 0.46 * np.clip(bow, 0, 1) ** 0.75
    edge = 0.0012 * unit
    lips = ease(top - dy, -edge, edge) * ease(dy + bottom, -edge, edge) * (across < 1) * ease(z, mouth[2] - 0.022 * unit, mouth[2] - 0.014 * unit)
    if painted is not None:
        lips = painted

    ex, ey = (x - eye[0]) / unit, (y - eye[1]) / unit
    ring = np.hypot(ex, ey * 1.25)
    lid = (1 - ease(ring, 0.017, 0.024)) * front
    upper = lid * ease(ey, -0.002, 0.004)
    under = np.exp(-((ring - 0.021) / 0.006) ** 2) * ease(-ey, 0.002, 0.009) * front

    tip = spot(0, nose[1], 0.011, 0.010, nose[2], 0.02)
    wing = spot(0.014 * unit, nose[1] - 0.003, 0.007, 0.008, nose[2] - 0.014, 0.014)
    ridge = np.exp(-((x / (0.009 * unit)) ** 2)) * ease(y, nose[1] - 0.008, nose[1]) * (1 - ease(y, eye[1], eye[1] + 0.012)) * front
    crown = spot(0, eye[1] + 0.046 * unit, 0.036, 0.024) * front
    chin = spot(0, mouth[1] - 0.030 * unit, 0.016, 0.012) * front
    cheek = spot(0.040 * unit, nose[1] + 0.004, 0.020, 0.017) * front
    inner = spot(0.024 * unit, nose[1] + 0.003, 0.013, 0.018) * front
    bone = spot(0.046 * unit, eye[1] - 0.022 * unit, 0.018, 0.010) * front
    ear = ease(x, 0.066 * unit, 0.074 * unit) * spot(0.078 * unit, eye[1] - 0.012 * unit, 0.03, 0.034)

    skin = 1 - lips
    patch, fine = noise(5, 0.011), noise(6, 0.003)
    oil = PLAIN[0] + 0.30 * crown + 0.42 * np.maximum(np.maximum(tip, wing), 0.8 * ridge) + 0.16 * chin + 0.26 * upper + 0.14 * bone - 0.13 * cheek + 0.10 * inner
    oil = (oil * (1 + 0.45 * patch * front + 0.35 * fine * front)) * skin + 0.86 * lips
    blood = 0.16 * cheek + 0.24 * tip + 0.20 * wing + 0.10 * inner + 0.26 * ear + 0.09 * chin + 0.08 * lid + 0.05 * under - 0.10 * crown
    blood = 0.5 + 0.5 * ((blood * 1.3 + (0.22 * noise(8, 0.013) + 0.14 * noise(9, 0.004)) * front) * skin + 0.14 * lips)
    brown = 0.15 * under + 0.05 * upper + 0.05 * spot(0, mouth[1], 0.034, 0.026) * front + (0.12 * noise(11, 0.016) + 0.07 * noise(12, 0.0035)) * front - 0.05 * tip

    rng = np.random.default_rng(31)
    where = np.flatnonzero(rng.random(len(q)) < np.clip(0.02 * (cheek + ridge + 0.4 * crown), 0, 1))
    if len(where):
        spots = q[rng.choice(where, FRECKLES)]
        size = rng.uniform(0.0004, 0.0010, FRECKLES)
        d, near = cKDTree(spots).query(q, distance_upper_bound=0.003)
        hit = np.isfinite(d)
        brown[hit] += args.freckles * rng.uniform(0.15, 0.6, FRECKLES)[near[hit]] * np.exp(-((d[hit] / size[near[hit]]) ** 2))
    blood = 0.5 + (blood - 0.5) * args.blood
    brown = 0.5 + 0.5 * brown * skin
    pore = 0.42 + 0.50 * np.maximum(tip, np.maximum(wing, ridge)) + 0.38 * inner + 0.16 * crown + 0.22 * chin - 0.05 * cheek - 0.34 * lid - 0.22 * ear
    pore = np.clip(pore * (1 + 0.3 * patch), 0, 1) * (1 - 0.92 * lips)

    keep = np.minimum(ease(y, mouth[1] - 0.085 * unit, mouth[1] - 0.045 * unit), 1.0)
    if args.border > 0:
        u, v = np.meshgrid((np.arange(args.size) + 0.5) / args.size, (np.arange(args.size) + 0.5) / args.size)
        out = distance_transform_edt(np.pad(islands == islands[use][0], 1))[1:-1, 1:-1]
        keep = keep * ease(np.minimum(out, np.minimum(np.minimum(u, 1 - u), np.minimum(v, 1 - v)) * args.size)[use] / args.size, 0, args.border)
    layers = np.stack([oil, blood, brown, pore], 1)
    image = np.tile(PLAIN, (args.size, args.size, 1))
    image[use] = PLAIN + (np.clip(layers, 0, 1) - PLAIN) * keep[:, None]
    away, near = distance_transform_edt(~use, return_indices=True)
    spill = (away > 0) & (away < 12)
    image[spill] = image[near[0][spill], near[1][spill]]
    small = Image.fromarray((image * 255 + 0.5).astype(np.uint8), "RGBA").resize((args.map_size, args.map_size), Image.BOX)
    small.save(args.map, optimize=True)

    warp = np.stack([signed + 0.0009 * noise(21, 0.004), y, z], 1)
    line = np.abs(Noise(22)(warp, (0.0011, 0.012, 0.012))) + 0.5 * np.abs(Noise(23)(warp, (0.0006, 0.006, 0.006)))
    relief = -LIP_DEPTH * np.clip(1 - line * 1.3, 0, 1) * lips
    angle = np.arctan2(ey, ex)
    turn = np.stack([ring + 0.0006 * noise(24, 0.004), angle * 0.02, signed], 1)
    fold = np.abs(Noise(25)(turn, (0.0011, 0.012, 1.0))) + 0.6 * np.abs(Noise(26)(q + 0.01, (0.0012, 0.0012, 0.003)))
    relief -= LID_DEPTH * np.clip(1 - fold * 1.1, 0, 1) * np.clip(under * 1.2 + 0.7 * lid, 0, 1)
    height = np.zeros(seen.shape)
    height[use] = relief * keep
    height = gaussian_filter(height, 0.7)
    slope = normal_map(height, at, use, islands)
    if args.base:
        base = np.asarray(Image.open(args.base).convert("RGB"), np.float64)[..., :2] / 127.5 - 1
        slope = slope + args.base_scale * base / np.sqrt(np.maximum(1 - (base ** 2).sum(-1, keepdims=True), 0.05))
    save_normal(args.normal, slope)
    uv_area = np.linalg.norm(np.gradient(at, axis=1), axis=-1)[use & (at[..., 2] > eye[2] - 0.03)]
    print("metres per uv %.3f" % (np.median(uv_area) * args.size), "crease slope max %.2f" % np.abs(slope).max())


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("glb")
    parser.add_argument("material")
    parser.add_argument("map")
    parser.add_argument("normal")
    parser.add_argument("--size", type=int, default=2048)
    parser.add_argument("--map-size", type=int, default=2048)
    parser.add_argument("--base")
    parser.add_argument("--base-scale", type=float, default=0.35)
    parser.add_argument("--color")
    parser.add_argument("--blood", type=float, default=0.8)
    parser.add_argument("--freckles", type=float, default=1.0)
    parser.add_argument("--border", type=float, default=0.0)
    build(parser.parse_args())
