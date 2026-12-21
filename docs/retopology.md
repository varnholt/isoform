# Retopology for static game assets

The first release should let an artist select a shape or group, set a triangle budget,
inspect a quad-dominant wireframe and export editable geometry. The original SDF stays
editable. Prioritize silhouette, feature preservation and regular spacing over quad count.

## Tonight — prove the mesh representation and measure a baseline

Time box the first session to about three hours. Keep it CPU-only so the experiment
runs in core_tests without a window or GPU. Start from a clean worktree to keep the
uncommitted texture, preview and drag work separate.

1. **First 45 minutes — faces and validation.** Add a small indexed mixed-face type
   in src/core/retopology.h and .cpp. Store three or four ordered vertex indices per
   face and a chosen diagonal for each quad. Convert to the existing Mesh for validation
   and rendering. Register the source in src/core/CMakeLists.txt and
   tests/test_retopology.cpp in tests/CMakeLists.txt. Start with a square split into
   two triangles. Check winding, index bounds, repeated vertices and zero area.
2. **Next hour — pair triangles.** Build an undirected edge table with oriented
   incident faces. Consider only two oppositely wound neighbours. Remove their shared
   edge tentatively. Reject creases, concave or crossed boundaries, badly warped
   faces and slivers. Score candidates by corner angles, edge ratio and planarity.
   Sort by score with vertex IDs as tie breakers. Take disjoint pairs, preserve the
   original diagonal and retain unmatched triangles. Reject malformed input explicitly.
3. **Next 45 minutes — measure real shapes.** Use the analytic grid pattern from
   tests/test_meshing.cpp and polygonize() on a sphere, a rounded box and a box with
   a through-hole. Test two cell sizes and a half-cell translation. Compare input and
   output using the report below. Include negative tests for a folded pair, inconsistent
   winding and three faces sharing one edge.
4. **Last 30 minutes — record the result.** Run
   `python tools/build.py --target core_tests --test`. Record fixture settings,
   measurements and failures in this document. Save a local wireframe or simple OBJ
   for inspection if time permits. Keep generated files out of version control.

**Exit test.** A flat square becomes one quad. A sharp fold stays two triangles.
Re-triangulation recovers the original oriented triangles up to cyclic order and
permutation. Repeated runs give identical faces. Closed fixtures remain closed.
Pairing alone saves no runtime triangles. This experiment establishes how much
grid bias and uneven spacing remain before spending time on the editor.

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

## Next milestones

### 1. Control density and preserve features

Start with the existing VolumeSampler → DistanceGrid → polygonize path. Follow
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
