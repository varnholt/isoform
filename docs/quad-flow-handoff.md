# Quad Flow handoff · issue 80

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

The last measured default is `6314777`, with rim diagnostics in `71eccce`.
The last default change was barely visible. The new core-only experiment
constructs whole supporting strips from feature boundaries. The experimental fifth method has been removed. Keep the four existing
methods and avoid adding new dependencies. No change to the editor or exported Deck yet.

**Completed checkpoint** — `planarQuadBand` in `src/core/quadband.cpp`
accepts two ordered strictly convex nested planar loops (3–512 vertices
each, equal counts). It scores cyclic correspondences and returns faces
referencing the caller's indices. It neither finds regions nor removes
old faces. In `tests/test_quadband.cpp` the fixture supplies both rings
and assembles a plate with 16 quads in place of 64 fan triangles. The
test verifies winding, volume, watertightness and a lower runtime count.

**Next checkpoint** — start with the fan fixture in the test. Give the
extractor only its triangle mesh and a seed face. Compare both recovered
rings against the known loops up to rotation and reversal. Do not rely on
the fixture's vertex numbering or on the Deck's dimensions.

1. Extract boundaries from connected coplanar triangle regions bounded
   by creases. Reject branches, multiple holes, ambiguous projections and
   incompatible counts. Keep the original patch on any failure.
2. Validate against the sampled surface before using the replacement.
   Check source deviation, silhouette, hard cuts, winding, internal
   intersections, manifold incidence, unchanged exterior boundaries and
   runtime triangle count. Never spend the remaining budget just to fill it.
3. Only then try the full Deck, followed by unequal counts and curved
   grips. A planar two-loop proof does not solve the multi-opening casing.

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
of the screen perimeter and 9–14% of pad perimeters have quads on both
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
