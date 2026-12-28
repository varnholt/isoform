"""Score the quad flow of the Quad Remesh export of every example, and catch regressions on the proof models.

Each case exports one part with `isoform_cli retopology --method quads` at the default settings (the mesh a game
asset gets before Auto Unwrap) and measures it against the part's true surface: the scene's own Shadertoy export
with only that part visible, in its rest pose, evaluated on the GPU. Where a part hides pieces inside itself (the
Poke Ball), the hidden faces count as off the surface.

- quad share by count and by area
- poles (vertices with other than four edges): how many, and how many sit on curved or sharp areas
- sharp edges: share of the true sharp edges that an edge loop follows, its distance and its continuity
- quad shape: worst corner angles (skew), edge length evenness and long thin quads
- distance of the mesh to the true surface, mean and maximum
- Catmull-Clark subdivision, one and two levels: distance, normals that wander (lumps) and faces that flip
- export time

    python tools/quad_flow_score.py                      score every example (a few minutes)
    python tools/quad_flow_score.py --check              proof models only; fails when one got clearly worse
    python tools/quad_flow_score.py --write-baseline     record the proof models' numbers as the new baseline

It needs a GPU (for the export and the true surface), numpy, moderngl and Pillow. Results and
the wireframe pictures of the proof models (poles marked: red with five or more edges, blue with three) go to
build/quad_score.
"""

import argparse
import json
import subprocess
import sys
import time
from pathlib import Path

import numpy as np

import retopology_views
from mesh_quality import read_obj

ROOT = Path(__file__).resolve().parent.parent
BASELINE = Path(__file__).with_name("quad_flow_baseline.json")
CREASE_DEGREES = 40  # the retopology default: steeper edges are kept hard
# a surface counts as curved where it bends with a radius below this share of the model's largest side
CURVED_RADIUS_SHARE = 1 / 3
ALIGNED_DEGREES = 20  # an edge loop follows a sharp edge when it runs within this angle of it
# true normals are taken at this share of the mesh's typical edge length, so detail finer than a face is averaged out
NORMAL_SCALE_SHARE = 0.5
LOOSE_GRADIENT = 0.5  # floor for the SDF gradient length, so distance estimates near seams stay bounded

# name: (scene in examples/, part, extra retopology arguments)
CASES = {
    "animation_demo": ("animation_demo", 4, []),
    "autobahn_tunnel": ("autobahn_tunnel", 3, []),
    "decal_car": ("decal_car", 1, []),
    "gameboy_sp": ("gameboy_sp", 1, []),
    "gameboy_sp_weld": ("gameboy_sp", 1, ["--pieces", "--weld"]),
    "glass_demo": ("glass_demo", 2, []),
    "light_orbit": ("light_orbit", 2, []),
    "material_switches": ("material_switches", 3, []),
    "noise_demo": ("noise_demo", 1, []),
    "outline_demo": ("outline_demo", 3, []),
    "pokeball": ("pokeball", 1, []),
    "sample_scene": ("sample_scene", 1, []),
    "sculpt_stone": ("sculpt_stone", 1, []),
    "shadowbox_car": ("shadowbox_car", 1, []),
    "skeleton_bear": ("skeleton_bear", 11, []),
    "stage_light": ("stage_light", 2, []),
    "steam_deck": ("steam_deck", 1, []),
    "toy_plane": ("toy_plane", 13, []),
}
PROOF_MODELS = ("skeleton_bear", "gameboy_sp")
# the Shadertoy export leaves out sculpt volumes, so these have no true surface to compare with
NO_TRUE_SURFACE = {"sculpt_stone"}

# measurement: (worse when "higher" or "lower", absolute slack, slack as a share of the baseline)
# A proof model fails the check when a number moves past both slacks added together in the worse direction.
TOLERANCES = {
    "quad_share_area": ("lower", 0.03, 0),
    "pole_share": ("higher", 0.03, 0),
    "poles_curved_or_sharp": ("higher", 10, 0.25),
    "corner_angle_p95": ("higher", 4, 0),
    "edge_length_cv": ("higher", 0.05, 0),
    "distance_mean": ("higher", 0.01, 0.3),
    "distance_max": ("higher", 0.1, 0.5),
    "sharp_followed_share": ("lower", 0.1, 0),
    "subdiv2_distance_max": ("higher", 0.1, 0.5),
    "subdiv2_flipped_share": ("higher", 0.005, 0.5),
    "export_seconds": ("higher", 5, 2),
}

