"""MCP server (stdio) that lets an agent list Isoform's node types, check a scene and render it to images.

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
angles degrees, colours linear RGB 0..1.

{"format": "isoform-scene", "version": 1, "objects": [ ... ]}
Object (every object needs a unique positive "id" and an "operation"):
  {"id": 1, "name": "Body", "kind": "shape",
   "operation": {"type": "union"},                    how it combines with the siblings before it
   "shape": {"type": "sphere", "values": {"radius": 10}},
   "modifiers": [{"type": "taper", "values": {...}}],  bottom (on the shape) to top
   "transform": {"position": [x, y, z], "rotation_degrees": [x, y, z], "scale": [1, 1, 1]},
   "material": [{"look": {"type": "basic", "values": {"color": [0.8, 0.2, 0.1], "roughness": 0.4}}},
                {"look": {...}, "mask": {"type": "edges", "values": {...}}, "amount": 1, "space": "object"}]}
  A layer's "space" places its look and mask: "object" on the shape as placed, so modifiers such as elongate,
  twist or bend do not stretch the pattern; "follow_modifiers" stretches and bends it with the shape; "world"
  fixes it in the scene. A layer without "space" loads as "follow_modifiers" (older files keep their look), so
  write "space": "object" for patterned layers on modified shapes.
Group: {"id": 2, "kind": "group", "operation": {...}, "transform": {...}, "modifiers": [...], "children": [...]}
Children combine top to bottom: the first is the base, later ones are added, subtracted or intersected.
Rotation applies X, then Y, then Z. Primitives have their pivot at the centre of their base.
2D profiles (circle, rectangle, outline, ...) need one lift modifier (extrude or revolve) to become a solid.
The outline profile is a closed loop of 3 to 32 points, each [x, y, rounding]. Rounding -1 is smooth: the outline
  passes through the point without a corner, so smooth points trace curves (wing edges, blades). 0 (or [x, y]) is a
  sharp corner; r > 0 rounds the corner with an arc inside it that does not reach the point. E.g. a blade:
  "shape": {"type": "outline", "values": {"points": [[-8, 0, 0], [8, 0, 0], [12, 60, -1], [0, 80, -1], [-12, 60, -1]]}}
  with "modifiers": [{"type": "extrude", "values": {"height": 4, "centred": true}}]; centred puts half the thickness
  on each side of the profile plane, otherwise it grows along +Z. Revolve uses x as the distance from the Z axis and
  y as the height, so a vase outline is drawn on the x >= 0 side. A profile lies on XY; rotation_degrees [90, 0, 0]
  stands it upright on XZ (extruding towards -Y), [90, 0, -90] on YZ (extruding towards -X).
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
    """Lists the node types: primitive, profile, modifier, operation, material, mask.

    Each entry has the id to use as "type" in a scene, and its parameters with type, unit, default and range.
    kind: only nodes of this kind; empty for all.
    """
    _, nodes = run_cli("nodes")
    return [node for node in nodes if not kind or node["kind"] == kind]


@server.tool()
def validate_scene(scene_path: str = "", scene_json: str = "") -> dict:
    """Checks a scene: unknown node types, nodes of the wrong kind, misspelt parameter names, missing or
    repeated ids. Give a scene file path or the scene as JSON text. Returns {"ok": bool, "problems": [...]}."""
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
) -> list:
    """Renders a scene with the editor's viewport renderer and returns the images.

    Views: front (from -Y), side (from +X), top (from +Z), three_quarter (perspective from front right, above),
    each framed tightly to the model; size is the longer image side in pixels, the other follows the model's shape.
    Also returns the PNG paths, the model's size in mm and any problems.
    Give a scene file path or the scene as JSON text. out_dir defaults to a temporary folder.
    grid: draw the 10 mm floor grid at Z = 0.
    matcap: colour every surface from a MatCap instead of lights and materials, which shows the form clearly and draws
    faster: clay_red, white_clay, grey_skin, dark_wax, chrome or toon. matcap_tint tints it with the material colours.
    """
    scene = scene_file(scene_path, scene_json)
    folder = Path(out_dir) if out_dir else Path(tempfile.gettempdir()) / "isoform_mcp" / "renders"
    options = ["--grid"] if grid else []
    options += ["--matcap", matcap] if matcap else []
    options += ["--matcap-tint"] if matcap_tint else []
    _, result = run_cli("render", str(scene), "--out", str(folder), "--views", views, "--size", str(size), *options)
    content = [json.dumps(result, indent=1)]
    for view in result.get("views", []):
        content.append(Image(path=view["path"]))
    return content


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
    color: "r,g,b" (0..1, the same values as a material colour) for painting. paint: "fill" (the whole surface) or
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


def main():
    server.run()


if __name__ == "__main__":
    sys.exit(main())
