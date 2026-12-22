# Quad Flow handoff · issue 80

Start with [the issue](https://github.com/varnholt/isoform/issues/80) and
[the benchmark](quad-flow-benchmark.md). The working branch is
`feature/80-quad-flow`. The current local checkout is
`D:\worktrees\isoform-quad-flow-80`. Check the branch and status before
editing. The main checkout may be on unrelated work. Read AGENTS.md.
The work is local. For a transfer to another machine, include the branch
history or a verified Git bundle. A branch name alone is insufficient.

## Resume here

The last measured default is `6314777`, with rim diagnostics in `71eccce`.
The user saw very little visual difference. The next experiment is to
construct an entire supporting strip from feature boundaries before
choosing triangle diagonals. Keep the existing default available and
compare identical views. No new application dependencies or UI mode.

1. Build a native, opt-in core prototype on a planar annular patch. Start
   with two ordered, convex, nested loops with equal counts. Preserve
   boundary indices, choose a cyclic correspondence, emit one quad per
   interval and reject unsupported inputs. Prove a complete strip on a
   closed plate with a bore. Include an intentionally poor input layout.
2. Extract boundaries from connected coplanar triangle regions bounded
   by creases. Reject branches, multiple holes, ambiguous projections and
   incompatible counts. Keep the original patch on any failure.
3. Validate against the sampled surface before using the replacement.
   Check source deviation, silhouette, hard cuts, winding, internal
   intersections, manifold incidence, unchanged exterior boundaries and
   runtime triangle count. Never spend the remaining budget just to fill it.
4. Only then try the full Deck, followed by unequal counts and curved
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
- `src/core/retopology.cpp` pairs existing triangles. Both flow modes use
  the same vertex placement. A polygon's stored diagonal joins corners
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
97 core tests, six measurement tests, GPU checks and shader checks. Use
the exact issue settings for visual review. Never infer a visual win from
the aggregate score alone.
