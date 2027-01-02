# Isoform MCP server

Lets an agent build an Isoform scene as JSON and look at it without opening the editor.
It is a small Python server (stdio) around the `isoform_cli` program.

Tools:

- `list_nodes` - the node types (primitives, profiles, modifiers, operations, materials, masks) with their
  parameters, units, defaults and ranges.
- `validate_scene` - checks a scene for unknown node types, nodes in the wrong place, misspelt parameter names
  and missing or repeated object ids, and lists every material and light colour with its hex code.
- `undo_scene` - takes back the last change (or several) a tool made to a scene file, or lists the earlier versions.
- `render_scene` - renders front, side, top and three-quarter views with the editor's own viewport renderer and
  returns the images, their PNG paths, the model size in mm and any problems.
- `check_print` - checks a scene for 3D printing: overhangs that need support and walls thinner than a minimum,
  as areas and patches with their positions. `render_scene` with `print_check` colours them in the images.
- `sculpt_part` - converts a part to a sculpt object if needed and runs one brush stroke on it (any of the
  editor's eight brushes, with radius, strength, falloff, invert and symmetry), then saves the scene.
- `find_parts` - searches the ready-made parts (screws, nuts, washers) by name, tag, group or size.
- `add_part` - adds such a part with its size, length and position, or a rope or chain from one point to another, and
  saves the scene.
- `save_part` - keeps objects of a scene as one of the user's own parts; `find_parts` lists it and `add_part` copies it into other scenes.
- `add_shadowbox` - adds a ShadowBox: a shape built from its front, side and top silhouettes, and saves the scene.
- `auto_skeleton` - fits a Skeleton shape to a part or group so it can be posed, and saves the scene.
- `repeat_along_curve` - puts copies of a part along a stroke on the surface (rivets, studs, scales, a row of holes
  with `subtract`) into a new group, with spacing, scale, end scale, lift and smoothing, and saves the scene.
- `drop_to_ground` - lets parts fall until they touch what lies below them, uneven ground included, with an optional
  sink depth, and saves the scene.
- `scatter_parts` - spreads copies of parts over another part (stones on sand), by number or density, with a size
  range, random turn and tilt, spacing, sink depth and a seed, and saves the scene.
- `add_curve_tube` - adds a tube (or with subtract a groove) along a stroke of world points, and saves the scene.
- `set_keys` - animates a scene: keys on a part's position, rotation, scale, a shape, boolean or modifier parameter,
  or a Skeleton ball's pose, plus the animation's length and looping. `render_scene` takes a `time` to show a moment, and `turntable` draws one turn around the model; `yaw` and `pitch` move the three-quarter camera, and `frame` keeps one camera for every moment of an animation.
- `connect_gears` - lets one part turn another: a gear whose teeth run in the driver's teeth (right distance, module and
  ratio), or anything on the driver's axle. Animate the `turn` of the first wheel and the whole train follows.
  With `clock_seconds` the time of day turns a part, such as a clock hand or the first wheel of a clock.
  With `kind` `escapement` and `swing` an anchor makes the train tick and swings a balance wheel.
- `add_wear` - makes parts look used: worn edges, scratches, dirt, streaks, dust, sand or snow on top of any material.
- `set_sky` - gives a scene a sky with a sun that lights it, for outdoor pictures: sun direction and height,
  brightness, haze, clouds (heaped or in long bands, and a bank low over the horizon) and how blue it is.
- `set_water` - fills a scene with water up to a level: waves and long swell, white
  breaking lines along the shore, a shallow and a deep colour, clearness, foam and how far things are wet.
- `place_on_golden_ratio` - turns and moves the scene's camera so an object sits on a golden ratio crossing and the
  horizon on a line, without moving any object. `render_scene` takes the camera it returns, and with `guides` and
  `size_reference` also returns a copy of each picture with composition lines and a ruler or hand for scale.
- `export_shadertoy` - writes the scene as a Shadertoy image tab; an animated scene plays its keys with `iTime`, and
  clock hands show the viewer's time. It looks through the scene's picture camera unless told otherwise.
- `render_scene` with `path_trace` follows light from surface to surface for a high quality picture; `denoise` cleans the
  grain of a quick draft.
- `render_scene` with `cost` draws the render cost heat map and lists each part's share of the graphics card's time.
- `render_scene` with `checker` draws the surface checker: how patterns and textures lie on each shape.
- `set_surface_map` - adds or changes a part's Surface Map (from shape, planar, box, cylinder, sphere, along curve,
  along skeleton limb, box by surface; tile, offset, rotation), its gizmo fitted around the part or placed by hand
  (position, rotation, size, curve bend), and its fixes per part (rows start at the other end, go round the other
  way, seam turned). `start_at` and `seam_at` do what the Fix surface tool's click and seam drag do at a point.
- `get_surface_map` - reads a part's Surface Map and its part fixes; with `points` it tells which surface part lies
  under each point and where on it (along, around), the numbers `fix_part` and decals take.
- `add_decal` - puts a picture on a part like a sticker (a non-repeating image laid out by its surface coordinates),
  on every part of the surface or one side of a Box map or one limb of a Skeleton; `projection` and `repeat` lay it
  out in space instead, like the editor's image texture.
- `edit_decal` - moves, resizes, turns, swaps or removes a decal or image texture already on a part.
- `set_editor_shading` - switches the editor's viewport between lit, MatCap, the render cost heat map and the surface checker, like the
  Display list in its toolbar. The editor reads it when it starts, so close the editor first.
