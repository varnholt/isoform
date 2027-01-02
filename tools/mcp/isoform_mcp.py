"""MCP server (stdio) that lets an agent list Isoform's node types, check, animate and render a scene, and export it.

It runs the isoform_cli program, found through the ISOFORM_CLI environment variable or in the build folders of
this repository. See README.md in this folder.
"""

import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

try:
    from mcp.server.mcpserver import Image, MCPServer
except ImportError:  # mcp 1.x
    from mcp.server.fastmcp import FastMCP as MCPServer
    from mcp.server.fastmcp import Image

ROOT = Path(__file__).resolve().parents[2]
EXE = "isoform_cli.exe" if os.name == "nt" else "isoform_cli"
CLI_TIMEOUT_SECONDS = 300

INSTRUCTIONS = """Isoform builds models from signed distance fields. A scene is JSON; Z is up, lengths are millimetres,
angles degrees.
Colours: write them as in a colour picker, "color": "#ff8800" (sRGB hex) or {"srgb": [255, 136, 0]} (0..255, or 0..1
when no number is above 1). A plain list [0.6, 0.25, 0.03] is linear RGB 0..1, as the editor saves it; the same numbers
look much lighter than in a colour picker (that orange shows as a pale yellow). Every tool that takes a colour takes
the same forms as text ("#ff8800", "srgb:255,136,0", "linear:0.6,0.25,0.03"). validate_scene lists every colour of the
scene with its hex, so check there what you wrote.
Every tool that overwrites a scene file keeps the old one first (the last 10 versions, in a .isoform-history folder
next to it): undo_scene takes changes back, so risky tries need no hand-made copy.

{"format": "isoform-scene", "version": 1, "objects": [ ... ]}
Object (every object needs a unique positive "id" and an "operation"):
  {"id": 1, "name": "Body", "kind": "shape",
   "operation": {"type": "union"},                    how it combines with the siblings before it
   "shape": {"type": "sphere", "values": {"radius": 10}},
   "modifiers": [{"type": "taper", "values": {...}}],  bottom (on the shape) to top
   "transform": {"position": [x, y, z], "rotation_degrees": [x, y, z], "scale": [1, 1, 1]},
   "material": [{"look": {"type": "basic", "values": {"color": "#e63c1e", "roughness": 0.4}}},
                {"look": {...}, "mask": {"type": "edges", "values": {...}}, "amount": 1, "space": "object"}]}
  A layer's "space" places its look and mask: "object" on the shape as placed, so modifiers such as elongate,
  twist or bend do not stretch the pattern; "follow_modifiers" stretches and bends it with the shape; "world"
  fixes it in the scene; "along_surface" runs X round the shape and Y along it, so patterns follow a Growing Spiral's
  coil or a limb. A layer without "space" loads as "follow_modifiers" (older files keep their look), so
  write "space": "object" for patterned layers on modified shapes.
  The mask "stripes" lays irregular stripes round or along the shape's surface (shell flames, tiger, zebra, agate); a
  shape without surface coordinates needs a surface_map modifier for it to follow its form.
  A layer's optional "bump" is a pattern node that shades a relief onto it, like a bump map: {"type": "noise_relief",
  "values": {...}, "strength": 0.9, "shade": 0.8}; strength is the relief height in mm, shade (0..1) how much darker
  its low parts are. Patterns: noise_relief (soft value noise, "scale" in mm), crochet_stitches (V stitches in rings, "axis" 0/1/2 picks
  the X/Y/Z axis they run around). The shape does not change. The crochet material fills its layer's bump with
  crochet_stitches; for close-ups also add a pattern_displacement modifier with crochet_stitches (strength 1.5).
  To move the surface itself (relief on the outline, in exports), add the modifier {"type": "pattern_displacement",
  "values": {"strength": 1.5, "detail": 1}, "pattern": {"type": "noise_relief", "values": {...}}}; strength in mm. "covers": 1
  moves only the side a flat or round pattern faces (0 all sides, 2 the opposite side), so a plate keeps its width.
Group: {"id": 2, "kind": "group", "operation": {...}, "transform": {...}, "modifiers": [...], "children": [...]}
Children combine top to bottom: the first is the base, later ones are added, subtracted or intersected.
Rotation applies X, then Y, then Z. Primitives have their pivot at the centre of their base.
2D profiles (circle, rectangle, outline, ...) need one lift modifier (extrude, revolve, helix_sweep or
growing_spiral) to become a solid. growing_spiral makes shells and horns: "turns", "growth" (nautilus 3, snail 2, turret
shell 1.25), "climb", "axis_offset" (distance from the Z axis), "wall" (0 = solid), "tip" (turns that taper to a point),
"opening_curve" (degrees the sides of the opening reach further round than its outer edge; nautilus 14, 0 = straight).
The mask "inside" keeps a material layer to the inside of a hollow growing_spiral, e.g. the pearl lining of a shell.
The outline profile is a closed loop of 3 to 32 points, each [x, y, rounding]. Rounding -1 is smooth: the outline
  passes through the point without a corner, so smooth points trace curves (wing edges, blades). 0 (or [x, y]) is a
  sharp corner; r > 0 rounds the corner with an arc inside it that does not reach the point. E.g. a blade:
  "shape": {"type": "outline", "values": {"points": [[-8, 0, 0], [8, 0, 0], [12, 60, -1], [0, 80, -1], [-12, 60, -1]]}}
  with "modifiers": [{"type": "extrude", "values": {"height": 4, "centred": true}}]; centred puts half the thickness
  on each side of the profile plane, otherwise it grows along +Z. Revolve uses x as the distance from the Z axis and
  y as the height, so a vase outline is drawn on the x >= 0 side. A profile lies on XY; rotation_degrees [90, 0, 0]
  stands it upright on XZ (extruding towards -Y), [90, 0, -90] on YZ (extruding towards -X).
  Bezier curves: list indices in "bezier_handles" next to "values" mark entries as handles, not points. Two handles
  between two points make a cubic edge (each handle sets the direction at the point next to it), one a quadratic.
  A point with handles on both sides and rounding -1 keeps them in line (a tangent point), e.g. a corner at [20, -20]
  rounded off by handles: [..., [10, -29, 0], [20, -20, -1], [29, -11, 0], ...] with both handle indices listed.
add_shadowbox builds a shape from its front, side and top silhouettes (three extruded outlines, intersected).
A Skeleton ball is [x, y, z, radius, parent] or, posed, [x, y, z, radius, parent, rx, ry, rz]: the rotation (degrees,
  X then Y then Z) turns the balls hanging from it about it, so an arm bends at the elbow ball.
Animation: "animation": {"duration": 2, "loop": true, "tracks": [{"object": 1, "target": "position",
  "interpolation": "smooth", "keys": [[0, x, y, z], [1.5, x, y, z]]}]}, time in seconds. Targets: position, rotation,
  scale, shape.<parameter>, operation.<parameter>, modifier.<index>.<parameter> (0 = bottom of the stack),
  material.<layer>.<parameter> (0 = base layer), material.<layer>.amount and material.<layer>.mask.<parameter> (layers
  above the base), light.color, light.intensity, light.range, light.hotspot, light.falloff, light.softness (lights; spot
  angles in degrees), pose.<ball> (ball index from 0). A number
  parameter's key is [time, value, 0, 0]; a switch is on while its value is above 0.5. Use set_keys rather than writing it by hand;
  render_scene with time shows a moment, export_shadertoy writes a shader that plays it with iTime.
Use list_nodes for the node types and their parameters; omitted parameters take their defaults.
Validate after editing, then render and look at the images."""

server = MCPServer("isoform", instructions=INSTRUCTIONS)


def find_cli():
    configured = os.environ.get("ISOFORM_CLI")
    if configured:
        return Path(configured)
    candidates = [path for path in ROOT.glob(f"build*/src/cli/{EXE}") if path.is_file()]
    if not candidates:
        raise RuntimeError(f"isoform_cli not found; build it (python tools/build.py) or set ISOFORM_CLI")
    return max(candidates, key=lambda path: path.stat().st_mtime)


def run_cli(*arguments):
    """Runs the CLI with --json and returns its exit code and parsed output."""
    completed = subprocess.run(
        [str(find_cli()), *arguments, "--json"], capture_output=True, text=True, timeout=CLI_TIMEOUT_SECONDS
    )
    try:
        return completed.returncode, json.loads(completed.stdout)
    except json.JSONDecodeError:
        message = (completed.stdout + completed.stderr).strip()
        raise RuntimeError(message or f"isoform_cli failed with exit code {completed.returncode}")


