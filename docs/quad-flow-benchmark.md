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

## Experimental Neural Quad Flow

The fifth method scores eligible triangle pairs after Quad Flow aligns the
field. It uses eight scale-independent measurements and 16 hidden units
to estimate whether a shared edge splits a quad. The 161 parameters are
embedded in C++. To retrain offline, run `python tools/train_quad_pairs.py`
with NumPy. Training uses synthetic split grids, with curved patches held
out. This measures diagonal recovery only.

On the Steam Deck at 1.15 mm and a 24,000 triangle ceiling, the sampled
shell retained the same 7,565 vertex positions and 15,126 oriented triangles.
The learned scorer produced 4,039 quads versus 4,036 for Quad Flow.
The 95th percentile corner error improved from 42.04 to 41.32 degrees,
while the 95th percentile adjacent quad area ratio rose from 6.43 to 6.52.
Keep Quad Flow as the default. Pair selection cannot redistribute vertices
along the grips or plan global loops. Profiles retain their existing loops.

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
