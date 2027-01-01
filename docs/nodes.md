# Adding your own nodes

Back to the [README](../README.md).

## The Creator

The Creator makes your own shapes and materials inside Isoform. Open it with "Make your own..." in the Create or
Materials panel, or from the Create menu. It opens with a box or the basic material; "Start from" loads any other one.

- Settings: the label, default, minimum, maximum and arrow step of each parameter. "Add parameter" adds one; the "..."
  button at the end of a row renames it in the code, moves it or removes it. For shapes, "Drawing it with the mouse"
  sets what each mouse step measures.
- Code: the GLSL, with suggestions while you type. An error shows at its line, and the picture keeps the last version
  that worked. A node can be saved once its code compiles.
- The picture turns when you drag it; the wheel zooms and a double-click goes back.
- Saving writes a file into your own `nodes` folder. A built-in node is never changed: you always get a copy. Saving
  again updates your copy, also in the open scene.
- "Add to scene" saves the shape if needed and puts one into the scene. "Put on selection" does the same for a material.

`isoform_cli validate my_shape.glsl` checks a node file, including whether its GLSL compiles, and names the lines with
errors. The folder the file is in (`primitives`, `materials`, ...) tells its kind.

## Node files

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
  On a `lift` modifier it gives them for the solid it makes and may call `profile(vec2)` like `lift` does (Growing Spiral).
  Growing Spiral gives part 1 inside a hollow coil and part 0 outside; the mask `inside` reads that.
- A primitive that defines `vec3 lamp(...)` and `float lampArea(...)` is a lamp when its material glows: path traced
  pictures aim for its glowing face directly, which keeps soft light free of grain (see `library/primitives/light_panel.glsl`).
- Modifiers define `vec3 warp(vec3 p)` (change the point before the shape is evaluated) and/or
  `float adjust(float d, vec3 p)` (change the distance afterwards). They work in the object's own space;
  `@space parent` makes one work in the parent's space instead, before the object is moved and turned
  (Mirror does this, so it mirrors across the parent's axes like 3ds Max's Symmetry at the world origin).
  A modifier that only takes material away can define `float carve(float d, vec3 p, inout float steepness)` instead of
  `adjust`: it returns the new distance without shortening it and raises `steepness`, the most the distance can change per
  millimetre (it comes in as what the cuts below it need). Isoform divides once after neighbouring cuts, so stacked cuts
  each go as deep as they say (see `library/modifiers/rock_cracks.glsl`; `shaders/rock.glsl` has shared `rock...` helpers).
  One that defines `float cutShare(vec3 p, inout float steepness)` keeps the cuts after it to a part of the shape: it returns
  the share of each cut to keep, 0 to 1, and adds the most that share can change per millimetre (`limit_area.glsl`).
- A modifier that repeats a shape at places of its own (Scatter Field) defines `int copyCount(vec3 p)` (how many copies may
  matter near a point), `CopyPlace copyPlace(vec3 p, int index, float nearest)` (one of them: the point in the original's
  space, its size, which member of a group it shows and its tint; size 0 when it is further away than `nearest`) and
  `float copiesBeyond(vec3 p)` (a distance no other copy is closer than). On a group each copy shows one member. The
  functions also get `int ground`, for the measured heights read with `groundHeight()` in `shaders/copies.glsl`.
- Operations define `float combine(float a, float b)` and optionally `float weight(float a, float b)`
  (how much of b's material shows), plus `@mode union|subtract|intersect` and `@blend <style>`.
  An operation that raises the ground around its object also defines
  `bool surround(float a, float b)`, which calls `heapStart()`; see `library/operations/union_heap.glsl`.
- `@create` lists the drag creation steps, as in 3ds Max: the first is a press and drag (`base(x, y)`
  corner to corner, `radius(...)` or `diameter(...)` from the pivot), each later one follows the mouse
  and a click sets it (`radius`, `ring`, `height`, `length`). Join parameters with `/` to give them the
  same value. Without `@create` a click places the shape at its default size.
- `@param name type unit defaults...` takes `min=`, `max=`, `label="..."` and `step=`; `step` is how far
  one click of the field's arrows moves the value (without it, lengths step by the grid snap or 1 mm,
  angles by the angle snap or 1 degree, counts by 1 and other numbers by 0.05 or 0.1). `zero=standard` makes the
  field show that word instead of 0, for values where 0 means something else than nothing.
