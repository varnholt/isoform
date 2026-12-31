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

    python tools/quad_flow_score.py                      score every example at the default and two low budgets
    python tools/quad_flow_score.py --check              proof models only; fails when one got clearly worse
    python tools/quad_flow_score.py --write-baseline     record the proof models' numbers as the new baseline
    python tools/quad_flow_score.py --compare <cli_a> <cli_b> --out <folder>
                                                         two builds on the same models and budgets, side by side

Exports keep one mesh per object (--pieces), as real exports do: each object is scored against its own true surface,
plus a total for the model. --merged scores one merged mesh instead. --budgets sets the runtime triangle budgets for
the whole exported model (default: the CLI's default, 1500 and 3000; with --compare 1500 and 3000). --check and
--write-baseline keep scoring the merged mesh at the default budget, as the baseline was recorded.

It needs a GPU (for the export and the true surface), numpy, moderngl and Pillow. Results and the wireframe pictures
(poles marked: red with five or more edges, blue with three) go to build/quad_score, or build/quad_compare.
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
# the models --compare runs unless --only names others
COMPARE_MODELS = ("skeleton_bear", "gameboy_sp", "toy_plane", "noise_demo")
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
        inside = (
            corners[:, 0] + first[:, None] * (far - corners[:, 0]) + second[:, None] * (corners[:, 2] - corners[:, 0])
        )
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
        "inner_vertices": int(interior.sum()),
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


def budget_name(budget):
    return "default" if budget is None else str(budget)


def export(cli, name, out, budget=None, pieces=False):
    """Exports the case's part. Returns the OBJ and the export's facts, or no OBJ and the error when it failed."""
    scene, part, extra = CASES[name]
    obj = out / (f"{name}.obj" if budget is None else f"{name}_{budget}.obj")
    command = [str(cli), "retopology", str(ROOT / "examples" / f"{scene}.isoform"), "--part", str(part)]
    command += ["--method", "quads", *extra, "--out", str(obj), "--json"]
    if "--pieces" not in extra:
        command.append("--pieces" if pieces else "--merged")
    if budget is not None:
        command += ["--budget", str(budget)]
    started = time.perf_counter()
    run = subprocess.run(command, capture_output=True, text=True)
    seconds = time.perf_counter() - started
    if run.returncode != 0:
        return None, {"export_seconds": seconds, "error": (run.stderr or run.stdout).strip()}
    report = json.loads(run.stdout)
    return obj, {
        "export_seconds": seconds,
        "fell_back": "Reduced the sampled surface" in report.get("note", ""),
        "runtime_triangles": report["runtime_triangles"],
        # share of the surface built from the scene recipe (exact meshes joined), when the export reports it
        "recipe_share": report.get("recipe_share"),
    }


def is_visible(item):
    return item.get("visible", True)


def has_geometry(item):
    if (not is_visible(item)) or (item.get("kind") == "light"):
        return False
    return (item.get("kind") != "group") or any(has_geometry(child) for child in item.get("children", []))


def operation(item):
    return (item.get("operation") or {}).get("type", "union")


def piece_keeps(group, outer_cuts=(), pieces=None):
    """The pieces `--pieces` splits a group into, as {lead id: ids kept visible when the piece is sampled alone}.
    Mirrors collectPieces in src/gpu/retopologyrun.cpp: a plain union starts a piece, blended unions after it melt
    into it, and every cut after a piece's lead still applies to it."""
    pieces = {} if pieces is None else pieces
    children = [child for child in group.get("children", []) if is_visible(child) and has_geometry(child)]
    for i, lead in enumerate(children):
        if (i > 0) and (operation(lead) != "union"):
            continue
        keep, cuts, blended = {lead["id"]}, list(outer_cuts), False
        for j in range(i + 1, len(children)):
            kind = operation(children[j])
            if kind == "union":
                cuts += [later["id"] for later in children[j + 1 :] if not operation(later).startswith("union")]
                break
            if kind.startswith("union"):
                keep.add(children[j]["id"])
                blended = True
            else:
                cuts.append(children[j]["id"])
        if (lead.get("kind") == "group") and (not lead.get("modifiers")) and (not blended):
            piece_keeps(lead, cuts, pieces)
            continue
        pieces[lead["id"]] = keep | set(cuts)
    return pieces


def show_only(group, keep):
    """hides everything below the group that is not kept and holds nothing kept, like showOnly in the exporter"""
    shown = False
    for child in group.get("children", []):
        if child.get("id") not in keep:
            child["visible"] = is_visible(child) and (child.get("kind") == "group") and show_only(child, keep)
        shown |= is_visible(child)
    return shown


class TrueSurfaces:
    """True surfaces from the scenes' Shadertoy exports: a part alone, or one of its pieces alone (only what the
    exporter sampled for that piece is visible, so a piece is not judged by the parts that bury it). Each is
    exported and compiled once per run."""

    def __init__(self, cli, folder):
        import moderngl

        self.context = moderngl.create_standalone_context(require=430)
        self.cli, self.folder = cli, folder
        self.surfaces, self.keeps, self.texts = {}, {}, {}
        folder.mkdir(parents=True, exist_ok=True)

    def lead_named(self, name, object_name):
        """the lead id of the one piece whose lead object is called `object_name`, or None"""
        scene, part, _ = CASES[name]
        if scene in NO_TRUE_SURFACE:
            return None
        if scene not in self.texts:
            self.texts[scene] = (ROOT / "examples" / f"{scene}.isoform").read_text(encoding="utf-8")
        document = json.loads(self.texts[scene])
        root = next(item for item in document["objects"] if item.get("id") == part)
        keeps = piece_keeps(root) if root.get("kind") == "group" else {}
        named, stack = [], [root]
        while stack:
            item = stack.pop()
            if (item.get("id") in keeps) and (item.get("name") == object_name):
                named.append(item["id"])
            stack.extend(item.get("children", []))
        return named[0] if len(named) == 1 else None

    def get(self, name, lead=None):
        scene, part, extra = CASES[name]
        if scene in NO_TRUE_SURFACE:
            return None
        if scene not in self.texts:
            self.texts[scene] = (ROOT / "examples" / f"{scene}.isoform").read_text(encoding="utf-8")
        document = json.loads(self.texts[scene])
        root = next(item for item in document["objects"] if item.get("id") == part)
        if scene not in self.keeps:
            self.keeps[scene] = piece_keeps(root) if root.get("kind") == "group" else {}
        # welded pieces merge into one surface, so they are judged against the part as a whole
        keep = None if ("--weld" in extra) else self.keeps[scene].get(lead)
        key = (scene, part, lead if keep else None)
        if key not in self.surfaces:
            # the other top-level parts are hidden, so a floor or a tunnel around the part is not its surface
            for item in document["objects"]:
                if (item.get("id") != part) and (item.get("kind") != "light"):
                    item["visible"] = False
            if keep:
                show_only(root, keep)
            stem = f"{scene}_{part}" + (f"_piece_{lead}" if keep else "")
            alone = self.folder / f"{stem}.isoform"
            alone.write_text(json.dumps(document), encoding="utf-8")
            glsl = self.folder / f"{stem}.glsl"
            subprocess.run(
                [str(self.cli), "shadertoy", str(alone), "--out", str(glsl)], check=True, capture_output=True
            )
            self.surfaces[key] = TrueSurface(self.context, glsl.read_text(encoding="utf-8"))
        return self.surfaces[key]


def read_mesh(obj):
    with obj.open(encoding="utf-8") as file:
        positions, polygons = read_obj(file, None)
    return Mesh(*weld(positions, polygons))


def read_objects(obj):
    """one welded mesh per OBJ object, in file order"""
    positions, objects, current = [], {}, ""
    with obj.open(encoding="utf-8") as file:
        for line in file:
            fields = line.split()
            if not fields:
                continue
            if fields[0] == "o":
                current = " ".join(fields[1:])
            elif fields[0] == "v":
                positions.append([float(x) for x in fields[1:4]])
            elif fields[0] == "f":
                objects.setdefault(current, []).append([int(token.split("/")[0]) - 1 for token in fields[1:]])
    positions = np.array(positions)
    meshes = {}
    for name, polygons in objects.items():
        used, local = np.unique(np.concatenate(polygons), return_inverse=True)
        sizes = np.cumsum([0] + [len(polygon) for polygon in polygons])
        local_polygons = [tuple(local[sizes[k] : sizes[k + 1]]) for k in range(len(polygons))]
        meshes[name] = Mesh(*weld(positions[used], local_polygons))
    return meshes


def lead_of(object_name, surfaces=None, name=None):
    """the part id an exported piece is named after: its id, as in 3_Muzzle, or the name of the scene object it
    starts with (Muzzle), when no other piece of the model has that name"""
    head = object_name.split("_", 1)[0]
    if head.isdigit():
        return int(head)
    return surfaces.lead_named(name, object_name) if surfaces else None


def model_total(scores, meshes):
    """One score for all objects of a model: counts add up, maxima take the largest, shares and means are weighted
    by surface area (the sharp edge numbers by sharp edge count)."""
    total = {}
    for key in sorted({key for score in scores.values() for key in score}):
        values = [(score[key], name) for name, score in scores.items() if score.get(key) is not None]
        if not values:
            total[key] = None
        elif all(isinstance(value, int) for value, _ in values):
            total[key] = sum(value for value, _ in values)
        elif "max" in key:
            total[key] = max(value for value, _ in values)
        else:
            weigh = (
                (lambda name: scores[name]["sharp_edges"])
                if key.startswith("sharp_")
                else (lambda name: meshes[name].areas.sum())
            )
            weights = np.array([weigh(name) for _, name in values], np.float64)
            numbers = np.array([value for value, _ in values], np.float64)
            total[key] = (
                float((numbers * weights).sum() / weights.sum()) if weights.sum() > 0 else float(numbers.mean())
            )
    faces = total.get("quads", 0) + total.get("triangles", 0)
    total["quad_share"] = total.get("quads", 0) / max(faces, 1)
    total["pole_share"] = total.get("poles", 0) / max(total.get("inner_vertices", 0), 1)
    total["objects"] = len(scores)
    return total


def score_export(cli, surfaces, name, out, budget=None, pieces=True):
    """exports and scores one case at one budget: each object on its own and the model as a whole"""
    obj, facts = export(cli, name, out, budget, pieces)
    if obj is None:
        return {"export": facts}, {}
    meshes = read_objects(obj) if pieces else {"merged": read_mesh(obj)}
    objects = {
        object_name: score_mesh(mesh, surfaces.get(name, lead_of(object_name, surfaces, name) if pieces else None))
        for object_name, mesh in meshes.items()
    }
    return {"export": facts, "objects": objects, "total": {**facts, **model_total(objects, meshes)}}, meshes


POLE_COLOURS = ((230, 50, 50), (60, 120, 255))  # five or more edges, three edges
CLOSE_UP_SHARE = 0.45  # the close-up window as a share of the model's largest side


def combined_drawing(meshes):
    """all objects' polygons in one list, with their poles as marks"""
    positions, polygons, marks, offset = [], [], [], 0
    for mesh in meshes.values():
        used = np.zeros(len(mesh.positions), bool)
        used[np.unique(mesh.faces)] = True
        inner = used & ~mesh.boundary_vertices()
        valence = mesh.valence()
        marks += [(offset + v, POLE_COLOURS[0]) for v in np.flatnonzero(inner & (valence >= 5))]
        marks += [(offset + v, POLE_COLOURS[1]) for v in np.flatnonzero(inner & (valence == 3))]
        polygons += [[offset + int(i) for i in face[:size]] for face, size in zip(mesh.faces, mesh.sizes)]
        positions.append(mesh.positions)
        offset += len(mesh.positions)
    return np.vstack(positions), polygons, marks


def overview_views(positions):
    views = retopology_views.fit_views(positions)
    # step back a little from the whole-model views so tall models such as the opened Game Boy fit
    return {name: (*view[:3], view[3] * (1 if name == "fit_close" else 1.3)) for name, view in views.items()}


def draw_poles(meshes, folder):
    folder.mkdir(parents=True, exist_ok=True)
    positions, polygons, marks = combined_drawing(meshes)
    views = overview_views(positions[np.unique(np.concatenate(polygons))])
    for view in views:
        image = retopology_views.render(positions, polygons, view, 1400, views, marks)
        image.save(folder / f"{view}.png")


def framed_view(positions, yaw, pitch, margin=1.08):
    """a view from the given direction whose window just holds all the points"""
    right, up, _ = retopology_views.camera(yaw, pitch)
    across, upward = positions @ right, positions @ up
    width = max(np.ptp(across), np.ptp(upward) * 4 / 3) * margin
    middle = ((across.min() + across.max()) / 2) * right + ((upward.min() + upward.max()) / 2) * up
    return (yaw, pitch, tuple(middle), width)


def busiest_view(drawings):
    """A close-up of the spot where poles and triangles crowd most, over all given drawings, so every side is shown
    from the same camera. The camera looks along the surface normal there."""
    points, everything = [], []
    for positions, polygons, marks in drawings:
        points += [positions[vertex] for vertex, _ in marks]
        points += [positions[polygon].mean(axis=0) for polygon in polygons if len(polygon) == 3]
        everything.append(positions[np.unique(np.concatenate(polygons))])
    everything = np.vstack(everything)
    low, high = everything.min(axis=0), everything.max(axis=0)
    largest = (high - low).max()
    cell = 0.12 * largest
    if points:
        points = np.array(points)
        keys, inverse, counts = np.unique(
            np.floor((points - low) / cell).astype(np.int64), axis=0, return_inverse=True, return_counts=True
        )
        spot = points[inverse.ravel() == counts.argmax()].mean(axis=0)
    else:
        spot = (low + high) / 2
    normal = np.zeros(3)
    for positions, polygons, _ in drawings:
        for polygon in polygons:
            corners = positions[polygon]
            if np.linalg.norm(corners.mean(axis=0) - spot) < cell:
                normal += np.cross(corners[2] - corners[0], corners[-1] - corners[1])
    if np.linalg.norm(normal) < 1e-12:
        return (35, 35, tuple(spot), CLOSE_UP_SHARE * largest)
    normal /= np.linalg.norm(normal)
    pitch = np.degrees(np.arcsin(np.clip(normal[2], -1, 1)))
    yaw = np.degrees(np.arctan2(normal[0], -normal[1]))
    return (float(yaw), float(pitch), tuple(spot), CLOSE_UP_SHARE * largest)


def in_front_removed(drawing, view):
    """drops polygons well in front of a close-up's centre, so nothing between the camera and the spot hides it"""
    positions, polygons, marks = drawing
    toward = retopology_views.camera(view[0], view[1])[2]
    depth = (positions - np.array(view[2])) @ toward
    kept = [polygon for polygon in polygons if depth[polygon].min() < 0.4 * view[3]]
    return positions, kept, [(v, colour) for v, colour in marks if depth[v] < 0.4 * view[3]]


def font(size):
    from PIL import ImageFont

    try:
        return ImageFont.truetype("arial.ttf", size)
    except OSError:
        return ImageFont.load_default(size=size)


def caption(label, total):
    if not total:
        return f"{label}: export failed"
    return (
        f"{label}: {total['quads']} quads, {total['triangles']} triangles, {total['runtime_triangles']} runtime, "
        f"{total['poles']} poles ({total['poles_curved_or_sharp']} curved/sharp), {total['objects']} objects"
    )


def draw_comparison(title, sides, path, width=900):
    """One picture: each side (label, meshes, total score, error) in a column, the overview above the close-up of
    the busiest area, all from the same cameras. Poles: red with five or more edges, blue with three."""
    from PIL import Image, ImageDraw

    drawings = {label: combined_drawing(meshes) for label, meshes, _, _ in sides if meshes}
    height, header, band = width * 3 // 4, 44, 34
    picture = Image.new("RGB", (width * len(sides), header + 2 * (band + height)), (14, 18, 24))
    pen = ImageDraw.Draw(picture)
    pen.text((12, 10), title, fill=(235, 235, 235), font=font(24))
    if drawings:
        everything = np.vstack([p[np.unique(np.concatenate(polygons))] for p, polygons, _ in drawings.values()])
        overview = ("overview", framed_view(everything, *retopology_views.FIT_VIEWS["fit_angle"][:2]))
        close = ("close-up of the busiest area", busiest_view(list(drawings.values())))
    for column, (label, meshes, total, error) in enumerate(sides):
        left = column * width
        for row, (name, view) in enumerate((overview, close) if drawings else ()):
            top = header + row * (band + height)
            text = caption(label, total) if row == 0 else f"{label}: {name}"
            pen.text((left + 10, top + 8), text, fill=(235, 235, 235), font=font(17))
            if label not in drawings:
                pen.text(
                    (left + 20, top + band + 20),
                    "export failed:\n" + (error or "")[:300],
                    fill=(240, 120, 110),
                    font=font(17),
                )
                continue
            drawing = drawings[label] if row == 0 else in_front_removed(drawings[label], view)
            image = retopology_views.render(*drawing[:2], "view", width, {"view": view}, drawing[2])
            picture.paste(image, (left, top + band))
    path.parent.mkdir(parents=True, exist_ok=True)
    picture.save(path)


def score_cases(cli, names, out, pictures):
    """the proof check: one merged mesh per case at the default budget, as the baseline was recorded"""
    surfaces = TrueSurfaces(cli, out)
    scores = {}
    for name in names:
        obj, facts = export(cli, name, out)
        if obj is None:
            raise RuntimeError(f"{name}: export failed: {facts['error']}")
        mesh = read_mesh(obj)
        facts.pop("runtime_triangles")
        scores[name] = {**facts, **score_mesh(mesh, surfaces.get(name))}
        if pictures and name in PROOF_MODELS:
            draw_poles({"merged": mesh}, out / "pictures" / name)
        print(f"{name}: {scores[name]['quad_share']:.0%} quads, {scores[name]['export_seconds']:.1f} s", flush=True)
    return scores


def score_budgets(cli, names, budgets, out, pieces):
    """every case at every budget, each object on its own and the model total; pictures for the proof models"""
    surfaces = TrueSurfaces(cli, out / "surfaces")
    results = {}
    for name in names:
        for budget in budgets:
            key = f"{name} {budget_name(budget)}"
            results[key], meshes = score_export(cli, surfaces, name, out, budget, pieces)
            if meshes and (name in PROOF_MODELS):
                draw_poles(meshes, out / "pictures" / key.replace(" ", "_"))
            print(f"{key}: {summary(results[key])}", flush=True)
    return results


def summary(result):
    if "total" not in result:
        return "export failed: " + result["export"]["error"]
    total = result["total"]
    return f"{total['quad_share']:.0%} quads, {total['objects']} objects, {total['export_seconds']:.1f} s"


def compare_builds(clis, labels, names, budgets, out, pieces):
    """runs both builds on the same cases and budgets; writes compare.md, compare.json and one picture per case and
    budget"""
    surfaces = TrueSurfaces(clis[0], out / "surfaces")
    results = {}
    for name in names:
        for budget in budgets:
            key = f"{name} {budget_name(budget)}"
            sides = []
            for cli, label, folder in zip(clis, labels, ("a", "b")):
                (out / folder).mkdir(parents=True, exist_ok=True)
                result, meshes = score_export(cli, surfaces, name, out / folder, budget, pieces)
                results.setdefault(key, {})[folder] = result
                sides.append((label, meshes, result.get("total"), result["export"].get("error")))
                print(f"{key} {label}: {summary(result)}", flush=True)
            title = f"{name}, budget {budget_name(budget)} runtime triangles" + ("" if pieces else ", merged mesh")
            draw_comparison(title, sides, out / "pictures" / f"{name}_{budget_name(budget)}.png")
    return results


# measurement: better when "higher" or "lower"; the compare table marks a change only where the shown numbers differ
BETTER = {
    "quad_share": "higher",
    "quad_share_area": "higher",
    "pole_share": "lower",
    "poles": "lower",
    "poles_curved_or_sharp": "lower",
    "corner_angle_p95": "lower",
    "edge_length_cv": "lower",
    "sharp_followed_share": "higher",
    "distance_mean": "lower",
    "distance_max": "lower",
    "subdiv2_distance_max": "lower",
    "subdiv2_flipped_share": "lower",
    "export_seconds": "lower",
    "recipe_share": "higher",
}


def cell(form, value):
    return "-" if value is None else form.format(value).replace("%", "")


def versus(form, key, a, b):
    """a / b with + where b is better and - where it is worse"""
    shown_a, shown_b = cell(form, (a or {}).get(key)), cell(form, (b or {}).get(key))
    text = f"{shown_a} / {shown_b}"
    if (shown_a == shown_b) or ("-" in (shown_a, shown_b)) or (key not in BETTER):
        return text
    higher = b[key] > a[key]
    return text + (" +" if higher == (BETTER[key] == "higher") else " -")


def compare_table(results):
    columns = [("Runtime tris", "runtime_triangles", "{}"), *TABLE_COLUMNS[1:]]
    lines = ["| Case | " + " | ".join(title for title, _, _ in columns) + " |"]
    lines.append("| --- |" + " ---: |" * len(columns))
    for key, sides in results.items():
        a, b = sides["a"].get("total"), sides["b"].get("total")
        failed = " ".join(f"({side} failed)" for side in ("a", "b") if not sides[side].get("total"))
        cells = [versus(form, column, a, b) for _, column, form in columns]
        lines.append(f"| {key} {failed}".rstrip() + " | " + " | ".join(cells) + " |")
    return "\n".join(lines)


def failed_exports(results, labels):
    lines = [
        f"- {key}, {label}: {sides[side]['export']['error']}"
        for key, sides in results.items()
        for side, label in zip(("a", "b"), labels)
        if "error" in sides[side]["export"]
    ]
    return ["Failed exports:", "", *lines, ""] if lines else []


OBJECT_COLUMNS = [
    ("Quads %", "quad_share", "{:.0%}"),
    ("Poles", "poles", "{}"),
    ("Poles curved/sharp", "poles_curved_or_sharp", "{}"),
    ("Corner p95 deg", "corner_angle_p95", "{:.1f}"),
    ("Mean mm", "distance_mean", "{:.3f}"),
    ("Max mm", "distance_max", "{:.2f}"),
]


def object_table(results):
    lines = ["| Case | Object | " + " | ".join(title for title, _, _ in OBJECT_COLUMNS) + " |"]
    lines.append("| --- | --- |" + " ---: |" * len(OBJECT_COLUMNS))
    for key, sides in results.items():
        a, b = sides["a"].get("objects", {}), sides["b"].get("objects", {})
        for name in list(a) + [name for name in b if name not in a]:
            cells = [versus(form, column, a.get(name), b.get(name)) for _, column, form in OBJECT_COLUMNS]
            lines.append(f"| {key} | {name} | " + " | ".join(cells) + " |")
    return "\n".join(lines)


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
    ("Recipe %", "recipe_share", "{:.0%}"),
]