def scene_file(scene_path, scene_json):
    """Returns a path to the scene: the given file, or the given JSON text written to a temporary file."""
    if scene_path:
        return Path(scene_path)
    if not scene_json:
        raise ValueError("give scene_path or scene_json")
    folder = Path(tempfile.gettempdir()) / "isoform_mcp"
    folder.mkdir(exist_ok=True)
    path = folder / "scene.json"
    path.write_text(scene_json, encoding="utf-8")
    return path


@server.tool()
def list_nodes(kind: str = "") -> list[dict]:
    """Lists the node types: primitive, profile, modifier, operation, material, mask, pattern (for a layer's bump or a
    pattern_displacement modifier).

    Each entry has the id to use as "type" in a scene, and its parameters with type, unit, default and range.
    kind: only nodes of this kind; empty for all.
    """
    _, nodes = run_cli("nodes")
    return [node for node in nodes if not kind or node["kind"] == kind]


@server.tool()
def validate_scene(scene_path: str = "", scene_json: str = "") -> dict:
    """Checks a scene: unknown node types, nodes of the wrong kind, misspelt parameter names, missing or
    repeated ids. Give a scene file path or the scene as JSON text. Returns {"ok": bool, "problems": [...],
    "colors": [...]}: every material and light colour with its object, layer and parameter, as stored ("linear") and
    as the sRGB "hex" a colour picker shows, to check that a colour is the one meant."""
    _, result = run_cli("validate", str(scene_file(scene_path, scene_json)))
    return result


