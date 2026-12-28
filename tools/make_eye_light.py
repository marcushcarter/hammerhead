import argparse

import numpy as np
from scipy.ndimage import gaussian_filter1d, map_coordinates

ETA = 1.0 / 1.336
F0 = 0.0207
CORNEA = 1.4
EYEBALL = 2.17
IRIS_PLANE = -0.13
RADII, SIDES, ANGLES = 12, 12, 12
COS_MIN = -0.4
FINE_R, FINE_SIDE, FINE_ANGLE = 48, 48, 60
RAYS = 1300
LIGHT_BLUR = np.radians(3.0)
IRIS_BLUR = 0.06
LEAK = 0.16
PEAK = 3.0


def irradiance(angle):
    light = np.array([np.sin(angle), 0.0, np.cos(angle)])
    side = np.array([np.cos(angle), 0.0, -np.sin(angle)])
    grid = (np.arange(RAYS) + 0.5) / RAYS * 4.0 - 2.0
    a, b = np.meshgrid(grid, grid[RAYS // 2:])
    start = a[..., None] * side + b[..., None] * np.array([0.0, 1.0, 0.0])
    start = start.reshape(-1, 3)
    down = -np.sqrt(CORNEA ** 2 - 1.0)

    def hit(center, radius):
        o = start - np.array([0.0, 0.0, center])
        along = o @ light
        gap = radius ** 2 - ((o ** 2).sum(1) - along ** 2)
        return np.where(gap > 0, -along + np.sqrt(np.maximum(gap, 0)), -np.inf)

    top = hit(down, CORNEA)
    point = start + np.where(np.isfinite(top), top, 0)[:, None] * light
    ball = hit(-np.sqrt(EYEBALL ** 2 - 1.0), EYEBALL)
    good = np.isfinite(top) & (point[:, 2] > 0) & (top >= ball - 1e-6)
    p = point[good]
    n = (p - np.array([0.0, 0.0, down])) / CORNEA
    c = n @ light
    k = 1.0 - ETA ** 2 * (1.0 - c ** 2)
    ray = -ETA * light + (ETA * c - np.sqrt(k))[:, None] * n
    through = 1.0 - (F0 + (1.0 - F0) * (1.0 - np.clip(c, 0, 1)) ** 5)
    land = p + ray * ((p[:, 2] - IRIS_PLANE) / -ray[:, 2])[:, None]
    r = np.hypot(land[:, 0], land[:, 1])
    inside = r < 1.0
    turn = np.arctan2(land[inside, 1], land[inside, 0]) / np.pi
    out, _, _ = np.histogram2d(r[inside], turn, bins=(FINE_R, FINE_SIDE), range=((0, 1), (0, 1)), weights=through[inside])
    edge = np.linspace(0, 1, FINE_R + 1)
    area = (edge[1:] ** 2 - edge[:-1] ** 2) * np.pi / 2 / FINE_SIDE
    return out * (4.0 / RAYS) ** 2 / area[:, None]


def blur(table):
    full = np.concatenate([table, table[:, :, ::-1]], 2)
    r = (np.arange(FINE_R) + 0.5) / FINE_R
    grid = (np.arange(129) - 64) / 64 * 1.15
    x, y = np.meshgrid(grid, grid)
    radius, turn = np.hypot(x, y), np.arctan2(y, x) / np.pi % 2.0
    out = np.zeros_like(table)
    sigma = IRIS_BLUR / (grid[1] - grid[0])
    side = (np.arange(FINE_SIDE) + 0.5) / FINE_SIDE * np.pi
    qx, qy = np.outer(r, np.cos(side)), np.outer(r, np.sin(side))
    for i in range(len(table)):
        flat = map_coordinates(full[i], [np.minimum(radius, 1) * FINE_R - 0.5, turn * FINE_SIDE - 0.5], order=1, mode="nearest")
        for axis in (0, 1):
            flat = gaussian_filter1d(flat, sigma, axis=axis)
        out[i] = map_coordinates(flat, [(qy / 1.15 + 1) * 64, (qx / 1.15 + 1) * 64], order=1)
    return out


def build(path):
    angles = np.linspace(0, np.radians(125), FINE_ANGLE)
    fine = np.stack([irradiance(a) for a in angles])
    fine = gaussian_filter1d(fine, LIGHT_BLUR / (angles[1] - angles[0]), axis=0, mode="nearest")
    fine = blur(fine) + LEAK * np.clip((np.cos(angles) + 0.4) / 1.4, 0, 1)[:, None, None]

    weight = np.sin(angles) * np.gradient(angles)
    side = (np.arange(FINE_SIDE) + 0.5) / FINE_SIDE * np.pi
    sky = np.einsum("a,ars->r", weight, fine) * 2 * np.pi / FINE_SIDE / np.pi
    lean = np.einsum("a,ars,s->r", weight * np.sin(angles), fine, np.cos(side)) * 2 * np.pi / FINE_SIDE / np.pi
    up = np.einsum("a,ars->r", weight * np.cos(angles), fine) * 2 * np.pi / FINE_SIDE / np.pi
    r = (np.arange(FINE_R) + 0.5) / FINE_R
    sky_fit = np.polyfit(r ** 2, sky, 2)[::-1]
    lean_fit = np.polyfit(r[4:], lean[4:] / up[4:], 1, w=r[4:])[::-1]

    cosine = np.linspace(COS_MIN, 1, ANGLES)
    toward = np.linspace(-1, 1, SIDES)
    rr = np.linspace(0, 1, RADII)
    a, s, q = np.meshgrid(np.arccos(cosine) / (angles[1] - angles[0]), np.arccos(toward) / np.pi * FINE_SIDE - 0.5, rr * FINE_R - 0.5, indexing="ij")
    table = map_coordinates(fine, [a, q, s], order=1, mode="nearest")
    table[:, :, 0] = table[:, :, 0].mean(1, keepdims=True)
    packed = (np.clip(np.sqrt(table / PEAK), 0, 1) * 255 + 0.5).astype(np.uint8)
    words = packed.reshape(-1, 4).astype(np.uint32) @ np.array([1, 1 << 8, 1 << 16, 1 << 24], np.uint32)
    print("peak %.2f, facing center %.2f edge %.2f, sky center %.2f edge %.2f, lean" % (table.max(), table[-1, 0, 0], table[-1, 0, -2], sky[0], sky[-3]), lean_fit.round(3))
    text = ["#ifndef EYE_LIGHT_GLSL", "#define EYE_LIGHT_GLSL", ""]
    text += ["const int EYE_LIGHT_RADII = %d;" % RADII, "const int EYE_LIGHT_SIDES = %d;" % SIDES, "const int EYE_LIGHT_ANGLES = %d;" % ANGLES]
    text += ["const float EYE_LIGHT_COS_MIN = %.2f;" % COS_MIN, "const float EYE_LIGHT_PEAK = %.1f;" % PEAK]
    text += ["const vec3 EYE_LIGHT_SKY = vec3(%.4f, %.4f, %.4f);" % tuple(sky_fit), "const vec2 EYE_LIGHT_LEAN = vec2(%.4f, %.4f);" % tuple(lean_fit)]
    text += ["const uint EYE_LIGHT[%d] = uint[](" % len(words)]
    rows = [", ".join("0x%08Xu" % w for w in words[i:i + 12]) for i in range(0, len(words), 12)]
    text += [",\n".join("    " + row for row in rows), ");", "", "#endif", ""]
    open(path, "w", newline="\n").write("\n".join(text))
    return fine, table, sky


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("out", help="output .glsl")
    build(parser.parse_args().out)
