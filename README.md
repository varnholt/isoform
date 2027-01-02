# Isoform

A 3D modeler in the spirit of Inigo Quilez's articles. Instead of a mesh of triangles, every shape is a small
formula that tells how far a point is from its surface (a signed distance field). That makes rounded blends,
cut-outs and endless detail cheap, and nothing is ever baked: you can go back and change any step.

You build models from simple shapes (box, sphere, cylinder, ...), combine them by adding, subtracting or
intersecting, and bend or shape them with modifiers. Then you export them to Shadertoy (one shader that draws
the scene), to STL in millimetres for 3D printing, or to glTF/OBJ with textures for games.

[![Isoform in 18 seconds: a sports car driving through a tunnel, the toy plane and the skeleton bear turning, the propeller spinning, a Shadertoy export and the handheld console](docs/images/demo.gif)](docs/images/demo.mp4)

Also as a [sharper video](docs/images/demo.mp4). Every frame comes from the scenes in `examples/`.

**Get it:** [itch.io](https://midnight-machine.itch.io/isoform) (Windows and Linux, pay what you want) or the
[GitHub releases](https://github.com/varnholt/isoform/releases).
**Try it in your browser:** [varnholt.github.io/isoform](https://varnholt.github.io/isoform/), nothing to install
(simpler shading than the desktop editor).

## Showcase

On the left the finished picture, path traced in Isoform. On the right the scene open in the editor, seen from the same
camera.

<table>
<tr>
<td width="33%"><a href="docs/images/showcase_sword_eclipse.jpg"><img src="docs/images/showcase_sword_eclipse.jpg" alt="A sword with a bronze crescent moon as its guard, a glowing sun in the middle and glowing stones down the split blade"></a></td>
<td width="33%"><a href="docs/images/showcase_sword_thorn.jpg"><img src="docs/images/showcase_sword_thorn.jpg" alt="A worn steel sword whose guard is a knot of twisted, thorny branches, with an ember glowing at the end of the handle"></a></td>
<td width="33%"><a href="docs/images/showcase_sword_raven.jpg"><img src="docs/images/showcase_sword_raven.jpg" alt="A curved sword held by a bronze raven's foot, with a wing of steel feathers"></a></td>
</tr>
</table>

<table>
<tr>
<td width="50%"><a href="docs/images/showcase_sword_thorn_close.jpg"><img src="docs/images/showcase_sword_thorn_close.jpg" alt="The thorny branches of the guard from close up, with splinters, fibres and thorns"></a></td>
<td width="50%"><a href="docs/images/editor_sword_thorn.png"><img src="docs/images/editor_sword_thorn.png" alt="The thorn sword open in the editor, with its parts in the scene list"></a></td>
</tr>
</table>

**Three swords**: Eclipse, Thorn and Raven, made entirely in Isoform with the shapes, modifiers and materials it comes
with. The branches of Thorn are bundles of strands, twisted and bent. Eclipse is an example scene
(`examples/sword_eclipse.isoform`); the other two hold sculpted parts and are large, so all three are
[a download of their own](https://github.com/varnholt/isoform/releases/download/v0.8.0/isoform-swords.zip) (about 35 MB).

<table>
<tr>
<td width="50%"><a href="examples/autobahn_tunnel.isoform"><img src="docs/images/showcase_autobahn_tunnel.jpg" alt="A sports car in a motorway tunnel, with motion blur and lens flares"></a></td>
<td width="50%"><a href="examples/autobahn_tunnel_breakdown.isoform"><img src="docs/images/editor_autobahn_tunnel.png" alt="The car and a piece of the tunnel as separate parts, open in the editor"></a></td>
</tr>
</table>

**Motorway tunnel**: 98 named objects and groups to take apart (`examples/autobahn_tunnel_breakdown.isoform`). The scene
of the picture (`examples/autobahn_tunnel.isoform`) has the whole tunnel; there the car and the tunnel are one custom
shape each, written as code.

<table>
<tr>
<td width="50%"><a href="examples/wristwatch_leather.isoform"><img src="docs/images/showcase_wristwatch_leather.jpg" alt="A wristwatch with a blue sunburst dial, a small seconds dial and a tan leather strap"></a></td>
<td width="50%"><a href="examples/wristwatch_leather.isoform"><img src="docs/images/editor_wristwatch_leather.png" alt="The same wristwatch open in the editor, with its parts in the scene list"></a></td>
</tr>
</table>

**Wristwatch** (`examples/wristwatch_leather.isoform`): the same scene on both sides. Case, dial, hands and strap are
ready-made watch parts from the library. It carries its own camera and lights:

    isoform_cli render examples/wristwatch_leather.isoform --out pictures --size 1600 --path-trace 500 --views front

For a watch made only with the ordinary tools, open [examples/wristwatch.isoform](examples/wristwatch.isoform): 60 named
objects with a running gear train behind the dial, and hands that show the time.

<table>
<tr>
<td width="50%"><a href="examples/australian_beach.isoform"><img src="docs/images/showcase_australian_beach.jpg" alt="A nautilus shell on a pale sand beach, with red rocks, seaweed and shallow water under a cloudy sky"></a></td>
<td width="50%"><a href="examples/australian_beach.isoform"><img src="docs/images/editor_australian_beach.png" alt="The beach open in the editor, with sand, pebbles, rocks and shell in the scene list"></a></td>
</tr>
</table>

**Australian beach** (`examples/australian_beach.isoform`): sand, pebbles, rocks, seaweed, shell, water and sky, all
made with the ordinary tools and named, so you can change it or build your own beach from it. The picture on the
left is from an earlier version of the scene, whose shell, rocks and sand were written as code; the two differ in details
such as the rocks. It is a heavy scene: the editor needs minutes to draw it.

Every picture below is an example scene you can open and change.

<table>
<tr>
<td width="25%"><a href="examples/toy_plane.isoform"><img src="docs/images/showcase_toy_plane.png" alt="The toy plane"></a><br><b>Toy plane</b>: primitives, modifiers, outlines, glass and material layers</td>
<td width="25%"><a href="examples/steam_deck.isoform"><img src="docs/images/showcase_steam_deck.png" alt="A handheld console"></a><br><b>Handheld console</b>: a rounded shell, sticks, trackpads and a screen image</td>
<td width="25%"><a href="examples/gameboy_sp.isoform"><img src="docs/images/showcase_gameboy_sp.png" alt="A folding handheld"></a><br><b>Folding handheld</b>: a hinged lid, buttons in recesses, image textures</td>
<td width="25%"><a href="examples/skeleton_bear.isoform"><img src="docs/images/showcase_skeleton_bear.png" alt="A crocheted teddy bear"></a><br><b>Bear</b>: a crocheted teddy on one Skeleton shape, ready to pose</td>
</tr>
<tr>
<td width="25%"><a href="examples/glass_demo.isoform"><img src="docs/images/showcase_glass_demo.png" alt="A glass dome on a wooden base"></a><br><b>Glass</b>: a glass dome over a cube on a wooden stand</td>
<td width="25%"><a href="examples/pokeball.isoform"><img src="docs/images/showcase_pokeball.png" alt="A red and white ball"></a><br><b>Ball</b>: a glossy shell, a black band and a button</td>
<td width="25%"><a href="examples/noise_demo.isoform"><img src="docs/images/showcase_noise_demo.png" alt="A sphere covered in dense, rocky surface noise"></a><br><b>Surface noise</b>: a rock from eight octaves of gradient noise</td>
</tr>
</table>

**On Shadertoy.** Export > Shadertoy writes the whole scene as one shader, animation included. Paste
[light_orbit.glsl](examples/shadertoy/light_orbit.glsl),
[material_switches.glsl](examples/shadertoy/material_switches.glsl) or
[stage_light.glsl](examples/shadertoy/stage_light.glsl) into a new Shadertoy and press Play.

<table>
<tr>
<td width="50%"><img src="examples/shadertoy/light_orbit.gif" alt="A light circling a ring and a ball"><br>A light circles the ring, keyed in the Timeline</td>
<td width="50%"><img src="examples/shadertoy/material_switches.gif" alt="Material colours and switches changing over time"><br>Material colours and on/off switches, keyed</td>
</tr>
</table>

**Pictures and films.** `isoform_cli render --path-trace` traces light from surface to surface: glowing materials
light their surroundings and shadows are soft. Camera keys, motion blur, haze and lens flares live in the scene
file (`animation.camera`, `picture`):

    isoform_cli render examples/autobahn_tunnel.isoform --out film --size 1280 --path-trace 256 --film 384,24

A draft with few passes is grainy; `--denoise on` (or Remove grain under Final picture, at the bottom of the Scene list) cleans it,
so 16 to 64 passes are enough to judge a picture:

    isoform_cli render examples/wristwatch.isoform --out draft --size 640 --path-trace 32 --views front --denoise on

**Sky and sun.** Outdoor scenes switch on a sky with Sky and sun, at the bottom of the Scene list (or Create > Sky and sun): sun
direction and height, brightness, haze and clouds. It lights the live view and path traced pictures, where the sun also
glints on water and metal. From the command line:

    isoform_cli sky scene.isoform --sun 225,30 --clouds 0.4

Cloud variation gives other clouds, cloud stretch goes from heaped ones to long flat bands, cloud direction turns them, and
horizon clouds adds a bank low over the horizon. Blue deepens the sky, horizon blue keeps it blue down to the horizon. A
summer day with heaped clouds, and an evening:

    isoform_cli sky scene.isoform --sun 200,50 --clouds 0.2 --horizon-clouds 0.7 --sky-blue 0.4 --horizon-blue 0.5
    isoform_cli sky scene.isoform --sun 140,7 --clouds 0.4 --cloud-stretch 0.6 --horizon-clouds 1 --cloud-variation 2

**Water.** With Water, below the sky in the Scene list (or Create > Water), a scene can be filled with water up to a level. The ground shows
through and sinks into the water's colour with depth, foam gathers where the water meets things, and whatever stands near
the waterline is wet:

    isoform_cli water scene.isoform --water-level 0 --waves 20,1500 --clear-depth 3000

For a beach, stretch the waves into long flat swell, let some of them break in a white line that follows the shore, and
give deep water a colour of its own:

    isoform_cli water scene.isoform --wave-stretch 4,0 --breaker 1500,40,0.4 --deep-color "#0b4f78" --deep-depth 900

**Composing a picture.** View > Display > Camera guides draws golden ratio lines, golden spirals, thirds and a 1 m ruler or a hand
for scale over the view. Place selected object moves the camera, never the scene, so the object sits on a golden ratio
crossing and the horizon on a line; Use this view stores the camera for path traced pictures. From the command line, the
lines go onto a copy of the picture:

    isoform_cli place-camera scene.isoform --part 3 --crossing lower-left --horizon upper
    isoform_cli render scene.isoform --out pictures --path-trace 64 --views front --guides golden,spiral-lower-left --size-reference hand --part 3

`--turntable 60` draws one turn around the model in 60 pictures, ready for ffmpeg.

## The editor

![The editor with the toy plane example](docs/images/toy_plane_editor.png)

Everything stays editable: a box subtracted from a cylinder and twisted is still a box with a size you can
change. Open `examples/toy_plane.isoform` to follow the steps below.

## Workflow

**Find your way.** Add things in the Create panel, pick them in the Scene list, change them in the Properties panel: its
pages are Shape, Modifiers and Material. The toolbar has what you need all the time; Find (Ctrl+F) runs everything else by
name and shows where it lives. The Timeline opens with Animate. Not sure how to
do something? Help > Show me how lists common tasks and walks you through one in your own scene.

**Build from primitives.** Pick one in the Create panel; its size and transform are number fields in the Properties panel.

![A tyre selected, its parameters in the Properties panel](docs/images/toy_plane_primitives.png)

**Stack modifiers.** A modifier changes a shape without destroying it: Stretch, Taper, Twist, Shell (hollow it out)
and many more. They stack on top of each other, and each can be switched off, reordered or removed at any time.

![The canopy with three modifiers in its stack](docs/images/toy_plane_modifier_stack.png)

**Draw an outline.** An Outline profile is drawn point by point in the viewport (Edit points), then extruded,
revolved or mirrored. Points can be smooth, rounded corners or Bezier handles.

![Editing the wing outline in the Top view](docs/images/toy_plane_outline.png)

**Block out with a skeleton.** For characters and animals: a Skeleton shape is a chain of balls joined by smooth,
tapered links, like ZBrush's ZSpheres. Drag a ball to grow an arm or a leg out of it; both sides can mirror each
other. The bear is one Skeleton of 14 balls, and the same balls later let you pose it.

![The bear's balls and links in the Front view](docs/images/skeleton_bear_balls.png)

**Build from silhouettes.** ShadowBox (Create panel, Structure) intersects a front, side and top outline, like
ZBrush's ShadowBox. The car in `examples/shadowbox_car.isoform` is three silhouettes.

![A car built from three silhouettes](docs/images/shadowbox_car.png)

**Turn any part into a skeleton.** Tools > Convert to skeleton fills a finished model with balls along every limb,
so something built from boxes or sculpted by hand can still be posed. The original stays hidden in the scene.

![The bear converted back into a skeleton: 69 balls](docs/images/auto_skeleton_bear.png)

**Draw on the surface.** Curve tube drags a tube across the model (cables, veins, horns), like ZBrush's CurveTube.
Repeat along curve lines up copies of a part along a stroke, such as rivets or scales.

**Put things on the ground.** Drop to ground lets the selected objects fall until they touch what lies below them, on
uneven ground too. Scatter spreads copies of them over another object: how many, how large, how far apart and how deep
they sink in, all over it or in a rectangle or circle with a soft edge, each copy with a slightly different colour if
you like. The copies are ordinary objects, up to 500 at a time. With **As one field** they are made by formula instead:
thousands of pebbles or tufts of grass draw fast and stay small in a Shadertoy export, but no copy can be moved on its
own, a large bump between two measured points of the ground is missed, and the field has to be made again after the
ground changed. From the command line:

    isoform_cli drop scene.isoform --part 4 --sink 1
    isoform_cli scatter scene.isoform --part 4 --part 5 --on 1 --count 80
    isoform_cli scatter scene.isoform --part 4 --part 5 --on 1 --field on --count 5000 --brightness-variation 0.2

![A tube drawn across the bear's chest with the Curve tube tool](docs/images/curve_tube_bear.png)

**Paint with material layers.** Materials are stacked like layers in an image editor. The bottom layer covers the
whole shape, and each layer above shows only where its mask allows: the plane's cream stripe is a second layer
limited to a band of height. A layer can also carry a picture, either projected through the shape or stuck on the
surface like a sticker (a decal).

![The hull's material layers in the Properties panel](docs/images/toy_plane_materials.png)

![Decals on a rally car: the number on both doors and the name on the roof](docs/images/decal_car.jpg)

**Bump and displacement.** Two ways to add fine surface detail such as stone grain or crochet stitches. A bump only
changes the shading, so the detail looks raised but the outline stays smooth and it costs almost nothing.
Displacement really moves the surface: the detail shows on the silhouette, casts shadows and is printed.

![A crochet ball with the bump only (left) and with Pattern Displacement added (right)](docs/images/crochet_bump_vs_displacement.jpg)

![The same Noise pattern as a bump (left, the outline stays round) and as Pattern Displacement (right, the outline gets bumpy)](docs/images/noise_bump_vs_displacement.jpg)

**Shading modes.** Draft (D) skips shadows so big scenes stay fast. MatCap (M) shows every surface in one neutral
studio look, which makes dents and bumps easy to judge. The render cost heat map colours the slow parts of a scene
red. The surface checker draws a checkerboard over every shape to show how patterns such as stitches will run;
where it looks wrong, the Fix surface tool lets you drag it straight on the model.

![Draft shading on the left, full shading on the right](docs/images/toy_plane_draft_vs_full.png)

![Full shading, the red clay MatCap, and white clay tinted with the materials](docs/images/toy_plane_matcap.png)

**Rock.** Four modifiers turn any shape into stone: Broken Faces splits it into flat faces with sharp edges, Rock Layers
into tilted, uneven layers with broken blocks, Rock Cracks and Weathered Pits do what their names say. Put them on in that
order and set each one's size; the other values are parts of that size. A material layer with the Rock Bands mask and
the same values as Rock Layers colours the layers. Put Limit to Area before any of them to keep them to one part of the
shape: a box or ball with a soft edge, whole or in patches. It counts until the next Limit to Area.

![A block of red layered sandstone made from a box](docs/images/rock_sandstone.png)

**Surface noise.** The Surface Noise modifier moves a surface by up to eight octaves of 3D noise, for skin or stone.

![A sphere covered in dense, rocky gradient noise](docs/images/surface_noise.png)

**Light the scene.** Sun, Omni and Spot lights, named and controlled as in 3ds Max. A scene without lights keeps the
built-in studio light.

![The Steam Deck lit by a sun, an omni and a rim spot](docs/images/steam_deck_lights.png)

![The same lights seen from above](docs/images/steam_deck_lights_top.png)

![The lights around the handheld, with the rim spot selected in the Properties panel](docs/images/steam_deck_lights_editor.png)

**Sculpt.** Tools > Convert to sculpt turns a part into a sculpt object. The brushes, layers, masks and paint follow
ZBrush (Standard, Clay Buildup, Inflate, Smooth, Move, Flatten, Pinch, Dam Standard).
The grooves on this raven's foot, part of one of the swords above, are strokes of the Dam Standard brush.

![A bronze raven's foot with deep grooves across its toes, and black claws](docs/images/sculpt_raven_foot.jpg)

![The foot selected in the editor, with the sculpt brushes in the Properties panel](docs/images/sculpt_raven_foot_editor.png)

**Textured assets.** Export > Textured asset retopologizes a part, unwraps it and bakes colour, normal, occlusion,
roughness, metallic and curvature maps into a .glb or .obj. See [docs/retopology.md](docs/retopology.md).

**Print kits.** Export > Prepare print plates lays the parts out on plates and writes one STL per part.

**Animate.** The Timeline works like 3ds Max's time slider: move to a time, change something, press Set key.
Transforms, shape and material values, lights and Skeleton poses can be keyed, and the Shadertoy export plays them.

![A spot light widens and dims while rust creeps up a metal ball](examples/shadertoy/stage_light.gif)

![The Timeline with the arm's keys, the arm selected in the Front view](docs/images/animation_timeline.png)

![The exported Shadertoy at 0, 0.5 and 1 second](docs/images/animation_demo.png)

**Gears and clockwork.** Select a gear and press Add gear beside it, or pick a driver under Gears and axles in the
Properties panel: the teeth run in each other at the right distance and ratio. Anything can sit on a wheel's axle, such as a
second gear, an arm or a clock hand. Turn once keys the first wheel, and the rest of the train follows, in films and in the
Shadertoy export too. Change a tooth count and the train moves back into mesh. To move a running train, group it and move
the group.

**Clocks that show the time.** Under Gears and axles, let The time of day turn a hand or the first wheel of a train: one
turn in 12 hours, an hour, a minute or any other time, evenly or in ticks. The editor shows the time of your computer, the
Shadertoy export the time of whoever looks at it, and pictures and films a time you set, so they can be repeated. Try it
with `examples/wristwatch.isoform`.

**Your own clock.** Dial Marks, Dial Numbers and Clock Hand are 2D shapes for any dial or gauge: extrude them. For a clock
that ticks, put an Escape Wheel on the last axle of the train and let an Escape Anchor be turned by it. The train then runs
in ticks. Put a rod on the anchor's axle for a pendulum, or let a Balance Wheel be turned by the anchor and set a
Hairspring on its axle.

**Spokes, belts and bracelets.** Spur Gear has Spokes and a Bevel for clock wheels and light machine gears. The Loop Array
modifier repeats a part, or a whole group, round a closed loop: model one link lying along X with its outside up, add the
modifier and set the two wheel radii and their distance. Copies sets how close the links sit. Roundness turns the straight
runs into an oval for a bracelet, Gap leaves room for a watch case, Narrowing tapers it. With Bend copies on and one copy as
long as the loop it makes a belt or a strap. Key Travel in the timeline and a track runs.

**For agents.** Almost every feature is also an `isoform_cli` command and a tool of the MCP server in
[tools/mcp](tools/mcp/README.md).

## Concepts

- **Scene tree.** Inside a group the first child is the base; each later one is added, subtracted or intersected.
- **Blend styles.** Every boolean can be sharp, smooth or chamfered, with its own radius. An added object can
  also heap up the ground it lies in: sand, snow or soil rises around it in a soft slope, sized in mm.
- **Modifier stack.** As in 3ds Max; groups have one too, so a twist can bend a whole assembly.
- **2D profiles** (circle, polygon, Outline, Text, ...) become solid through Extrude, Revolve, Helix Sweep or
  Growing Spiral (shells, horns: a coil that grows with each turn, solid or hollow).
- **Units.** Millimetres, Z up, as in 3ds Max and in slicers.

## Controls

| Action | Input |
| --- | --- |
| Orbit | Alt + middle mouse |
| Pan | Middle mouse, Shift + left mouse, the round handle under the view cube, two-finger scroll sideways or Shift + wheel |
| Zoom | Mouse wheel, Alt + right mouse |
| Select / Move / Rotate / Scale | Q / W / E / R |
| Nudge selection | Cursor keys (Shift x10, Ctrl x0.1), Page Up / Down for depth |
| Views | P perspective, T top, F front, L left, B bottom |
| Frame all / Frame selected | Z / Shift + Z |
| Find any command, shape or material | Ctrl+F |
| Measure / MatCap shading | M / Shift+M |
| Select all / Select none | Ctrl+A / Esc (also in the Edit menu) |
| Sculpt tool / brush size | C / [ and ] |
| Undo / Redo | Ctrl+Z / Ctrl+Y |
| Group / Duplicate | Ctrl+G / Ctrl+D |

The View menu also has image references to trace over, one, two or four viewports, and a light or dark theme.

## Adding your own nodes

Primitives, modifiers, materials and patterns are small GLSL files with a header that describes their parameters.
Put your own into a `nodes/` folder next to the program. See [docs/nodes.md](docs/nodes.md).

## Building

Needs CMake 3.25+, a C++23 compiler and an OpenGL 4.5 GPU. Dependencies are downloaded by CMake.

```
python tools/build.py            # configure and build into build/
python tools/build.py --test     # also run the core tests
```

The icons are Isoform scenes in `resources/icons`: open one, change it and draw all of them again with

```
python tools/build.py --target icons
```

The pictures land in `build/icons`, one folder per style and size, with an `overview_<style>.png` to look them over. The
ones the editor has built in are renewed in `resources/icons/sheets`; build the editor again to see them. This runs on the
CPU, so it needs no GPU. A scene has the groups `Light`, `Colour` and `Dark`, which take
their colours from `resources/icons/styles.json`.

The pictures on the tiles of the Create and Parts panels are in `resources/tiles`, one per shape. They have no colours, so
one picture serves every style. After a change to a shape the core tests name the pictures that are out of date; draw them
again with

```
python tools/build.py --target tiles
```

This needs a graphics card. Look at the new pictures and commit them together with `resources/tiles/keys.json`.

On Linux the Open and Save dialogs need `zenity` or `kdialog`. Frame timing is described in
[docs/profiling.md](docs/profiling.md).

## Layout

- `src/core` - scene, node library, shader generation, meshing, exporters (no window, no GPU)
- `src/gpu` - OpenGL loader, viewport raymarcher, volume sampler
- `src/editor` - the program (Dear ImGui)
- `src/plugins` - the C interface for compiled plugins and their loader
- `library` - built-in nodes, compiled into the program
- `shaders` - renderer code shared by the viewport and the Shadertoy export
- `tests` - core tests

## Roadmap

Planned work is kept as GitHub issues with the
[roadmap label](https://github.com/varnholt/isoform/issues?q=is%3Aopen+label%3Aroadmap).

## Credits

Many distance functions and operators follow Inigo Quilez's articles at iquilezles.org (MIT licensed
where code is given). Dear ImGui, ImGuizmo, ImGuiColorTextEdit, GLFW, GLM, nlohmann/json, Eigen and the Instant Meshes
remeshing core (external/instant-meshes) are used under their licenses.
The editor fonts are kept in external/ with their license texts: Inter, JetBrains Mono and Font Awesome Free
(SIL Open Font License 1.1), and the icon names from IconFontCppHeaders (zlib).