@server.tool()
def render_scene(
    scene_path: str = "",
    scene_json: str = "",
    out_dir: str = "",
    views: str = "front,side,top,three_quarter",
    size: int = 512,
    grid: bool = False,
    matcap: str = "",
    matcap_tint: bool = False,
    time: float = -1.0,
    print_check: bool = False,
    turntable: int = 0,
    yaw: float = 0.0,
    pitch: float | None = None,
    frame: str = "",
    cost: bool = False,
    checker: bool = False,
    checker_size: float = 0.0,
    path_trace: int = 0,
    denoise: bool | None = None,
    camera: str = "",
    guides: str = "",
    size_reference: str = "",
    size_reference_part: int = 0,
    time_of_day: str = "",
) -> list:
    """Renders a scene with the editor's viewport renderer and returns the images.

    Views: front (from -Y), side (from +X), top (from +Z), three_quarter (perspective from front right, above),
    each framed tightly to the model; size is the longer image side in pixels, the other follows the model's shape.
    Also returns the PNG paths, the model's size in mm and any problems.
    Give a scene file path or the scene as JSON text. out_dir defaults to a temporary folder.
    grid: draw the 10 mm floor grid at Z = 0.
    matcap: colour every surface from a MatCap instead of lights and materials, which shows the form clearly and draws
    faster: clay_red, white_clay, grey_skin, dark_wax, chrome or toon. matcap_tint tints it with the material colours.
    time: for an animated scene, the moment to show in seconds (negative: the values as saved).
    time_of_day: "h:m:s" or "now", for parts that follow the clock (empty: the time saved in the scene).
    print_check: colour overhangs red and walls thinner than 0.8 mm blue (see check_print for numbers).
    turntable: instead of the views, draw one turn around the model in this many frames with one camera (for a
    turntable video); all paths are returned, but only four pictures, a quarter turn apart.
    yaw: turn the three_quarter view (and the turntable's start) about the vertical axis, in degrees.
    pitch: the three_quarter view's height above the horizon in degrees (left out: the default, about 27).
    frame: "x,y,z,x,y,z", a box in mm to frame instead of the model; the camera then stays put, so pictures of an
    animation at different times share one camera.
    cost: draw the render cost heat map instead (blue cheap, red expensive: scene evaluations per pixel, the same as
    the editor's Render cost shading) and report per view the evaluations per pixel and each part's share of the
    graphics card's time (per_part, per_top_part), to find what makes a scene slow.
    checker: draw the surface checker instead (the editor's Checker shading): squares laid out by each shape's
    surface coordinates, as row patterns follow them; red where stretched, blue where squeezed, seams yellow, a green
    dot where a part's rows start, dark grey for shapes without coordinates. checker_size: the square in mm (0: one
    that suits the model).
    path_trace: follow light from surface to surface with this many passes for a high quality picture, through the
    scene's camera when it has one; 32 is a draft, 256 a good picture. It takes seconds to minutes per view, so ask for
    one view and a small size. denoise: remove the grain that is left (needs at least 8 passes), so a draft of 16 to 64
    passes is usable; left out, the scene's own setting counts.
    camera: "eyex,y,z,targetx,y,z,angle,roll" (mm, degrees): a 16:9 picture from there, as place_on_golden_ratio
    returns it. Give one view then, since every view shows the same picture.
    guides: lines to judge the composition, drawn on a copy that is returned after each picture: golden, thirds, spiral
    (all four), spiral-lower-left, spiral-lower-right, spiral-upper-left, spiral-upper-right, separated by commas.
    size_reference: "bar" (a 1 m ruler, or 10 cm, 10 m, ... when that suits the picture better) or "hand" on that copy,
    as large as it would look beside size_reference_part, or without a part where the camera looks.
    """
    scene = scene_file(scene_path, scene_json)
    folder = Path(out_dir) if out_dir else Path(tempfile.gettempdir()) / "isoform_mcp" / "renders"
    options = ["--grid"] if grid else []
    options += ["--matcap", matcap] if matcap else []
    options += ["--matcap-tint"] if matcap_tint else []
    options += ["--time", str(time)] if time >= 0 else []
    options += ["--time-of-day", time_of_day] if time_of_day else []
    options += ["--print-check"] if print_check else []
    options += ["--turntable", str(turntable)] if turntable > 0 else []
    options += ["--yaw", str(yaw)] if yaw != 0.0 else []
    options += ["--pitch", str(pitch)] if pitch is not None else []
    options += ["--frame", frame] if frame else []
    options += ["--cost"] if cost else []
    options += ["--checker"] if checker else []
    options += ["--checker-size", str(checker_size)] if checker_size > 0.0 else []
    options += ["--path-trace", str(path_trace)] if path_trace > 0 else []
    options += ["--denoise", "on" if denoise else "off"] if denoise is not None else []
    options += ["--camera", camera] if camera else []
    options += ["--guides", guides] if guides else []
    options += ["--size-reference", size_reference] if size_reference else []
    options += ["--part", str(size_reference_part)] if size_reference_part > 0 else []
    _, result = run_cli("render", str(scene), "--out", str(folder), "--views", views, "--size", str(size), *options)
    content = [json.dumps(result, indent=1)]
    rendered = result.get("views", [])
    shown = rendered[:: max(1, len(rendered) // 4)] if turntable > 0 else rendered
    for view in shown:
        content.append(Image(path=view["path"]))
        if "guides" in view:
            content.append(Image(path=view["guides"]))
    return content


@server.tool()
def check_print(
    scene_path: str = "", scene_json: str = "", min_wall: float = 0.8, overhang: float = 45.0, resolution: float = 0.2
) -> dict:
    """Checks a scene for 3D printing: overhangs and thin walls.

    Overhangs are surfaces facing down more steeply than overhang degrees from the vertical (a wall is 0, a ceiling
    90) that do not rest on the build plate, which is the model's lowest point. Thin walls are where a ray straight
    into the model leaves it again within min_wall mm (both sides of a wall count). Returns the areas in mm2 and the
    patches, largest first, each with its area, centre and box (thin walls also the thinnest measurement).
    resolution is the sampling cell in mm; walls near it in thickness are measured roughly.
    render_scene with print_check shows the same in colour.
    """
    scene = scene_file(scene_path, scene_json)
    _, result = run_cli(
        "print-check", str(scene), "--min-wall", str(min_wall), "--overhang", str(overhang), "--resolution", str(resolution)
    )
    return result


@server.tool()
def sculpt_part(
    scene_path: str,
    part_id: int,
    out_path: str,
    brush: str = "standard",
    stroke: str = "",
    drag: str = "",
    radius: float = 5.0,
    strength: float = 0.5,
    falloff: str = "smooth",
    invert: bool = False,
    symmetry: str = "",
    resolution: float = 0.0,
    layer: str = "",
    layer_strength: float | None = None,
    layer_visible: bool | None = None,
    mask: str = "",
    mask_stroke: str = "",
    mask_erase: bool = False,
    color: str = "",
    paint: str = "",
    paint_stroke: str = "",
    paint_erase: bool = False,
) -> dict:
    """Sculpts a part like the editor's Sculpt tool and saves the result to out_path.

    A part or group that is not a sculpt object yet is converted first: its subtree is sampled into a grid of
    distances (resolution: mm between samples; 0 picks about 200 samples along the longest side).
    brush: standard, clay, inflate, smooth, move, flatten, pinch, dam (Dam Standard).
    stroke: world points "x,y,z;x,y,z;..." near the surface; dabs are placed along the line through them.
    drag: Move only, "x,y,z" in mm: grabs the surface at the first stroke point and pulls it by this offset.
    radius in mm, strength 0..1, falloff: smooth, sharp, flat, linear. invert digs in instead of building up.
    symmetry: any of "xyz", mirrors every dab across the part's own planes.
    layer: sculpt layer the stroke goes into, made when missing ("base" or empty: the sculpt itself, as before).
    A layer shows at strength 1 while it is sculpted; layer_strength (-1..2) and layer_visible are set after the
    stroke, so they also work without a stroke to weaken, exaggerate or hide a layer.
    mask (before the stroke, separated by ";", in order): invert, clear, blur, cavity, edges, facing:x,y,z (the surface
    facing that world direction). mask_stroke: world points along which a mask is painted with the brush's radius and
    strength (mask_erase: erased instead), also before the stroke. Masked parts are protected from the stroke.
    color: the paint colour, "#ff8800" or "srgb:255,136,0" as in a colour picker, or linear "r,g,b" (0..1, as a
    material colour is stored); the result's paint_color shows it as hex. paint: "fill" (the whole surface) or
    "clear". paint_stroke: world points along which color is painted with the brush's radius and strength
    (paint_erase: wiped off). Painting also runs before the stroke; masked parts keep their paint.
    Returns the grid size, the time taken, the number of dabs, the part's layers, masked_share and painted_share
    (0..1 of the surface). Render out_path with render_scene to see it.
    """
    arguments = ["sculpt", scene_path, "--part", str(part_id), "--out", out_path, "--brush", brush]
    arguments += ["--radius", str(radius), "--strength", str(strength), "--falloff", falloff]
    if resolution > 0:
        arguments += ["--resolution", str(resolution)]
    if symmetry:
        arguments += ["--symmetry", symmetry]
    for operation in filter(None, (part.strip() for part in mask.split(";"))):
        arguments += ["--mask", operation]
    if mask_stroke:
        erase = ["--invert"] if mask_erase else []
        arguments += erase + ["--mask-stroke", mask_stroke] + erase
    if color:
        arguments += ["--color", color]
    if paint:
        arguments += ["--paint", paint]
    if paint_stroke:
        erase = ["--invert"] if paint_erase else []
        arguments += erase + ["--paint-stroke", paint_stroke] + erase
    if invert:
        arguments.append("--invert")
    if layer:
        arguments += ["--layer", layer]
    if stroke:
        arguments += ["--stroke", stroke]
    if drag:
        arguments += ["--drag", drag]
    if layer and layer != "base":
        if layer_strength is not None:
            arguments += ["--layer-strength", str(layer_strength)]
        if layer_visible is not None:
            arguments += ["--layer-visible", "1" if layer_visible else "0"]
    _, result = run_cli(*arguments)
    return result


@server.tool()
def find_parts(search: str = "", group: str = "") -> dict:
    """Finds ready-made hard-surface parts (screws, bolts, nuts, washers, holes for them, ...) to add with add_part.

    search: words that must all fit the part's name, tags or group, or name a size: "allen m6", "nut", "washer".
    Empty lists every part. group: only this group; the answer lists the groups. Each part has its id, tags and
    parameters with defaults and choices; "asked_for" repeats the size named in the search. "cuts" marks holes: they are subtracted. "relief"
    marks patterns (knurl, honeycomb, vent slots, tread plate, rivets, panel lines, ...) that go on a shape. Prefer a part over
    building a screw or nut from primitives: it has real metric sizes and exports as a clean quad mesh.
    "own" marks the user's own parts (group "My Parts", see save_part): add_part takes their id too, with at and rotation only.
    """
    _, result = run_cli("parts", *search.split(), *(["--group", group] if group else []))
    return result


@server.tool()
def save_part(scene_path: str, part_ids: list[int], name: str = "") -> dict:
    """Saves objects of a scene as one of the user's own parts, to use again in other scenes with add_part.

    The part is a copy with modifiers, materials, paint and sculpts, without animation keys; several part_ids become one
    group. Placing it copies it again, so later changes touch no scene, and scenes open where the part is missing.
    A group is put down by the middle of its underside, a single shape by its own pivot. name: must not be taken; empty
    uses the name of the first object. Only save a part when the user wants to keep it: it shows in their Parts panel after the
    next start. Returns the part's id, name and file.
    """
    arguments = ["save-part", scene_path] + [text for part in part_ids for text in ("--part", str(part))]
    _, result = run_cli(*arguments, *(["--name", name] if name else []))
    return result


@server.tool()
def add_part(
    part: str,
    out_path: str,
    scene_path: str = "",
    settings: dict[str, str | float | bool] | None = None,
    at: str = "",
    rotation: str = "",
    name: str = "",
    after: str = "",
    on: str = "",
    start: str = "",
    end: str = "",
) -> dict:
    """Adds a ready-made part from find_parts to a scene and saves it to out_path.

    settings: parameters by name, e.g. {"size": "M6", "shaft_length": 16, "threaded": true}. outline_recess and outline_seam
    cut along, and raised_outline is a plate with, an outline of 3 to 32 points in mm: {"points": "x,y[,rounding];x,y[,rounding];..."}, rounding -1 smooth,
    0 or left out a sharp corner, r > 0 a rounded corner. at: "x,y,z" in mm,
    rotation: "x,y,z" in degrees. start and end: "x,y,z" each, for a rope or chain between two points instead of at and
    rotation; the rope gets the length for it, the chain the number of whole links that comes closest, and with the
    setting curve (degrees) it hangs down between them. Screws have their pivot where the head seats (countersunk: its flush top face) and
    point down -Z; nuts and washers stand on their pivot.
    Holes start at their pivot in the surface and point down -Z; a screw at the same place fits in. A hole cuts every
    shape above it in the same group, so add it right after the object to drill: after is the id of that object. scene_path: add to this scene; empty starts a new one.
    Patterns are relief for a shape: on is the id of that shape; settings takes the pattern's parameters and strength
    (mm outwards, negative cuts in; deeper than a plate goes through) and detail (as small as the pattern's edge width).
    On cylinders they run round the axis (wrap: Top, Front, Side or Round).
    Only the side a pattern faces moves; covers (All sides, Facing side, Opposite side) changes that. Without on they come on a sample shape.
    Returns the new object's id and name (with on: the id of that shape).
    """
    arguments = ["add-part"] + ([scene_path] if scene_path else []) + ["--type", part, "--out", out_path]
    for parameter, value in (settings or {}).items():
        text = ("on" if value else "off") if isinstance(value, bool) else str(value)
        arguments += ["--set", f"{parameter}={text}"]
    options = {"--at": at, "--rotation": rotation, "--name": name, "--after": after, "--on": on, "--from": start, "--to": end}
    for option, value in options.items():
        if value:
            arguments += [option, value]
    _, result = run_cli(*arguments)
    return result


@server.tool()
def add_shadowbox(out_path: str, front: str = "", side: str = "", top: str = "", scene_path: str = "", at: str = "") -> dict:
    """Adds a ShadowBox (as in ZBrush): the shape whose front, side and top silhouettes are the given outlines.

    It becomes a group of three extruded outline shapes, intersected, and is saved to out_path; edit or render it
    like any other scene. Points are "a,b[,rounding];a,b[,rounding];..." in world mm, rounding -1 smooth, 0 or left
    out a sharp corner, r > 0 a rounded corner: front is (x, z), side (y, z), top (x, y). A silhouette left empty
    keeps the default dome (about 40 mm wide, 45 mm high). scene_path: add to this scene; empty starts a new one.
    at: "x,y,z" for the group's position. Returns the group id and the ids of the three silhouette shapes.
    """
    arguments = ["shadowbox"] + ([scene_path] if scene_path else []) + ["--out", out_path]
    for name, value in (("--front", front), ("--side", side), ("--top", top), ("--at", at)):
        if value:
            arguments += [name, value]
    _, result = run_cli(*arguments)
    return result


@server.tool()
def auto_skeleton(scene_path: str, part_id: int, out_path: str, max_balls: int = 128, resolution: float = 0.0) -> dict:
    """Fits a Skeleton shape (balls joined by tapered links, like ZSpheres) to a part or group, so it can be posed.

    The skeleton goes right after the part, with its placement, operation and material, and the part is hidden.
    max_balls: at most this many balls (1 to 128). resolution: mm between distance samples; 0 picks about 200 along
    the longest side. Returns the new object id, the ball count and "overlap": the share of inside both the skeleton
    and the part among inside either (1 is a perfect fit; limbs fit well, flat plates poorly).
    The balls are in the scene file under the new object's "shape" values; edit them to pose the model.
    """
    arguments = ["auto-skeleton", scene_path, "--part", str(part_id), "--out", out_path, "--max-balls", str(max_balls)]
    if resolution > 0:
        arguments += ["--resolution", str(resolution)]
    _, result = run_cli(*arguments)
    return result


@server.tool()
def add_decal(
    scene_path: str,
    part_id: int,
    image_path: str,
    out_path: str,
    surface_part: int = -1,
    width: float = 50.0,
    at: str = "0,0",
    angle: float = 0.0,
    opacity: float = 1.0,
    projection: str = "surface",
    repeat: bool = False,
) -> dict:
    """Puts a picture (PNG, JPEG or BMP file) on a part like a sticker: a new material layer on top whose image is
    laid out by the part's surface coordinates and does not repeat. The layer keeps the look of the part's base layer,
    so the decal shares its gloss. The image is embedded in the scene.

    surface_part: the part of the surface it lies on, -1 for every part. With a Box Surface Map 0 is the +X side,
    1 -X, 2 +Y, 3 -Y, 4 top, 5 bottom; on a Skeleton 0 is the body and each limb has its own number (render_scene
    with checker=True shows them, get_surface_map with points tells the part under a point). width: mm. at: "u,v",
    mm across and up the surface from the part's middle. angle: degrees. Shapes written as code (the sports car) give
    no coordinates: call set_surface_map(mode="box") or mode="box_by_surface" first. projection: "surface" (the
    sticker), or "triplanar", "front" (XZ), "side" (YZ), "top" (XY) to lay the image out in space like the editor's
    image texture, which needs no Surface Map; repeat tiles the image. Returns the part, the index of the new layer
    and its placement; edit_decal changes or removes it later.
    """
    arguments = ["decal", scene_path, "--part", str(part_id), "--image", image_path, "--out", out_path]
    arguments += ["--surface-part", str(surface_part), "--width", str(width), "--at", at]
    arguments += ["--angle", str(angle), "--opacity", str(opacity)]
    arguments += ["--projection", projection, "--repeat", "on" if repeat else "off"]
    _, result = run_cli(*arguments)
    return result


@server.tool()
def edit_decal(
    scene_path: str,
    part_id: int,
    layer: int,
    out_path: str,
    image_path: str = "",
    surface_part: int | None = None,
    width: float | None = None,
    at: str = "",
    angle: float | None = None,
    opacity: float | None = None,
    projection: str = "",
    repeat: bool | None = None,
    remove: bool = False,
) -> dict:
    """Moves, resizes, turns or swaps the picture of a decal (or any image texture) already on a part, or removes it,
    like the image controls of a material layer in the editor. layer: the material layer index add_decal returned.

    Values left out stay as they are: image_path swaps the picture, surface_part (-1 every part), width (mm),
    at ("u,v" mm from the part's middle), angle (degrees), opacity (0..1), projection ("surface", "triplanar", "front",
    "side", "top") and repeat. remove takes the picture off; a layer above the base layer is removed with it.
    Returns the layer's placement afterwards.
    """
    arguments = ["decal", scene_path, "--part", str(part_id), "--layer", str(layer), "--out", out_path]
    arguments += ["--remove"] if remove else []
    arguments += ["--image", image_path] if image_path else []
    arguments += ["--surface-part", str(surface_part)] if surface_part is not None else []
    arguments += ["--width", str(width)] if width is not None else []
    arguments += ["--at", at] if at else []
    arguments += ["--angle", str(angle)] if angle is not None else []
    arguments += ["--opacity", str(opacity)] if opacity is not None else []
    arguments += ["--projection", projection] if projection else []
    arguments += ["--repeat", "on" if repeat else "off"] if repeat is not None else []
    _, result = run_cli(*arguments)
    return result


@server.tool()
def set_surface_map(
    scene_path: str,
    part_id: int,
    out_path: str,
    mode: str = "",
    tile: str = "",
    offset: str = "",
    rotation: float | None = None,
    fit: bool = False,
    fix_part: int | None = None,
    from_other_end: bool | None = None,
    reversed: bool | None = None,
    seam_turn: float | None = None,
    clear_fixes: bool = False,
    gizmo_position: str = "",
    gizmo_rotation: str = "",
    gizmo_size: str = "",
    bend: float | None = None,
    start_at: str = "",
    seam_at: str = "",
) -> dict:
    """Sets how patterns that follow a part's surface (Crochet, the surface checker, exported texture coordinates)
    lie on it, like 3ds Max's UVW Map, by adding or changing its Surface Map modifier.

    mode: from_shape (the shape's own parts, the default), planar, box, cylinder, sphere, along_curve,
    along_skeleton_limb or box_by_surface (like box, but each point takes the side its surface faces, so a car's bonnet
    maps from the top and not from the front); empty keeps the current one. A new map gets its gizmo around the part. tile: "u,v" repeats
    across the gizmo (or round and along each part). offset: "u,v" shares of one repeat. rotation: degrees about the
    mapping's axis (moves the seam). fit: put the gizmo around the part again. Shapes written as code (the sports car,
    the road tunnel) give no coordinates of their own; planar, box, cylinder or sphere give them some.
    Fixes on the surface, no UV editor: fix_part picks one of the map's parts (0 is a Skeleton's body), and for it
    from_other_end starts its rows at its other end, reversed sends them round the other way, seam_turn (degrees)
    turns its seam round the part, out of sight. clear_fixes drops all fixes first. Values left out stay as they are.
    Like the editor's Fix surface tool, start_at "x,y,z" (a world point on the part) starts the rows of the surface
    part under it at the end nearest it, and seam_at "x,y,z" turns that part's seam onto the point.
    gizmo_position "x,y,z" (mm, in the part's space), gizmo_rotation "x,y,z" (degrees) and gizmo_size "x,y,z" (mm)
    place the gizmo by hand, as dragging it in the editor does; bend (degrees) is how far along_curve bends its axis.
    Check the result with render_scene(checker=True). Returns the mode, the gizmo's position, rotation and size, the
    bend and the part fixes.
    """
    arguments = ["surface-map", scene_path, "--part", str(part_id), "--out", out_path]
    arguments += ["--mode", mode] if mode else []
    arguments += ["--tile", tile] if tile else []
    arguments += ["--offset", offset] if offset else []
    arguments += ["--rotation", str(rotation)] if rotation is not None else []
    arguments += ["--fit"] if fit else []
    arguments += ["--clear-fixes"] if clear_fixes else []
    arguments += ["--fix-part", str(fix_part)] if fix_part is not None else []
    arguments += ["--from-other-end", "on" if from_other_end else "off"] if from_other_end is not None else []
    arguments += ["--reversed", "on" if reversed else "off"] if reversed is not None else []
    arguments += ["--seam-turn", str(seam_turn)] if seam_turn is not None else []
    arguments += ["--gizmo-position", gizmo_position] if gizmo_position else []
    arguments += ["--gizmo-rotation", gizmo_rotation] if gizmo_rotation else []
    arguments += ["--gizmo-size", gizmo_size] if gizmo_size else []
    arguments += ["--bend", str(bend)] if bend is not None else []
    arguments += ["--start-at", start_at] if start_at else []
    arguments += ["--seam-at", seam_at] if seam_at else []
    _, result = run_cli(*arguments)
    return result


@server.tool()
def get_surface_map(scene_path: str, part_id: int, points: str = "") -> dict:
    """Reads a part's Surface Map without changing anything: its mode, the gizmo's position, rotation and size, the
    curve bend and its part fixes (per part: from_other_end, reversed, seam_turn_degrees).

    points: "x,y,z;x,y,z;..." world points on or near the part; for each the result lists where it lies on the
    surface: the surface part (the number fix_part and add_decal's surface_part take), "along" mm from that part's
    row start, its "part_length", "around" 0..1 round it from its seam, and the "ring" length in mm.
    """
    arguments = ["surface-map", scene_path, "--part", str(part_id)]
    arguments += ["--probe", points] if points else []
    _, result = run_cli(*arguments)
    return result


@server.tool()
def list_plugins(plugin_folder: str = "") -> dict:
    """Lists Isoform's compiled plugins (.dll/.so/.dylib), whether each is on, why one did not load, and the export
    formats each adds. plugin_folder: empty uses the plugins folder next to the program."""
    arguments = ["plugins"]
    if plugin_folder:
        arguments += ["--plugins", plugin_folder]
    _, result = run_cli(*arguments)
    return result


@server.tool()
def export_mesh(scene_path: str, out_path: str, format: str = "stl", resolution: float = 0.5, plugin_folder: str = "") -> dict:
    """Exports the scene's surface as a triangle mesh in millimetres: STL, or a format a compiled plugin adds
    (list_plugins shows their ids, e.g. "ply_points"). resolution: mm between samples (0.05 to 10).
    Returns the triangle count, whether the mesh is watertight, its size and any scene problems."""
    arguments = ["export", scene_path, "--out", out_path, "--resolution", str(resolution), "--format", format]
    if plugin_folder:
        arguments += ["--plugins", plugin_folder]
    _, result = run_cli(*arguments)
    return result


@server.tool()
def add_curve_tube(
    out_path: str,
    stroke: str,
    scene_path: str = "",
    radius: float = 2.0,
    end_scale: float = 1.0,
    spacing: float = 1.0,
    smoothing: int = 2,
    subtract: bool = False,
) -> dict:
    """Adds a tube along a stroke, like ZBrush's CurveTube: cables, veins, handles, horns; or a groove with subtract.

    stroke: world points "x,y,z;x,y,z;..." of the tube's middle line, at least two; put them on or just above a
    surface to lay the tube on it. radius in mm at the start, end_scale the end radius as a share of it (below 1
    tapers), spacing balls apart in radii, smoothing evens out a wobbly stroke. The tube is a skeleton shape whose
    balls form one chain. scene_path: add to this scene; empty starts a new one. Saves to out_path and returns the
    new object id and its ball count.
    """
    arguments = ["curve-tube"] + ([scene_path] if scene_path else []) + ["--out", out_path, "--stroke", stroke]
    arguments += ["--radius", str(radius), "--end-scale", str(end_scale), "--spacing", str(spacing)]
    arguments += ["--smoothing", str(smoothing)]
    if subtract:
        arguments.append("--subtract")
    _, result = run_cli(*arguments)
    return result


@server.tool()
def repeat_along_curve(
    scene_path: str,
    part_id: int,
    out_path: str,
    stroke: str,
    spacing: float = 10.0,
    scale: float = 1.0,
    end_scale: float = 1.0,
    lift: float = 0.0,
    smoothing: int = 2,
    keep_rotation: bool = False,
    subtract: bool = False,
) -> dict:
    """Puts copies of a part along a stroke on the surface, like ZBrush's Insert Multi Mesh curve: rivets, studs,
    scales, chain links, a row of holes with subtract.

    stroke: world points "x,y,z;x,y,z;..." on the model's surface, at least two. spacing in mm between copies, scale
    their size as a share of the part, end_scale the last copy's size as a share of the first, lift mm off the
    surface. Each copy stands on the surface (normals measured from the scene without the part) and turns along the
    stroke; keep_rotation keeps the part's own turn instead. The copies go into a new group; the part stays. Saves to
    out_path and returns the group id and the number of copies (at most 64; a longer stroke spreads them wider).
    """
    arguments = ["repeat-along", scene_path, "--part", str(part_id), "--out", out_path, "--stroke", stroke]
    arguments += ["--spacing", str(spacing), "--scale", str(scale), "--end-scale", str(end_scale), "--lift", str(lift)]
    arguments += ["--smoothing", str(smoothing)]
    if keep_rotation:
        arguments.append("--keep-rotation")
    if subtract:
        arguments.append("--subtract")
    _, result = run_cli(*arguments)
    return result


@server.tool()
def drop_to_ground(scene_path: str, part_ids: list[int], out_path: str = "", sink: float = 0.0) -> dict:
    """Puts parts on the ground without working out heights: each falls straight down until it touches what lies below it
    (uneven surfaces, other parts), or is lifted out of what it sits in.

    It uses the real shapes, turned and modified as they are. A group falls as one; parts of a stack stay on each other.
    Without anything below, the floor at z = 0 holds a part. sink: mm the parts are pressed into the ground, which hides
    the gap a stiff shape leaves on uneven ground. Without out_path it changes the scene file. Returns how far each part
    moved along Z and whether it rests on other objects or on the floor.
    """
    arguments = ["drop", scene_path, "--sink", str(sink)]
    for part_id in part_ids:
        arguments += ["--part", str(part_id)]
    arguments += ["--out", out_path] if out_path else []
    _, result = run_cli(*arguments)
    return result


@server.tool()
def scatter_parts(
    scene_path: str,
    part_ids: list[int],
    ground_id: int,
    out_path: str = "",
    count: int = 30,
    density: float = 0.0,
    min_size: float = 0.7,
    max_size: float = 1.3,
    turn: float = 360.0,
    tilt: float = 0.0,
    follow_slope: bool = True,
    max_slope: float = 50.0,
    spacing: float = 0.0,
    sink: float = 0.0,
    avoid_others: bool = True,
    seed: int = 1,
    as_field: bool = False,
    area: str = "whole",
    area_center: list[float] | None = None,
    area_size: list[float] | None = None,
    soft_edge: float = 0.0,
    brightness_variation: float = 0.0,
    hue_variation: float = 0.0,
    disorder: float = 0.85,
    ground_points: int = 33,
    patches: float = 0.0,
    patch_size: float = 100.0,
) -> dict:
    """Spreads copies of parts over the upper side of another part, each touching it: stones on sand, plants on a hill.

    count copies (at most 500), or with density above 0 that many per 100 x 100 mm of ground. min_size and max_size: the
    range of sizes as shares of the original. turn: random turn about the vertical, up to this many degrees; tilt: random
    lean. follow_slope lays copies along the slope (False keeps them upright). Ground steeper than max_slope degrees,
    places where other parts stand (avoid_others) and spacing mm between copies stay free. sink: mm a full-size copy
    is pressed into the ground. patches (0 to 1) gathers the copies in loose patches about patch_size mm wide: 0 spreads
    them evenly, 1 leaves the ground bare between the patches, as pebbles on a beach lie. The same seed gives the
    same arrangement. The copies are ordinary parts in a new group of patches. Without out_path it changes the scene file. Returns the group id and how many copies fitted.

    as_field makes one field by formula instead (the Scatter Field modifier): thousands of copies draw fast and export
    small, but none can be moved on its own and spacing does not apply. Use it above a few hundred copies and for
    Shadertoy. disorder: 0 in rows, 1 anywhere. A field lies on the ground as measured at ground_points places along each
    side of the area, so make it again after changing the ground. The returned number of copies is an estimate then.

    area: whole, rectangle or circle, with area_center [x, y] and area_size [width, depth] in world mm; over the last
    soft_edge mm the copies thin out. brightness_variation 0.2 makes each copy up to 20 percent brighter or darker,
    hue_variation turns its colours by up to that many degrees.
    """
    arguments = ["scatter", scene_path, "--on", str(ground_id), "--count", str(count), "--density", str(density)]
    for part_id in part_ids:
        arguments += ["--part", str(part_id)]
    arguments += ["--out", out_path] if out_path else []
    arguments += ["--min-size", str(min_size), "--max-size", str(max_size), "--turn", str(turn), "--tilt", str(tilt)]
    arguments += ["--follow-slope", "on" if follow_slope else "off", "--max-slope", str(max_slope)]
    arguments += ["--spacing", str(spacing), "--sink", str(sink), "--seed", str(seed)]
    arguments += ["--avoid-others", "on" if avoid_others else "off"]
    arguments += ["--field", "on" if as_field else "off", "--area", area, "--soft-edge", str(soft_edge)]
    arguments += ["--area-center", ",".join(str(value) for value in area_center)] if area_center else []
    arguments += ["--area-size", ",".join(str(value) for value in area_size)] if area_size else []
    arguments += ["--brightness-variation", str(brightness_variation), "--hue-variation", str(hue_variation)]
    arguments += ["--disorder", str(disorder), "--ground-points", str(ground_points)]
    arguments += ["--patches", str(patches), "--patch-size", str(patch_size)]
    _, result = run_cli(*arguments)
    return result


@server.tool()
def set_keys(
    scene_path: str,
    out_path: str,
    part_id: int = 0,
    target: str = "",
    keys: list[list[float | str]] | None = None,
    interpolation: str = "",
    clear: bool = False,
    duration: float = 0.0,
    loop: str = "",
    time_of_day: str = "",
) -> dict:
    """Animates a scene: sets keys on one value of one part and saves the result to out_path.

    target: position, rotation, scale (the part's transform), turn (degrees about the part's own Z axis, which also turns
    what connect_gears tied to it), shape.<parameter>, operation.<parameter>,
    modifier.<index>.<parameter> (index 0 is the bottom of the stack), material.<layer>.<parameter> (layer 0 is the
    base), material.<layer>.amount (how strongly a layer above the base covers the ones below, 0 to 1),
    material.<layer>.mask.<parameter> (a parameter of that layer's mask), light.color (a light's colour; 0 switches it
    off, above 1 makes it brighter), light.intensity, light.range (mm), light.hotspot and light.falloff (a spot light's
    cone, half angles in degrees), light.softness (mm) or pose.<ball> (a Skeleton ball's rotation, which turns the balls
    hanging from it; ball index from 0). keys: [[time, value], ...] for a number or
    [[time, x, y, z], ...] for a vector, time in seconds; a colour key may be [time, "#ff8800"] (or "srgb:255,136,0"),
    while [time, r, g, b] numbers are linear. interpolation: smooth (default for a new track), linear or
    step. clear removes the part's keys on that target first (all its keys when target is empty).
    duration (seconds, 0 keeps it) and loop ("on", "off", "" keeps it) set the whole animation's length and looping.
    time_of_day "h:m:s": what clock hands show in pictures, and where films start (see connect_gears clock_seconds).
    Returns the number of tracks and keys. Check the motion with render_scene(time=...) or export_shadertoy.
    """
    arguments = ["key", scene_path, "--out", out_path]
    if part_id > 0:
        arguments += ["--part", str(part_id)]
    if target:
        arguments += ["--target", target]
    for key in keys or []:
        arguments += ["--key", f"{key[0]}:" + ",".join(str(value) for value in key[1:])]
    if interpolation:
        arguments += ["--interpolation", interpolation]
    if clear:
        arguments.append("--clear")
    if duration > 0:
        arguments += ["--duration", str(duration)]
    if loop:
        arguments += ["--loop", loop]
    if time_of_day:
        arguments += ["--time-of-day", time_of_day]
    _, result = run_cli(*arguments)
    return result


@server.tool()
def connect_gears(
    scene_path: str,
    part_id: int,
    driven_by: int = 0,
    kind: str = "mesh",
    angle: float | None = None,
    offset: float | None = None,
    flip: bool = False,
    out_path: str = "",
    clock_seconds: float = 0.0,
    ticks_per_second: float = 0.0,
    swing: float = 200.0,
) -> dict:
    """Lets one part turn another: gear trains, wheels on a common axle, clock hands. The relation stays in the scene.

    kind "mesh": part_id is a gear (a shape with teeth and gear_module, e.g. spur_gear) whose teeth run in those of the
    gear driven_by. It moves to the right distance, takes the driver's module and turns the other way by the ratio of the
    tooth counts. angle: degrees round the driver where it sits. kind "axle": part_id (any part or group) sits on the
    axle of driven_by and turns with it; angle: how it points while the first wheel is at turn 0. offset: mm along the driver's axle. Left
    out, angle and offset come from where the part stands. flip turns it to face the other way along the axle.
    kind "escapement": part_id is an escape_anchor, driven_by an escape_wheel. The anchor takes its place and size from the
    wheel and rocks, and the wheel and its whole train run in ticks. kind "swing": part_id (a balance_wheel) swings with the
    ticks of the escape_anchor driven_by, swing degrees to each side, and stays where it is; a hairspring on its axle is
    wound by it. For a pendulum put a rod on the anchor's axle.
    clock_seconds (instead of driven_by): the time of day turns the part, one turn in this many seconds, clockwise seen
    from its +Z end: 43200 an hour hand, 3600 a minute hand, 60 a seconds hand, 86400 a globe. Model it as it stands at
    midnight. Gears and hands driven by it follow. ticks_per_second: 0 moves evenly, 1 jumps like a quartz clock. The
    Shadertoy export then shows the viewer's own time, pictures the time_of_day of set_keys or render_scene.
    driven_by 0 without clock_seconds sets the part free. Change tooth counts, modules or places later and the train follows by itself.
    To run it, animate only the first wheel: set_keys(part_id=<first wheel>, target="turn", keys=[[0, 0], [4, 360]],
    interpolation="linear"); films and the Shadertoy export turn the rest. Without out_path it changes the scene file.
    Returns how the part turns and "turns_per_turn_of_first_wheel" (negative: the other way round).
    """
    arguments = ["drive", scene_path, "--part", str(part_id)]
    if clock_seconds > 0:
        arguments += ["--clock", str(clock_seconds), "--ticks", str(ticks_per_second)]
    else:
        arguments += ["--swing", str(swing)] if kind == "swing" else []
        arguments += ["--by", str(driven_by), "--as", kind] if driven_by > 0 else ["--free"]
    arguments += ["--angle", str(angle)] if angle is not None else []
    arguments += ["--offset", str(offset)] if offset is not None else []
    arguments += ["--flip"] if flip else []
    arguments += ["--out", out_path] if out_path else []
    _, result = run_cli(*arguments)
    return result


@server.tool()
def add_wear(
    scene_path: str,
    parts: list[int],
    kind: str,
    out_path: str = "",
    amount: float | None = None,
    size: float | None = None,
    unevenness: float | None = None,
    seed: float | None = None,
) -> dict:
    """Makes parts look used: puts wear or dirt on top of their material, whatever the material is.

    kind, one layer each: worn_edges, worn_patches, scratches (rubbed matt, for wood, stone, ceramic, plastic);
    worn_edges_metal, worn_patches_metal, scratches_metal (paint worn down to metal); grime (dirt in hollows), streaks and
    rust_streaks (run down steep faces), dust, sand, snow (on what faces up). Sets of several layers: used, used_metal,
    neglected, neglected_metal. amount: 0 none to 1 everywhere it can be. size: of the pattern in mm, chosen from the
    part's size when left out; not for sets. unevenness: 0 regular to 1 patchy. seed: another number gives another pattern.
    The layers are normal material layers: change or remove them in the part's "material" list, where each has its mask
    with these values. Without out_path it changes the scene file. Returns the index of the first new layer per part.
    """
    arguments = ["wear", scene_path, "--kind", kind]
    for part in parts:
        arguments += ["--part", str(part)]
    arguments += ["--out", out_path] if out_path else []
    for option, value in (("--amount", amount), ("--size", size), ("--unevenness", unevenness), ("--seed", seed)):
        arguments += [option, str(value)] if value is not None else []
    _, result = run_cli(*arguments)
    return result


@server.tool()
def set_sky(
    scene_path: str,
    out_path: str = "",
    enabled: bool = True,
    sun_turn: float | None = None,
    sun_height: float | None = None,
    brightness: float | None = None,
    haze: float | None = None,
    clouds: float | None = None,
    cloud_variation: float | None = None,
    cloud_direction: float | None = None,
    cloud_stretch: float | None = None,
    horizon_clouds: float | None = None,
    blue: float | None = None,
    horizon_blue: float | None = None,
) -> dict:
    """Gives a scene a sky with a sun that lights it (outdoor pictures), changes the one it has, or turns it off.

    It shows in render_scene, the editor and path traced pictures, and replaces the studio backdrop. Values left out stay
    as they are. sun_turn: where the sun stands in degrees, 0 towards +X, 90 towards +Y (270 is behind the front view's
    camera). sun_height: degrees above the horizon; 5 is a sunset, 25 a late afternoon, 60 noon. brightness: 1 is normal.
    haze: 0 clear air to 1 a milky day. clouds: 0 none to 1 overcast. cloud_variation: every number (0 to 20) gives other
    clouds. cloud_stretch: 0 heaped to 1 long flat bands. cloud_direction: the way the bands run in degrees, 0 along X, 90
    along Y; it turns all clouds. horizon_clouds: a separate bank of clouds low over the horizon, 0 none to 1 closed.
    blue: 0 natural to 1 the deepest blue. horizon_blue: 0 a pale horizon to 1 blue all the way down.
    Without out_path it changes the scene file. Returns the sky's values.
    """
    arguments = ["sky", scene_path, "--sky", "on" if enabled else "off"]
    arguments += ["--out", out_path] if out_path else []
    if sun_turn is not None or sun_height is not None:
        current = json.loads(Path(scene_path).read_text(encoding="utf-8")).get("picture", {}).get("sky", {})
        turn = sun_turn if sun_turn is not None else current.get("sun_turn", 225.0)
        height = sun_height if sun_height is not None else current.get("sun_height", 40.0)
        arguments += ["--sun", f"{turn},{height}"]
    arguments += ["--sky-brightness", str(brightness)] if brightness is not None else []
    arguments += ["--sky-haze", str(haze)] if haze is not None else []
    arguments += ["--clouds", str(clouds)] if clouds is not None else []
    arguments += ["--cloud-variation", str(cloud_variation)] if cloud_variation is not None else []
    arguments += ["--cloud-direction", str(cloud_direction)] if cloud_direction is not None else []
    arguments += ["--cloud-stretch", str(cloud_stretch)] if cloud_stretch is not None else []
    arguments += ["--horizon-clouds", str(horizon_clouds)] if horizon_clouds is not None else []
    arguments += ["--sky-blue", str(blue)] if blue is not None else []
    arguments += ["--horizon-blue", str(horizon_blue)] if horizon_blue is not None else []
    _, result = run_cli(*arguments)
    return result


@server.tool()
def set_water(
    scene_path: str,
    out_path: str = "",
    enabled: bool = True,
    level: float | None = None,
    wave_height: float | None = None,
    wave_length: float | None = None,
    wave_turn: float | None = None,
    color: str = "",
    clear_depth: float | None = None,
    foam: float | None = None,
    splash: float | None = None,
    wave_stretch: float | None = None,
    stretch_turn: float | None = None,
    breaker_height: float | None = None,
    breaker_distance: float | None = None,
    breaker_gaps: float | None = None,
    breaker_lines: int | None = None,
    deep_color: str = "",
    deep_depth: float | None = None,
) -> dict:
    """Fills a scene with water up to a level (sea, lake, puddles), changes the water it has, or turns it off.

    The ground and whatever else lies below the level show through; the water is no object, so nothing is hidden or cut.
    Values left out stay as they are; lengths are mm. level: height of the calm surface. wave_height: crests above the
    level, at most 0.08 of wave_length. wave_turn: where the waves run in degrees, 0 towards +X, 90 towards +Y. color:
    what something white looks like through clear_depth of water, as "#ff8800"; more clear_depth is clearer water. foam:
    how far foam reaches from whatever the water touches. splash: how far things are wet above the waves.
    wave_stretch: how many times longer the waves are along stretch_turn degrees (0 along X), 1 to 20; 4 is long flat
    swell. breaker_height: waves that break in a white line following the shore, 0 for none; breaker_distance is from
    the shore to the first of breaker_lines (1 to 4) lines, breaker_gaps how much of them is missing (0 to 1).
    deep_color takes over with depth, fully from deep_depth on; deep_depth 0 keeps one colour. It looks best with a sky (set_sky). Without out_path it changes the scene file. Returns the water's values.
    """
    arguments = ["water", scene_path, "--water", "on" if enabled else "off"]
    arguments += ["--out", out_path] if out_path else []
    current = json.loads(Path(scene_path).read_text(encoding="utf-8")).get("picture", {}).get("water", {})

    def number_list(option: str, *values: tuple[str, float | None, float]) -> list[str]:
        """One option made of several values; those left out keep the scene's value, or the default without one."""
        if all(value is None for _, value, _ in values):
            return []
        return [option, ",".join(str(current.get(name, default) if value is None else value) for name, value, default in values)]

    arguments += number_list(
        "--waves", ("wave_height", wave_height, 20.0), ("wave_length", wave_length, 1500.0), ("wave_turn", wave_turn, 90.0)
    )
    arguments += number_list("--wave-stretch", ("wave_stretch", wave_stretch, 1.0), ("stretch_turn", stretch_turn, 0.0))
    arguments += number_list(
        "--breaker",
        ("breaker_distance", breaker_distance, 1500.0),
        ("breaker_height", breaker_height, 0.0),
        ("breaker_gaps", breaker_gaps, 0.4),
        ("breaker_lines", breaker_lines, 1),
    )
    arguments += ["--deep-color", deep_color] if deep_color else []
    arguments += ["--deep-depth", str(deep_depth)] if deep_depth is not None else []
    arguments += ["--water-level", str(level)] if level is not None else []
    arguments += ["--water-color", color] if color else []
    arguments += ["--clear-depth", str(clear_depth)] if clear_depth is not None else []
    arguments += ["--foam", str(foam)] if foam is not None else []
    arguments += ["--splash", str(splash)] if splash is not None else []
    _, result = run_cli(*arguments)
    return result


@server.tool()
def place_on_golden_ratio(
    scene_path: str, part_id: int, crossing: str = "lower-left", horizon: str = "upper", camera: str = "", out_path: str = ""
) -> dict:
    """Composes a picture: turns and moves the scene's camera so a part's middle sits on a crossing of the golden ratio
    lines (38% and 62% of the picture). No object moves; the part is seen from the same side and distance as before.

    crossing: lower-left, lower-right, upper-left or upper-right. horizon: put it on the "upper" or "lower" golden ratio
    line, or "keep" the camera as steep as it is. camera: where to start from, "eyex,y,z,targetx,y,z,angle,roll" (mm,
    degrees); without it the scene's camera, or a view that frames the part. The camera is stored in the scene file (or
    out_path), where path traced pictures use it. Returns {"ok", "problem", "camera"}: give camera to render_scene, with
    guides="golden" to check the result.
    """
    arguments = ["place-camera", scene_path, "--part", str(part_id), "--crossing", crossing, "--horizon", horizon]
    arguments += ["--camera", camera] if camera else []
    arguments += ["--out", out_path] if out_path else []
    _, result = run_cli(*arguments)
    return result


@server.tool()
def undo_scene(scene_path: str, steps: int = 1, list_only: bool = False) -> dict:
    """Takes back changes the tools made to a scene file. Every tool that overwrites a scene (sculpt_part, set_keys,
    connect_gears, set_surface_map, add_decal, edit_decal, add_shadowbox, auto_skeleton, add_curve_tube, repeat_along_curve,
    drop_to_ground, scatter_parts) first keeps the old file in a .isoform-history folder next to it, the last 10 versions.

    steps: how many changes to take back (1: the last one). The replaced file is kept as <name>.undone in that folder,
    so an undo can be taken back by hand. list_only: change nothing, only list the earlier versions.
    Returns restored_steps, earlier_versions (steps back and path, newest first) and replaced_version_kept_at.
    """
    arguments = ["undo", scene_path, "--steps", str(steps)]
    arguments += ["--list"] if list_only else []
    _, result = run_cli(*arguments)
    return result


@server.tool()
def export_shadertoy(
    scene_path: str = "",
    scene_json: str = "",
    out_path: str = "",
    camera_target: str = "",
    camera_distance: float = 0.0,
    yaw: float | None = None,
    pitch: float | None = None,
    path_trace: bool = False,
) -> dict:
    """Writes the scene as one Shadertoy image tab (GLSL); an animated scene plays its keys with iTime, and parts that
    follow the clock show the viewer's own time.

    camera_target "x,y,z" in mm and camera_distance in mm frame the view (empty and 0 frame the whole scene); yaw 0
    looks from the front (-Y), pitch tilts down from above (default 35 and 25). With none of the four it looks through
    the scene's picture camera, if it has one. Sculpt objects cannot go to Shadertoy and are left out.
    path_trace follows light as the high quality pictures do; the picture gets cleaner while it runs. It needs two tabs:
    the returned path is Buffer A, <name>_image.glsl beside it is Image, and both read Buffer A on iChannel0.
    out_path defaults to a temporary file. Returns the path, whether the scene is animated and any problems.
    """
    scene = scene_file(scene_path, scene_json)
    path = out_path or str(Path(tempfile.gettempdir()) / "isoform_mcp" / "shadertoy.glsl")
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    arguments = ["shadertoy", str(scene), "--out", path]
    arguments += ["--path-trace"] if path_trace else []
    arguments += ["--yaw", str(yaw)] if yaw is not None else []
    arguments += ["--pitch", str(pitch)] if pitch is not None else []
    if camera_target:
        arguments += ["--camera-target", camera_target]
    if camera_distance > 0:
        arguments += ["--camera-distance", str(camera_distance)]
    _, result = run_cli(*arguments)
    return result


def retopology_arguments(
    budget, tolerance, local_error, profile_segments, crease_angle, relaxation_passes, merged, combine_materials, weld_pieces
):
    """The command line options for the retopology settings that were given; the command line picks the others."""
    arguments = []
    for option, value in (
        ("--budget", budget),
        ("--tolerance", tolerance),
        ("--error", local_error),
        ("--segments", profile_segments),
        ("--crease", crease_angle),
        ("--passes", relaxation_passes),
    ):
        arguments += [option, str(value)] if value is not None else []
    arguments += ["--merged"] if merged else []
    arguments += ["--combine-materials"] if combine_materials else []
    arguments += ["--weld"] if weld_pieces else []
    return arguments


@server.tool()
def export_asset(
    scene_path: str = "",
    scene_json: str = "",
    part_id: int = 1,
    out_path: str = "",
    texture_size: int = 1024,
    cell_size: float = 0.5,
    auto_unwrap: bool = False,
    padding: int = 4,
    mirror_uvs: bool = False,
    uv_layout_path: str = "",
    method: str = "",
    budget: int | None = None,
    tolerance: float | None = None,
    local_error: float | None = None,
    profile_segments: int | None = None,
    crease_angle: float | None = None,
    relaxation_passes: int | None = None,
    merged: bool = False,
    combine_materials: bool = False,
    weld_pieces: bool = False,
) -> dict:
    """Exports one part as a textured game asset: retopologized mesh, UV charts and baked texture maps.

    The maps are baked from the part's field: colour (material mixed with sculpt paint), tangent-space normal, and
    ambient occlusion / roughness / metallic in one image (R, G, B, as glTF reads them), and a curvature map (mid grey
    flat, lighter convex, darker concave). out_path ending in .glb writes one binary glTF 2.0 file (metres, Y up,
    textures embedded) with <name>_curvature.png next to it; .obj writes OBJ + MTL + four PNGs next to it
    (millimetres, Z up). cell_size is the retopology sampling in mm: raise it for large parts. out_path defaults
    to a temporary .glb. Every object of the part is its own glTF node or OBJ object, named like the scene object
    (a repeated name gets a number; shapes blended into each other stay one mesh), and all of them share one texture
    sheet; merged writes one mesh. Returns the path, the objects, triangle, vertex and chart counts and the seconds
    taken.

    auto_unwrap lays the texture out like a hand unwrap: one chart per part (Skeleton limbs, body, head, each
    primitive), seams where they are least seen, every chart relaxed and packed with one texel density; the result
    adds the fill share and each chart's stretch (1.0 is none). padding keeps that many pixels round each chart,
    mirror_uvs lets parts mirrored across X = 0 share texels, uv_layout_path writes the charts coloured by stretch.
    It also counts mirrored_triangles and overlapping_triangles in the texture and lists in problems what would
    show mirrored or smeared in the bake (those, or a chart stretched more than 3 times); the file is still written.

    The mesh is made like retopologize_part, whose options it takes (left out: the command line's defaults): method
    (quads, fast, shape, adaptive), budget, tolerance, local_error, profile_segments, crease_angle, relaxation_passes,
    merged, combine_materials and weld_pieces, as the editor exports the mesh its Retopology panel made.
    """
    scene = scene_file(scene_path, scene_json)
    path = out_path or str(Path(tempfile.gettempdir()) / "isoform_mcp" / "asset.glb")
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    arguments = ["export-asset", str(scene), "--part", str(part_id), "--out", path, "--texture-size", str(texture_size),
                 "--resolution", str(cell_size)]
    if auto_unwrap:
        arguments += ["--auto-unwrap", "--padding", str(padding)]
        if mirror_uvs:
            arguments.append("--mirror-uvs")
        if uv_layout_path:
            arguments += ["--uv-layout", uv_layout_path]
    arguments += ["--method", method] if method else []
    arguments += retopology_arguments(
        budget, tolerance, local_error, profile_segments, crease_angle, relaxation_passes, merged, combine_materials, weld_pieces
    )
    _, result = run_cli(*arguments)
    return result


@server.tool()
def retopologize_part(
    scene_path: str,
    part_id: int,
    out_path: str,
    method: str = "quads",
    cell_size: float = 0.5,
    budget: int | None = None,
    tolerance: float | None = None,
    local_error: float | None = None,
    profile_segments: int | None = None,
    crease_angle: float | None = None,
    relaxation_passes: int | None = None,
    merged: bool = False,
    combine_materials: bool = False,
    weld_pieces: bool = False,
) -> dict:
    """Runs the editor's Retopology panel on a part or group and writes the quads and triangles to out_path (OBJ).

    method: quads (default: evenly sized quads along the form and its hard edges), or the older reductions fast,
    shape and adaptive, which leave a triangle mesh. relaxation_passes are smoothing passes for quads.
    With quads every object of a group (buttons, case, lid) is its own OBJ object, named like the scene object;
    shapes blended into each other stay one mesh. merged: one merged skin instead. combine_materials: join objects
    that share a material into one mesh (fewer draw calls). weld_pieces: join overlapping objects into one mesh with
    a strip of quads per seam.
    cell_size: mm between distance samples. budget: runtime triangles the objects share (a quad counts as two; 8000
    when left out). tolerance without a budget sizes each object instead: as many quads as keep it within tolerance
    percent of its size of its surface; turned parts become rings and repeated parts identical copies.
    local_error: mm the surface may move, for method adaptive only. An option the method cannot use is an error.
    profile_segments: segments around round profile parts; 0 picks them from each part's size and the quad size.
    Returns the objects (name, quads, runtime triangles) and the quad, triangle and runtime triangle counts. Render
    out_path with tools/retopology_views.py to see it.
    """
    arguments = ["retopology", scene_path, "--part", str(part_id), "--out", out_path, "--method", method]
    arguments += ["--resolution", str(cell_size)]
    arguments += retopology_arguments(
        budget, tolerance, local_error, profile_segments, crease_angle, relaxation_passes, merged, combine_materials, weld_pieces
    )
    _, result = run_cli(*arguments)
    return result


THEME_NAMES = {"dark": "Dark", "light": "Light", "follow_system": "Follow system"}
ACCENT_NAMES = ("Blue", "Teal", "Green", "Orange", "Pink", "Purple")
INTERFACE_SIZES = (85, 100, 115, 130, 150, 175, 200)


def editor_settings_file():
    """The editor's settings.json: next to the editor program (in a build folder, src/editor beside src/cli), or in
    ~/Library/Application Support/Isoform on macOS."""
    if sys.platform == "darwin":
        return Path.home() / "Library" / "Application Support" / "Isoform" / "settings.json"
    cli_folder = find_cli().parent
    editor_folder = cli_folder.parent / "editor"
    return (editor_folder if editor_folder.is_dir() else cli_folder) / "settings.json"


@server.tool()
def set_editor_appearance(theme: str = "", interface_size: int = 0, accent_color: str = "") -> dict:
    """Sets how the Isoform editor looks, like View > Appearance: theme "dark", "light" or "follow_system";
    interface_size in percent (85, 100, 115, 130, 150, 175 or 200); accent_color Blue, Teal, Green, Orange, Pink or
    Purple. Empty or 0 keeps a value. The editor reads it when it starts, and writes its own settings when it quits,
    so close the editor first. Renders and exports never depend on it. Returns the settings now saved."""
    path = editor_settings_file()
    settings = json.loads(path.read_text(encoding="utf-8")) if path.is_file() else {}
    if theme:
        if theme not in THEME_NAMES:
            raise ValueError(f"theme must be one of {', '.join(THEME_NAMES)}")
        settings["theme"] = THEME_NAMES[theme]
    if interface_size:
        if interface_size not in INTERFACE_SIZES:
            raise ValueError(f"interface_size must be one of {INTERFACE_SIZES}")
        settings["interface_scale"] = interface_size / 100
    if accent_color:
        if accent_color.capitalize() not in ACCENT_NAMES:
            raise ValueError(f"accent_color must be one of {', '.join(ACCENT_NAMES)}")
        settings["accent_color"] = accent_color.capitalize()
    path.write_text(json.dumps(settings, indent=3) + "\n", encoding="utf-8")
    return {"settings_file": str(path), **{key: settings.get(key) for key in ("theme", "interface_scale", "accent_color")}}


SHADING_NAMES = ("lit", "matcap", "cost", "checker")


@server.tool()
def set_editor_shading(shading: str) -> dict:
    """Sets how the Isoform editor's viewport shades the scene, like the Display list in its toolbar: "lit" (the
    scene's lights and materials), "matcap" (the MatCap last chosen) or "cost" (the render cost heat map: where the
    graphics card spends its time, with the most expensive parts listed) or "checker" (the surface checker: how
    patterns and textures lie on the surface). The editor reads it when it starts, and
    writes its own settings when it quits, so close the editor first. Returns the settings now saved."""
    if shading not in SHADING_NAMES:
        raise ValueError(f"shading must be one of {', '.join(SHADING_NAMES)}")
    path = editor_settings_file()
    settings = json.loads(path.read_text(encoding="utf-8")) if path.is_file() else {}
    settings["matcap_display"] = shading == "matcap"
    settings["cost_display"] = shading == "cost"
    settings["surface_check_display"] = shading == "checker"
    path.write_text(json.dumps(settings, indent=3) + "\n", encoding="utf-8")
    shown = ("matcap_display", "cost_display", "surface_check_display")
    return {"settings_file": str(path), **{key: settings.get(key) for key in shown}}


def main():
    server.run()


if __name__ == "__main__":
    sys.exit(main())
