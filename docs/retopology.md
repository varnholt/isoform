# Retopology for static game assets

The first release should let an artist select a shape or group, set a triangle budget,
inspect a quad-dominant wireframe and export editable geometry. The original SDF stays
editable. Prioritize silhouette, feature preservation and regular spacing over quad count.

## Editor preview

Select a shape or group and open **Tools > Retopology**. Generate processes the
primary selection in world space. A group includes its internal booleans. A
selected child excludes its siblings. The original scene stays editable.

The default method, Quad Remesh, rebuilds the sampled surface as evenly sized
quads that follow the form and its hard edges, in the style of Instant Meshes
(Jakob et al. 2015, external/instant-meshes). The Crease angle decides which
edges count as hard, Smoothing passes even the quads out along the surface, and
the budget sets the quad size: about half the budget in quads, so details
smaller than one quad are smoothed over. A whole Game Boy at 8,000 triangles
takes about a second. Where the quad lattice leaves a gap or a squashed face,
only that spot is opened a little wider and closed again with a few faces; the
quads everywhere else stay. Two neighbouring triangles are joined into a quad
where that quad is close to a flat square. If a surface still cannot be
closed, the panel says so and makes no mesh; it does not fall back to reducing
the sampled triangles. The older
methods (Fast, Shape Aware, Adaptive) reduce the sampled triangles and pair
them into quads where they can, leaving a mix of quads and triangles.

Output (Quad Remesh only) is one mesh per object by default: on a Game Boy,
the case, lid, every button, foot and hinge come out as separate objects in the
OBJ (and as separate nodes in a game asset), each with its own quads and named
like the scene object. Small parts keep their shape this way, where a merged
skin would smooth a button into a bump. Cuts still apply to the parts they come
after, and shapes blended smoothly into each other stay one mesh. Round parts
such as buttons and feet (cylinders and rounded cylinders) that no cut touches
use their exact rings, with eight segments instead of sixteen when the budget
is low; a thin panel the quads cannot close uses its exact outline. The budget
is shared by surface area, after a floor for every object so small parts keep
their shape; large flat areas give up the rest. If an object still cannot be
meshed cleanly, the panel names it and writes nothing.

