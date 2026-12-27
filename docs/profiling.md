# Profiling editor frames

Back to the [README](../README.md).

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
