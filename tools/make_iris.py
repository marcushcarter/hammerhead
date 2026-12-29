import argparse

import numpy as np
from PIL import Image, ImageDraw
from scipy.ndimage import gaussian_filter, map_coordinates

SIZE = 2048
SHARP = SIZE / 1024
IRIS_RADIUS = 0.23
PUPIL = 0.28
SCLERA = np.array([0.89, 0.87, 0.855])
VEIN = np.array([0.72, 0.27, 0.24])
DEEP = np.array([0.66, 0.60, 0.68])
YELLOW = np.array([0.90, 0.84, 0.74])
PINK = np.array([0.90, 0.76, 0.73])
CORNER = np.array([0.90, 0.78, 0.73])
VESSELS = 64
STYLES = {
    "natural": dict(seed=7, layers=((90, 5, 0.40), (190, 8, 0.36), (380, 14, 0.24)), bend=0.035, contrast=0.30, collarette=0.46, ragged=0.035, ridge=0.13, inner=0.10, pits=0.30, pit_from=1.0, pit_count=30),
    "fine": dict(seed=11, layers=((170, 4, 0.28), (320, 7, 0.40), (560, 12, 0.32)), bend=0.018, contrast=0.24, collarette=0.42, ragged=0.022, ridge=0.07, inner=0.05, pits=0.12, pit_from=1.3, pit_count=40),
    "coarse": dict(seed=29, layers=((64, 3, 0.46), (130, 6, 0.34), (300, 12, 0.20)), bend=0.050, contrast=0.30, collarette=0.48, ragged=0.045, ridge=0.14, inner=0.14, pits=0.20, pit_from=0.8, pit_count=34),
    "ringed": dict(seed=43, layers=((80, 3, 0.44), (170, 5, 0.36), (340, 9, 0.20)), bend=0.045, contrast=0.30, collarette=0.56, ragged=0.080, ridge=0.26, inner=0.02, pits=0.25, pit_from=1.0, pit_count=26),
}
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


def vessels(radius, seed, count, thick, blur):
    rng = np.random.default_rng(seed)
    size = SIZE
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

    for i in range(count):
        side = rng.choice([0, np.pi]) + rng.normal(0, 0.55) if rng.random() < 0.75 else rng.uniform(0, 2 * np.pi)
        start = 0.5 + np.array([np.cos(side), np.sin(side)]) * rng.uniform(0.40, 0.60)
        grow(start, side + np.pi + rng.normal(0, 0.45), rng.uniform(0.9, 2.4), rng.uniform(0.25, 0.75), int(rng.uniform(35, 95)), 0)
    for strength, a, b, width in sorted(strokes, key=lambda s: s[0]):
        draw.line([tuple(a * size), tuple(b * size)], fill=int(strength * 255), width=max(1, round(width * thick * SHARP)))
    drawn = np.asarray(image, np.float64) / 255
    glow = gaussian_filter(drawn, 5 * SHARP) * 0.55
    return np.clip(gaussian_filter(drawn, blur * SHARP) + glow, 0, 0.8) * np.clip((radius - 1.08) / 0.30, 0, 1)


def iris_band(rng, style, radius, angle, t):
    s = STYLES[style]
    bend = polar(ring_noise(rng, 24, 3), angle, t) * s["bend"]
    fibers = sum(weight * polar(ring_noise(rng, around, along), angle + bend * t, t) for around, along, weight in s["layers"])
    fibers = np.tanh(fibers * 1.5)
    ragged = s["collarette"] + s["ragged"] * polar(ring_noise(rng, 34, 1), angle, t * 0)
    inner = 1 / (1 + np.exp((radius - ragged) / 0.018))
    ridge = np.exp(-(((radius - ragged) / 0.045) ** 2))
    pits = np.clip(polar(ring_noise(rng, s["pit_count"], 4), angle, t) - s["pit_from"], 0, 1) * np.clip((radius - ragged) / 0.08, 0, 1)
    return 0.66 + s["contrast"] * fibers * (1 - 0.35 * inner) + s["ridge"] * ridge - s["inner"] * inner - s["pits"] * pits


def build(out, style):
    rng = np.random.default_rng(STYLES["natural"]["seed"])
    axis = (np.arange(SIZE) + 0.5) / SIZE - 0.5
    dx, dy = np.meshgrid(axis, axis)
    radius = np.hypot(dx, dy) / IRIS_RADIUS
    angle = np.arctan2(dy, dx)
    t = np.clip((radius - PUPIL) / (1 - PUPIL), 0, 1)

    iris = iris_band(rng, "natural", radius, angle, t)
    if style != "natural":
        iris = iris_band(np.random.default_rng(STYLES[style]["seed"]), style, radius, angle, t)
    iris *= 1 - 0.35 * np.clip((radius - 0.86) / 0.14, 0, 1) ** 2
    iris = np.where(radius < PUPIL, 0.2, iris * (0.55 + 0.45 * np.clip((radius - PUPIL) / 0.05, 0, 1)))
    band = (radius > PUPIL) & (radius < 1)
    iris = np.clip(iris * MEAN / iris[band].mean(), 0.12, 1.0)

    veins = vessels(radius, 23, VESSELS, 1.0, 0.6)
    deep = vessels(radius, 41, 30, 2.6, 3.5)
    patch = gaussian_filter(rng.standard_normal((SIZE // 16, SIZE // 16)), 5, mode="wrap")
    patch = np.asarray(Image.fromarray((patch / patch.std()).astype(np.float32)).resize((SIZE, SIZE), Image.BICUBIC))
    mottle = gaussian_filter(rng.standard_normal((SIZE, SIZE)), 3 * SHARP, mode="wrap")
    mottle /= mottle.std()
    warm = np.clip((np.abs(dx) - 0.30) / 0.20, 0, 1)[..., None] * 0.35
    white = SCLERA * (1 - warm) + CORNER * warm
    yellow, pink = np.clip(patch * 0.22, 0, 0.5)[..., None], np.clip(-patch * 0.22, 0, 0.5)[..., None]
    white = white * (1 - yellow) + YELLOW * yellow
    white = white * (1 - pink) + PINK * pink
    white = white * (1 + 0.008 * mottle[..., None])
    white = white * (1 - 0.7 * deep[..., None]) + DEEP * 0.7 * deep[..., None]
    white = white * (1 - veins[..., None]) + VEIN * veins[..., None]

    grey = np.where(iris <= 0.0031308, iris * 12.92, 1.055 * iris ** (1 / 2.4) - 0.055)
    edge = np.clip((radius - 0.97) / 0.06, 0, 1)[..., None]
    image = grey[..., None] * (1 - edge) + white * edge
    Image.fromarray((np.clip(image, 0, 1) * 255 + 0.5).astype(np.uint8)).resize((1024, 1024), Image.LANCZOS).save(out, optimize=True)
    print("iris linear mean %.3f, min %.3f, max %.3f" % (iris[band].mean(), iris[band].min(), iris[band].max()))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("out", help="output .png")
    parser.add_argument("--style", choices=STYLES, default="natural")
    args = parser.parse_args()
    build(args.out, args.style)
