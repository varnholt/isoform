"""Measure an Isoform OBJ export without changing its triangulation.

Use --object to isolate the sampled object in an assembly. Repeat --region
with NAME XMIN YMIN ZMIN XMAX YMAX ZMAX in model coordinates. Regions use
face centroids and retain full-mesh vertex degrees at the selection boundary.
"""

import argparse
from collections import Counter, defaultdict
import json
import math
from statistics import median
from pathlib import Path


def sub(a, b):
    return tuple(x - y for x, y in zip(a, b))


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def cross(a, b):
    x, y, z = a
    u, v, w = b
    return y*w-z*v, z*u-x*w, x*v-y*u


def angle(a, b):
    return math.degrees(math.atan2(math.hypot(*cross(a, b)), dot(a, b)))


def p95(values):
    return sorted(values)[math.ceil(len(values) * 0.95) - 1] if values else None


def read_obj(lines, selected):
    vertices, faces = [], []
    name = ""
    for line in lines:
        fields = line.partition("#")[0].split()
        if not fields:
            continue
        if fields[0] == "o":
            name = " ".join(fields[1:])
        elif fields[0] == "v":
            point = tuple(map(float, fields[1:4]))
            if len(point) != 3 or not all(map(math.isfinite, point)):
                raise ValueError("Invalid vertex")
            vertices.append(point)
        elif fields[0] == "f" and (selected is None or selected == name):
            ids = [int(token.split("/")[0]) for token in fields[1:]]
            face = tuple(i-1 if i > 0 else len(vertices)+i for i in ids)
            if (len(face) not in (3, 4) or len(set(face)) != len(face)
                    or min(face) < 0 or max(face) >= len(vertices)):
                raise ValueError("Expected indexed triangles or quads")
            faces.append(face)
    if not faces:
        raise ValueError("No matching faces")
    return vertices, faces


def measure(vertices, faces, crease=40, bounds=None):
    edges = defaultdict(list)
    normals, areas = {}, {}
    errors = []
    triangles = thin = 0
    for index, face in enumerate(faces):
        points = [vertices[i] for i in face]
        for a, b in zip(face, face[1:] + face[:1]):
            edges[min(a, b), max(a, b)].append(index)
        if bounds:
            center = [sum(axis)/len(face) for axis in zip(*points)]
            if any(not bounds[k] <= x <= bounds[k+3] for k, x in enumerate(center)):
                continue
        parts = []
        # Isoform stores the original diagonal between corners zero and two.
        for j in range(2, len(face)):
            a, b, c = points[0], points[j-1], points[j]
            n = cross(sub(b, a), sub(c, a))
            twice_area = math.hypot(*n)
            if not twice_area:
                raise ValueError(f"Degenerate triangle in face {index}")
            parts.append(n)
            longest = max(math.dist(a, b), math.dist(b, c), math.dist(c, a))
            thin += longest**2 > 10 * twice_area
            triangles += 1
        normals[index] = tuple(map(sum, zip(*parts)))
        areas[index] = sum(math.hypot(*n) for n in parts) / 2
        if len(face) == 4:
            for j, p in enumerate(points):
                errors.append(abs(90-angle(sub(points[j-1], p), sub(points[(j+1)%4], p))))
    if not triangles:
        raise ValueError("Empty region")
    degrees = Counter()
    neighbours = defaultdict(list)
    ratios, mixed = [], []
    for edge, incident in edges.items():
        degrees.update(edge)
        a, b = edge
        neighbours[a].append(b)
        neighbours[b].append(a)
        if len(incident) != 2 or not all(i in areas for i in incident):
            continue
        a, b = incident
        if angle(normals[a], normals[b]) < crease:
            ratio = max(areas[a], areas[b]) / min(areas[a], areas[b])
            ratios.append(ratio)
            if len(faces[a]) != len(faces[b]):
                mixed.append(ratio)
    used = {vertex for i in areas for vertex in faces[i]}
    # Compare edges along a run, not the width of a bevel with its length.
    runs, turns = [], []
    # Measure each incoming polygon edge once at each endpoint. Count
    # dead ends and irregular junctions even if there is no straight run.
    for i in used:
        p = vertices[i]
        if bounds and any(not bounds[k] <= x <= bounds[k+3] for k, x in enumerate(p)):
            continue
        best = {a: 180.0 for a in neighbours[i]}
        for a in neighbours[i]:
            for b in neighbours[i]:
                if a >= b:
                    continue
                u, w = sub(vertices[a], p), sub(vertices[b], p)
                turn = 180.0 - angle(u, w)
                best[a] = min(best[a], turn)
                best[b] = min(best[b], turn)
                if turn < 30:
                    lengths = math.hypot(*u), math.hypot(*w)
                    runs.append(max(lengths) / min(lengths))
        turns.extend(best.values())
    return dict(continuation_median_deg=median(turns) if turns else None,
                straight_fraction=sum(t < 10 for t in turns)/len(turns) if turns else None,
                run_length_ratio_p95=p95(runs), run_pairs=len(runs),
                runtime_triangles=triangles, quads=len(errors)//4, thin_triangles=thin,
                thin_fraction=thin/triangles, adjacent_area_ratio_p95=p95(ratios),
                mixed_area_ratio_p95=p95(mixed), mixed_edges=len(mixed),
                quad_angle_error_p95_deg=p95(errors),
                valence=Counter(degrees[v] for v in used))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("obj", type=Path)
    parser.add_argument("--object")
    parser.add_argument("--crease", type=float, default=40)
    parser.add_argument("--region", action="append", nargs=7, default=[])
    args = parser.parse_args()
    with args.obj.open(encoding="utf-8") as file:
        vertices, faces = read_obj(file, args.object)
    regions = {"all": None}
    for name, *limits in args.region:
        if name in regions:
            parser.error("Duplicate region name")
        regions[name] = list(map(float, limits))
    print(json.dumps({name: measure(vertices, faces, args.crease, bounds)
                      for name, bounds in regions.items()}, indent=2, sort_keys=True))


if __name__ == "__main__":
    main()
