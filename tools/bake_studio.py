import struct
import sys
import numpy as np

AVERAGE = 0.55
INTENSITY = 0.62
BACKGROUND_SIZE = 512
BACKGROUND_SCALE = 0.8
BACKGROUND_BLUR = 0.05
BACKGROUND_SAMPLES = 220
BACKGROUND_MAX = 60.0
SPECULAR_SIZE = 256
SPECULAR_MIPS = 6
SPECULAR_SAMPLES = 160
SPECULAR_MAX = 40.0
GOLDEN = 2.3999632


def load_hdr(path):
    data = open(path, "rb").read()
    head = data.index(b"\n\n") + 2
    end = data.index(b"\n", head)
    dims = data[head:end].split()
    h, w = int(dims[1]), int(dims[3])
    at = end + 1
    out = np.empty((h, 4, w), np.uint8)
    for y in range(h):
        if data[at:at + 2] != b"\x02\x02":
            raise ValueError("only RLE scanlines are supported")
        at += 4
        for c in range(4):
            row = bytearray()
            while len(row) < w:
                n = data[at]
                if n > 128:
                    row += data[at + 1:at + 2] * (n - 128)
                    at += 2
                else:
                    row += data[at + 1:at + 1 + n]
                    at += 1 + n
            out[y, c] = np.frombuffer(bytes(row), np.uint8)
    rgbe = out.transpose(0, 2, 1).astype(np.float32)
    scale = np.where(rgbe[..., 3:] > 0, np.exp2(rgbe[..., 3:] - 136.0), 0.0)
    return (rgbe[..., :3] * scale).astype(np.float32)


def halve(image):
    return (image[0::2, 0::2] + image[1::2, 0::2] + image[0::2, 1::2] + image[1::2, 1::2]) * 0.25


def bilinear(image, u, v):
    h, w = image.shape[:2]
    x = u * w - 0.5
    y = np.clip(v * h - 0.5, 0, h - 1)
    x0, y0 = np.floor(x).astype(np.int32), np.floor(y).astype(np.int32)
    fx, fy = (x - x0)[..., None], (y - y0)[..., None]
    y1 = np.minimum(y0 + 1, h - 1)
    a = image[y0, x0 % w] * (1 - fx) + image[y0, (x0 + 1) % w] * fx
    b = image[y1, x0 % w] * (1 - fx) + image[y1, (x0 + 1) % w] * fx
    return a * (1 - fy) + b * fy


def sample(pyramid, d, lod):
    u = np.arctan2(d[..., 2], d[..., 0]) / (2 * np.pi) + 0.5
    v = np.arccos(np.clip(d[..., 1], -1, 1)) / np.pi
    lo = min(int(lod), len(pyramid) - 1)
    hi = min(lo + 1, len(pyramid) - 1)
    return bilinear(pyramid[lo], u, v) * (1 - (lod - lo)) + bilinear(pyramid[hi], u, v) * (lod - lo)


def normalize(v):
    return v / np.linalg.norm(v, axis=-1, keepdims=True)


def octahedron(size):
    p = (np.arange(size, dtype=np.float32) + 0.5) / size * 2 - 1
    x, z = np.meshgrid(p, p)
    y = 1 - np.abs(x) - np.abs(z)
    fx = np.where(y < 0, (1 - np.abs(z)) * np.where(x >= 0, 1, -1), x)
    fz = np.where(y < 0, (1 - np.abs(x)) * np.where(z >= 0, 1, -1), z)
    n = normalize(np.stack([fx, y, fz], -1))
    up = np.where(np.abs(n[..., 1:2]) < 0.99, np.array([0, 1, 0]), np.array([1, 0, 0]))
    t = normalize(np.cross(up, n))
    return n, t, np.cross(n, t)


def seam(image):
    for _ in range(2):
        image[0] = (image[0] + image[0, ::-1]) * 0.5
        image[-1] = (image[-1] + image[-1, ::-1]) * 0.5
        image[:, 0] = (image[:, 0] + image[::-1, 0]) * 0.5
        image[:, -1] = (image[:, -1] + image[::-1, -1]) * 0.5
    return image


