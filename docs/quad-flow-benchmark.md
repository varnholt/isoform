# Quad Flow benchmark for issue #80

Use the settings in [#80](https://github.com/varnholt/isoform/issues/80). Export the group as OBJ. Check its object names and select the sampled object so the procedural controls cannot mask changes in the shell.

```powershell
python tools/mesh_quality.py deck.obj --object 1_Steam_Deck --region right_grip 115 -60 -45 155 0 5 --region front -90 -60 -20 90 -53 1
python -B tools/test_mesh_quality.py
```

The initial measurements use the saved sampled-only export from the last pre-merge run of #76 (local file D:/worktrees/isoform-retopology/build/shellfix.obj, omit --object). It includes the shell and remaining sampled details. The full assembly had 23,606 runtime triangles.

| Region | Runtime triangles | Quads | Adjacent area ratio p95 | Quad angle error p95 | Thin triangles |
| --- | ---: | ---: | ---: | ---: | ---: |
| Sampled geometry | 15,126 | 3,665 | 8.75 | 42.48° | 112 |
| Right grip | 1,605 | 424 | 8.40 | 40.93° | 14 |
| Front strip | 798 | 137 | 8.24 | 44.98° | 14 |

Area ratios use larger face area divided by smaller across shared edges with a normal change below 40°. Quad errors measure absolute deviation from 90° per corner. Thin triangles have longest edge divided by corresponding altitude above 10. These are geometry measurements only. Compare wireframes and UV checkers independently.

Next experiment: add a local area-ratio penalty to Quad Flow collapse ordering in src/core/remesh.cpp. Compare the same regions with unchanged sampling and budget, including the mirrored grip. Check silhouette and hard cuts before accepting any improvement.
