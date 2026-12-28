import json
import os
import struct
import sys
import numpy as np
from PIL import Image

SIZE = 2048
BACK_LIMIT = -0.9
TYPES = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
WIDTHS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}
GROOVE_DEPTH = 0.00042
GROOVE_WIDTH = 0.030
SLOPE_MAX = 0.55


class Glb:
    def __init__(self, path):
        data = open(path, "rb").read()
        length = struct.unpack_from("<I", data, 12)[0]
        self.doc = json.loads(data[20:20 + length])
        self.bin = data[28 + length:]

    def _view(self, view, offset, kind, count, width):
        v = self.doc["bufferViews"][view]
        dtype = np.dtype(TYPES[kind])
        start = v.get("byteOffset", 0) + offset
        stride = v.get("byteStride", dtype.itemsize * width)
        rows = np.ndarray((count, width), dtype, self.bin, start, (stride, dtype.itemsize))
        return rows.copy()

    def read(self, index):
        a = self.doc["accessors"][index]
        width = WIDTHS[a["type"]]
        if "bufferView" in a:
            out = self._view(a["bufferView"], a.get("byteOffset", 0), a["componentType"], a["count"], width)
        else:
            out = np.zeros((a["count"], width), TYPES[a["componentType"]])
        if "sparse" in a:
            s = a["sparse"]
            at = self._view(s["indices"]["bufferView"], s["indices"].get("byteOffset", 0), s["indices"]["componentType"], s["count"], 1)[:, 0]
            out[at] = self._view(s["values"]["bufferView"], s["values"].get("byteOffset", 0), a["componentType"], s["count"], width)
        return out

    def joint(self, name):
        skin = self.doc["skins"][0]
        names = [self.doc["nodes"][j]["name"] for j in skin["joints"]]
        bind = self.read(skin["inverseBindMatrices"]).reshape(-1, 4, 4).transpose(0, 2, 1)
        return np.linalg.inv(bind[names.index(name)])[:3, 3]


def rasterize(uv, tri, values):
    out = np.zeros((SIZE, SIZE, values.shape[1]), np.float32)
    seen = np.zeros((SIZE, SIZE), bool)
    px = uv * SIZE - 0.5
    for t in tri:
        a, b, c = px[t]
        lo = np.maximum(np.floor(np.minimum(np.minimum(a, b), c)).astype(int) - 1, 0)
        hi = np.minimum(np.ceil(np.maximum(np.maximum(a, b), c)).astype(int) + 2, SIZE)
        area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
        if abs(area) < 1e-9 or np.any(hi <= lo):
            continue
        x, y = np.meshgrid(np.arange(lo[0], hi[0]), np.arange(lo[1], hi[1]))
        v = ((x - a[0]) * (c[1] - a[1]) - (y - a[1]) * (c[0] - a[0])) / area
        w = ((b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0])) / area
        u = 1.0 - v - w
        inside = (u >= -0.02) & (v >= -0.02) & (w >= -0.02)
        rows, cols = y[inside], x[inside]
        out[rows, cols] = u[inside][:, None] * values[t[0]] + v[inside][:, None] * values[t[1]] + w[inside][:, None] * values[t[2]]
        seen[rows, cols] = True
    return out, seen


def island(tri, count, start):
    label = np.arange(count)
    while True:
        low = label[tri].min(1)
        new = label.copy()
        for k in range(3):
            np.minimum.at(new, tri[:, k], low)
        if np.array_equal(new, label):
            return tri[label[tri[:, 0]] == label[start]]
        label = new