- `set_editor_appearance` - sets the editor's theme (dark, light, follow system), interface size and accent colour,
  like View > Appearance. The editor reads it when it starts, so close the editor first.
- `export_asset` - exports one part as a textured game asset (GLB or OBJ): retopologized mesh, UV charts and baked
  colour, normal, occlusion / roughness / metallic and curvature maps; `auto_unwrap` lays the charts out like a hand
  unwrap (with `padding`, `mirror_uvs` and a `uv_layout_path` picture of the charts); it takes the retopology
  options of `retopologize_part` (method, budget, error, ...).
- `export_mesh` - exports the scene's surface as a triangle mesh in mm: STL, or a format a compiled plugin adds.
- `list_plugins` - lists the compiled plugins, whether each loaded (and why not) and the export formats they add.
- `retopologize_part` - runs the Retopology panel (Quad Remesh by default) on a part or group and writes the
  quad-dominant mesh as OBJ, with its quad and triangle counts.

Scenes can be given as a file path or as JSON text. The server's instructions describe the scene format.

## Colours

Write colours as a colour picker shows them. A scene file, `sculpt_part`'s `color` and colour keys of `set_keys` take:

- `"#ff8800"` (or `"#f80"`): sRGB hex.
- `{"srgb": [255, 136, 0]}` in a scene file, `"srgb:255,136,0"` in a tool option: sRGB numbers, 0..255. When no
  number is above 1 they are read as 0..1 (`[1, 0.53, 0]`).
- `[0.6, 0.25, 0.03]` in a scene file, `"0.6,0.25,0.03"` or `"linear:0.6,0.25,0.03"` in a tool option: linear RGB
  0..1. This is how the editor saves colours, so every existing scene keeps its look. The same numbers look much
  lighter than in a colour picker: this "orange" shows as a pale yellow (#cb8930).

Scene files keep storing linear numbers: a colour given as hex is converted when the scene is read and saved as
numbers the next time a tool or the editor writes the file. `validate_scene`, `list_nodes` (`default_hex`) and
`sculpt_part` (`paint_color`) show colours as hex too.

## Undo

Every tool that overwrites a scene file (`sculpt_part`, `set_keys`, `add_wear`, `set_sky`, `set_water`, `place_on_golden_ratio`,
`connect_gears`, `set_surface_map`, `add_decal`, `edit_decal`, `add_shadowbox`, `auto_skeleton`, `add_curve_tube`, `repeat_along_curve`,
`drop_to_ground`, `scatter_parts`) first copies the old file into a
`.isoform-history` folder next to it. The last 10 versions are kept, per scene file. `undo_scene` puts the newest one
back (`steps` for more than one) and keeps the file it replaced there as `<name>.undone`. The editor does not use
this folder; it has its own undo.

## Setup

1. Build the program: `python tools/build.py` (it builds `isoform_cli` next to the editor).
2. Install the Python package: `python -m pip install -r tools/mcp/requirements.txt`
3. Register the server in Claude Code, from the repository folder:

       claude mcp add isoform -- python tools/mcp/isoform_mcp.py

   Use an absolute path to `isoform_mcp.py` to register it for other folders too (`--scope user`).

The server looks for `isoform_cli` in the `build*` folders of this repository and takes the newest one.
Set the `ISOFORM_CLI` environment variable to use another one.

## The command line tool alone

    isoform_cli render <scene> --out <folder> [--views front,side,top,three_quarter] [--size 512] [--grid] [--time s] [--json]
    isoform_cli nodes [--json]
    isoform_cli validate <scene|node.glsl> [--json]
    isoform_cli sculpt <scene> --part <id> --out <scene> [--brush standard] [--stroke "x,y,z;x,y,z"] [--drag x,y,z]
                [--radius 5] [--strength 0.5] [--falloff smooth] [--invert] [--symmetry xyz] [--resolution mm] [--color "#ff8800"] [--json]
    isoform_cli parts [<words> ...] [--group <name>] [--json]
    isoform_cli add-part [<scene>] --type <part> --out <scene> [--set size=M6 ...] [--at x,y,z] [--rotation x,y,z]
                [--from x,y,z --to x,y,z] [--name <name>] [--json]
    isoform_cli save-part <scene> --part <id> [--part <id> ...] [--name <name>] [--json]
    isoform_cli shadowbox [<scene>] --out <scene> [--front "x,z,r;..."] [--side "y,z,r;..."] [--top "x,y,r;..."]
                [--at x,y,z] [--json]
    isoform_cli auto-skeleton <scene> --part <id> --out <scene> [--resolution mm] [--max-balls 128] [--json]
    isoform_cli curve-tube [<scene>] --out <scene> --stroke "x,y,z;x,y,z;..." [--radius 2] [--end-scale 1]
                [--spacing 1] [--smoothing 2] [--subtract] [--json]
    isoform_cli key <scene> --out <scene> [--part <id> --target position --key 0:0,0,0 --key 2:0,0,40] [--interpolation smooth]
                [--clear] [--duration 2] [--loop on|off] [--json]
    isoform_cli undo <scene> [--steps 1] [--list] [--json]
    isoform_cli shadertoy <scene> --out <file.glsl> [--camera-target x,y,z] [--camera-distance mm] [--yaw 35] [--pitch 25] [--json]

`isoform_cli --help` lists every command and option.

It needs an OpenGL 4.5 driver; the window it opens stays hidden. The exit code is 1 when the scene has problems
or a view shows nothing (the images are still written), 2 for wrong arguments.
