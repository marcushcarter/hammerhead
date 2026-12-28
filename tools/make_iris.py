import argparse

import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter, map_coordinates

SIZE = 1024
IRIS_RADIUS = 0.23
PUPIL = 0.28
COLLARETTE = 0.46
SCLERA = np.array([0.90, 0.865, 0.85])
VEIN = np.array([0.80, 0.52, 0.48])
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

    lines = 1 - np.abs(polar(ring_noise(rng, 26, 5, height=1024), angle + 0.06 * np.sin(radius * 9), np.clip((radius - 1) / 2.2, 0, 1)))
    veins = np.clip(gaussian_filter(np.clip(lines - 0.93, 0, 1) / 0.07, 0.8), 0, 1) * np.clip((radius - 1.25) / 0.9, 0, 1) * 0.45
    white = SCLERA * (1 - veins[..., None]) + VEIN * veins[..., None]

    grey = np.where(iris <= 0.0031308, iris * 12.92, 1.055 * iris ** (1 / 2.4) - 0.055)
    edge = np.clip((radius - 0.97) / 0.06, 0, 1)[..., None]
    image = grey[..., None] * (1 - edge) + white * edge
    Image.fromarray((np.clip(image, 0, 1) * 255 + 0.5).astype(np.uint8)).save(out, optimize=True)
    print("iris linear mean %.3f, min %.3f, max %.3f" % (iris[band].mean(), iris[band].min(), iris[band].max()))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("out", help="output .png")
    build(parser.parse_args().out)
