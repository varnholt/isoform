"""Draws the MatCap images the viewport's MatCap display uses (resources/matcaps/*.png).

Usage: python tools/make_matcaps.py [--size 128]

A MatCap is a picture of a lit ball seen straight on: the viewport looks up each surface point's colour by
where its normal (in view space) points on that ball. Every image here is computed from a few lights, so no
third-party pictures are needed. Pixels outside the ball repeat its rim, so filtering at the edge stays clean.
Only the standard library is used.
"""

import argparse
import math
import struct
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "resources" / "matcaps"


def normalize(v):
    length = math.sqrt(sum(c * c for c in v))
    return tuple(c / length for c in v)


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def mix(a, b, t):
    return tuple(x + (y - x) * t for x, y in zip(a, b))


def scale(v, s):
    return tuple(c * s for c in v)


def add(*vs):
    return tuple(sum(c) for c in zip(*vs))


def smoothstep(e0, e1, x):
    t = min(max((x - e0) / (e1 - e0), 0.0), 1.0)
    return t * t * (3.0 - 2.0 * t)


KEY = normalize((-0.45, 0.55, 0.7))  # upper left, towards the viewer, as in a sculpting app
FILL = normalize((0.7, -0.3, 0.4))
VIEW = (0.0, 0.0, 1.0)


def specular(n, light, power):
    h = normalize(add(light, VIEW))
    return max(dot(n, h), 0.0) ** power


def clay(base, spec_strength, spec_power, wrap=0.15, rim=0.25, warm_wrap=(0.0, 0.0, 0.0)):
    def shade(n):
        key = max((dot(n, KEY) + wrap) / (1.0 + wrap), 0.0)
        fill = max(dot(n, FILL), 0.0) * 0.25
        ambient = 0.05 + 0.05 * n[1]
        light = key + fill + ambient
        color = scale(base, light)
        # a little warm light wraps around the terminator, as through skin or clay
        terminator = math.exp(-((dot(n, KEY) - 0.05) ** 2) * 18.0)
        color = add(color, scale(warm_wrap, terminator))
        color = add(color, scale((1.0, 1.0, 1.0), spec_strength * specular(n, KEY, spec_power)))
        # the rim catches a soft light from behind
        edge = (1.0 - n[2]) ** 3
        return add(color, scale((0.9, 0.92, 1.0), rim * edge * 0.35))

    return shade


def chrome(n):
    r = (2.0 * n[2] * n[0], 2.0 * n[2] * n[1], 2.0 * n[2] * n[2] - 1.0)
    up = r[1]
    sky = mix((0.55, 0.62, 0.75), (1.4, 1.45, 1.5), smoothstep(0.0, 0.9, up))
    ground = mix((0.05, 0.045, 0.04), (0.28, 0.25, 0.22), smoothstep(-0.9, -0.05, up))
    color = sky if up > 0.0 else ground
    horizon = math.exp(-(up * up) * 140.0)
    color = mix(color, (0.02, 0.02, 0.025), horizon * 0.85)
    # two window highlights
    for centre, size, strength in (((-0.45, 0.5, 0.75), 0.25, 3.0), ((0.6, 0.25, 0.75), 0.15, 1.2)):
        c = normalize(centre)
        glow = smoothstep(math.cos(size), math.cos(size * 0.6), dot(normalize(r), c))
        color = add(color, scale((1.0, 1.0, 1.0), glow * strength))
    return color


def toon(n):
    key = dot(n, KEY)
    base = (0.85, 0.55, 0.3)
    if key > 0.55:
        color = base
    elif key > 0.05:
        color = scale(base, 0.62)
    else:
        color = scale(base, 0.32)
    if specular(n, KEY, 40.0) > 0.6:
        color = (1.0, 0.95, 0.85)
    if n[2] < 0.28:
        color = (0.06, 0.04, 0.03)
    return color


MATCAPS = {
    "clay_red": clay((0.62, 0.2, 0.13), 0.18, 18.0, warm_wrap=(0.08, 0.02, 0.0)),
    "white_clay": clay((0.78, 0.76, 0.72), 0.12, 14.0),
    "grey_skin": clay((0.42, 0.42, 0.44), 0.22, 26.0, wrap=0.45, warm_wrap=(0.06, 0.03, 0.02)),
    "dark_wax": clay((0.035, 0.03, 0.03), 0.9, 70.0, wrap=0.1, rim=0.6),
    "chrome": chrome,
    "toon": toon,
}


def to_srgb(linear):
    linear = min(max(linear, 0.0), 1.0)
    value = linear * 12.92 if linear <= 0.0031308 else 1.055 * linear ** (1.0 / 2.4) - 0.055
    return int(round(value * 255.0))


def write_png(path, size, pixels):
    rows = b"".join(b"\x00" + bytes(pixels[y * size * 3:(y + 1) * size * 3]) for y in range(size))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)

    header = struct.pack(">IIBBBBB", size, size, 8, 2, 0, 0, 0)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def render(shade, size):
    supersample = 3
    pixels = []
    for row in range(size):
        for column in range(size):
            total = (0.0, 0.0, 0.0)
            for sy in range(supersample):
                for sx in range(supersample):
                    x = (column + (sx + 0.5) / supersample) / size * 2.0 - 1.0
                    y = 1.0 - (row + (sy + 0.5) / supersample) / size * 2.0
                    r = math.hypot(x, y)
                    if r > 0.999:
                        x, y = x / r * 0.999, y / r * 0.999
                    n = (x, y, math.sqrt(max(1.0 - x * x - y * y, 0.0)))
                    total = add(total, shade(n))
            pixels.extend(to_srgb(c / (supersample * supersample)) for c in total)
    return pixels


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--size", type=int, default=128)
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    for name, shade in MATCAPS.items():
        write_png(OUT / f"{name}.png", args.size, render(shade, args.size))
        print(f"wrote {OUT / name}.png")


if __name__ == "__main__":
    main()
