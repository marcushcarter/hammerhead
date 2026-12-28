import argparse

import numpy as np
from PIL import Image, ImageDraw
from scipy.ndimage import gaussian_filter, map_coordinates

SIZE = 1024
IRIS_RADIUS = 0.23
PUPIL = 0.28
COLLARETTE = 0.46
SCLERA = np.array([0.90, 0.865, 0.85])
VEIN = np.array([0.74, 0.30, 0.27])
CORNER = np.array([0.90, 0.78, 0.73])
VESSELS = 64
VESSEL_SHARPNESS = 2
FIBER_LAYERS = ((90, 5, 0.40), (190, 8, 0.36), (380, 14, 0.24))
MEAN = 0.62


def ring_noise(rng, around, along, width=2048, height=512):
    grid = rng.standard_normal((along + 3, around))
    y, x = np.meshgrid(np.linspace(0, along, height), np.arange(width) * around / width, indexing="ij")
    x0 = np.floor(x).astype(int)
    fx = x - x0
    fx = fx * fx * (3 - 2 * fx)
    a = map_coordinates(grid, [y, x0 % around], order=1, mode="nearest")
    b = map_coordinates(grid, [y, (x0 + 1) % around], order=1, mode="nearest")
    return a * (1 - fx) + b * fx


def polar(image, angle, radius):
    h, w = image.shape
    x = (angle / (2 * np.pi) % 1.0) * w
    wide = np.concatenate([image, image[:, :1]], 1)
    return map_coordinates(wide, [np.clip(radius, 0, 1) * (h - 1), x], order=1)


def vessels(radius):
    rng = np.random.default_rng(23)
    size = SIZE * VESSEL_SHARPNESS
    image = Image.new("L", (size, size))
    draw = ImageDraw.Draw(image)
    strokes = []

    def grow(at, heading, width, strength, steps, depth):
        turn = 0.0
        for i in range(steps):
            turn = turn * 0.6 + rng.normal(0, 0.085)
            inward = np.arctan2(0.5 - at[1], 0.5 - at[0])
            heading += turn + 0.07 * np.sin(inward - heading)
            to = at + np.array([np.cos(heading), np.sin(heading)]) * 0.0045
            fade = 1 - i / steps
            strokes.append((strength * (0.35 + 0.65 * fade), at, to, width * (0.35 + 0.65 * fade)))
            at = to
            if np.hypot(*(at - 0.5)) < IRIS_RADIUS * 1.12:
                return
            if depth < 3 and rng.random() < 0.055:
                grow(at, heading + rng.choice([-1, 1]) * rng.uniform(0.35, 0.8), width * 0.62, strength * 0.75, int((steps - i) * rng.uniform(0.4, 0.8)), depth + 1)

    for i in range(VESSELS):
        side = rng.choice([0, np.pi]) + rng.normal(0, 0.55) if rng.random() < 0.75 else rng.uniform(0, 2 * np.pi)
        start = 0.5 + np.array([np.cos(side), np.sin(side)]) * rng.uniform(0.40, 0.60)
        grow(start, side + np.pi + rng.normal(0, 0.45), rng.uniform(0.9, 2.4), rng.uniform(0.25, 0.75), int(rng.uniform(35, 95)), 0)
    for strength, a, b, width in sorted(strokes, key=lambda s: s[0]):
        draw.line([tuple(a * size), tuple(b * size)], fill=int(strength * 255), width=max(1, round(width * VESSEL_SHARPNESS)))
    sharp = np.asarray(image.resize((SIZE, SIZE), Image.LANCZOS), np.float64) / 255
    glow = gaussian_filter(sharp, 5) * 0.55
    return np.clip(gaussian_filter(sharp, 0.6) + glow, 0, 0.8) * np.clip((radius - 1.08) / 0.30, 0, 1)


def build(out):
    rng = np.random.default_rng(7)
    axis = (np.arange(SIZE) + 0.5) / SIZE - 0.5
    dx, dy = np.meshgrid(axis, axis)
    radius = np.hypot(dx, dy) / IRIS_RADIUS
    angle = np.arctan2(dy, dx)
    t = np.clip((radius - PUPIL) / (1 - PUPIL), 0, 1)

    bend = polar(ring_noise(rng, 24, 3), angle, t) * 0.035
    fibers = sum(weight * polar(ring_noise(rng, around, along), angle + bend * t, t) for around, along, weight in FIBER_LAYERS)
    fibers = np.tanh(fibers * 1.5)
    ragged = COLLARETTE + 0.035 * polar(ring_noise(rng, 34, 1), angle, t * 0)
    inner = 1 / (1 + np.exp((radius - ragged) / 0.018))
    ridge = np.exp(-(((radius - ragged) / 0.045) ** 2))
    pits = np.clip(polar(ring_noise(rng, 30, 4), angle, t) - 1.0, 0, 1) * np.clip((radius - ragged) / 0.08, 0, 1)

    iris = 0.66 + 0.30 * fibers * (1 - 0.35 * inner) + 0.13 * ridge - 0.10 * inner - 0.30 * pits
    iris *= 1 - 0.35 * np.clip((radius - 0.86) / 0.14, 0, 1) ** 2
    iris = np.where(radius < PUPIL, 0.2, iris * (0.55 + 0.45 * np.clip((radius - PUPIL) / 0.05, 0, 1)))
    band = (radius > PUPIL) & (radius < 1)
    iris = np.clip(iris * MEAN / iris[band].mean(), 0.12, 1.0)

    veins = vessels(radius)
    warm = np.clip((np.abs(dx) - 0.30) / 0.20, 0, 1)[..., None] * 0.35
    white = SCLERA * (1 - warm) + CORNER * warm
    white = white * (1 - veins[..., None]) + VEIN * veins[..., None]

    grey = np.where(iris <= 0.0031308, iris * 12.92, 1.055 * iris ** (1 / 2.4) - 0.055)
    edge = np.clip((radius - 0.97) / 0.06, 0, 1)[..., None]
    image = grey[..., None] * (1 - edge) + white * edge
    Image.fromarray((np.clip(image, 0, 1) * 255 + 0.5).astype(np.uint8)).save(out, optimize=True)
    print("iris linear mean %.3f, min %.3f, max %.3f" % (iris[band].mean(), iris[band].min(), iris[band].max()))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("out", help="output .png")
    build(parser.parse_args().out)
