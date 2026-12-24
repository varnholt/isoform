# Quad Flow handoff Â· issue 80

Start with [the issue](https://github.com/varnholt/isoform/issues/80) and
[the benchmark](quad-flow-benchmark.md). The working branch is
`feature/80-quad-flow`. The current local checkout is
`D:\worktrees\isoform-quad-flow-80`. Check the branch and status before
editing. The main checkout may be on unrelated work. Read AGENTS.md.
The branch is on [GitHub](https://github.com/varnholt/isoform/tree/feature/80-quad-flow).
On another machine, fetch origin and check out the branch. Compare HEAD
with origin/feature/80-quad-flow before editing. Push each checked commit
to this branch as requested. Leave main untouched.

## Resume here

**UV checker and mirrored features** - `tools/uv_checker.py` unwraps an
export in Blender by a fixed rule and reports checker stretch per region;
the benchmark compares the issue's starting export with main, and the left
and right grips and trackpads. Next: the right grip keeps about twice the
fan vertices of the left one. The screen floor (88 triangles) did not get
sparser by changing the lattice spacing alone; the benchmark lists what was
tried.

**Thin triangles after relaxation** - `removeThinTriangles()` in
`src/core/remesh.cpp` runs after the last relaxation pass: it turns or
merges away thin triangles within the local error. Deck: thin
triangles 139 -> 47 (main before the field remesh had 76). The rest would
need merges larger than the local error. Still open: loops that start at
the openings and run into the grips, and a sparser screen area.

**Field-aligned casing (feature/quad-flow-remesh)** - after the rows and
the evening out, `remeshAlongField()` in `src/core/fieldremesh.cpp`
rebuilds the surface between feature lines and rows as quads along a cross
field (`src/core/crossfield.cpp`, Instant Meshes style orientation and
position fields on a vertex hierarchy). The surface is refined, vertices of
one lattice point merge and snap, edges turn to join lattice neighbours.
Feature line vertices slide and merge along straight stretches; rows and
the vertices right beside them stay, so the trackpad rims keep quads on
both sides. Lattice spacing follows the reduction's own vertex density,
graded slowly; one scale factor brings the count back to what the
reduction chose, flat parts take the full factor and curved parts only its
square root, so the screen stays sparse. Deck: quad area 67% -> 75%, screen
87 triangles (main 63), grips about 93% of main's triangles. Open: thin
triangles 146 (main 76), grips slightly sparser than main, loops do not yet
run from the openings into the grips.

**Evening out the casing (feature/quad-flow-field)** - after the rows,
`regularizeSurface()` in `src/core/regularize.cpp` turns edges of nearly
flat triangle pairs towards six triangles per vertex and smooths vertices
along the surface, keeping feature lines and rows. Vertices with nine or
more edges on the Deck: 76 -> 10. Next: a cross field on the casing,
aligned with feature lines and rows, to steer turns and moves, then a
field-aligned remesh between the openings.

**Support loops (feature/quad-flow-loops)** - Quad Flow rebuilds the faces
around every closed feature line as rows of quads that grow outward until
they reach the region boundary, another rim or the surrounding spacing
(`src/core/supportloops.cpp`, called from `remesh()`, which measures the
budget the rows need). Numbers and images are in the benchmark under
"Support loops around openings". Reproduce with `isoform_cli retopology`
and `tools/retopology_views.py` (see docs/retopology.md). Growing the rows
farther (up to 24 cells, regions split halfway between rims) did not move
the whole-mesh numbers: the casing keeps the fans of the triangle
reduction. Next step: remesh the casing between the openings along the
rows (field-aligned quads) instead of patching around each rim.

The last measured default is `6314777`, with rim diagnostics in `71eccce`.
The last default change was barely visible. The new core-only experiment
constructs whole supporting strips from feature boundaries. The experimental fifth method has been removed. Keep the four existing
methods and avoid adding new dependencies. No change to the editor or exported Deck yet.

**Completed checkpoint** â€” `planarQuadBand` in `src/core/quadband.cpp`
accepts two ordered strictly convex nested planar loops (3â€“512 vertices
each, equal counts). It scores cyclic correspondences and returns faces
referencing the caller's indices. It neither finds regions nor removes
old faces. In `tests/test_quadband.cpp` the fixture supplies both rings
and assembles a plate with 16 quads in place of 64 fan triangles. The
test verifies winding, volume, watertightness and a lower runtime count.

**Whole Deck checkpoint** — `findPlanarBands` scans a closed triangle
mesh and returns candidate faces plus source triangle IDs. The full
assembly comparison in the benchmark found no casing candidates.
Keep the detector off the editor path. The earlier manually supplied
trackpad contours do not exist as matching loops in the sampled shell.

**Pause after 8b84c39** — no side-wall replacement has been implemented.
The ignored local `build/actual80.obj` is a full 23,606-triangle capture
from the editor's Quad Flow polygon result at the benchmark settings.
On another checkout export the group again. Use the actual polygons,
keeping quad diagonals hidden. The older trackpad demo used supplied
contours and is unsuitable for judging the casing.

**First measurement** — select polygons whose every vertex is within
0.02 mm of Y = -58.41 mm. Count undirected edges used once among these
polygons, then restrict both endpoints to |X| <= 55 mm. Above Z = -9 mm
there are 11 boundary edges spanning X = -49.51 to 53.51 mm. Below it
there are 22 spanning -53.32 to 53.78 mm. These windows have slightly
different endpoints. This is a sampling diagnostic, not a correspondence.
Toward the right grip the upper selection fragments. Do not sort
disconnected edges together or hard-code these model coordinates.

**Next checkpoint** — build a bevelled wall fixture with unequal counts.
Trace connected open chains, clip to a shared span and compare cumulative
arclength. Test whether splitting sparse edges while updating adjacent
bevel faces can avoid T-junctions within the budget. Reject branches and
keep the input on failure. Preserve the exterior boundary, validate
source deviation, silhouette, winding, intersections, manifold incidence
and triangle budget. Compare complete meshes including both grips.
Do not spend unused triangles just to reach the ceiling.

Keep one verified change per commit. Update this section in the same commit
whenever the next starting point changes. Record a failing command and
the last passing commit if interrupted. Keep experimental builds separate.

## Where the current result comes from

- `src/editor/retopologypanel.cpp` separates profiles from sampled parts,
  reserves the profile budget and enforces the final ceiling. A tight
  budget can invoke a further reduction after relaxation.
- `src/core/remesh.cpp` reduces, flips diagonals and relaxes the sampled
  mesh. The flow pass builds temporary polygon constraints, follows
  locally straight rows and limits large adjacent area jumps.
- `src/core/retopology.cpp` pairs existing triangles. Quad Flow is the
  fourth and default method. A polygon's stored diagonal joins corners
  0 and 2. A triangle repeats corner 2. Keep the existing pairing API's
  triangulation-preservation contract intact.
- `tests/test_retopology.cpp` covers the bore, rounded box and mirrored
  grips. `tools/mesh_quality.py` and `tools/deck_rims.py` measure the
  sampled casing separately. See the benchmark for regions and settings.

## Evidence and limits

The last spacing pass reduced casing p95 area ratio from 6.48 to 6.13,
with 76 thin triangles and 23,606 assembly triangles unchanged. Median
row turns barely changed. The screen and pad rims close, but only 0.9%
of the screen perimeter and 9â€“14% of pad perimeters have quads on both
sides. Sparse planar interiors are intentional. Judge support on the
visible side as well as overall coverage.

Increasing quad count, retuning pair scores, preserving a uniform grid
and protecting every crease neighbour did not reliably form strips.
Avoid another broad weight sweep. The checker layouts still overlap.
UV generation is outside this issue. The optional local comparison
`build/quad-flow-80.html` and `build/quad-flow-80-review.zip` are ignored
artifacts, not prerequisites for building or testing.

## Checks

Run from the branch root in PowerShell.

```powershell
git status -sb
git log -4 --oneline
python tools/build.py --target core_tests --test
python -B tools/test_mesh_quality.py
python tools/check_glsl.py
git diff --check
```

For viewport or integration changes also build `isoform` and `gpu_check`
and run `build/src/gpu/gpu_check.exe build`. The starting checkpoint passed
99 core tests, six measurement tests, shader checks and the earlier GPU checks on the default implementation. Use
the exact issue settings for visual review. Never infer a visual win from
the aggregate score alone.