def table(scores):
    """one row per case; a case whose export failed shows the error"""
    lines = ["| " + " | ".join(title for title, _, _ in TABLE_COLUMNS) + " |"]
    lines.append("| --- |" + " ---: |" * (len(TABLE_COLUMNS) - 1))
    for name, score in scores.items():
        if "error" in score:
            lines.append(f"| {name} (export failed: {score['error']}) |" + " - |" * (len(TABLE_COLUMNS) - 1))
            continue
        cells = [name + (" (fell back)" if score.get("fell_back") else "")]
        cells += [cell(form, score.get(key)) for _, key, form in TABLE_COLUMNS[1:]]
        lines.append("| " + " | ".join(cells) + " |")
    return "\n".join(lines)


def rounded(value):
    if isinstance(value, dict):
        return {key: rounded(item) for key, item in value.items()}
    return round(value, 4) if isinstance(value, float) else value


def parse_budgets(text):
    """comma-separated runtime triangle budgets; "default" leaves the CLI's own default"""
    return [None if item.strip() == "default" else int(item) for item in text.split(",")]


def find_cli(path):
    return path if path.exists() else path.with_suffix("")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--cli", type=Path, default=ROOT / "build/src/cli/isoform_cli.exe")
    parser.add_argument("--out", type=Path, help="output folder, default build/quad_score (build/quad_compare)")
    parser.add_argument(
        "--only", help="comma-separated case names, default all (with --compare: " + ",".join(COMPARE_MODELS) + ")"
    )
    parser.add_argument(
        "--check", action="store_true", help="score the proof models and compare them with the baseline"
    )
    parser.add_argument("--write-baseline", action="store_true", help="store the proof models' numbers as the baseline")
    parser.add_argument(
        "--budgets",
        help="runtime triangle budgets per exported model, default default,1500,3000 (with --compare: 1500,3000)",
    )
    parser.add_argument(
        "--merged", action="store_true", help="score the export as one merged mesh, not one mesh per object"
    )
    parser.add_argument(
        "--compare", nargs=2, type=Path, metavar=("CLI_A", "CLI_B"), help="score two builds side by side"
    )
    parser.add_argument("--labels", help="comma-separated names for the two builds in --compare, default a,b")
    args = parser.parse_args()
    baseline_run = args.check or args.write_baseline
    if args.compare and baseline_run:
        parser.error("--compare does not go with --check or --write-baseline")
    if baseline_run:
        names = PROOF_MODELS
    else:
        names = args.only.split(",") if args.only else list(COMPARE_MODELS if args.compare else CASES)
    unknown = [name for name in names if name not in CASES]
    if unknown:
        parser.error(f"unknown case {', '.join(unknown)}; known: {', '.join(CASES)}")
    out = args.out or (ROOT / ("build/quad_compare" if args.compare else "build/quad_score"))
    out.mkdir(parents=True, exist_ok=True)
    budgets = parse_budgets(args.budgets or ("1500,3000" if args.compare else "default,1500,3000"))
    started = time.perf_counter()
    if args.compare:
        clis = [find_cli(path) for path in args.compare]
        labels = args.labels.split(",") if args.labels else ["a", "b"]
        results = rounded(compare_builds(clis, labels, names, budgets, out, pieces=not args.merged))
        (out / "compare.json").write_text(json.dumps(results, indent=1, sort_keys=True), encoding="utf-8")
        seconds = time.perf_counter() - started
        report = [
            "# Quad flow compare",
            "",
            f"a = {labels[0]}: {clis[0]}",
            f"b = {labels[1]}: {clis[1]}",
            "",
            "Each cell is a / b. + means b is better, - means b is worse. Budgets are runtime triangles for the whole",
            "exported model" + (", shared by its objects." if not args.merged else ", scored as one merged mesh."),
            "",
            compare_table(results),
            "",
            *failed_exports(results, labels),
            "## Per object",
            "",
            object_table(results),
            "",
            f"Pictures in {out / 'pictures'}. Run time {seconds:.0f} s.",
        ]
        (out / "compare.md").write_text("\n".join(report) + "\n", encoding="utf-8")
        print(compare_table(results))
        print(f"compared {len(results)} cases in {seconds:.0f} s; report in {out / 'compare.md'}")
        return
    cli = find_cli(args.cli)
    if baseline_run:
        scores = rounded(score_cases(cli, names, out, pictures=False))
        rows = scores
    else:
        scores = rounded(score_budgets(cli, names, budgets, out, pieces=not args.merged))
        rows = {key: result.get("total") or result["export"] for key, result in scores.items()}
    (out / "scores.json").write_text(json.dumps(scores, indent=1, sort_keys=True), encoding="utf-8")
    print(table(rows))
    print(f"scored {len(scores)} cases in {time.perf_counter() - started:.0f} s; details in {out / 'scores.json'}")
    if args.write_baseline:
        BASELINE.write_text(json.dumps(scores, indent=1, sort_keys=True) + "\n", encoding="utf-8")
    if args.check:
        problems = regressions(scores, json.loads(BASELINE.read_text(encoding="utf-8")))
        for problem in problems:
            print("worse than the baseline: " + problem)
        sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()