def prefilter(pyramid, size, roughness):
    n, t, b = octahedron(size)
    if roughness < 0.02:
        return np.minimum(sample(pyramid, n, 1.5), SPECULAR_MAX)
    a2 = roughness ** 4
    total, weight = 0.0, 0.0
    for i in range(SPECULAR_SAMPLES):
        x = (i + 0.5) / SPECULAR_SAMPLES
        c = np.sqrt((1 - x) / (1 + (a2 - 1) * x))
        s = np.sqrt(1 - c * c)
        light = 2 * c * (t * s * np.cos(i * GOLDEN) + b * s * np.sin(i * GOLDEN) + n * c) - n
        k = float(2 * c * c - 1)
        if k <= 0:
            continue
        total = total + np.minimum(sample(pyramid, light, 1 + roughness * 5), SPECULAR_MAX) * k
        weight += k
    return total / weight


def blur(pyramid, size):
    n, t, b = octahedron(size)
    total, weight = 0.0, 0.0
    for i in range(BACKGROUND_SAMPLES):
        q = np.sqrt((i + 0.5) / BACKGROUND_SAMPLES)
        r = q * BACKGROUND_BLUR
        k = 0.8 + 0.5 * q
        d = normalize(n + r * (t * np.cos(i * GOLDEN) + b * np.sin(i * GOLDEN)))
        total = total + np.minimum(sample(pyramid, d, 1.5), BACKGROUND_MAX) * k
        weight += k
    return total / weight


def harmonics(small):
    h, w = small.shape[:2]
    t = (np.arange(h) + 0.5) / h * np.pi
    p = ((np.arange(w) + 0.5) / w - 0.5) * 2 * np.pi
    p, t = np.meshgrid(p, t)
    x, y, z = np.sin(t) * np.cos(p), np.cos(t), np.sin(t) * np.sin(p)
    k = np.array([.282095, .488603, .488603, .488603, 1.092548, 1.092548, .315392, 1.092548, .546274])
    basis = np.stack([np.ones_like(x), y, z, x, x * y, y * z, 3 * z * z - 1, x * z, x * x - y * y], -1) * k
    solid = np.sin(t) * (np.pi / h) * (2 * np.pi / w)
    band = np.array([1.0] + [2 / 3] * 3 + [0.25] * 5)
    return np.einsum("hwc,hwb,hw->bc", small, basis, solid) * (k * band)[:, None]


def pack(image):
    c = np.clip(image, 0, 65408.0).astype(np.float64)
    m = np.maximum(c.max(-1), 1e-12)
    e = np.maximum(-16, np.floor(np.log2(m))) + 16
    e = np.where(np.floor(m / np.exp2(e - 24) + 0.5) >= 512, e + 1, e)
    q = np.clip(np.floor(c / np.exp2(e - 24)[..., None] + 0.5), 0, 511).astype(np.uint32)
    return (q[..., 0] | q[..., 1] << 9 | q[..., 2] << 18 | e.astype(np.uint32) << 27).astype("<u4").tobytes()


def main():
    image = load_hdr(sys.argv[1])
    pyramid = [image]
    while min(pyramid[-1].shape[:2]) > 8:
        pyramid.append(halve(pyramid[-1]))
    small = np.minimum(image, 50.0)
    while small.shape[0] > 64:
        small = halve(small)
    weight = np.sin((np.arange(64) + 0.5) / 64 * np.pi)[:, None]
    scale = INTENSITY * AVERAGE / float((small[..., 1] * weight).sum() / (weight.sum() * small.shape[1]))
    sh = np.zeros((9, 4), "<f4")
    sh[:, :3] = harmonics(small) * scale
    with open(sys.argv[2], "wb") as out:
        out.write(struct.pack("<4I", BACKGROUND_SIZE, SPECULAR_SIZE, SPECULAR_MIPS, 0))
        out.write(sh.tobytes())
        out.write(pack(seam(blur(pyramid, BACKGROUND_SIZE)) * scale * BACKGROUND_SCALE))
        for m in range(SPECULAR_MIPS):
            out.write(pack(seam(prefilter(pyramid, SPECULAR_SIZE >> m, (m / (SPECULAR_MIPS - 1)) ** 2)) * scale))
    print("scale", scale, "ambient up", sh[0, :3] + sh[1, :3])


main()
