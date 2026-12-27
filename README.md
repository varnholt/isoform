# Isoform

A modeler for signed distance fields in the spirit of Inigo Quilez's articles. You build shapes from
primitives, booleans and a non-destructive modifier stack, then export them:

- to Shadertoy, as one self-contained shader
- to STL in millimetres, for 3D printing
- to glTF or OBJ with baked textures, as game assets

[![Isoform in 21 seconds: a sports car driving through a tunnel, the toy plane, the skeleton bear and the sculpted stone turning, the propeller spinning, a Shadertoy export and the handheld console](docs/images/demo.gif)](docs/images/demo.mp4)

The clip is also a [sharper video](docs/images/demo.mp4). Every frame of it comes from the example
scenes in `examples/`, drawn by `isoform_cli` and by the exported Shadertoy shaders. The tunnel drive is slowed down.

**Get it:** [itch.io](https://deceptus.itch.io/isoform) (Windows and Linux, pay what you want) or the
[GitHub releases](https://github.com/varnholt/isoform/releases). Open an example with File > Open.

**Try it in your browser:** [varnholt.github.io/isoform](https://varnholt.github.io/isoform/), nothing to
install. It runs in Chrome, Edge and Firefox. The page keeps the open scene in the browser's storage,
so a reload or a later visit continues where you left off ("Start over" in the note forgets it). The
browser viewport uses simpler shading than the desktop editor (no glass or shadows).

## Showcase

[![A sports car in a motorway tunnel, with motion blur and lens flares](docs/images/showcase_autobahn_tunnel.jpg)](examples/autobahn_tunnel.isoform)

**Motorway tunnel**: drawn in Isoform from `examples/autobahn_tunnel.isoform`. The car and the tunnel are one custom shape
each, written as code. How to make such pictures and films is described below.

[![The tunnel scene as separate parts, open in the editor](docs/images/tunnel_breakdown.png)](examples/autobahn_tunnel_breakdown.isoform)

**The same scene to take apart**: `examples/autobahn_tunnel_breakdown.isoform` builds it from 98 named objects and groups.
One wheel is mirrored into four, one spoke is repeated around the rim, and the tunnel is a short piece, cut open. Everything
is an ordinary shape except the car's body and windows, which stay custom shapes.

All of these are example scenes you can open, take apart and change. Each picture is one
`isoform_cli render`; scenes without lights of their own were lit with the toy plane's three lights.

<table>
<tr>
<td width="25%"><a href="examples/toy_plane.isoform"><img src="docs/images/showcase_toy_plane.png" alt="The toy plane"></a><br><b>Toy plane</b>: primitives, modifiers, outlines, glass and material layers</td>
<td width="25%"><a href="examples/steam_deck.isoform"><img src="docs/images/showcase_steam_deck.png" alt="A handheld console"></a><br><b>Handheld console</b>: a rounded shell, sticks, trackpads and a screen image</td>
<td width="25%"><a href="examples/gameboy_sp.isoform"><img src="docs/images/showcase_gameboy_sp.png" alt="A folding handheld"></a><br><b>Folding handheld</b>: a hinged lid, buttons in recesses, image textures</td>
<td width="25%"><a href="examples/skeleton_bear.isoform"><img src="docs/images/showcase_skeleton_bear.png" alt="A crocheted teddy bear"></a><br><b>Bear</b>: a crocheted teddy on one Skeleton shape, ready to pose</td>
</tr>
<tr>
<td width="25%"><a href="examples/glass_demo.isoform"><img src="docs/images/showcase_glass_demo.png" alt="A glass dome on a wooden base"></a><br><b>Glass</b>: a glass dome over a cube on a wooden stand</td>
<td width="25%"><a href="examples/sculpt_stone.isoform"><img src="docs/images/showcase_sculpt_stone.png" alt="A carved stone"></a><br><b>Sculpt</b>: a leaf carved into a stone with the sculpt brushes</td>
<td width="25%"><a href="examples/pokeball.isoform"><img src="docs/images/showcase_pokeball.png" alt="A red and white ball"></a><br><b>Ball</b>: a glossy shell, a black band and a button</td>
<td width="25%"><a href="examples/noise_demo.isoform"><img src="docs/images/showcase_noise_demo.png" alt="A sphere covered in dense, rocky surface noise"></a><br><b>Surface noise</b>: a rock from eight octaves of gradient noise</td>
</tr>
</table>

**On Shadertoy.** The Shadertoy export (Export menu or toolbar) writes the whole scene as one shader,
animation included. Three exported shaders are in `examples/shadertoy`: paste
[light_orbit.glsl](examples/shadertoy/light_orbit.glsl),
[material_switches.glsl](examples/shadertoy/material_switches.glsl) or
[stage_light.glsl](examples/shadertoy/stage_light.glsl) into the Image tab of a new
Shadertoy and press Play.

<table>
<tr>
<td width="50%"><img src="examples/shadertoy/light_orbit.gif" alt="A light circling a ring and a ball"><br>A light circles the ring, keyed in the Timeline</td>
<td width="50%"><img src="examples/shadertoy/material_switches.gif" alt="Material colours and switches changing over time"><br>Material colours and on/off switches, keyed</td>
</tr>
</table>

**High quality pictures and films.** With `--path-trace`, `isoform_cli render` follows light from surface to surface:
glowing materials light their surroundings, paint and glass reflect the scene, and shadows are soft. More passes remove
more grain. `examples/autobahn_tunnel.isoform` is a sports car in a motorway tunnel with four camera shots, motion blur,
haze and lens flares; the picture at the top of the showcase is one moment of it:

    isoform_cli render examples/autobahn_tunnel.isoform --out film --size 1280 --path-trace 256 --film 384,24

The camera is keyed in the scene file under `animation.camera`: each key has a `time`, an `eye`, a `target` and an `angle`
of view, and `cut` starts a new shot. `picture` holds exposure, haze, shutter time and lens flares. The editor keeps both
but cannot edit them yet, and its viewport still draws the quick shading. Of this example it shows the car on a piece of
road: a tunnel without an end does not fit in the box the viewport draws.

**A turntable of your own model.** `isoform_cli render <scene> --out <folder> --turntable 60` draws one
turn around the model in 60 pictures with one camera, so the model keeps its size; ffmpeg turns them
into a video: `ffmpeg -framerate 20 -i <folder>/<scene>_turntable_%03d.png turntable.mp4`.

## The editor

![The editor with the toy plane example](docs/images/toy_plane_editor.png)

Everything stays editable: a box that was subtracted from a cylinder and twisted is still a box with a
size you can change.

## Workflow

The toy plane in `examples/toy_plane.isoform` shows the common steps. Open it with File > Open to follow
along.

**Prepare a print kit.** Choose Export > Prepare print plates to lay out visible top-level
parts without moving the model. Choose a plate size and optionally split by base material,
then use Prepare all parts to refresh the preview. Surface patterns do not create separate
parts. The rectangles show each part's footprint bounds. Check thickness and overhang
warnings in your slicer, especially for details smaller than the sampling step.
Export to a new folder for one STL per part in millimetres, grouped by plate number.

**Build from primitives.** Every part starts as a primitive from the Create panel. Select one, in the
viewport or the Scene list, and its size and transform are number fields in the Modify panel: type a
value, drag it, or step it with the arrows. The tyre is a chamfered cylinder, 25 mm in radius.

![A tyre selected, its parameters in the Modify panel](docs/images/toy_plane_primitives.png)

**Stack modifiers.** The canopy bubble is an ellipsoid with Stretch, Taper and Shell on top. Add one
from Add modifier; each entry can be switched off, reordered or removed, and the shape below
stays editable.

![The canopy with three modifiers in its stack](docs/images/toy_plane_modifier_stack.png)

**Draw an outline.** The wing is an Outline profile with Extrude and Mirror. In the Top view, Edit
points shows its points as handles: drag a point, click the outline to add one, and set exact values,
smoothness and rounding in the point list.

![Editing the wing outline in the Top view](docs/images/toy_plane_outline.png)

**Block out with a skeleton.** A Skeleton shape (Create panel, Organic) is a tree of balls, like
ZBrush's ZSpheres: each ball hangs from a parent and a tapered link joins the two, blended by the
Blend radius. Edit balls in the Modify panel shows them over the model. Drag a ball to grow a child
out of it, or switch to Move or Radius (Ctrl and Shift do the same while dragging); the ring around
the picked ball always sizes it. X symmetry mirrors every edit across the object's X = 0 plane. The
ball list holds exact positions and radii, Add child and Delete. The crocheted bear in
`examples/skeleton_bear.isoform` is one Skeleton shape of 14 balls for body, head, arms and legs,
plus a muzzle, ears, nose and eyes in a Head group pivoting at the neck: give the group the same turn
as the neck ball and the face follows the head. The ears are Cup shapes (Create panel, More Shapes): a bowl
cut from a hollow ball with a rolled rim, as a crocheted ear is worked. Its rows run round the bowl, over the
rim and down the inside, so a row pattern is not stretched anywhere on it.

A Crochet material on a Skeleton is built part by part, as a crocheted toy is. The body runs from the root ball up
through its largest child; every other branch (an arm, a leg) is a part of its own that starts with a small ring at
its tip and is sewn on where it meets the body. Left and right limbs run round in mirror image, so both sides match.

![The bear's balls and links in the Front view](docs/images/skeleton_bear_balls.png)

**Build from silhouettes.** ShadowBox (Create panel, Structure) builds a shape from how it looks from
the front, the side and the top, like ZBrush's ShadowBox. It is a group of three Outline shapes, each
extruded straight through the model and intersected with the others. Select the ShadowBox and pick
Front, Side or Top in the Modify panel: that silhouette is selected and Edit points starts; draw it in
the matching view (F, L, T), for example over an image reference. Fit depths makes every extrusion
reach past the other two again after a silhouette grew a lot. The car in
`examples/shadowbox_car.isoform` is three silhouettes of 8, 6 and 4 points. Agents use
`isoform_cli shadowbox` or the `add_shadowbox` tool of the MCP server.

![A car built from three silhouettes](docs/images/shadowbox_car.png)

**Turn any part into a skeleton.** Edit > Convert to skeleton (also in the toolbar) fits a Skeleton
shape to the selected part or group, so a model built from primitives or sculpted can be posed ball by
ball. The fit is plain geometry: balls sit on the middle line of every limb, as thick as the limb
there, and a ball is only kept where the links between its neighbours would miss the shape. The
original stays in the scene, hidden, right above the new skeleton, and the log says how much of it
the skeleton covers. Round, limb-like shapes fit well; thin or flat parts such as wings turn lumpy (the bear: 69 balls,
84 % overlap, most of them on its thin, hollow ears). Agents use `isoform_cli auto-skeleton` or the `auto_skeleton` tool
of the MCP server.

![The bear converted back into a skeleton: 69 balls](docs/images/auto_skeleton_bear.png)

**Draw tubes on the surface.** The Curve tube tool (toolbar, next to Edit balls) works like ZBrush's
CurveTube: drag over the model and a tube follows the stroke, for cables, veins, handles or horns. Its
options set the radius, the end size (below 1 it tapers to a point), how far it lifts off the surface,
the spacing of its balls and how much the wobble of the hand is smoothed out; Subtract carves a groove
instead. The tube is a Skeleton shape whose balls form one chain, so Edit balls can reshape or pose it
later. Agents use `isoform_cli curve-tube` or the `add_curve_tube` tool of the MCP server.

![A tube drawn across the bear's chest with the Curve tube tool](docs/images/curve_tube_bear.png)

**Repeat a part along a stroke.** The Repeat along curve tool (toolbar, next to Curve tube) works like
ZBrush's Insert Multi Mesh curve: select a part, such as a rivet or a scale, then drag over the model.
Copies of the part line up along the stroke, each standing on the surface and turned along the stroke.
Circles show where they will go while you drag. The options set the spacing (in part sizes), the size,
an end size to let them shrink, a lift off the surface, smoothing, and whether they follow the curve or
keep the part's own rotation. Subtract carves them out, for a row of holes. The copies go into a new
group and stay ordinary objects. Agents use `isoform_cli repeat-along` or the `repeat_along_curve` tool
of the MCP server.

**Paint with material layers.** The hull is dark blue with a cream stripe: a second Basic layer masked
by height. Each layer has its own look, mask and Space. The Add layer and Material menus
show each preset on a sphere. The larger sphere in Modify previews all enabled layers together.
Hover to enlarge it, drag to rotate the view and double-click to reset.

![The hull's material layers in the Modify panel](docs/images/toy_plane_materials.png)

**Apply an image texture.** In Modify, select a material layer and expand **Image texture**.
Load a PNG, JPEG or BMP. Triplanar mapping blends three projections around the shape.
For a label, add a layer, choose Front, Side or Top and turn off Repeat. Adjust width and
offsets in millimetres, angle in degrees and opacity. Transparent pixels reveal the underlying
layer or the base material. A planar image projects through the object. Use a mask to limit it
to one face.

Images are embedded in the scene. The viewport supports 14 distinct images, each up to
16 MiB, 16 megapixels and 8192 pixels per side. Shadertoy and mesh exports omit image textures.

**Put a decal on it.** Projection **Surface (decal)** places the picture on the surface like a sticker, by the
shape's surface coordinates instead of straight through the object: it bends round a ball, a limb or a car's
flank and does not show through on the far side. Turn Repeat off, set Width, and Offset U and V move it across and
up the surface in mm from the middle of the part. On every part off picks one part: one side of a Box Surface
Map (0 +X, 1 -X, 2 +Y, 3 -Y, 4 top, 5 bottom), or one limb of a Skeleton. Shapes written as code, such as the
sports car, give no coordinates of their own: add a Surface Map (Box suits most objects) first. Several decals are
several layers. Agents use `isoform_cli decal` or the `add_decal` tool of the MCP server.

**Add a bump.** Expand **Bump** under a material layer and pick a pattern from the Patterns
library, for example Noise. It works like the bump map slot of a 3ds Max material: the pattern's relief catches the light
and its low parts darken (Shade), while the shape itself stays as it is. Strength is the relief height in
millimetres. A material can bring its own bump along when you pick it. Bump shows in the
viewport, the path tracer and Shadertoy exports; mesh exports leave it out. Scene files store it as the
layer's `"bump"`.

**Displace by a pattern.** The Pattern Displacement modifier (Surface) moves the surface itself by the same
patterns, like the Displacement slot of a 3ds Max material: the relief then shows on the outline, casts real
shadows and ends up in mesh exports. Pick the pattern in the modifier; Strength is how far the surface comes
out, Smallest detail how quickly the pattern can change (smaller is safer, but slower). Use it for coarse
relief and keep a bump for fine fuzz on top. Scene files store the pattern as the modifier's `"pattern"`.

**Crochet.** The Crochet material is matte cotton yarn whose colour drifts a little from stitch to stitch.
Picking it also puts the Crochet pattern in the layer's bump: single crochet worked in rings, as a crocheted
toy is made. Each row is a soft ridge of yarn; in it every stitch is a plump V whose legs meet at the bottom,
the Vs stack in columns that drift a little as the spiral climbs, and small holes sit between them where the
hook went in. The rows follow each shape's surface coordinates (see the Surface checker below), so on a
Skeleton every limb is worked from its own tip. For toys seen up close, add a Pattern Displacement modifier
with the same Crochet pattern as well: the stitches then stand out on the outline and cast real shadows, and
the bump adds the fine yarn on top. Keep both low, as real yarn is: the bear uses Strength 1.1 mm on the
modifier and 0.45 on the bump with 4.2 mm stitches; more turns the rows into stacked tubes in side light.

![A crochet ball with the bump only (left) and with Pattern Displacement added (right)](docs/images/crochet_bump_vs_displacement.jpg)

![The same Noise pattern as a bump (left, the outline stays round) and as Pattern Displacement (right, the outline gets bumpy)](docs/images/noise_bump_vs_displacement.jpg)

**Draft or full shading.** Draft shading (D) skips shadows and ambient occlusion and looks through
one glass layer. Full shading adds a small refractive shift through the glass.

![Draft shading on the left, full shading on the right](docs/images/toy_plane_draft_vs_full.png)

**Stored distances.** Once the scene stops changing for a moment, the viewport stores its distances.
Rays then skip quickly through empty space, so big scenes like the plane draw about twice as fast,
and close to surfaces every part is still computed exactly. Until the copy is made, and while you
drag, everything is computed exactly. `isoform_cli render` draws the same way; `--cost` shows a heat
map of where the drawing time goes, and `--exact` skips the stored copy, only as a check for tests
and comparisons.

If the graphics driver builds a wrong shader for a very large scene, the model shows magenta and
the viewport says so, instead of drawing it black. `isoform_cli render` then fails with a message.

**MatCap display.** The shading list in the toolbar, next to Draft, switches the viewport from Lit (the
scene's lights and materials) to a MatCap, as in sculpting apps: every surface takes its colour from a
picture of a lit ball, so the form reads the same in any scene. Pick one of six from their pictures: red
clay, white clay, grey skin, dark wax, chrome and toon. Tint with material colour keeps each part's colour
on the ball. M toggles it. Glass stays see-through: it shows as a faint layer of the MatCap with stronger
rims, and what lies behind it shows. MatCap skips shadows, occlusion and refraction, so big scenes draw
faster: the plane about 2.5 times faster than full shading. `isoform_cli render` takes `--matcap <name>` and `--matcap-tint`.
The pictures are drawn by `tools/make_matcaps.py`.

**Render cost heat map.** The same shading list, and View > Render cost heat map, colour every pixel by the
work it takes: blue for a few scene evaluations, over green and yellow to red for 4096 or more. A box in the
corner lists the parts that take the most of the graphics card's time (on macOS and in the browser, the most
computations), measured once a second. It shows where a scene is slow while you model; the cross in the box
turns it off. `isoform_cli render --cost` draws the same picture and writes the numbers.

**Surface checker.** Checker in the same shading list, and View > Surface checker, show how patterns and textures
lie on every shape: a checker laid out by each shape's surface coordinates, as a row pattern such as Crochet follows
them. Squares tint red where the pattern is stretched and blue where it is squeezed, seams show as thin yellow lines
and a green dot marks where a part's rows start. Shapes that do not give coordinates stay dark grey. The squares
suit the size of the scene; the box in the corner sets their size and its cross turns the checker off. Only the
viewport changes: renders and exports stay as they are. `isoform_cli render --checker [--checker-size <mm>]` draws
the same picture.

**Surface Map.** The Surface Map modifier (Modify panel, Surface) sets how patterns that follow the surface lie on a
shape, like 3ds Max's UVW Map. From shape (the default) keeps the shape's own parts and rows; Planar, Box, Cylinder,
Sphere and Along curve lay the pattern out from a gizmo, which also gives coordinates to shapes written as code, such
as the sports car; Along skeleton limb runs every limb of a Skeleton from where it joins towards its tip. Tile,
Offset and Rotation move the pattern; it keeps its own millimetres, so stitches stay the same size. A new map's gizmo
sits around the shape; Edit gizmo lets the Move, Rotate and Scale tools drag it while the pattern follows, and Fit to
shape puts it back. `isoform_cli surface-map <scene> --part <id> --mode box --out <scene>` and the MCP tool
`set_surface_map` do the same.

**Fix surface.** No UV editor: the Fix surface tool (toolbar and Tools menu) fixes how a part's rows lie right on the
model, and switches the viewport to the surface checker so the result shows at once. Click a part and its rows start
at the end nearest the click. Drag across it and the rows go the way you drag: along the part it sets where they
start, round it which way they go round. Grab a seam line and drag it, and the seam follows the mouse, out of sight.
The fixes are kept per part on the shape's Surface Map (one is added in From shape mode when it has none), listed in
the Modify panel while the tool is active, and stored in the scene file. `isoform_cli surface-map <scene> --part <id>
--fix-part 1 --seam-turn 90 --out <scene>` (also `--from-other-end on|off`, `--reversed on|off`, `--clear-fixes`;
without `--out` it only lists them) and the MCP tools `set_surface_map` and `get_surface_map` do the same.

![Full shading, the red clay MatCap, and white clay tinted with the materials](docs/images/toy_plane_matcap.png)

**Surface noise.** The Surface Noise modifier moves a surface in and out by 3D noise, for skin, stone or
cast textures without modelling them. Choose value, gradient or cell noise, a scale (the size of one noise
cell) and a strength in millimetres, up to eight octaves of finer detail, a roughness and a seed. Roughness
sets how strong each finer octave is: 0.5 gives soft bumps, around 0.6 a dense, rocky surface with fine
grain on top of larger lumps. A negative strength turns bumps into dents. `examples/noise_demo.isoform`
is a rock made this way: gradient noise, eight octaves, roughness 0.62.

![A sphere covered in dense, rocky gradient noise](docs/images/surface_noise.png)

**Light the scene.** The Lights section of the Create panel adds a Sun, an Omni or a Spot, named
after the standard lights of 3ds Max. A new light starts above the middle of the view and shines
straight down. Lights are scene objects: click their icon in the viewport or their row in the Scene
list, move them with W and aim a Sun or Spot with E. The Modify panel has the 3ds Max controls:
colour, multiplier, shadows with a soft shadow Size, and Range for lamps or Hotspot and Falloff for
a spot. A scene without lights keeps the built-in studio key and fill, so older scenes look the same.

![The Steam Deck lit by a sun, an omni and a rim spot](docs/images/steam_deck_lights.png)

![The same lights seen from above](docs/images/steam_deck_lights_top.png)

![The lights around the handheld, with the rim spot selected in the Modify panel](docs/images/steam_deck_lights_editor.png)

**Sculpt.** Select a part or group and choose Edit > Convert to sculpt, the toolbar button, or
Convert to sculpt in the Sculpt tool's options. The part is sampled into a grid of distances and
replaced by a sculpt object. It keeps its name, place in the tree, position and material. The grid
spacing is picked from the part's size (about 200 samples along its longest side); turn off
Automatic detail to set it yourself. The Modify panel shows the grid and can resample it later.

Then pick the Sculpt tool (C, or the hand in the Modify panel) and drag on the surface. The
brushes follow ZBrush: Standard, Clay Buildup, Inflate, Smooth, Move, Flatten, Pinch and Dam
Standard. The options set the radius (on the screen or in millimetres), strength, falloff,
Subtract and X, Y, Z symmetry. Hold Alt to subtract and Shift to smooth with any brush; [ and ]
change the size. The circle on the surface shows the brush. Each stroke is one undo step. The
grid grows when a stroke reaches its border.

Layers work as in ZBrush. Add a layer in the tool's Layers list and the next strokes go into it
instead of into the sculpt itself (the Base row). Each layer has an eye to show or hide it and a
strength: 0 leaves it out, 1 shows it as sculpted, 2 doubles it, below 0 turns it over. A layer
shows at strength 1 again while you sculpt on it. Merge moves the selected layer into the base as
it shows; Delete removes it with everything its strokes changed. Double-click a name to rename it.

Masks protect parts of the surface from the brushes, as in ZBrush. Set Drag to Mask (or hold
Ctrl in any mode) and drag to paint a mask; Alt erases it. Masked parts show dark blue in the
editor. Invert, Blur and Clear change the whole mask; Cavity masks the hollows, Edges the sharp
creases and ridges, and Facing view the surface that faces you. Masks are saved with the scene.

Paint puts colour on a sculpt, like ZBrush's Polypaint. Set Drag to Paint, pick a colour (the same
values as a material colour) and drag; Alt wipes the paint off. Fill paints the whole surface,
Clear paint removes it. The paint replaces the material's colour where it covers and keeps its
roughness, metal and the rest. Masked parts keep their paint. Paint is saved with the scene and
shows in renders. The Shadertoy export leaves sculpt objects out (with their paint), and STL has no
colour; a textured asset keeps it.

**Textured assets for games.** Export > Textured asset opens the Retopology panel. Select a part,
press Generate, then Export textured asset and pick a .glb or .obj name. Isoform unwraps the mesh and
bakes maps from the model itself: colour with sculpt paint, normal (carved detail the mesh lost
still shows), occlusion / roughness / metallic in one image, and curvature (lighter on edges, darker
in creases, for wear and dirt masks). A .glb holds everything but the curvature map, which lands
next to it; an .obj comes with an MTL and the maps as PNG files. Agents use
`isoform_cli export-asset` or the `export_asset` tool of the MCP server.

Sculpts are saved in the scene file, compressed. STL export, print plates and retopology work on
them. The Shadertoy export leaves them out and says so. `examples/sculpt_stone.isoform` is a
pebble with a carved leaf, made with Dam Standard and Clay Buildup. Agents can sculpt too, with
`isoform_cli sculpt` or the `sculpt_part` tool of the MCP server, layers, masks and paint included.

![Sculpting the stone: the brush palette, the brush circle on the surface](docs/images/sculpt_editor.png)

![The carved stone](docs/images/sculpt_stone.png)

**Animate.** The Timeline below the viewport plays the scene, like the time slider of 3ds Max. Drag
in its bar to move to another time, or press Play. To animate, select an object, move to a time,
change it (move, turn or scale it, or change a value of its shape or a modifier in the Modify panel)
and press Set key. Set key keys what you changed since the time last moved, plus everything of the
object that is animated already. A value's first key away from the start also keeps the old value
at 0 s, so the change plays from the start. A change without a key is lost when the time moves,
as in 3ds Max with Auto Key off. Delete key removes the selected object's keys at the shown time.
The list next to it picks how the object moves between keys: smooth eases in and out, linear keeps
an even speed, step jumps. Length and Loop set how long the animation runs and whether it starts
again. Keys are saved in the scene file. Material values (colour, roughness, ...), on/off switches
(they flip halfway between keys), a material layer's amount and mask values, and a light's place,
turn, colour, intensity, range, size and spot cone can be keyed too; the Shadertoy export plays all
of them. `examples/light_orbit.isoform`, `examples/material_switches.isoform` and
`examples/stage_light.isoform` (a spot light opening up while rust creeps up a ball) show this.

![A spot light widens and dims while rust creeps up a metal ball](examples/shadertoy/stage_light.gif)

A Skeleton can be posed. In Edit balls, switch to Pose and drag a ball: it swings about its parent,
and everything hanging from it follows. The ball list shows the picked ball's Joint turn, and Clear
pose turns every joint back. Set key keys the pose, so an arm can wave.

The Shadertoy export plays the animation with `iTime`, with the same timing as the editor.
`examples/animation_demo.isoform` has a bouncing ball, a turning box that swells, a ring that
grows thicker and a waving Skeleton arm. Agents animate with `isoform_cli key` or the `set_keys`
tool of the MCP server; `isoform_cli render --time` shows a moment and `isoform_cli shadertoy`
writes the shader.

![The Timeline with the arm's keys, the arm selected in the Front view](docs/images/animation_timeline.png)

![The exported Shadertoy at 0, 0.5 and 1 second](docs/images/animation_demo.png)

## Concepts

- **Scene tree.** Shapes and groups. Inside a group the children are combined from top to bottom: the
  first one is the base, every later one is added, subtracted or intersected with the result so far.
  Each child shows its operation as a coloured badge in the outliner. Lights sit in the same tree but
  take no part in the combination: they only shine, along their own -Z axis.
- **Lights.** A sun shines in parallel from far away; an omni shines in all directions and fades out
  at its range; a spot is a cone with a bright hotspot and a softer falloff edge. Up to eight lights
  light a scene, and the first two that cast shadows do so; the others light without shadows. Lights
  follow their group's transform like any other object.
- **Blend styles.** Every boolean can be sharp, smooth or chamfered, with its own radius in millimetres.
- **Modifier stack.** Like 3ds Max: the shape at the bottom, modifiers on top, each one can be switched
  off, reordered or removed. Groups have a stack too, so a twist can bend a whole assembly.
- **2D profiles.** Circle, rectangle, polygon, Outline and others are flat shapes; Extrude, Revolve or
  Helix Sweep on their stack makes them solid. Outline is drawn point by point (3 to 32 points): select
  it, then Modify panel > Edit points in the viewport. Drag a point to move it, click the outline
  between two points to add one, Delete removes the picked point. The point list in the Modify panel
  takes exact values, adds, deletes and reorders. Each point is smooth (the outline passes through it
  without a corner, so a run of smooth points is one smooth curve; new points start smooth) or a corner
  with a rounding radius (0 is sharp). A rounded corner's arc lies inside the corner and does not reach
  the point. Edit points draws the outline the surface follows as a bright line, the points' polygon
  thin. For Revolve, x is the distance from the axis and y the height.
- **Text.** The Text profile writes its text in Inter Bold (an open font built into Isoform), with the
  letter height of the capitals, extra spacing and left, centred or right alignment. Type the text in the
  Modify panel; a new line starts a second line. Letters with holes (A, o, 8) come out right, and with
  Extrude on the stack the text is solid and exports to STL like any other shape. In a scene file it is
  `{"type": "text", "values": {"text": "Isoform", "size": 10}}`, so scripts and agents can write it too.
- **Profile plane.** A profile is drawn on XY (flat), XZ (upright, as the Front view shows it) or YZ
  (upright, as the Left view shows it): "Draw on" in the Create panel for new ones, "Profile plane" in
  the Modify panel's transform for existing ones. It sets the rotation. Extrude grows from the plane,
  or with Centred half its height to each side.
- **Units.** The scene is stored in millimetres. The display unit (mm, cm, m, in) is a setting.
- **Z is up**, like in 3ds Max and in slicers.

## Controls

Open **View > Image references** to add a PNG, JPEG or BMP by file path or with Browse on
Windows. Choose Front, Left or Top, set the full image width and center in millimetres, then
click **Frame image**. Adjust opacity to trace over the image. Each guide keeps its aspect
ratio and has its own visibility switch. The scene embeds the original files, including any
metadata. Guides stay out of object selection, bounds, rendered exports and printed geometry.
Each file can be up to 16 MiB, 16 megapixels and 8192 pixels per side.

Choose **View > Viewport layout** for one, two or four cameras. Click a view to activate it and use
its label to change direction or frame the model in every view. Alt+W toggles the active view
between its tile and the full window. Inactive views use reduced-resolution Draft shading.
The arrows at the window edges hide and restore the side panels. View > Reset layout restores
the default arrangement.

Choose **View > Appearance** for a Dark or Light theme, or Follow system to match Windows, Linux
(GNOME's colour scheme or `GTK_THEME`) or, in the browser, the browser's light or dark preference. The
same menu sets the interface size (85 % to 200 %) and the accent colour. The choice is saved
in `settings.json` (in the browser, in the page's local storage). The viewport backdrop and grid follow
the theme; rendered pictures and exports always look the same.

In the Outline point list, pick an anchor and choose **Bezier to next point**. Drag the two blue
handles in the viewport. **Tangent handles** (in the point list and in the Edit points options) gives
the picked point two round handles in line, like a Bezier vertex in 3ds Max: drag one to bend the
outline there and the other turns with it while the point is Smooth. Untick Smooth to move them
separately for a corner; moving the point carries its handles along. **Remove handles** makes it a
corner again. Each cubic uses 24 straight segments for both display and distance
measurements. The handles count toward the 32-point limit. A single remaining handle gives a
quadratic curve.

| Action | Input |
| --- | --- |
| Orbit | Alt + middle mouse |
| Pan | Middle mouse, Shift + left mouse, the round handle under the view cube, two-finger scroll sideways or Shift + wheel |
| Zoom | Mouse wheel, Alt + right mouse |
| Select / Move / Rotate / Scale | Q / W / E / R |
| Nudge selection | Cursor keys (Shift x10, Ctrl x0.1), Page Up / Down for depth |
| Views | P perspective, T top, F front, L left, B bottom |
| Zoom to selection | Z |
| Select all / Select none | Ctrl+A / Esc (also in the Edit menu) |
| Sculpt tool / brush size | C / [ and ] |
| Undo / Redo | Ctrl+Z / Ctrl+Y |
| Group / Duplicate | Ctrl+G / Ctrl+D |

## Adding your own nodes

Primitives, modifiers and boolean blends are small GLSL files with a header that describes their
parameters. The built-in ones live in `library/`. Put your own into a `nodes/primitives`,
`nodes/modifiers` or `nodes/operations` folder next to the program (on macOS in
`~/Library/Application Support/Isoform`); a file with the same `@node` id
replaces a built-in one.

```glsl
// @node rounded_cylinder
// @name Rounded Cylinder
// @category My Shapes
// @param radius float length 10 min=0
// @param height float length 20 min=0
// @create radius(radius) height(height)
float sdf(vec3 p)
{
   // pivot at the centre of the base, so it stands on the floor
   vec2 d = vec2(length(p.xy) - radius, abs(p.z - 0.5 * height) - 0.5 * height);
   return min(max(d.x, d.y), 0.0) + length(max(d, 0.0));
}
```

- Primitives define `float sdf(vec3 p)`. They may also define `SurfaceCoordinates coordinates(vec3 p)`, which says
  how their surface is built for patterns that run in rows (Crochet): which part the point belongs to, how far it lies
  along the part from its start ring, the part's length, where it lies around the part's axis (seam on the back)
  and how long the row through it is (see `shaders/surface.glsl`). Sphere, Ellipsoid, Capsule, Cup and Skeleton do;
  a Skeleton's parts are its chains of balls (see `src/core/skeletonsurface.h`).
  A modifier may define `SurfaceCoordinates coordinates(vec3 p, SurfaceCoordinates shape)` to change them (Surface Map).
- Modifiers define `vec3 warp(vec3 p)` (change the point before the shape is evaluated) and/or
  `float adjust(float d, vec3 p)` (change the distance afterwards). They work in the object's own space;
  `@space parent` makes one work in the parent's space instead, before the object is moved and turned
  (Mirror does this, so it mirrors across the parent's axes like 3ds Max's Symmetry at the world origin).
- Operations define `float combine(float a, float b)` and optionally `float weight(float a, float b)`
  (how much of b's material shows), plus `@mode union|subtract|intersect` and `@blend <style>`.
- `@create` lists the drag creation steps, as in 3ds Max: the first is a press and drag (`base(x, y)`
  corner to corner, `radius(...)` or `diameter(...)` from the pivot), each later one follows the mouse
  and a click sets it (`radius`, `ring`, `height`, `length`). Join parameters with `/` to give them the
  same value. Without `@create` a click places the shape at its default size.
- `@param name type unit defaults...` takes `min=`, `max=`, `label="..."` and `step=`; `step` is how far
  one click of the field's arrows moves the value (without it, lengths step by the grid snap or 1 mm,
  angles by the angle snap or 1 degree, counts by 1 and other numbers by 0.05 or 0.1).
- `@order` sorts a node within its category in the Create panel.
- `@icon <name>` gives a modifier its small icon in the Add modifier list and the stack. Names: `surface_map`, `bend`, `twist`,
  `taper`, `stretch`, `mirror`, `grid_array`, `circular_array`, `radial`, `extrude`, `revolve`, `helix`,
  `inflate`, `ripple`, `shell`, `slice`, `offset`, `outline`, `move`. Without it, or with another name, the
  modifier gets a generic icon.
- Materials (`library/materials`, user folder `nodes/materials`) define `Look material(SurfaceInfo info)`;
  masks (`library/masks`, `nodes/masks`) define `float mask(SurfaceInfo info)` returning 0..1. Both may call
  `noise`, `fbm`, `surfaceCurvature` and `surfaceOcclusion` from `shaders/surface.glsl`, and `map()`.
  A shape's material is a stack of layers: the bottom one covers it, each one above shows through its mask.
  Each layer has a Space (scene file: `"space"`) that says where its look and mask are laid out, the
  `info.local` they see: `object` (the default for layers added in the editor) puts the pattern on the shape as placed, so
  Elongate, Twist, Bend and the modifiers of parent groups do not stretch it; `follow_modifiers` lets the
  pattern stretch and bend with the shape; `world` fixes it in the scene, so the shape moves through it.
  A layer without the field (files saved before it existed) loads as `follow_modifiers` and looks as it did. Edge, cavity and
  curvature masks measure the surface itself and look the same in every space.
  `Look(color, roughness, metallic, emission, transmission)`: transmission 0 is opaque, towards 1 the surface
  is see-through like the Glass material, and what lies behind shows tinted by the colour. Model glass as a
  thin shell (Shell modifier), so what sits inside stays its own surface. Older four-argument
  `Look` constructors default to zero transmission.
- Patterns (`library/patterns`, user folder `nodes/patterns`) define `float pattern(SurfaceInfo info)` returning a
  relief height 0..1 for a layer's bump. A node that reads `info.coordinates` gets the shape's surface coordinates
  (`part` is -1 on shapes that do not give them); they are only worked out for nodes that read them. A new pattern file is all it takes to offer a new relief. A material's
  `// @bump <pattern> strength=<mm> shade=<0..1>` header line fills the bump of a layer when the material is picked.
- Profiles (`library/profiles`, user folder `nodes/profiles`) define `float sdf2d(vec2 p)` in the XY plane.
- Parameter types: `float vec2 vec3 bool points balls`. A `points` parameter (at most one per node) is a list of
  3 to 32 points with x, y and a rounding radius; its defaults are the numbers of each point in turn
  (`// @param points points length 0 0 0  10 0 2  5 8 0`). In GLSL it arrives as an `int`: read it with
  `pointListCount(points)` and `pointListPoint(points, i)` (a `vec3`). Moving, adding or removing points
  changes values only, so the viewport does not recompile. A `balls` parameter (at most one per node) is a tree of
  1 to 128 balls, five numbers each: x, y, z, radius and the index of the parent ball (-1 for the first). It arrives
  as an `int` too; `ballListLinkCount(balls)` and `ballListLink(balls, i, a, b, bound)` give the links, ends and
  radii in `a` and `b`, a bounding sphere in `bound` (see `library/primitives/skeleton.glsl`). Units: `length`
  (mm), `angle` (degrees in the UI, radians in GLSL), `scalar`, `count`, `color`.

## Building

Needs CMake 3.25+, a C++23 compiler and an OpenGL 4.5 GPU. Dependencies are downloaded by CMake.

```
python tools/build.py            # configure and build into build/
python tools/build.py --test     # also run the core tests
```

On Linux the editor's Open and Save dialogs come from `zenity` (most desktops) or `kdialog` (KDE).
Install one of them, for example `sudo apt install zenity`.

## Profiling editor frames

Set `ISOFORM_SNAPSHOT` to an output BMP path and `ISOFORM_SNAPSHOT_FRAME_TIMES` to
a text file path before launching the editor. The editor writes frame times and a
`.stages.csv` file beside them. To repeat a box placement on the toy plane, run
this PowerShell example from the repository root with the editor on PATH.

```powershell
$env:ISOFORM_SNAPSHOT = 'box.bmp'
$env:ISOFORM_SNAPSHOT_FRAME_TIMES = 'box.txt'
$env:ISOFORM_SNAPSHOT_SCENE = 'examples/toy_plane.isoform'
$env:ISOFORM_SNAPSHOT_FRAMES = '900'
$env:ISOFORM_SNAPSHOT_TOOL = 'create:box'
$env:ISOFORM_SNAPSHOT_MOUSE = ('0.4,0.5,0;' * 80) + '0.4,0.5,1;0.6,0.6,1;0.6,0.6,0;0.6,0.4,0;0.6,0.4,1;0.6,0.4,0'
isoform.exe
```

The picture is saved after `ISOFORM_SNAPSHOT_FRAMES` frames (30 by default), but not before the
editor has settled: the shader is built, the model is measured (so a zoom has framed it) and the
viewport picture is smooth. After five minutes it is saved anyway. The README pictures are taken
this way by `python tools/take_readme_pictures.py`.

`link_status_ms` measures time spent querying link status on the main thread.
It can overlap `finish_ms` or `bounds_ms`. For a separate diagnostic run, set
`ISOFORM_SNAPSHOT_SYNC=1` to wait for GPU completion after the editor draw, UI
draw and swap. These waits change scheduling. Use the default mode for performance
comparisons. Swap and presentation waits appear on the following frame.

Measured boxes are kept in `measured_boxes.txt` in the settings folder, under a hash of each object's
measuring code and values, so an object measured once is not measured again in later runs. The file starts
with the Isoform version and the graphics driver; boxes from another version or driver are dropped. Delete
the file to measure everything again, e.g. when comparing startup times.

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
where code is given). Dear ImGui, ImGuizmo, GLFW, GLM, nlohmann/json, Eigen and the Instant Meshes
remeshing core (external/instant-meshes) are used under their licenses.
The editor fonts are kept in external/ with their license texts: Inter and Font Awesome Free
(SIL Open Font License 1.1), and the icon names from IconFontCppHeaders (zlib).
