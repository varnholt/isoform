#!/usr/bin/env python3
"""Runs each interactive editor tool once with a scripted stroke or drag and checks that it worked.

Every case starts the editor in its snapshot mode (see src/editor/snapshot.cpp) on an example scene, plays one mouse
stroke, saves a picture and quits. A case passes when the editor exits cleanly and the picture differs from the same
run with the mouse only hovering (retopology: from the scene left alone), so the tool really acted.
It needs a GPU, so it is a local check:

    python tools/check_editor_tools.py [--editor build/src/editor/isoform.exe] [--keep <folder>]
"""

import argparse
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TIMEOUT_SECONDS = 300
# share of picture bytes that must differ before a picture counts as changed; two runs without a stroke match exactly,
# a gizmo that is only highlighted changes about 0.04 % and a single short sculpt stroke about 0.1 %
MIN_CHANGED_SHARE = 0.0006
IDLE_STEPS = 60  # frames before a stroke starts, so the first shader is built and the surface can be picked


def stroke(points, steps_per_leg=12):
    """Scripted viewport mouse (fractions of the viewport): wait, press at the first point, drag through the rest, let go."""
    first = points[0]
    steps = [(first[0], first[1], 0)] * IDLE_STEPS
    for start, end in zip(points, points[1:]):
        for i in range(steps_per_leg):
            t = i / steps_per_leg
            steps.append((start[0] + t * (end[0] - start[0]), start[1] + t * (end[1] - start[1]), 1))
    steps += [(points[-1][0], points[-1][1], 1), (points[-1][0], points[-1][1], 0)]
    return ";".join(f"{x:.4f},{y:.4f},{down}" for x, y, down in steps)


def then_click(steps, at, moves=12):
    """Adds to a stroke: move the free mouse to at (the next creation step, e.g. a box's height follows it), then click."""
    last = [float(v) for v in steps.rsplit(";", 1)[1].split(",")[:2]]
    hover = [
        (last[0] + (i / moves) * (at[0] - last[0]), last[1] + (i / moves) * (at[1] - last[1]), 0)
        for i in range(1, moves + 1)
    ]
    hover += [(at[0], at[1], 1), (at[0], at[1], 0)]
    return steps + ";" + ";".join(f"{x:.4f},{y:.4f},{down}" for x, y, down in hover)


def drag(start, end, steps=16):
    """Scripted window input (pixels of the 1600 x 960 snapshot window): hover, press at start, drag to end, let go."""
    events = [(IDLE_STEPS, *start, 0), (IDLE_STEPS + 2, *start, 1)]
    for i in range(1, steps + 1):
        t = i / steps
        events.append((IDLE_STEPS + 2 + i, start[0] + t * (end[0] - start[0]), start[1] + t * (end[1] - start[1]), 1))
    events.append((IDLE_STEPS + steps + 4, *end, 0))
    return ";".join(f"{frame},{x:.0f},{y:.0f},{buttons}" for frame, x, y, buttons in events)


# the middle of the sculpt ball's gizmo, where it stands in the snapshot window
GIZMO_CENTRE = (761, 512)
ROTATE_RING = (GIZMO_CENTRE[0] - 50, GIZMO_CENTRE[1])  # the left of the rotate gizmo's outer ring (turns in the view)
ACROSS = [(0.42, 0.5), (0.5, 0.47), (0.58, 0.5)]

# name, scene, selected id, environment of the run that plays the stroke
CASES = [
    ("sculpt stroke", "sculpt_ball", 1, {"ISOFORM_SNAPSHOT_TOOL": "sculpt", "ISOFORM_SNAPSHOT_MOUSE": stroke(ACROSS)}),
    (
        "drag creation (box)",
        "sculpt_ball",
        1,
        {
            "ISOFORM_SNAPSHOT_TOOL": "create:box",
            "ISOFORM_SNAPSHOT_MOUSE": then_click(stroke([(0.45, 0.45), (0.56, 0.56)]), (0.56, 0.48)),
        },
    ),
    # the box stays waiting for its height click: the editor must still settle while the mouse rests
    (
        "box waiting for its height",
        "sculpt_ball",
        1,
        {"ISOFORM_SNAPSHOT_TOOL": "create:box", "ISOFORM_SNAPSHOT_MOUSE": stroke([(0.45, 0.45), (0.56, 0.56)])},
    ),
    (
        "rope from start to end",
        "sculpt_ball",
        1,
        {"ISOFORM_SNAPSHOT_TOOL": "draw_line:rope", "ISOFORM_SNAPSHOT_MOUSE": stroke([(0.35, 0.75), (0.65, 0.75)])},
    ),
    (
        "curve tube",
        "sculpt_ball",
        1,
        {"ISOFORM_SNAPSHOT_TOOL": "curve_tube", "ISOFORM_SNAPSHOT_MOUSE": stroke(ACROSS)},
    ),
    (
        "repeat along curve",
        "sculpt_ball",
        1,
        {"ISOFORM_SNAPSHOT_TOOL": "repeat_along_curve", "ISOFORM_SNAPSHOT_MOUSE": stroke(ACROSS)},
    ),
    (
        "scatter",
        "sample_scene",
        4,
        {"ISOFORM_SNAPSHOT_TOOL": "scatter", "ISOFORM_SNAPSHOT_MOUSE": stroke(ACROSS)},
    ),
    (
        "fix surface drag",
        "skeleton_bear",
        1,
        {
            "ISOFORM_SNAPSHOT_TOOL": "surface_fix",
            "ISOFORM_SNAPSHOT_COMMANDS": "checker",
            "ISOFORM_SNAPSHOT_MOUSE": stroke(ACROSS),
        },
    ),
    ("move gizmo drag", "sculpt_ball", 1, {"ISOFORM_SNAPSHOT_INPUT": drag(GIZMO_CENTRE, (881, 530))}),
    (
        "rotate gizmo drag",
        "sculpt_ball",
        1,
        {
            "ISOFORM_SNAPSHOT_COMMANDS": "rotate",
            "ISOFORM_SNAPSHOT_INPUT": drag(ROTATE_RING, (GIZMO_CENTRE[0] - 20, GIZMO_CENTRE[1] + 60)),
        },
    ),
    (
        "scale gizmo drag",
        "sculpt_ball",
        1,
        {"ISOFORM_SNAPSHOT_COMMANDS": "scale", "ISOFORM_SNAPSHOT_INPUT": drag(GIZMO_CENTRE, (841, 470))},
    ),
    ("retopology from the panel", "sculpt_ball", 1, {"ISOFORM_SNAPSHOT_COMMANDS": "retopology"}),
]