SHADER_HEADER = """#version 430
layout(local_size_x = 64) in;
layout(std430, binding = 0) buffer Points { vec4 points[]; };
layout(std430, binding = 1) buffer Distances { float distances[]; };
uniform uint count;
const float iTime = 0.0;
const vec3 iResolution = vec3(512.0, 512.0, 1.0);
const vec4 iMouse = vec4(0.0);
const int iFrame = 0;
#define gl_FragCoord vec4(0.5)  // the shading code dithers with it; distances do not use it
"""

SHADER_MAIN = """
void main() {
  uint i = gl_GlobalInvocationID.x;
  if (i >= count) return;
  distances[i] = map(points[i].xyz);
}
"""


class TrueSurface:
    """The scene's signed distance, from its Shadertoy export, evaluated on the GPU at many points at once."""

    def __init__(self, context, glsl):
        # animateScene() is never called, so animated scenes stay in the rest pose that the export uses
        code = glsl[: glsl.index("void mainImage")]
        self.context = context
        self.program = context.compute_shader(SHADER_HEADER + code + SHADER_MAIN)

    def distance(self, points, chunk=1 << 18):
        points = np.asarray(points, np.float32)
        result = np.empty(len(points), np.float32)
        for start in range(0, len(points), chunk):
            part = points[start : start + chunk]
            padded = np.zeros((len(part), 4), np.float32)
            padded[:, :3] = part
            point_buffer = self.context.buffer(padded.tobytes())
            distance_buffer = self.context.buffer(reserve=len(part) * 4)
            point_buffer.bind_to_storage_buffer(0)
            distance_buffer.bind_to_storage_buffer(1)
            self.program["count"] = len(part)
            self.program.run((len(part) + 63) // 64)
            result[start : start + len(part)] = np.frombuffer(distance_buffer.read(), np.float32)
            point_buffer.release()
            distance_buffer.release()
        return result.astype(np.float64)

    def distance_and_gradient(self, points, step=0.01):
        points = np.asarray(points, np.float64)
        offsets = np.vstack([np.zeros(3), np.eye(3) * step, -np.eye(3) * step])
        values = self.distance((points[None] + offsets[:, None]).reshape(-1, 3)).reshape(7, len(points))
        gradient = (values[1:4] - values[4:7]).T / (2 * step)
        return values[0], gradient

    def error(self, points):
        """distance in mm from each point to the true surface"""
        distance, gradient = self.distance_and_gradient(points)
        return np.abs(distance) / np.maximum(np.linalg.norm(gradient, axis=1), LOOSE_GRADIENT)

    def normals(self, points, scale):
        """True surface normals, seen at the given scale in mm: detail smaller than that (crochet stitches, fine
        noise) is averaged out, so the mesh is judged on the shape it can carry."""
        gradient = self.distance_and_gradient(points, step=scale)[1]
        return gradient / np.maximum(np.linalg.norm(gradient, axis=1), 1e-12)[:, None]


class Mesh:
    """Triangles and quads as an F x 4 array; a triangle repeats its last corner, which keeps area vectors exact."""

    def __init__(self, positions, polygons):
        self.positions = np.asarray(positions, np.float64)
        self.sizes = np.array([len(p) for p in polygons])
        self.faces = np.array([list(p) + [p[-1]] * (4 - len(p)) for p in polygons], np.int64)
        corners = self.positions[self.faces]
        area_vectors = np.cross(corners[:, 2] - corners[:, 0], corners[:, 3] - corners[:, 1])
        self.areas = np.linalg.norm(area_vectors, axis=1) / 2
        self.normals = area_vectors / np.maximum(2 * self.areas, 1e-30)[:, None]
        self.centroids = corners.sum(axis=1) - np.where(self.sizes == 3, 1, 0)[:, None] * corners[:, 3]
        self.centroids /= self.sizes[:, None]
        # one directed edge per polygon side, in corner order
        side_ends = [self.faces[:, [j, (j + 1) % 4]] for j in range(4)]
        sides = np.stack(side_ends, axis=1).reshape(-1, 2)
        owners = np.repeat(np.arange(len(self.faces)), 4)
        real = sides[:, 0] != sides[:, 1]
        self.sides, self.side_owners = sides[real], owners[real]
        self.edges, inverse, self.edge_use = np.unique(
            np.sort(self.sides, axis=1), axis=0, return_inverse=True, return_counts=True
        )
        self.side_edges = inverse.ravel()

    def manifold_edge_faces(self):
        """edge indices used by exactly two faces, and those two faces"""
        order = np.argsort(self.side_edges, kind="stable")
        shared = self.edge_use[self.side_edges[order]] == 2
        pairs = self.side_owners[order][shared].reshape(-1, 2)
        return self.side_edges[order][shared][::2], pairs

    def valence(self):
        return np.bincount(self.edges.ravel(), minlength=len(self.positions))

    def boundary_vertices(self):
        boundary = np.zeros(len(self.positions), bool)
        boundary[self.edges[self.edge_use != 2].ravel()] = True
        return boundary

    def surface_samples(self, rng):
        """the vertices, one random point inside every face and every edge midpoint"""
        used = np.unique(self.faces)
        corners = self.positions[self.faces]
        first, second = rng.random(len(self.faces)), rng.random(len(self.faces))
        flip = (first + second) > 1
        first[flip], second[flip] = 1 - first[flip], 1 - second[flip]
        upper = (rng.random(len(self.faces)) < 0.5) & (self.sizes == 4)  # which half of a quad
        far = np.where(upper[:, None], corners[:, 3], corners[:, 1])
        inside = corners[:, 0] + first[:, None] * (far - corners[:, 0]) + second[:, None] * (corners[:, 2] - corners[:, 0])
        midpoints = self.positions[self.edges].mean(axis=1)
        return np.vstack([self.positions[used], inside, midpoints])


def weld(positions, polygons, tolerance=1e-5):
    keys = np.round(np.asarray(positions) / tolerance).astype(np.int64)
    _, first, inverse = np.unique(keys, axis=0, return_index=True, return_inverse=True)
    inverse = inverse.ravel()
    return np.asarray(positions)[first], [tuple(int(inverse[i]) for i in polygon) for polygon in polygons]


def catmull_clark(mesh):
    """one level of Catmull-Clark subdivision; boundary vertices stay put"""
    positions, faces = mesh.positions, mesh.faces
    vertex_count, edge_count = len(positions), len(mesh.edges)
    face_points = mesh.centroids
    face_sum = np.zeros((edge_count, 3))
    np.add.at(face_sum, mesh.side_edges, face_points[mesh.side_owners])
    ends = positions[mesh.edges]
    midpoints = ends.mean(axis=1)
    inner = (mesh.edge_use == 2)[:, None]
    edge_points = np.where(inner, (ends.sum(axis=1) + face_sum) / 4, midpoints)
    around_faces = np.zeros_like(positions)
    np.add.at(around_faces, mesh.sides[:, 0], face_points[mesh.side_owners])
    face_count = np.bincount(mesh.sides[:, 0], minlength=vertex_count)
    around_edges = np.zeros_like(positions)
    np.add.at(around_edges, mesh.edges[:, 0], midpoints)
    np.add.at(around_edges, mesh.edges[:, 1], midpoints)
    valence = mesh.valence()
    moved = (face_count > 0) & ~mesh.boundary_vertices()
    n = valence[moved][:, None]
    vertex_points = positions.copy()
    vertex_points[moved] = (
        around_faces[moved] / face_count[moved][:, None] + 2 * around_edges[moved] / n + (n - 3) * positions[moved]
    ) / n
    new_positions = np.vstack([vertex_points, edge_points, face_points])
    # each polygon corner becomes a quad: corner, its outgoing side, the face centre, its incoming side
    polygons = []
    side_starts = np.concatenate([[0], np.cumsum(mesh.sizes)])
    for face, size in enumerate(mesh.sizes):
        edges = mesh.side_edges[side_starts[face] : side_starts[face] + size]
        for j in range(size):
            polygons.append(
                (
                    faces[face, j],
                    vertex_count + edges[j],
                    vertex_count + edge_count + face,
                    vertex_count + edges[j - 1],
                )
            )
    return Mesh(new_positions, polygons)


def angle_between(a, b):
    return np.degrees(np.arctan2(np.linalg.norm(np.cross(a, b), axis=-1), (a * b).sum(axis=-1)))


def percentile(values, share):
    return float(np.percentile(values, share)) if len(values) else None


def quad_shape(mesh):
    quads = mesh.positions[mesh.faces[mesh.sizes == 4]]
    if not len(quads):
        return {"corner_angle_p50": None, "corner_angle_p95": None, "quad_aspect_p95": None}
    corner_errors = [
        np.abs(90 - angle_between(quads[:, j - 1] - quads[:, j], quads[:, (j + 1) % 4] - quads[:, j])) for j in range(4)
    ]
    sides = np.stack([np.linalg.norm(quads[:, (j + 1) % 4] - quads[:, j], axis=1) for j in range(4)], axis=1)
    return {
        "corner_angle_p50": percentile(np.concatenate(corner_errors), 50),
        "corner_angle_p95": percentile(np.concatenate(corner_errors), 95),
        "quad_aspect_p95": percentile(sides.max(axis=1) / np.maximum(sides.min(axis=1), 1e-12), 95),
    }


def classify_poles(mesh):
    """interior vertices with other than four edges, split by the shape of the surface around them"""
    edge_ids, pairs = mesh.manifold_edge_faces()
    bend = np.radians(angle_between(mesh.normals[pairs[:, 0]], mesh.normals[pairs[:, 1]]))
    lengths = np.linalg.norm(np.diff(mesh.positions[mesh.edges[edge_ids]], axis=1)[:, 0], axis=1)
    largest_side = np.ptp(mesh.positions[np.unique(mesh.faces)], axis=0).max()
    steepest = np.zeros(len(mesh.positions))
    curvature = np.zeros(len(mesh.positions))
    for end in (0, 1):
        vertices = mesh.edges[edge_ids, end]
        np.maximum.at(steepest, vertices, bend)
        np.maximum.at(curvature, vertices, bend / np.maximum(lengths, 1e-12))
    sharp = steepest >= np.radians(CREASE_DEGREES)
    curved = ~sharp & (curvature * CURVED_RADIUS_SHARE * largest_side > 1)
    used = np.zeros(len(mesh.positions), bool)
    used[np.unique(mesh.faces)] = True
    interior = used & ~mesh.boundary_vertices()
    valence = mesh.valence()
    poles = interior & (valence != 4)
    return {
        "pole_share": float(poles.sum() / max(interior.sum(), 1)),
        "poles": int(poles.sum()),
        "poles_6_plus": int((interior & (valence >= 6)).sum()),
        "poles_flat": int((poles & ~sharp & ~curved).sum()),
        "poles_curved": int((poles & curved).sum()),
        "poles_sharp": int((poles & sharp).sum()),
        "poles_curved_or_sharp": int((poles & (curved | sharp)).sum()),
    }


def sharp_edge_loops(mesh, surface, scale):
    """Edges where the true surface turns by more than the crease angle between the two faces, and how well the
    mesh follows them: an edge loop on the sharp edge runs along it and its midpoint stays on the surface."""
    edge_ids, pairs = mesh.manifold_edge_faces()
    normals = surface.normals(np.vstack([mesh.centroids[pairs[:, 0]], mesh.centroids[pairs[:, 1]]]), scale)
    first, second = normals[: len(pairs)], normals[len(pairs) :]
    sharp = angle_between(first, second) > CREASE_DEGREES
    if not sharp.any():
        return {"sharp_edges": 0, "sharp_followed_share": None, "sharp_distance_mean": None, "sharp_continuity": None}
    ends = mesh.positions[mesh.edges[edge_ids[sharp]]]
    direction = ends[:, 1] - ends[:, 0]
    crease = np.cross(first[sharp], second[sharp])
    off_line = angle_between(direction, crease)
    off_line = np.minimum(off_line, 180 - off_line)
    followed = off_line < ALIGNED_DEGREES
    distance = surface.error(ends.mean(axis=1))
    # along a clean loop every vertex on it has exactly two loop edges; zigzags and dead ends do not
    loop_edges = np.bincount(mesh.edges[edge_ids[sharp][followed]].ravel(), minlength=len(mesh.positions))
    on_loop = loop_edges > 0
    return {
        "sharp_edges": int(sharp.sum()),
        "sharp_followed_share": float(followed.mean()),
        "sharp_distance_mean": float(distance.mean()),
        "sharp_continuity": float((loop_edges[on_loop] == 2).mean()) if on_loop.any() else None,
    }


def surface_fit(mesh, surface, rng, scale, prefix=""):
    errors = surface.error(mesh.surface_samples(rng))
    true_normals = surface.normals(mesh.centroids, scale)
    deviation = angle_between(mesh.normals, true_normals)
    flipped = deviation > 90
    return {
        prefix + "distance_mean": float(errors.mean()),
        prefix + "distance_p99": percentile(errors, 99),
        prefix + "distance_max": float(errors.max()),
        prefix + "normal_p95": percentile(deviation, 95),
        # as a share of the area: every subdivision level makes four faces out of one
        prefix + "flipped_share": float(mesh.areas[flipped].sum() / mesh.areas.sum()),
    }


def score_mesh(mesh, surface):
    rng = np.random.default_rng(1)
    quads = mesh.sizes == 4
    edge_lengths = np.linalg.norm(np.diff(mesh.positions[mesh.edges], axis=1)[:, 0], axis=1)
    result = {
        "quads": int(quads.sum()),
        "triangles": int((~quads).sum()),
        "quad_share": float(quads.mean()),
        "quad_share_area": float(mesh.areas[quads].sum() / mesh.areas.sum()),
        "edge_length_cv": float(edge_lengths.std() / edge_lengths.mean()),
        **quad_shape(mesh),
        **classify_poles(mesh),
    }
    if surface is None:
        return result
    scale = NORMAL_SCALE_SHARE * float(np.median(edge_lengths))
    result.update(surface_fit(mesh, surface, rng, scale))
    result.update(sharp_edge_loops(mesh, surface, scale))
    subdivided = mesh
    for level in (1, 2):
        subdivided = catmull_clark(subdivided)
        result.update(surface_fit(subdivided, surface, rng, scale, prefix=f"subdiv{level}_"))
    return result


def export(cli, name, out):
    scene, part, extra = CASES[name]
    obj = out / f"{name}.obj"
    command = [str(cli), "retopology", str(ROOT / "examples" / f"{scene}.isoform"), "--part", str(part)]
    command += ["--method", "quads", *extra, "--out", str(obj), "--json"]
    started = time.perf_counter()
    run = subprocess.run(command, capture_output=True, text=True)
    seconds = time.perf_counter() - started
    if run.returncode != 0:
        raise RuntimeError(f"{name}: export failed: {run.stderr.strip()}")
    report = json.loads(run.stdout)
    return obj, {"export_seconds": seconds, "fell_back": "Reduced the sampled surface" in report.get("note", "")}


def load_true_surface(cli, context, name, out):
    """the true surface of the exported part alone: the other top-level parts are hidden, so a floor or a tunnel
    around the part does not count as its surface"""
    scene, part, _ = CASES[name]
    if scene in NO_TRUE_SURFACE:
        return None
    document = json.loads((ROOT / "examples" / f"{scene}.isoform").read_text(encoding="utf-8"))
    for item in document["objects"]:
        if (item.get("id") != part) and (item.get("kind") != "light"):
            item["visible"] = False
    alone = out / f"{name}_alone.isoform"
    alone.write_text(json.dumps(document), encoding="utf-8")
    glsl = out / f"{name}_alone.glsl"
    subprocess.run([str(cli), "shadertoy", str(alone), "--out", str(glsl)], check=True, capture_output=True)
    return TrueSurface(context, glsl.read_text(encoding="utf-8"))


def read_mesh(obj):
    with obj.open(encoding="utf-8") as file:
        positions, polygons = read_obj(file, None)
    return Mesh(*weld(positions, polygons))


def draw_poles(mesh, folder):
    folder.mkdir(parents=True, exist_ok=True)
    valence = mesh.valence()
    interior = ~mesh.boundary_vertices()
    marks = [(v, (230, 50, 50)) for v in np.flatnonzero(interior & (valence >= 5))]
    marks += [(v, (60, 120, 255)) for v in np.flatnonzero(interior & (valence == 3))]
    polygons = [list(face[:size]) for face, size in zip(mesh.faces, mesh.sizes)]
    views = retopology_views.fit_views(mesh.positions[np.unique(mesh.faces)])
    # step back a little from the whole-model views so tall models such as the opened Game Boy fit
    views = {name: (*view[:3], view[3] * (1 if name == "fit_close" else 1.3)) for name, view in views.items()}
    for view in views:
        image = retopology_views.render(mesh.positions, polygons, view, 1400, views, marks)
        image.save(folder / f"{view}.png")


def score_cases(cli, names, out, pictures):
    import moderngl

    context = moderngl.create_standalone_context(require=430)
    scores = {}
    for name in names:
        obj, timing = export(cli, name, out)
        mesh = read_mesh(obj)
        scores[name] = {**timing, **score_mesh(mesh, load_true_surface(cli, context, name, out))}
        if pictures and name in PROOF_MODELS:
            draw_poles(mesh, out / "pictures" / name)
        print(f"{name}: {scores[name]['quad_share']:.0%} quads, {scores[name]['export_seconds']:.1f} s", flush=True)
    return scores


def regressions(scores, baseline):
    """for each proof model, the measurements that got clearly worse than the baseline"""
    problems = []
    for name in PROOF_MODELS:
        for key, (worse, slack, share) in TOLERANCES.items():
            before, now = baseline[name].get(key), scores[name].get(key)
            if (before is None) or (now is None):
                continue
            allowed = slack + share * abs(before)
            change = (now - before) if worse == "higher" else (before - now)
            if change > allowed:
                problems.append(f"{name}: {key} went from {before:.3g} to {now:.3g}")
    return problems


TABLE_COLUMNS = [
    ("Case", None, "{}"),
    ("Quads %", "quad_share", "{:.0%}"),
    ("Quad area %", "quad_share_area", "{:.0%}"),
    ("Poles %", "pole_share", "{:.0%}"),
    ("Poles curved/sharp", "poles_curved_or_sharp", "{}"),
    ("Corner p95 deg", "corner_angle_p95", "{:.1f}"),
    ("Edge CV", "edge_length_cv", "{:.2f}"),
    ("Sharp followed %", "sharp_followed_share", "{:.0%}"),
    ("Mean mm", "distance_mean", "{:.3f}"),
    ("Max mm", "distance_max", "{:.2f}"),
    ("Sub2 max mm", "subdiv2_distance_max", "{:.2f}"),
    ("Sub2 flipped %", "subdiv2_flipped_share", "{:.1%}"),
    ("Export s", "export_seconds", "{:.1f}"),
]


def table(scores):
    lines = ["| " + " | ".join(title for title, _, _ in TABLE_COLUMNS) + " |"]
    lines.append("| --- |" + " ---: |" * (len(TABLE_COLUMNS) - 1))
    for name, score in scores.items():
        cells = [name + (" (fell back)" if score.get("fell_back") else "")]
        for _, key, form in TABLE_COLUMNS[1:]:
            value = score.get(key)
            cells.append("-" if value is None else form.format(value).replace("%", ""))
        lines.append("| " + " | ".join(cells) + " |")
    return "\n".join(lines)


def rounded(scores):
    return {name: {k: (round(v, 4) if isinstance(v, float) else v) for k, v in s.items()} for name, s in scores.items()}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--cli", type=Path, default=ROOT / "build/src/cli/isoform_cli.exe")
    parser.add_argument("--out", type=Path, default=ROOT / "build/quad_score")
    parser.add_argument("--only", help="comma-separated case names, default all")
    parser.add_argument("--check", action="store_true", help="score the proof models and compare them with the baseline")
    parser.add_argument("--write-baseline", action="store_true", help="store the proof models' numbers as the baseline")
    args = parser.parse_args()
    if not args.cli.exists():
        args.cli = args.cli.with_suffix("")
    names = PROOF_MODELS if (args.check or args.write_baseline) else (args.only.split(",") if args.only else list(CASES))
    unknown = [name for name in names if name not in CASES]
    if unknown:
        parser.error(f"unknown case {', '.join(unknown)}; known: {', '.join(CASES)}")
    args.out.mkdir(parents=True, exist_ok=True)
    started = time.perf_counter()
    scores = rounded(score_cases(args.cli, names, args.out, pictures=not args.check))
    (args.out / "scores.json").write_text(json.dumps(scores, indent=1, sort_keys=True), encoding="utf-8")
    print(table(scores))
    print(f"scored {len(scores)} cases in {time.perf_counter() - started:.0f} s; details in {args.out / 'scores.json'}")
    if args.write_baseline:
        BASELINE.write_text(json.dumps(scores, indent=1, sort_keys=True) + "\n", encoding="utf-8")
    if args.check:
        problems = regressions(scores, json.loads(BASELINE.read_text(encoding="utf-8")))
        for problem in problems:
            print("worse than the baseline: " + problem)
        sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()
