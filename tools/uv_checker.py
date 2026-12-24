"""Unwrap an Isoform OBJ export in Blender and measure how a checker texture would stretch.

Run with Blender, which does the unwrap with the same rule for every mesh: by default cut where a
face turns to another side of the model's bounding box and at creases over 40 degrees, then unwrap
angle based; --method smart uses Smart UV Project instead.

    blender --background --factory-startup --python tools/uv_checker.py -- deck.obj --object 1_Steam_Deck
        --region left_grip -155 -60 -45 -115 0 5 --region right_grip 115 -60 -45 155 0 5

Per region it reports the 95th percentile of the checker stretch (the larger over the smaller
singular value of the surface-to-UV map of each triangle; 1 keeps checker squares square), the
area-weighted mean of the same, and triangles whose UVs are flipped. Quads are split on the
diagonal Isoform stores, between corners zero and two. Regions use triangle centroids in model
coordinates. Seams follow the mesh, so two different meshes get different seams.
"""

import argparse
import json
import math
import sys

import bpy


def parse():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("obj")
    parser.add_argument("--object", help="object to measure, default the first one with faces")
    parser.add_argument("--method", choices=("cube", "smart"), default="cube",
                        help="cube: cut where the face turns to another side of the model's box, and at creases, "
                        "then unwrap angle based; smart: Blender's Smart UV Project")
    parser.add_argument("--angle", type=float, default=40.0, help="crease or Smart UV Project angle limit in degrees")
    parser.add_argument("--region", nargs=7, action="append", default=[], metavar=("NAME", "X0", "Y0", "Z0", "X1", "Y1", "Z1"))
    return parser.parse_args(argv)


def unwrap(args):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.wm.obj_import(filepath=args.obj, forward_axis="Y", up_axis="Z")
    meshes = [o for o in bpy.context.scene.objects if o.type == "MESH" and o.data.polygons]
    chosen = [o for o in meshes if o.name == args.object] if args.object else meshes[:1]
    if not chosen:
        raise SystemExit(f"No object {args.object!r} in {args.obj}")
    obj = chosen[0]
    bpy.context.view_layer.objects.active = obj
    for o in meshes:
        o.select_set(o == obj)
    if args.method == "cube":
        mark_seams(obj.data, math.radians(args.angle))
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    if args.method == "cube":
        bpy.ops.uv.unwrap(method="ANGLE_BASED", margin=0.001)
    else:
        bpy.ops.uv.smart_project(angle_limit=math.radians(args.angle), island_margin=0.001, area_weight=0.0, scale_to_bounds=False)
    bpy.ops.object.mode_set(mode="OBJECT")
    return obj.data


def mark_seams(mesh, crease):
    """Seams where the side of the bounding box a face looks at changes, and at creases."""
    corners = [v.co for v in mesh.vertices]
    low = [min(c[k] for c in corners) for k in range(3)]
    high = [max(c[k] for c in corners) for k in range(3)]
    centre = [(a + b) / 2 for a, b in zip(low, high)]
    half = [max((b - a) / 2, 1e-6) for a, b in zip(low, high)]

    def side(polygon):
        d = [(polygon.center[k] - centre[k]) / half[k] for k in range(3)]
        k = max(range(3), key=lambda i: abs(d[i]))
        return k, d[k] > 0

    faces = {}
    for polygon in mesh.polygons:
        for key in polygon.edge_keys:
            faces.setdefault(key, []).append(polygon)
    for edge in mesh.edges:
        pair = faces.get(edge.key, [])
        edge.use_seam = len(pair) != 2 or side(pair[0]) != side(pair[1]) or pair[0].normal.angle(pair[1].normal, 0.0) > crease


