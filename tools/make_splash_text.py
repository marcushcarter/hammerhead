import argparse
import struct

import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy.ndimage import distance_transform_edt

EM = 160
OVERSAMPLE = 4
TRACKING = 0.42
CAP_HEIGHT = 0.064


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("output")
    parser.add_argument("--text", default="HAMMERHEAD")
    parser.add_argument("--font", default="C:/Windows/Fonts/bahnschrift.ttf")
    parser.add_argument("--style", default="Condensed")
    args = parser.parse_args()

    font = ImageFont.truetype(args.font, EM * OVERSAMPLE)
    font.set_variation_by_name(args.style)
    left, top, right, bottom = font.getbbox("H")
    cap = (bottom - top) / OVERSAMPLE
    gap = cap * TRACKING * OVERSAMPLE
    advances = [font.getlength(c) + gap for c in args.text]
    ink = sum(advances) - gap
    pad = cap / 4
    width = int(np.ceil(ink / OVERSAMPLE + 2 * pad))
    height = int(np.ceil(cap + 2 * pad))

    image = Image.new("L", (width * OVERSAMPLE, height * OVERSAMPLE))
    draw = ImageDraw.Draw(image)
    x = (width * OVERSAMPLE - ink) / 2
    y = (height - cap) / 2 * OVERSAMPLE - top
    for c, advance in zip(args.text, advances):
        draw.text((x, y), c, fill=255, font=font)
        x += advance

    inside = np.asarray(image) > 127
    distance = np.where(inside, 0.5 - distance_transform_edt(inside), distance_transform_edt(~inside) - 0.5) / OVERSAMPLE
    distance = distance.reshape(height, OVERSAMPLE, width, OVERSAMPLE).mean((1, 3))[::-1] * CAP_HEIGHT / cap

    with open(args.output, "wb") as f:
        f.write(struct.pack("<IIff", width, height, cap, ink / OVERSAMPLE))
        f.write(distance.astype("<f2").tobytes())
    print(width, height, cap, ink / OVERSAMPLE)


main()