Parts much thinner than a quad (a car's wing, mirrors, splitter) used to be pinched
apart, which left scraps floating beside the model. After the quads are made, each
separate part is compared with the sampled surface. A thin part that collapsed is
meshed again on its own, a thin form torn off a bigger part (a wing on its struts)
is brought back as its own closed mesh, and leftover scraps are removed. When the
budget is too small for that, the panel says that thin parts were left out or
simplified.
In one merged mesh, a collapsed part thinner than about one Cell size is left out
too: the samples of the whole model catch it only in places, as loose strips. One
mesh per object keeps it.

Set the budget to 0 (or pass `--tolerance` without `--budget`) and each object
is sized by its Tolerance instead: as many quads as keep it within that share
of its size of the true surface, so flat parts get few and curved parts more.
Sized this way, turned parts with cuts about their own axis (a tyre, a pulley)
become rings, parts under mirrors and repeats are meshed once and copied, thin
plates get quads on both faces and one row round the rim, and quad corners
settle onto hard edges. It is not the default yet: on some models it still
follows sharp edges less well than the budget does. A single object is not sized
this way: it gets the default budget, and the result says so.

One merged mesh (`--merged` on the command line) makes one skin around
everything instead. Combine objects that share a material
(`--combine-materials`) joins objects that look the same into one mesh, for
fewer draw calls in a game.

Round parts such as buttons, feet and sticks keep their exact rings, and their
flat tops are closed with a small quad grid, as a modeller would build them, not
with long strips from one side to the other. This holds with and without
Separate pieces.

How many segments a round part gets follows its size and the budget. Each
ring is made of edges about as long as the quads of the rest of the model, so
a big knob looks as round as the case around it, and its outline strays from
the true circle by at most an eighth of a quad. A part smaller than a quad,
such as a status light, gets the fewest segments (eight) and only a few quads.
Along the profile, a ring is kept only where the outline bends more than the
rings can show. If the round parts would take too much of the budget, their
quads grow until they fit. Profile segments (`--segments` on the command line)
fixes one count for every round part instead; 0, the default, picks it by size.

![Button tops as strips and as a quad grid](images/retopology/grid_caps_gameboy_buttons.png)

Weld where they touch (with one mesh per object, `--weld` on the command line)
joins pieces that run into each other into one closed mesh. The faces of each
piece inside the other are removed, and two rows of quads bridge the gap,
meeting on the line where the surfaces cross, so the crease stays sharp. Each
piece keeps its own quads elsewhere. Joins that are not simple stay as
separate pieces: parts that only sit in a hole, several parts in one opening,
or parts that touch side by side.

Try a Steam Deck stick at 0.5 mm and 8,000 triangles. Decrease cell size to
resolve smaller details. A selection too big for the cell size within the
eight-million-sample limit gets the finest cells that fit, and the panel says
which size it used.
The crease angle locks steep transitions during reduction. Extra relaxation
passes redistribute vertices. Counts include two runtime triangles per quad.

Drag to orbit, Shift-drag to pan, and double-click to reset. Teal faces are
quads and amber faces are triangles. Show diagonals reveals the triangulation.
On Windows, save an OBJ and matching MTL using a fresh basename. The MTL
represents one base material for the selection. Procedural details and
individual child materials are omitted.

The panel samples on the graphics thread and reduces the mesh on a worker.
Cancellation is checked between reduction passes. If the sharp mesh cannot
be reduced, the panel tries marching tetrahedra and labels that result.
Changing the selection, scene or settings discards the preview. The settings
are temporary and are not saved as a modifier in the scene.

## Export an inspection mesh

Build isoform_cli. Run these commands from the repository root on Windows.

    python tools/build.py --target isoform_cli
    python tools/export_deck.py --cli build/src/cli/isoform_cli.exe
    build/src/cli/isoform_cli.exe sdf-obj examples/steam_deck.isoform --part 10 --resolution 0.18 --out build/dpad.obj

The example script writes build/Steam-Deck.obj and a sibling MTL. Keep both
files together. It targets the built-in steam_deck.isoform part IDs and
dimensions. It samples the shell, D-pad, face buttons and ports separately
and approximates the sticks and panels with profiles derived from the shader
dimensions. The profile conversion is specific to this example. The MTL
uses base colours and approximate finish, with a dark placeholder for the
procedural display. No screen artwork, glyph masks or textures are baked.

The general sdf-obj command extracts quads with surface nets. Grid spacing
is in millimetres. Each selected ID becomes a separate object including
its subtree, so sibling booleans are ignored. The extractor removes shallow
inside samples in ambiguous cells and reports how many it changed. This
can remove fine details, change connectivity or leave visible grid patterns.
Check narrow gaps, disconnected parts and self-intersections before use.
The sample export is a dense inspection mesh, not a game-ready LOD.

To run the Retopology panel itself without the editor, use the retopology
command. It takes the panel's settings and writes the same polygons as its
Save button. An option that the chosen method would ignore is refused with a
message, for example `--weld` with `--merged`. tools/retopology_views.py draws matching wireframe views of the
result from fixed cameras, for before and after comparisons.

    build/src/cli/isoform_cli.exe retopology examples/steam_deck.isoform --part 1 --resolution 1.15 --budget 24000 --out build/deck.obj
    python tools/retopology_views.py build/deck.obj --out build/deck-views

The CPU reduction and triangle pairing experiments below run in core_tests.
They are separate from the CLI extraction paths. The STL pipeline is unchanged.

## What to measure

| Question | Measurement |
| --- | --- |
| Does it fit the game budget? | Triangles + twice the quads, requested versus achieved |
| Are the faces useful to edit? | Quad share by area, worst and 95th percentile corner deviation from 90 degrees, edge-length variation and vertex valence distribution |
| Did we preserve the shape? | Sampled maximum and RMS deviation in mm in both directions between reference and output, plus silhouette comparisons |
| Is the surface valid? | Degenerate faces, winding, edge incidence, vertex fans, connected components, Euler characteristic and self-intersections |
| Is it practical? | Sampling and CPU time separately, peak memory and cancellation latency |

Use the first two rows and basic validity checks tonight. Add the remaining checks
before enabling export. Measure face quality separately on flat and curved regions.
Report sampled errors as estimates. A low error against a coarse grid can hide a
missing hole, so compare against analytic fixtures or a finer independent reference.

## Quad flow score

`tools/quad_flow_score.py` exports one part of every example with Quad Remesh at the default
settings (the mesh a game asset gets before Auto Unwrap) and scores it against the part's true
surface. The true surface is the scene's own Shadertoy export, with only that part visible and in
its rest pose, evaluated on the GPU. The proof models are the crochet bear
(examples/skeleton_bear.isoform) and the Game Boy SP.

Exports keep one mesh per object, as real exports do (Separate pieces). Each object is scored on
its own, against the true surface of that piece alone, so an eye is not judged by the body that
buries half of it. The model total adds up the counts, takes the largest of the maxima and weighs
shares and means by surface area. `--merged` scores one merged mesh instead.

Real quality shows when polygons are scarce, so every model is also scored at low budgets: by
default 1,500 and 3,000 runtime triangles for the whole exported model, shared by its objects
(`--budgets` sets others, `default` is the CLI's own default). The full run takes a while; the
noise rock alone takes minutes at the default budget. For the proof models it also writes
wireframe pictures with the poles marked (red: five or more edges, blue: three) to
build/quad_score/pictures.

    python tools/quad_flow_score.py                  every example, default and low budgets
    python tools/quad_flow_score.py --check          proof models only, about 20 s
    python tools/quad_flow_score.py --write-baseline record the proof models as the new baseline

### Comparing two builds

Proof pictures for every quad change come from the compare mode at low budgets. It runs two
builds on the same models (the bear, the Game Boy, the toy plane and the noise rock unless
`--only` names others) and budgets (1,500 and 3,000 unless `--budgets` says otherwise):

    python tools/quad_flow_score.py --compare <old isoform_cli> <new isoform_cli> --labels main,fix --out <folder>

The folder gets:

- compare.md: one table with a / b for every number of the model totals, `+` where b is better
  and `-` where it is worse, then the same per object. An export that fails is marked as failed.
- pictures/<model>_<budget>.png: a left, b right, from the same cameras, poles marked. The top
  row shows the whole model, the bottom row a close-up of the busiest area (where poles and
  triangles crowd most on either side), seen along the surface there.
- compare.json with every number, and the exported OBJ files in a/ and b/.

`--check` fails when a proof model got clearly worse than tools/quad_flow_baseline.json, for
example 3 points less quad area, 4 degrees worse corners or 30 % more distance to the surface. The
slack for each number is in the tool. When a change makes the proof models better, record the new
baseline and update the table below.

What the columns mean:

- Quads and quad area: share of faces that are quads, by count and by surface area.
- Poles: share of inner vertices with other than four edges. Poles curved/sharp counts those on
  curved areas (the surface bends with a radius below a third of the model's size) or next to a
  sharp edge (faces meet at more than the 40 degree crease angle). Poles on flat areas are fine.
- Corner p95: the worst 5 % of quad corners are this many degrees away from 90 (skew).
- Edge CV: how much edge lengths vary (standard deviation over mean). Parts with their own exact
  rings, such as buttons, raise it on purpose.
- Sharp followed: share of the true sharp edges (where the true surface turns by more than the
  crease angle between two neighbouring faces) that run along an edge loop within 20 degrees.
  The JSON also has how far those edges are from the surface and how often the loop continues.
- Mean and max mm: distance of the mesh to the true surface, sampled at the vertices, one random
  point in every face and every edge midpoint.
- Sub2: the same after two levels of Catmull-Clark subdivision. Flipped is the share of the area
  whose faces point away from the true surface. The JSON has level one and how far the normals
  wander (lumps) as well.

### Baseline, 28 December 2026

main at 3c12aec, measured on Windows. Export times depend on the machine.

| Case | Quads % | Quad area % | Poles % | Poles curved/sharp | Corner p95 deg | Edge CV | Sharp followed % | Mean mm | Max mm | Sub2 max mm | Sub2 flipped % | Export s |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| animation_demo | 98 | 99 | 3 | 98 | 7.4 | 0.06 | - | 0.015 | 0.15 | 0.16 | 0.0 | 2.2 |
| autobahn_tunnel | 100 | 100 | 1 | 18 | 3.6 | 0.04 | 100 | 9.441 | 65.00 | 84.50 | 1.5 | 3.2 |
| decal_car | 100 | 100 | 1 | 14 | 3.2 | 0.04 | 100 | 9.254 | 65.01 | 84.50 | 1.3 | 2.9 |
| gameboy_sp | 94 | 97 | 10 | 341 | 17.1 | 0.15 | 72 | 0.259 | 2.91 | 3.59 | 0.3 | 4.3 |
| gameboy_sp_weld | 90 | 97 | 18 | 634 | 30.8 | 1.58 | 70 | 0.337 | 10.26 | 10.26 | 12.3 | 7.0 |
| glass_demo | 100 | 100 | 5 | 8 | 17.0 | 1.57 | - | 0.023 | 0.07 | 0.15 | 0.0 | 1.5 |
| light_orbit | 100 | 100 | 0 | 0 | 5.4 | 0.22 | - | 0.043 | 0.14 | 0.18 | 0.0 | 1.1 |
| material_switches | 100 | 100 | 2 | 0 | 22.5 | 0.08 | - | 0.021 | 0.07 | 0.07 | 0.0 | 1.0 |
| noise_demo (fell back) | 10 | 35 | 79 | 3162 | 45.9 | 0.86 | 26 | 0.030 | 0.39 | 0.49 | 0.1 | 193.7 |
| outline_demo | 100 | 100 | 0 | 0 | 5.6 | 0.74 | - | 0.033 | 0.18 | 0.37 | 0.0 | 1.6 |
| pokeball | 97 | 100 | 5 | 37 | 17.9 | 0.80 | 80 | 7.067 | 31.30 | 31.30 | 2.7 | 2.1 |
| sample_scene | 97 | 99 | 4 | 115 | 10.1 | 0.08 | 95 | 0.118 | 0.92 | 0.80 | 0.0 | 1.4 |
| sculpt_stone | 97 | 99 | 3 | 93 | 8.8 | 0.07 | - | - | - | - | - | 2.2 |
| shadowbox_car | 97 | 99 | 4 | 89 | 10.9 | 0.08 | 97 | 0.036 | 0.54 | 0.60 | 0.0 | 2.6 |
| skeleton_bear | 87 | 95 | 19 | 736 | 31.1 | 0.17 | 61 | 0.174 | 2.90 | 2.94 | 0.0 | 3.6 |
| stage_light | 100 | 100 | 2 | 0 | 22.5 | 0.08 | - | 0.049 | 0.16 | 0.17 | 0.0 | 1.7 |
| steam_deck | 98 | 99 | 10 | 335 | 25.8 | 2.26 | 52 | 0.386 | 5.00 | 5.66 | 24.3 | 3.3 |
| toy_plane | 96 | 99 | 7 | 213 | 14.2 | 0.10 | 84 | 0.315 | 2.38 | 2.49 | 0.0 | 2.5 |

Notes:

- Bear: about one face in eight is a triangle, and nearly every pole sits on a curved area. The
  poles do not gather where the limbs and ears join. Subdivision keeps the shape (2.94 mm worst,
  almost nothing flips); the 2.9 mm worst case is at the snout.
- Game Boy at the defaults: the buttons, D-pad and screen melt (#336), so the worst distance is
  2.9 mm and about 230 poles sit next to sharp edges. gameboy_sp_weld is the same model with
  Separate pieces and weld.
- The sports car in decal_car and autobahn_tunnel comes out as a large box (620 mm wide) instead
  of a car, so its distance is meaningless until that is fixed.
- Poke Ball, Steam Deck and Game Boy with weld are made of separate pieces. Faces where pieces
  touch or sit inside each other count as off the surface and as flipped, so compare those rows
  only with themselves.
- noise_demo falls back to reducing the sampled surface after three minutes (#335).
- sculpt_stone has no true surface: the Shadertoy export leaves out sculpt volumes.

## First baseline — 21 December 2026

All 12 runs preserved positions and oriented triangles exactly on re-triangulation.
Repeated pairing produced the same ordered faces. All outputs were watertight after
triangulation and the mixed faces had the expected Euler characteristic (2 for the
sphere and rounded box, 0 for the through-hole). No runtime triangles were removed.

The 24 mm grid starts at (-12, -12, -12) mm plus the listed shift in cells along
each axis. The sphere radius is 9.13 mm. The box half-extents are (7.23, 6.17, 5.31)
mm before adding a 1.42 mm rounding radius or subtracting a 2.37 mm radius Z bore.
The prototype allows up to 25 degrees between triangle normals, corner angles
from 40 to 140 degrees and a longest-to-shortest edge ratio up to 3.

Area is the percentage covered by quads, measured on the original triangles.
Angle columns show absolute deviation from 90 degrees at quad corners. Edge CV
is standard deviation divided by mean length over unique output edges.
V4 is the percentage of vertices with four incident output edges.

| Shape | Cell mm | Shift | Runtime tris | Quads | Area % | P95 ° | Worst ° | Edge CV | V4 % |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| sphere | 1.0 | 0.0 | 9384 | 2376 | 56.8 | 42.0 | 49.7 | 0.64 | 38.7 |
| sphere | 1.0 | 0.5 | 9312 | 2334 | 56.0 | 42.1 | 49.8 | 0.61 | 38.4 |
| sphere | 0.5 | 0.0 | 37632 | 9594 | 57.7 | 42.5 | 50.0 | 0.61 | 39.8 |
| sphere | 0.5 | 0.5 | 37584 | 9606 | 56.9 | 41.9 | 49.9 | 0.63 | 39.8 |
| rounded-box | 1.0 | 0.0 | 10376 | 5108 | 98.8 | 28.1 | 49.9 | 0.33 | 96.4 |
| rounded-box | 1.0 | 0.5 | 11000 | 2814 | 72.0 | 39.9 | 47.4 | 0.63 | 46.7 |
| rounded-box | 0.5 | 0.0 | 42400 | 15678 | 83.7 | 29.4 | 48.5 | 0.52 | 69.7 |
| rounded-box | 0.5 | 0.5 | 41144 | 13664 | 85.5 | 30.5 | 49.3 | 0.62 | 62.6 |
| through-hole | 1.0 | 0.0 | 8832 | 2856 | 75.4 | 35.3 | 44.7 | 0.54 | 58.9 |
| through-hole | 1.0 | 0.5 | 7448 | 2926 | 85.7 | 33.1 | 43.1 | 0.48 | 72.2 |
| through-hole | 0.5 | 0.0 | 33128 | 16246 | 98.4 | 28.7 | 49.5 | 0.28 | 95.3 |
| through-hole | 0.5 | 0.5 | 33056 | 8134 | 76.4 | 31.3 | 47.5 | 0.67 | 44.6 |

**Decision.** Keep pairing as a reversible final pass. On the coarse rounded box,
shifting the grid cut quad coverage by 26.8 percentage points. Halving the cell
size roughly quadrupled the sphere budget with little change in coverage. Next,
compare feature-constrained edge operations and tangential relaxation against
this baseline at matched triangle counts. Track edge CV and angle error alongside
coverage. The current checks cannot exclude self-intersections or prove fidelity
to features missing from the original grid.

## Adaptive reduction experiment

Run python tools/build.py --target core_tests --test in this worktree.
The remesh function takes a padded DistanceGrid, a triangle target, a feature
angle in degrees and a relaxation pass count. Pass its mesh to pairTriangles
for editable faces. Check reached_target before relying on a budget.

The reducer ranks local edge collapses by incident plane error and length,
locks vertices on creases over 40 degrees and checks edge links and face
orientation. It projects midpoints and tangential moves onto the trilinear
field using bounded gradient steps. It stops early when constraints prevent
further reduction. Exact grid hits are welded before reduction.

Each row reached 50% of the original triangle count. Control uses zero
relaxation passes, adaptive uses three. Error samples cover output vertices,
triangle centroids and edge midpoints against the analytic field. These
one-way absolute field residuals are estimates, not geometric guarantees.

| Shape | Cell mm | Shift | Tris | Control area % | Adaptive area % | Control CV | Adaptive CV | Adaptive P95 ° | RMS mm | Max mm |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| sphere | 1.0 | 0.0 | 4692 | 63.7 | 76.4 | 0.41 | 0.28 | 40.2 | 0.02559 | 0.05099 |
| sphere | 1.0 | 0.5 | 4656 | 63.5 | 76.0 | 0.39 | 0.29 | 40.6 | 0.02549 | 0.05349 |
| sphere | 0.5 | 0.0 | 18816 | 63.2 | 74.8 | 0.40 | 0.31 | 41.6 | 0.00635 | 0.01653 |
| sphere | 0.5 | 0.5 | 18792 | 65.0 | 75.5 | 0.40 | 0.31 | 41.7 | 0.00629 | 0.01347 |
| rounded-box | 1.0 | 0.0 | 5188 | 81.3 | 84.5 | 0.33 | 0.26 | 37.5 | 0.04693 | 0.21521 |
| rounded-box | 1.0 | 0.5 | 5500 | 78.5 | 84.7 | 0.44 | 0.28 | 38.9 | 0.04361 | 0.23052 |
| rounded-box | 0.5 | 0.0 | 21200 | 80.5 | 85.3 | 0.37 | 0.27 | 37.3 | 0.01129 | 0.07278 |
| rounded-box | 0.5 | 0.5 | 20572 | 81.6 | 85.4 | 0.42 | 0.28 | 34.8 | 0.01164 | 0.11621 |
| through-hole | 1.0 | 0.0 | 4416 | 75.3 | 75.8 | 0.46 | 0.37 | 37.3 | 0.04849 | 0.30505 |
| through-hole | 1.0 | 0.5 | 3724 | 77.2 | 77.6 | 0.37 | 0.33 | 38.0 | 0.08713 | 0.43917 |
| through-hole | 0.5 | 0.0 | 16564 | 82.2 | 80.8 | 0.33 | 0.28 | 36.9 | 0.02445 | 0.20667 |
| through-hole | 0.5 | 0.5 | 16528 | 85.3 | 79.5 | 0.47 | 0.32 | 36.1 | 0.02886 | 0.24750 |

Edge CV improved in all 12 comparisons. Quad coverage improved in ten.
On the shifted fine through-hole, coverage fell from 85.3% to 79.5%
while CV fell from 0.47 to 0.32. Keep relaxation adjustable. Also tested
an 8 mm grid-aligned sphere, a 1.32 mm hollow shell and a torus for closure,
Euler characteristic and volume. The shell check excludes faces bridging
its inner and outer walls.

The next experiment should compare local edge flips and splits at the same
budget, check self-intersections and measure reverse surface error. The
current ranking uses local planes and midpoints, without accumulated quadrics
or an optimized collapse position. The editor and export paths are unchanged.

## Next milestones

### 1. Control density and preserve features

Start with the existing VolumeSampler â†’ DistanceGrid â†’ polygonize path. Follow
src/editor/stlexportdialog.cpp for padded bounds and GPU sampling. Reject grids
with a zero crossing at the border to avoid artificial caps. Keep the existing
print and STL paths unchanged.

Build adjacency and identify sharp edges, corners and thin features. Simplify
with quadric-error edge collapses. Reject topology changes, inversions and
excessive deviation. Split long edges, flip poor diagonals and relax tangentially.
Project back with bounded steps using the sampled field and its gradient. Reject
weak gradients and jumps across thin walls. Re-pair after remeshing.

Compare against tonight's baseline at equal runtime triangle counts. Include a
bevelled housing, a thin hollow part and a torus. If regular regions still show
grid diagonals or broken loops, compare a direction-field approach on the same
fixtures before choosing the default. Keep a triangle-only fallback. Warn when
feature constraints prevent reaching the budget.

### 2. Add a non-destructive Retopology output

Expose it at the end of the selected shape or group's stack, after its booleans
and SDF modifiers. Resolve the whole subtree in world space. Keep triangle and
quad data out of the GLSL modifier chain. Save settings with the scene, support
undo and regenerate derived geometry on demand.

Start with **Generate**, **Cancel**, triangle budget, feature angle, deviation
tolerance and a choice of quad-dominant or triangle output. Sample on the GL
thread in bounded batches. Run mesh processing on a cancellable worker. Discard
outdated results after edits or document switches. Show actual counts, estimated
error and a stale indicator. Draw only true face edges in the wireframe. Add a
toggle for the runtime triangulation and highlight poor faces.

### 3. Export and verify

Write an OBJ with explicit quad and triangle faces for editing, plus a triangulated
option that respects chosen diagonals. Document scale and axis conventions. Reimport
both into Blender and compare face counts, dimensions, normals, holes and silhouette.
Check the triangulated version in a game engine. Repeat on an image-textured model
to verify geometry generation works independently of viewport-only materials.

Keep UV seams, material boundary constraints, texture baking, GLB and LODs as
follow-up milestones. All-quad output and guided animation edge loops need separate
quality criteria. The initial deliverable is geometry for static assets.

## Direct quad export for rotational parts

Use profile-obj with repeated --part IDs for cylinders, ring tori,
solid revolved outlines and compatible extrusions without taper or bevel. Supported
extruded profiles include rectangles, crosses, circles and outlines with
matching opposite sides. A 2D transform can precede extrusion and a centred
linear array can follow it. Parent modifiers and partial sweeps are unsupported.
The exporter builds circular strips and square cap grids for rotational
parts and splits corner normals at 40 degrees. It preserves part transforms.
