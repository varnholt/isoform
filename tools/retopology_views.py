"""Render matching wireframe views of a retopology OBJ, for before/after comparisons.

Quads are teal, triangles amber, polygon edges dark; stored quad diagonals stay hidden, as in the
editor's overlay. The views use fixed cameras in model coordinates, so two exports of the same
model are always shown from exactly the same place.

    python tools/retopology_views.py deck.obj --out views/before --object 1_Steam_Deck

The fixed views frame the Steam Deck example. For any other model pass --fit: the views then look at the
model's bounding box from the top, front, side and at an angle, plus a close-up of the top centre.

    python tools/retopology_views.py gameboy.obj --out views/after --fit
"""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image

# name: (yaw degrees around Z, pitch degrees, window centre x y z in mm, window width in mm)
VIEWS = {
    "top": (0, 90, (0, 0, 0), 320),
    "top_right_controls": (0, 90, (112, 4, 0), 92),
    "top_left_controls": (0, 90, (-112, 4, 0), 92),
    "front": (0, 8, (0, -58, -10), 200),
    "right_grip": (62, 12, (128, -20, -20), 80),
    "left_grip": (-62, 12, (-128, -20, -20), 80),
}


# name: (yaw degrees around Z, pitch degrees, centre as a share of the box from its middle, window as a share of
# the box's largest side)
FIT_VIEWS = {
    "fit_top": (0, 90, (0, 0, 0), 1.4),
    "fit_front": (0, 8, (0, 0, 0), 1.4),
    "fit_side": (90, 8, (0, 0, 0), 1.4),
    "fit_angle": (35, 35, (0, 0, 0), 1.5),
    "fit_close": (20, 60, (0, 0, 0.25), 0.4),
}


def fit_views(positions):
    low, high = positions.min(axis=0), positions.max(axis=0)
    middle, size = (low + high) / 2, high - low
    largest = size.max()
    return {
        name: (yaw, pitch, tuple(middle + np.array(offset) * size), share * largest)
        for name, (yaw, pitch, offset, share) in FIT_VIEWS.items()
    }


def read_obj(path, objects):
    positions, polygons, current = [], [], None
    with open(path, encoding="utf-8") as file:
        for line in file:
            if line.startswith("v "):
                positions.append([float(x) for x in line.split()[1:4]])
            elif line.startswith("o "):
                current = line.split(maxsplit=1)[1].strip()
            elif line.startswith("f ") and (not objects or current in objects):
                polygons.append([int(ref.split("/")[0]) - 1 for ref in line.split()[1:]])
    return np.array(positions), polygons


def camera(yaw, pitch):
    yaw, pitch = np.radians(yaw), np.radians(pitch)
    right = np.array([np.cos(yaw), np.sin(yaw), 0.0])
    toward = np.array([right[1] * np.cos(pitch), -right[0] * np.cos(pitch), np.sin(pitch)])
    up = np.cross(toward, right)
    return right, up, toward


def render(positions, polygons, view, width, views=VIEWS, marks=()):
    """marks: (vertex index, colour) dots drawn on top where the vertex is visible, such as poles"""
    yaw, pitch, centre, extent = views[view]
    right, up, toward = camera(yaw, pitch)
    height = width * 3 // 4
    scale = width / extent
    d = positions - np.array(centre)
    screen = np.stack([width / 2 + d @ right * scale, height / 2 - d @ up * scale, d @ toward], axis=1)
    colour = np.full((height, width, 3), (25, 32, 41), np.uint8)
    depth = np.full((height, width), -np.inf)
    light = np.array([-0.4, 0.5, 0.76]) / np.linalg.norm([-0.4, 0.5, 0.76])
    for polygon in polygons:
        quad = len(polygon) == 4
        corners = screen[polygon]
        lo = np.maximum(np.floor(corners[:, :2].min(axis=0)).astype(int), 0)
        hi = np.minimum(np.ceil(corners[:, :2].max(axis=0)).astype(int), [width - 1, height - 1])
        if (hi < lo).any():
            continue
        world = positions[polygon]
        normal = np.cross(world[1] - world[0], world[2] - world[0])
        shade = 0.38 + 0.62 * abs(normal @ light) / max(np.linalg.norm(normal), 1e-12)
        fill = np.array((83, 183, 192) if quad else (234, 162, 86)) * shade
        xs, ys = np.meshgrid(np.arange(lo[0], hi[0] + 1) + 0.5, np.arange(lo[1], hi[1] + 1) + 0.5)
        # Fan from corner 0. The edge test uses only the polygon's own sides.
        for k in range(1, len(polygon) - 1):
            a, b, c = corners[0], corners[k], corners[k + 1]
            area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
            if abs(area) < 1e-6:
                continue
            u = ((b[0] - xs) * (c[1] - ys) - (b[1] - ys) * (c[0] - xs)) / area
            v = ((c[0] - xs) * (a[1] - ys) - (c[1] - ys) * (a[0] - xs)) / area
            w = 1 - u - v
            inside = (u >= 0) & (v >= 0) & (w >= 0)
            if not inside.any():
                continue
            z = u * a[2] + v * b[2] + w * c[2]
            window = depth[lo[1] : hi[1] + 1, lo[0] : hi[0] + 1]
            visible = inside & (z > window)
            if not visible.any():
                continue
            window[visible] = z[visible]
            # Distance in pixels to each side: u faces side bc, v side ca, w side ab.
            sides = [np.hypot(*(c - b)[:2]), np.hypot(*(a - c)[:2]), np.hypot(*(b - a)[:2])]
            edge = u * abs(area) / sides[0] < 0.8
            if k == 1:
                edge |= w * abs(area) / sides[2] < 0.8
            if k == len(polygon) - 2:
                edge |= v * abs(area) / sides[1] < 0.8
            pixels = colour[lo[1] : hi[1] + 1, lo[0] : hi[0] + 1]
            pixels[visible] = fill.astype(np.uint8)
            pixels[visible & edge] = (12, 23, 31)
    draw_marks(colour, depth, screen, marks, tolerance=0.01 * extent)
    return Image.fromarray(colour)


def draw_marks(colour, depth, screen, marks, tolerance, radius=4):
    height, width = depth.shape
    ys, xs = np.mgrid[-radius : radius + 1, -radius : radius + 1]
    disc = xs**2 + ys**2 <= radius**2
    for vertex, rgb in marks:
        x, y, z = screen[vertex]
        column, row = int(x), int(y)
        if not ((radius <= column < width - radius) and (radius <= row < height - radius)):
            continue
        # hidden behind other faces: the nearest surface at that pixel is clearly in front of the vertex
        if depth[row, column] > z + tolerance:
            continue
        window = colour[row - radius : row + radius + 1, column - radius : column + radius + 1]
        window[disc] = rgb


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("obj", type=Path)
    parser.add_argument("--out", type=Path, required=True, help="folder for the PNG views")
    parser.add_argument("--object", action="append", default=[], help="OBJ object names to draw, default all")
    parser.add_argument("--fit", action="store_true", help="frame the views on the model instead of the Steam Deck")
    parser.add_argument("--views", help="comma-separated view names, default all")
    parser.add_argument("--width", type=int, default=1400)
    args = parser.parse_args()
    positions, polygons = read_obj(args.obj, args.object)
    args.out.mkdir(parents=True, exist_ok=True)
    views = fit_views(positions) if args.fit else VIEWS
    for view in args.views.split(",") if args.views else views:
        render(positions, polygons, view, args.width, views).save(args.out / f"{view}.png")


if __name__ == "__main__":
    main()