- `@tags allen, cap screw` makes a primitive a ready-made part: the parts search finds it by these words as well as by
  its name and category, and the Parts panel shows it instead of the Create panel.
- `@dress basic color=0.4,0.3,0.15 roughness=0.9` sets the material a ready-made part comes with; without it
  a part is steel.
- `@replaced_by hex_bolt` retires a node: scenes that use it still load, the menus leave it out.
- `@retired` does the same for a node that nothing replaces.
- `@order` sorts a node within its category in the Create panel.
- `@icon <name>` gives a modifier its small icon in the Add modifier list and the stack. Names: `surface_map`, `bend`, `twist`,
  `taper`, `stretch`, `mirror`, `grid_array`, `circular_array`, `radial`, `extrude`, `revolve`, `helix`, `spiral`,
  `inflate`, `ripple`, `noise`, `broken_faces`, `rock_layers`, `rock_cracks`, `weathered_pits`, `limit_area`,
  `shell`, `slice`, `offset`, `outline`, `move`. Without it, or with another name, the modifier gets a generic icon.
- Materials (`library/materials`, user folder `nodes/materials`) define `Look material(SurfaceInfo info)`;
  masks (`library/masks`, `nodes/masks`) define `float mask(SurfaceInfo info)` returning 0..1. Both may call
  `noise`, `fbm`, `surfaceCurvature` and `surfaceOcclusion` from `shaders/surface.glsl`, and `map()`.
  A shape's material is a stack of layers: the bottom one covers it, each one above shows through its mask.
  Each layer has a Space (scene file: `"space"`) that says where its look and mask are laid out, the
  `info.local` they see: `object` (the default for layers added in the editor) puts the pattern on the shape as placed, so
  Elongate, Twist, Bend and the modifiers of parent groups do not stretch it; `follow_modifiers` lets the
  pattern stretch and bend with the shape; `world` fixes it in the scene, so the shape moves through it; `along_surface`
  lays it out by the shape's surface coordinates in mm (x round each part, 0 opposite the seam; y along it), so any
  pattern follows a coil or a limb.
  A layer without the field (files saved before it existed) loads as `follow_modifiers` and looks as it did. Edge, cavity and
  curvature masks measure the surface itself and look the same in every space.
  Masks may also call the helpers of `shaders/wear.glsl`, whose names start with `wear`: seeded noise, scratches, open sky
  above a point, where water came from, and `wearShapeNormal()`, the surface's direction in the space of `info.local`.
  `Look(color, roughness, metallic, emission, transmission)`: transmission 0 is opaque, towards 1 the surface
  is see-through like the Glass material, and what lies behind shows tinted by the colour. A see-through look that is
  rough (above 0.35) or metallic is frosted instead: it shows nothing behind it, but light glows through (path traced
  pictures only; the live view shows it solid). `surface_ray` is the direction the surface is looked at along, for colours
  that change with the angle. Model glass as a
  thin shell (Shell modifier), so what sits inside stays its own surface. Older four-argument
  `Look` constructors default to zero transmission.
- Patterns (`library/patterns`, user folder `nodes/patterns`) define `float pattern(SurfaceInfo info)` returning a
  relief height 0..1 for a layer's bump. A node that reads `info.coordinates` gets the shape's surface coordinates
  (`part` is -1 on shapes that do not give them); they are only worked out for nodes that read them. A new pattern file is all it takes to offer a new relief.
  A pattern laid out with `reliefLayout()` also tells which way it faces, so that Pattern Displacement can move only that side. A material's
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