def smooth(lo, hi, x):
    t = np.clip((x - lo) / (hi - lo), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def blob(x, y, at, radius):
    return np.exp(-((x - at[0]) / radius[0]) ** 2 - ((y - at[1]) / radius[1]) ** 2)


def groove(x, y, points, width):
    best = np.full(x.shape, 1e9, np.float32)
    along = np.zeros(x.shape, np.float32)
    count = len(points) - 1
    for i in range(count):
        a, b = np.array(points[i]), np.array(points[i + 1])
        d = b - a
        t = np.clip(((x - a[0]) * d[0] + (y - a[1]) * d[1]) / (d @ d), 0.0, 1.0)
        far = np.hypot(x - a[0] - d[0] * t, y - a[1] - d[1] * t)
        closer = far < best
        best = np.where(closer, far, best)
        along = np.where(closer, (i + t) / count, along)
    taper = smooth(0.0, 0.25, along) * (1.0 - smooth(0.7, 1.0, along))
    return -np.exp(-(best / width) ** 2) * taper


def curve(a, b, bend, steps=12):
    a, b = np.array(a), np.array(b)
    side = np.array([-(b - a)[1], (b - a)[0]])
    t = np.linspace(0.0, 1.0, steps)[:, None]
    return a + (b - a) * t + side * bend * 4.0 * t * (1.0 - t)


def build(folder):
    glb = Glb(os.path.join(folder, "character.glb"))
    head = next(m for m in glb.doc["meshes"] if m["name"] == "Head")
    prim = head["primitives"][0]
    left, right = glb.joint("eye.L"), glb.joint("eye.R")
    middle, spacing = (left + right) * 0.5, np.linalg.norm(left - right)
    position = glb.read(prim["attributes"]["POSITION"])
    local = (position - middle) / spacing
    names = head["extras"]["targetNames"]

    def moved(name):
        delta = np.linalg.norm(glb.read(prim["targets"][names.index(name)]["POSITION"]), axis=1)
        weight = delta ** 2
        return local[delta.argmax()], (local * weight[:, None]).sum(0) / weight.sum()

    corner = moved("mouthSmileLeft")[0]
    brow = moved("browInnerUpLeft")[1]
    nose = moved("noseSneerLeft")[1]

    tri = glb.read(prim["indices"]).reshape(-1, 3).astype(np.int64)
    tri = island(tri, len(local), np.linalg.norm(local - corner, axis=1).argmin())
    field, seen = rasterize(glb.read(prim["attributes"]["TEXCOORD_0"]), tri, local)
    used = seen & (field[..., 2] > BACK_LIMIT)
    signed, y, z = field[used].T
    x = np.abs(signed)
    front = smooth(BACK_LIMIT, BACK_LIMIT + 0.4, z)

    cheek = (0.76, nose[1] + 0.02)
    blush = blob(x, y, cheek, (0.40, 0.27)) + 0.35 * blob(x, y, (0.42, nose[1] + 0.12), (0.28, 0.16)) + 0.30 * blob(x, y, (0.0, nose[1] + 0.10), (0.24, 0.16))
    blush = np.clip(blush, 0.0, 1.0) * front

    fore = brow[1] + 0.20
    raise_mask = smooth(fore - 0.16, fore, y) * (1.0 - smooth(fore + 0.62, fore + 0.80, y)) * (1.0 - smooth(0.80, 1.10, x)) * front
    furrow_mask = smooth(0.02, 0.14, y) * (1.0 - smooth(fore + 0.10, fore + 0.26, y)) * (1.0 - smooth(0.24, 0.40, x)) * front
    eye_mask = smooth(0.66, 0.78, x) * (1.0 - smooth(1.18, 1.34, x)) * smooth(-0.52, -0.36, y) * (1.0 - smooth(0.30, 0.44, y))
    fold_mask = smooth(corner[1] - 0.34, corner[1] - 0.16, y) * (1.0 - smooth(nose[1] + 0.04, nose[1] + 0.20, y)) * smooth(0.20, 0.30, x) * (1.0 - smooth(0.74, 0.90, x))
    squint_mask = np.maximum(eye_mask, fold_mask) * front

    height = np.zeros(x.shape, np.float32)
    for i, (gap, reach, power) in enumerate(((0.02, 0.82, 0.8), (0.17, 0.88, 1.0), (0.33, 0.80, 0.9), (0.48, 0.66, 0.6))):
        px = np.linspace(-reach, reach, 25)
        py = fore + gap + 0.05 * np.cos(px * 2.4 + 0.4 * i) - 0.16 * px ** 2 + 0.014 * np.sin(px * 7.0 + 1.7 * i)
        height += power * groove(signed, y, np.stack([px, py], 1), GROOVE_WIDTH)
    height += 1.1 * groove(signed, y, curve((-0.15, 0.10), (-0.20, brow[1] + 0.16), 0.08), GROOVE_WIDTH)
    height += 0.9 * groove(signed, y, curve((0.14, 0.12), (0.18, brow[1] + 0.12), -0.08), GROOVE_WIDTH)
    for start, end, bend, power in (((0.84, 0.10), (1.16, 0.26), 0.06, 0.7), ((0.86, 0.02), (1.22, 0.03), 0.04, 0.8), ((0.84, -0.07), (1.16, -0.22), -0.05, 0.7), ((0.78, -0.15), (1.04, -0.38), -0.05, 0.45)):
        height += power * groove(x, y, curve(start, end, bend), GROOVE_WIDTH * 0.8)
    height += 1.5 * groove(x, y, curve((nose[0] + 0.10, nose[1] + 0.02), (corner[0] + 0.20, corner[1] - 0.12), 0.08), GROOVE_WIDTH * 1.7)
    height *= GROOVE_DEPTH * front

    def spread(flat):
        image = np.zeros(seen.shape, np.float32)
        image[used] = flat
        return image

    height = spread(height)

    def slope(image, axis):
        step = np.zeros(image.shape, np.float32)
        a = [slice(None)] * image.ndim
        b, c = list(a), list(a)
        a[axis], b[axis], c[axis] = slice(1, -1), slice(2, None), slice(None, -2)
        step[tuple(a)] = image[tuple(b)] - image[tuple(c)]
        return step

    metres = field * spacing
    solid = seen.copy()
    for axis in (0, 1):
        solid &= np.roll(seen, 1, axis) & np.roll(seen, -1, axis)
    across = np.maximum(np.linalg.norm(slope(metres, 1), axis=2), 1e-6)
    down = np.maximum(np.linalg.norm(slope(metres, 0), axis=2), 1e-6)
    normal = np.stack([-slope(height, 1) / across, slope(height, 0) / down], 2) * solid[..., None]
    normal = np.clip(normal, -SLOPE_MAX, SLOPE_MAX)
    length = np.sqrt(1.0 + (normal ** 2).sum(2))
    encoded = np.stack([normal[..., 0] / length, normal[..., 1] / length, 1.0 / length], 2)

    mask = np.stack([spread(v) for v in (blush, raise_mask, furrow_mask, squint_mask)], 2)
    Image.fromarray((np.clip(mask, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8), "RGBA").save(os.path.join(folder, "skin_face_mask.png"))
    Image.fromarray((np.clip(encoded * 0.5 + 0.5, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8), "RGB").save(os.path.join(folder, "skin_wrinkle.png"))
    print(folder, "corner", corner.round(2), "brow", brow.round(2), "nose", nose.round(2), "steepest", np.abs(normal).max().round(2))


if __name__ == "__main__":
    for path in sys.argv[1:]:
        build(path)