# reversing a part's rows leaves the checker looking the same, so for this tool only a clean exit is checked
EXIT_ONLY = {"fix surface drag"}


def scene_file(name):
    """An example, or a plain scene kept for the tests."""
    example = ROOT / "examples" / f"{name}.isoform"
    return example if example.exists() else ROOT / "tests" / "scenes" / f"{name}.isoform"


def run(editor, scene, selection, extra, picture):
    env = dict(os.environ)
    env.update(
        {
            "ISOFORM_SNAPSHOT": str(picture),
            "ISOFORM_SNAPSHOT_SCENE": str(scene_file(scene)),
            "ISOFORM_SNAPSHOT_SELECT": str(selection),
        }
    )
    env.update(extra)
    # the picture is taken only after the whole stroke has been played, one step per frame
    if "ISOFORM_SNAPSHOT_MOUSE" in extra:
        env["ISOFORM_SNAPSHOT_FRAMES"] = str(extra["ISOFORM_SNAPSHOT_MOUSE"].count(";") + 30)
    if "ISOFORM_SNAPSHOT_INPUT" in extra:
        env["ISOFORM_SNAPSHOT_FRAMES"] = str(int(extra["ISOFORM_SNAPSHOT_INPUT"].rsplit(";", 1)[1].split(",")[0]) + 30)
    try:
        result = subprocess.run(
            [str(editor)], env=env, cwd=editor.parent, capture_output=True, text=True, timeout=TIMEOUT_SECONDS
        )
    except subprocess.TimeoutExpired:
        return "timed out"
    if result.returncode != 0:
        return f"exit code {result.returncode}: {result.stderr.strip()[-300:]}"
    if not picture.exists():
        return "no picture saved"
    return None


def changed_share(a, b):
    first, second = a.read_bytes(), b.read_bytes()
    if len(first) != len(second):
        return 1.0
    differing = sum(1 for x, y in zip(first, second) if abs(x - y) > 8)
    return differing / len(first)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    default_editor = ROOT / "build" / "src" / "editor" / ("isoform.exe" if os.name == "nt" else "isoform")
    parser.add_argument("--editor", type=Path, default=default_editor)
    parser.add_argument("--keep", type=Path, help="folder to keep the pictures in")
    parser.add_argument("--only", help="run only the cases whose name contains this text")
    args = parser.parse_args()
    folder = args.keep or Path(tempfile.mkdtemp(prefix="isoform_tools_"))
    folder.mkdir(parents=True, exist_ok=True)
    editor = args.editor.resolve()

    failures = 0
    for name, scene, selection, extra in CASES:
        if args.only and args.only not in name:
            continue
        started = time.monotonic()
        stem = folder / name.replace(" ", "_").replace("(", "").replace(")", "")
        # the same run with the mouse only hovering: the tool is active and its panel shows, but it never acts
        baseline = dict(extra)
        for key in ("ISOFORM_SNAPSHOT_MOUSE", "ISOFORM_SNAPSHOT_INPUT"):
            if key in extra:
                baseline[key] = extra[key].replace(",1;", ",0;")
        if "retopology" in extra.get("ISOFORM_SNAPSHOT_COMMANDS", ""):
            baseline = {}  # retopology changes the picture by itself: compare with the scene left alone
        error = run(editor, scene, selection, baseline, stem.with_name(stem.name + "_hover.bmp"))
        error = error or run(editor, scene, selection, extra, stem.with_suffix(".bmp"))
        share = 0.0
        if not error:
            share = changed_share(stem.with_name(stem.name + "_hover.bmp"), stem.with_suffix(".bmp"))
            if (name not in EXIT_ONLY) and (share < MIN_CHANGED_SHARE):
                error = f"the picture did not change ({share:.4%} differs)"
        print(
            f"{'FAIL' if error else 'ok  '}  {name}  ({time.monotonic() - started:.0f} s, {share:.3%} changed){'  ' + error if error else ''}",
            flush=True,
        )
        failures += bool(error)
    print(f"pictures in {folder}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