def stretch(p, q):
    """Singular value ratio of the map from triangle p (3D) to triangle q (UV), and q's signed area."""
    e1 = [p[1][k] - p[0][k] for k in range(3)]
    e2 = [p[2][k] - p[0][k] for k in range(3)]
    length = math.sqrt(sum(x * x for x in e1))
    normal = [e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]]
    double_area = math.sqrt(sum(x * x for x in normal))
    if length == 0 or double_area == 0:
        return None, 0.0
    # the triangle in its own plane: first edge along x
    x2 = sum(a * b for a, b in zip(e1, e2)) / length
    y2 = double_area / length
    u1, v1 = q[1][0] - q[0][0], q[1][1] - q[0][1]
    u2, v2 = q[2][0] - q[0][0], q[2][1] - q[0][1]
    # J maps (length, 0) -> (u1, v1) and (x2, y2) -> (u2, v2)
    a, c = u1 / length, v1 / length
    b, d = (u2 - a * x2) / y2, (v2 - c * x2) / y2
    uv_area = a * d - b * c
    frob = a * a + b * b + c * c + d * d
    root = math.sqrt(max(frob * frob - 4 * uv_area * uv_area, 0.0))
    high, low = math.sqrt((frob + root) / 2), math.sqrt(max((frob - root) / 2, 0.0))
    return (high / low if low > 0 else math.inf), uv_area


def charts(mesh):
    """Number of UV charts: faces joined across edges whose two ends keep their UVs."""
    uv = mesh.uv_layers.active.data
    parent = list(range(len(mesh.polygons)))

    def find(i):
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i

    sides = {}
    for polygon in mesh.polygons:
        loops = list(polygon.loop_indices)
        for a, b in zip(loops, loops[1:] + loops[:1]):
            va, vb = mesh.loops[a].vertex_index, mesh.loops[b].vertex_index
            key = (min(va, vb), max(va, vb))
            ends = {va: tuple(uv[a].uv), vb: tuple(uv[b].uv)}
            if key in sides:
                other, other_ends = sides[key]
                if all(math.dist(ends[v], other_ends[v]) < 1e-6 for v in ends):
                    parent[find(polygon.index)] = find(other)
            else:
                sides[key] = (polygon.index, ends)
    return len({find(i) for i in range(len(parent))})


def measure(mesh, regions):
    uv = mesh.uv_layers.active.data
    triangles = []
    for polygon in mesh.polygons:
        loops = list(polygon.loop_indices)
        for j in range(2, len(loops)):
            corner = (loops[0], loops[j - 1], loops[j])
            p = [tuple(mesh.vertices[mesh.loops[i].vertex_index].co) for i in corner]
            q = [tuple(uv[i].uv) for i in corner]
            centre = [sum(x[k] for x in p) / 3 for k in range(3)]
            ratio, uv_area = stretch(p, q)
            e1 = [p[1][k] - p[0][k] for k in range(3)]
            e2 = [p[2][k] - p[0][k] for k in range(3)]
            area = 0.5 * math.sqrt(
                (e1[1] * e2[2] - e1[2] * e2[1]) ** 2 + (e1[2] * e2[0] - e1[0] * e2[2]) ** 2 + (e1[0] * e2[1] - e1[1] * e2[0]) ** 2
            )
            triangles.append((centre, area, ratio, uv_area))
    report = {"charts": charts(mesh)}
    for name, bounds in [("all", None)] + regions:
        chosen = [t for t in triangles if bounds is None or all(bounds[k] <= t[0][k] <= bounds[k + 3] for k in range(3))]
        ratios = sorted(t[2] for t in chosen if t[2] is not None)
        weight = sum(t[1] for t in chosen if t[2] is not None and math.isfinite(t[2]))
        report[name] = {
            "triangles": len(chosen),
            "stretch_p95": ratios[math.ceil(len(ratios) * 0.95) - 1] if ratios else None,
            "stretch_area_mean": sum(t[1] * t[2] for t in chosen if t[2] is not None and math.isfinite(t[2])) / weight if weight else None,
            "flipped": sum(1 for t in chosen if t[3] <= 0),
        }
    return report


def main():
    args = parse()
    regions = [(r[0], tuple(map(float, r[1:]))) for r in args.region]
    mesh = unwrap(args)
    print("UV_CHECKER " + json.dumps(measure(mesh, regions)))


main()
