# Quad Flow benchmark for issue #80

Use the settings in [#80](https://github.com/varnholt/isoform/issues/80). Export the group as OBJ. Check its object names and select the sampled object so the procedural controls cannot mask changes in the shell.

```powershell
python tools/mesh_quality.py deck.obj --object 1_Steam_Deck --region left_grip -155 -60 -45 -115 0 5 --region right_grip 115 -60 -45 155 0 5 --region front -90 -60 -20 90 -53 1
python -B tools/test_mesh_quality.py
```

The initial measurements use the saved sampled-only export from the last pre-merge run of #76 (local file D:/worktrees/isoform-retopology/build/shellfix.obj, omit --object). It includes the shell and remaining sampled details. The full assembly had 23,606 runtime triangles.

| Region | Runtime triangles | Quads | Adjacent area ratio p95 | Quad angle error p95 | Thin triangles |
| --- | ---: | ---: | ---: | ---: | ---: |
| Sampled geometry | 15,126 | 3,665 | 8.75 | 42.48° | 112 |
| Right grip | 1,605 | 424 | 8.40 | 40.93° | 14 |
| Front strip | 798 | 137 | 8.24 | 44.98° | 14 |

Area ratios use larger face area divided by smaller across shared edges with a normal change below 40°. Quad errors measure absolute deviation from 90° per corner. Thin triangles have longest edge divided by corresponding altitude above 10. These are geometry measurements only. Compare wireframes and UV checkers independently.

## Spacing pass

The mixed ratio uses only edges shared by one triangle and one quad. Each column shows baseline → revised, with p95 used for ratios and angles.

| Region | All area ratios | Mixed area ratios | Quad angle error | Thin triangles |
| --- | ---: | ---: | ---: | ---: |
| Sampled geometry | 8.75 → 6.84 | 12.21 → 9.26 | 42.48° → 41.59° | 112 → 107 |
| Left grip | 7.79 → 6.00 | 11.54 → 8.04 | 43.52° → 40.27° | 12 → 12 |
| Right grip | 8.40 → 5.98 | 11.59 → 7.51 | 40.93° → 39.53° | 14 → 13 |
| Front strip | 8.24 → 5.78 | 15.60 → 6.42 | 44.98° → 45.57° | 14 → 14 |

Changing collapse priority worsened the front strip. The retained pass moves unlocked vertices along the sampled surface after diagonal optimization, then penalizes pairings that leave a large face beside small triangles. The sampled mesh went from 3,665 to 4,087 quads. Both assemblies have 23,606 runtime triangles. The front strip still needs straighter loops and better corner angles.

### Local unwrap check

Triangulate both sampled exports on the original diagonals. Confirm identical triangle indices and winding. Use Blender 5.0.1 conformal unwrap with margin 0.001. Cut at changes in dominant signed face-normal axis and at creases over 40° on the baseline, then reuse those exact 5,697 seam edges for the revised mesh.

The 95th percentile of the ratio of the two singular values of the triangle UV mapping fell from 1.028 to 1.025. Neither unwrap had inverted triangles. Using only dominant-axis seams left two inversions near the upper right shoulder on both meshes. The small change in stretch is specific to these seams.

Sampled volume changed by -0.084% and the largest triangle normal change was 39.23° or less. Neither measurement bounds distance from the original SDF. Follow up with silhouette comparisons, fewer seams and a visual checker test around the ports and grips.

## Row continuity

The reference is commit `b63cf4d`. These measurements use Quad Flow on
the Steam Deck group with 1.15 mm cells, 0.25 mm local error, a 40° crease
threshold, 32 profile segments, two relaxation passes and a 24,000 triangle
ceiling. Both builds used 23,606 runtime triangles, including 15,126 in the
sampled geometry. Run the command above on the sampled object.

For each incoming polygon edge, `continuation_median_deg` uses the smallest
turn to another visible edge at that vertex. Zero means straight ahead.
`straight_fraction` counts the fraction of these turns below 10°. The length
ratio compares the longer and shorter edges of pairs turning less than 30°.
A low median can still hide an interrupted row. Check the side view as well.

| Region | Median turn | Length ratio p95 | Adjacent area ratio p95 | Corner error p95 |
| --- | ---: | ---: | ---: | ---: |
| Sampled geometry | 23.11° → 20.53° | 2.96 → 2.82 | 6.51 → 6.48 | 39.46° → 38.56° |
| Left grip | 22.26° → 17.57° | 2.45 → 2.38 | 5.73 → 6.19 | 37.17° → 35.80° |
| Right grip | 21.39° → 17.40° | 2.72 → 2.61 | 5.70 → 5.70 | 34.72° → 34.50° |
| Front strip | 20.33° → 18.41° | 3.01 → 3.10 | 6.15 → 5.86 | 44.38° → 43.21° |

Sampled quads increased from 4,051 to 4,095 and thin runtime triangles
from 75 to 76. The left grip's area ratio and the front strip's length
ratio still need work. At a 12,000 triangle ceiling the final budget pass
used all 12,000 triangles, reduced the profiles to eight segments and
reported that preserving creases and local error was no longer guaranteed.

## Adjacent face spacing

Compare against `f2a49a0` using the same settings, regions and three views
as above. Add `--region cutouts 87 -44 -6 145 52 2 --region plane -75 -40 -4 75 40 1`
to include the right control cluster and the central screen area. Each
measurement uses the sampled object alone. The field relaxation penalizes
area jumps above 4:1 between the initially paired polygons on smooth
surfaces. Its influence is bounded so that a very large plane cannot
dominate the placement of vertices at a small opening.

| Region | Area ratio p95 | Corner error p95 | Median turn | Thin triangles |
| --- | ---: | ---: | ---: | ---: |
| Sampled geometry | 6.48 → 6.13 | 38.56° → 38.58° | 20.53° → 20.54° | 76 → 76 |
| Left grip | 6.19 → 5.48 | 35.80° → 35.58° | 17.57° → 17.82° | 7 → 7 |
| Right grip | 5.70 → 5.38 | 34.50° → 34.56° | 17.40° → 17.76° | 5 → 5 |
| Front strip | 5.86 → 5.51 | 43.21° → 43.20° | 18.41° → 18.94° | 14 → 14 |
| Cutouts | 7.14 → 6.64 | 38.81° → 38.58° | 22.35° → 22.33° | 6 → 6 |
| Plane | 10.00 → 8.43 | 38.26° → 40.54° | 19.16° → 18.19° | 0 → 0 |

Both samples contain 15,126 triangles with 0.502% thin triangles. The
central region retains 63 runtime triangles. Both assemblies use 23,606
of 24,000 triangles, including the same 13 profile parts. The median
turn regressed slightly on both grips and the front. Triangle fans at
openings and incomplete supporting loops remain visible.

| Polygon vertex valence | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Before | 245 | 3062 | 2399 | 1131 | 470 | 195 | 56 | 7 |
| After | 240 | 3066 | 2399 | 1128 | 462 | 206 | 57 | 7 |

The two exports have identical oriented triangle indices after restoring
the stored diagonals. Both are closed and manifold, with no triangle
normal reversals between builds. Absolute trilinear field residual at
vertices, triangle centres and edge midpoints (68,069 samples including
repeated midpoints) was 0.287 mm at p95 and 0.755 mm maximum in both
builds. The 0.25 mm local setting does not bound the full mesh error.
Maximum projected extent error against the sampled input changed from
0.280 to 0.286 mm across 360 directions in each principal view. This
tests the outer silhouette only and can miss concavities.

### UV comparison

Blender 5.0.1 angle-based unwrap, margin 0.001, on the triangulated
exports. Use the same seam indices and region membership from the
baseline for both meshes. Assign each triangle to the dominant signed
axis of its centroid relative to (0, 0, -12) divided componentwise by
(149.15, 58.4, 18). Cut at label changes. This 698-edge layout produced
85 → 86 nonpositive UV triangles on the right grip. It is unsuitable
for production.

Adding the baseline's 40° cuts gives 5,297 seam edges. Measure checker
anisotropy by the ratio of the two singular values of the surface-to-UV
map per triangle. A value of one preserves square proportions. At p95
the left grip measured 1.1911 → 1.1906, the right grip 1.1427 → 1.1403
and the cutouts 1.3507 → 1.3495. Neither grip had flipped UV triangles
with these seams. One nonpositive UV triangle remained around the
cutouts in each export. This is a fragmented diagnostic unwrap, with
no meaningful improvement in distortion or guarantee against overlap.

### Opening continuity

Run `python -B tools/deck_rims.py deck.obj --object 1_Steam_Deck` on
the untransformed example. Select only the sampled shell, or omit
`--object` for a sampled-only file. The tool uses the coordinates of the
example's pockets. It follows polygon edges with at least 20° of normal
change and checks the endpoints and quarter points against the XY rim.
For each opening it chooses the shortest closed path crossing a ray
from the centre exactly once, in the tightest successful band. Both
exports have a path at 0.35 mm for every tested opening except the B
well, which requires the 1.15 mm band. These are projected paths within
a depth window. A path can follow the bottom of a pocket.

The following percentages are weighted by 3D path length. They show
whether one or both incident faces are quads. They cannot establish
that the adjacent quads themselves form a complete supporting strip.

| Opening | At least one quad | Two quads |
| --- | ---: | ---: |
| Screen | 27.7% → 28.5% | 0.9% → 0.9% |
| Left pad | 68.8% → 68.8% | 13.7% → 13.7% |
| Right pad | 69.7% → 69.7% | 9.1% → 9.1% |
| A | 44.4% → 40.2% | 8.4% → 8.4% |
| B | 44.7% → 44.7% | 4.1% → 4.1% |
| X | 37.4% → 37.4% | 8.5% → 11.3% |
| Y | 53.8% → 57.8% | 15.0% → 10.8% |

For the general bore fixture, the core test separately checks for
nonzero winding on visible edges within one cell of both circular
rims. A small cycle adjacent to the opening cannot satisfy this check.

### UV fold and overlap checks

Two triangles had nonpositive UV orientation in each full shell with
the 5,297-edge layout. Marking the longest remaining uncut edge of each
affected baseline triangle as a seam and applying both cuts to both
exports removed the inversions. At 5,299 seams the p95 checker ratios
were 1.1885 → 1.1878 on the left grip, 1.1427 → 1.1403 on the right
and 1.3494 → 1.3457 around the cutouts.

A separate triangle intersection test projected UV triangles onto the
six unit edge normals of each candidate pair. Pairs with more than
1e-9 UV units of interval overlap on every axis counted as overlapping.
The 5,297-edge layout had 271 → 274 overlapping pairs. At 5,299 edges
there were still 266 → 269. Removing folds alone does not make these
layouts suitable for texturing.

## Automatic planar bands on the full assembly

With the row continuity settings above, a local editor experiment ran
`findPlanarBands` on the triangulated Quad Flow result before drawing.
Of 23,606 triangles, 640 belonged to ten eligible planar rings, five per
stick. None belonged to the casing. The detector requires a connected
planar region with exactly two strictly convex nested boundary loops
of equal size. The earlier trackpad preview supplied artificial loops.

For comparison, mark each candidate's source triangles. Walk the original
polygons in order, counting two triangles per quad. Reject a partially
marked quad. Keep all unmarked polygons and append the candidate faces
using the original positions. Both full assemblies were watertight with
23,606 triangles and zero measured volume difference. Sorting faces after
rotating each quad to start at its lowest vertex index gave identical
oriented polygon lists. The two full-view PNGs were byte-identical.
This experiment gives no support for enabling the pass in the editor.

## Support loops around openings

Compare `fc739e1` (main before this change) with the support loop branch,
using the issue settings and the same regions. Both meshes come from
`isoform_cli retopology` (see [retopology.md](retopology.md)), which runs
the panel's own code. Images are side by side, before on the left, from
the fixed cameras in `tools/retopology_views.py`.

Quad Flow rebuilds the faces around each closed feature line (the rim of
an opening) as rows: one row of quads along the rim, then rows that grow
about 1.3 times wider each and get coarser, at most halving their points,
until they reach the spacing of the surrounding mesh. A row that comes
within a row width of the region's boundary ends there and the next rows
run on through that point, so rows fill the region instead of ending in
one wide join. The region reaches up to 12 cells out and stops at other
rims, so a narrow gap between two rims becomes a single row. A side is
left unchanged when the rows would cross another feature, fold over, add
slivers or exceed the budget. The budget kept free for the rows is
measured: reduce with a small reserve, build the rows, and reduce further
by what they still need (at most three tries).

| Region | Area ratio p95 | Mixed ratio p95 | Corner error p95 | Median turn | Thin triangles |
| --- | ---: | ---: | ---: | ---: | ---: |
| Sampled geometry | 6.13 -> 6.08 | 8.20 -> 8.64 | 38.58 -> 37.16 | 20.54 -> 19.59 | 76 -> 82 |
| Cutouts | 6.64 -> 5.62 | 8.86 -> 7.02 | 38.58 -> 34.69 | 22.33 -> 17.16 | 6 -> 10 |
| Left grip | 5.48 -> 5.91 | 8.14 -> 8.64 | 35.58 -> 35.70 | 17.82 -> 17.76 | 7 -> 8 |
| Right grip | 5.38 -> 5.70 | 7.37 -> 8.23 | 34.56 -> 33.15 | 17.76 -> 17.63 | 5 -> 6 |
| Front strip | 5.51 -> 5.47 | 6.18 -> 6.98 | 43.20 -> 40.33 | 18.94 -> 18.30 | 14 -> 14 |

Opening rims with quads on both sides (`tools/deck_rims.py`, by length):
left pad 13.7% -> 25.3%, right pad 9.1% -> 23.4%, A 8.4% -> 15.4%.
Runtime triangles 23,606 -> 23,994 of 24,000. Quads cover 65.6% -> 66.5%
of the sampled area; vertices with seven or more edges 732 -> 751.

The rows hold up at other budgets: at 20,000 the cutouts go from
8.92 / 15.97 (area / mixed p95, without rows) to 7.23 / 10.21, at 28,000
both pads keep about a third of their rim between quads. The grips pay for
the rows with a slightly coarser reduction.

What the rows do not fix: the casing between openings keeps the fans of
the triangle reduction. Rows stop where their region does, after two to
six rings, because a ring must not wrap around another opening, and the
reduced mesh around them is coarse (3 to 5 mm edges) with its own high
valence vertices. The joins between the last row and that mesh show as
amber fans in the images. Reaching the grips with rows needs the casing
itself to be remeshed along the rows (a field-aligned quad remesh between
the openings), not patched around each rim.

## Evening out the casing

First step towards remeshing the casing between the openings. After the
rows are built, Quad Flow evens out the reduced surface around them
(`src/core/regularize.cpp`): it turns the shared edge of two nearly flat
triangles (within 20 degrees) when that moves edges from crowded vertices
to sparse ones, aiming at six triangles per vertex, and moves each free
vertex half way to the middle of its neighbours along the surface. Feature
lines and the rows stay as they are; no edge or triangle moves farther off
the surface than the local error. The triangle count does not change.

Same settings and regions as above: main, then the support loop branch
(#119), then this step.

| Region | Area ratio p95 | Mixed ratio p95 | Corner error p95 | Median turn | Thin triangles |
| --- | ---: | ---: | ---: | ---: | ---: |
| Sampled geometry | 6.13 / 6.08 / 6.12 | 8.20 / 8.64 / 8.68 | 38.58 / 37.16 / 36.73 | 20.54 / 19.59 / 19.99 | 76 / 82 / 86 |
| Cutouts | 6.64 / 5.62 / 5.59 | 8.86 / 7.02 / 7.78 | 38.58 / 34.69 / 35.45 | 22.33 / 17.16 / 17.72 | 6 / 10 / 8 |
| Left grip | 5.48 / 5.91 / 6.33 | 8.14 / 8.64 / 8.97 | 35.58 / 35.70 / 34.66 | 17.82 / 17.76 / 17.22 | 7 / 8 / 12 |
| Right grip | 5.38 / 5.70 / 5.67 | 7.37 / 8.23 / 7.96 | 34.56 / 33.15 / 33.87 | 17.76 / 17.63 / 16.91 | 5 / 6 / 6 |

| Whole sampled mesh | main | #119 | this step |
| --- | ---: | ---: | ---: |
| Vertices with seven or more edges (fans) | 732 | 751 | 560 |
| Vertices with nine or more edges | 64 | 76 | 10 |
| Share of the area covered by quads | 65.6% | 66.5% | 67.3% |
| Quads | 4,083 | 4,327 | 4,413 |
| Right pad rim with quads on both sides | 9.1% | 23.4% | 30.1% |

The large fans are gone. What remains: quads still follow the reduced
triangles rather than a direction field, so loops do not yet run from the
openings into the grips, and evening out makes the left grip's face sizes
a little less even. The next step is a cross field on the casing
(aligned with feature lines and the rows) that steers which edges are
turned and where vertices move, then a field-aligned remesh of the casing.

## Field-aligned casing

Same settings and regions; main, #119 (rows), #127 (evening out), the first
version of the field-aligned remesh, and the current one. Images in
`docs/images/quad_flow_remesh_*.png`.

| Whole sampled mesh | main | #119 | #127 | first | now |
| --- | ---: | ---: | ---: | ---: | ---: |
| Fan vertices (7+ edges) | 732 | 751 | 560 | 278 | 476 |
| Vertices with 9+ edges | 64 | 76 | 10 | 15 | 27 |
| Quad area | 65.6% | 66.5% | 67.3% | 85.3% | 75.3% |
| Area ratio p95 | 6.13 | 6.08 | 6.12 | 5.20 | 5.67 |
| Mixed ratio p95 | 8.20 | 8.64 | 8.68 | 7.36 | 8.03 |
| Thin triangles | 76 | 82 | 86 | 142 | 146 |
| Screen region triangles | 63 | 51 | 59 | 345 | 87 |
| Left grip triangles | 1458 | 1442 | 1438 | 1262 | 1364 |
| Right grip triangles | 1591 | 1559 | 1561 | 1440 | 1475 |
| Left / right pad rim between quads | 13.7 / 9.1% | 25.3 / 23.4% | 25.9 / 30.1% | 4.1 / 3.9% | 30.7 / 31.4% |
| Retopology time | | | about 7.2 s | 11-15 s | about 7.8 s |

Regions: screen -75 -40 -4 75 40 1, left grip -155 -60 -45 -115 0 5, right
grip 115 -60 -45 155 0 5.

## Slivers where the grid meets feature lines

Same settings and regions. The field remesh now treats a triangle as a sliver
by the same rule the quality report uses (longest edge squared over ten times
twice the area), and a sliver whose short edge lies on a straight stretch of
a feature line merges along the line. Images: `docs/images/quad_flow_finish_*.png`,
before on the left.

| Whole sampled mesh | before | now |
| --- | ---: | ---: |
| Thin triangles | 146 | 139 |
| Quads | 4,459 | 4,444 |
| Area ratio p95 | 5.67 | 5.70 |
| Mixed ratio p95 | 8.03 | 7.87 |
| Left / right grip triangles | 1364 / 1475 | 1368 / 1477 |
| Rims (tools/deck_rims.py) | | unchanged |
| Vertices with two visible edges | 2 | 2 |

What blocks the rest: right after the field remesh the casing has about 290
thin triangles by this rule; later relaxation brings that to about 150. In
the sliver pass about 50 slivers per pass have a short edge whose two ends
are both locked (rows around openings or bent feature lines), so neither a
merge nor a turn of the long edge is allowed. They sit on the rows around
the right buttons and the openings, not on the open grid. The next step is
to let the rows themselves drop a point where a row coarsens next to the
lattice, instead of cleaning up afterwards.

## Thin triangles after relaxation

Same settings and regions. After the last relaxation pass Quad Flow now
goes over every thin triangle (the report's rule) once more: it turns the
longest edge where the two triangles on it are within 20 degrees of each
other, or else merges the shortest edge where that moves the surface less
than the local error. A change is kept only if no face folds, fewer
triangles around it are thin, and no changed edge strays farther from the
sampled surface than the local error or than the edge it replaces. Merging
lowers the triangle count a little; nothing is added. Image:
`docs/images/quad_flow_thin_top_right_controls.png`, before on the left.

| Whole sampled mesh | before | now |
| --- | ---: | ---: |
| Thin triangles | 139 | 47 |
| Runtime triangles (sampled / assembly) | 15,064 / 23,544 | 14,964 / 23,444 |
| Quads | 4,444 | 4,429 |
| Area ratio p95 | 5.70 | 5.55 |
| Mixed ratio p95 | 7.87 | 7.77 |
| Corner error p95 | 37.45 | 37.45 |
| Vertices with 7+ / 9+ edges | 472 / 27 | 476 / 22 |
| Thin triangles: cutouts / left grip / right grip / front | 27 / 13 / 6 / 8 | 13 / 4 / 0 / 4 |
| Rims (tools/deck_rims.py) | | unchanged, B well 60.8% -> 64.5% with one quad |

Both meshes are closed with every edge used once in each direction. The
left grip's area ratio p95 went from 4.82 to 4.89. The box with a bore in
the core tests (0.6 mm cells, 4,000 triangles) goes from 143 thin
triangles to 12.

Most of the 47 that remain would need a merge that moves the surface by
more than the local error.

## UV checker and mirrored features

Compares the export the issue started from (the sampled shell from #76, 15,126
runtime triangles) with main after #190 (14,964). Both meshes are unwrapped
by the same rule, with `tools/uv_checker.py` in Blender 5.0:

```powershell
blender --background --factory-startup --python tools/uv_checker.py -- deck.obj --object 1_Steam_Deck --region left_grip -155 -60 -45 -115 0 5 --region right_grip 115 -60 -45 155 0 5 --region cutouts 87 -44 -6 145 52 2 --region left_cutouts -145 -44 -6 -87 52 2 --region front -90 -60 -20 90 -53 1
```

By default it cuts where a face turns to another side of the model's
bounding box and at creases over 40 degrees, then unwraps angle based.
`--method smart --angle 66` uses Smart UV Project instead. The two meshes
have different edges, so the same rule gives different seams; using the
very same seams is only possible for two meshes with the same triangles.
Stretch is the larger over the smaller singular value of each triangle's
surface-to-UV map (1 keeps a checker square square).

| Checker stretch, p95 (area-weighted mean) | issue start | main |
| --- | ---: | ---: |
| Cut at box sides and creases: left grip | 1.152 (1.037) | 1.137 (1.050) |
| right grip | 1.178 (1.036) | 1.141 (1.033) |
| right controls (cutouts) | 1.208 (1.014) | 1.194 (1.014) |
| left controls | 1.161 (1.009) | 1.164 (1.007) |
| front strip | 1.109 (1.052) | 1.171 (1.054) |
| whole shell | 1.171 (1.024) | 1.173 (1.066) |
| Smart UV Project: left / right grip | 1.424 / 1.421 | 1.601 / 1.557 |
| right / left controls | 1.288 / 1.311 | 1.388 / 1.506 |
| whole shell | 1.387 | 1.522 |

Charts: 557 -> 660 when cut at box sides and creases, 634 -> 684 with
Smart UV Project. Flipped UV triangles: 4 -> 5 and 0 -> 0.

With seams and an angle based unwrap the grips and the right controls
stretch a little less at p95 and the front strip a little more; the whole
shell is about the same. Smart UV Project stretches main's mesh more:
it flattens each chart onto one plane, and main has fewer, larger faces
on the curved grips (1,360 and 1,469 runtime triangles, from 1,469 and
1,605), so each face leans further from its chart's plane. For textures,
cut seams and unwrap angle based rather than project.

### Mirrored features

The grips and the trackpads are mirror images of each other on the casing.
Same settings and regions as above; trackpads are `--region left_pad -128
-22 -6 -89 22 2` and `--region right_pad 89 -22 -6 128 22 2`.

| Left / right | issue start | main |
| --- | ---: | ---: |
| Grip runtime triangles | 1469 / 1605 | 1360 / 1469 |
| Grip area ratio p95 | 7.79 / 8.40 | 4.89 / 5.43 |
| Grip mixed ratio p95 | 11.54 / 11.59 | 7.01 / 8.53 |
| Grip corner error p95 | 43.52 / 40.93 | 35.61 / 34.42 |
| Grip median turn | 22.21 / 22.61 | 14.88 / 18.00 |
| Grip vertices with 7+ edges | 90 / 92 | 41 / 76 |
| Grip thin triangles | 12 / 14 | 4 / 0 |
| Trackpad runtime triangles | 325 / 337 | 409 / 459 |
| Trackpad area ratio p95 | 8.71 / 8.78 | 5.43 / 4.92 |
| Trackpad rim between quads (`tools/deck_rims.py`) | 7.0% / 4.2% | 30.6% / 31.4% |

The trackpads match each other closely on both meshes. The grips got
more even on both sides, but they no longer match as well as they did:
the right grip keeps almost twice as many fan vertices as the left one,
and its rows turn more. That is the next thing to look at for the grips.

### Screen area

The screen pocket's floor is 88 runtime triangles on main (63 before the
field-aligned casing). Triangles on a flat patch are about its rim
vertices plus twice its inner vertices; the rim holds about 50 vertices,
so even an empty floor would take about 48. The inner vertices follow
the lattice spacing, which grows by at most 0.1 per millimetre from the
dense rounded edge at the floor's rim. Letting the spacing grow faster
on flat parts (0.2 to 0.4 per millimetre), or sizing flat parts only by
that growth, brought the floor to 67-73 triangles at 24,000, but at a
20,000 budget the same change gave 107-115 instead of 97: the count
follows small changes elsewhere more than the setting. Sizing the
lattice by edge lengths instead of face areas made the casing more
regular (vertices with 7+ edges 476 -> 350, quads 4,429 -> 4,681 at
24,000) but the floor denser (125) and, at 20,000, raised thin triangles
from 112 to 189. None of these was kept.
