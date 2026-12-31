"""Retakes the pictures in docs/images that README.md shows.

Editor screenshots come from the editor's snapshot mode, renders from isoform_cli. Build first
(python tools/build.py), then run from anywhere: python tools/take_readme_pictures.py
Needs Pillow (pip install pillow). Each editor shot waits until the model is measured and the
picture is smooth, so a full run takes several minutes.
"""

import argparse
import os
import shutil
import subprocess
import tempfile
from pathlib import Path

from PIL import Image

repo = Path(__file__).resolve().parent.parent
plane = repo / "examples/toy_plane.isoform"
deck = repo / "examples/steam_deck.isoform"
bear = repo / "examples/skeleton_bear.isoform"
car = repo / "examples/decal_car.isoform"

# object ids in the example scenes
plane_wings = 45
plane_tyre = 83
plane_bubble = 24
plane_wing_outline = 35
plane_hull = 1
deck_rim_spot = 22
bear_body = 2

# the part of a maximized viewport the plane fills, for the draft and full shading pair
plane_crop = (500, 360, 940, 740)
# the part of the 1500 pixel wide render of the decal car that the car fills
car_crop = (383, 0, 1217, 500)


def snapshot(editor, folder, name, scene, select=None, commands=None, tool=None, panel=None):
    env = dict(os.environ)
    bmp = folder / f"{name}.bmp"
    env["ISOFORM_SNAPSHOT"] = str(bmp)
    options = {
        "ISOFORM_SNAPSHOT_SELECT": None if select is None else str(select),
        "ISOFORM_SNAPSHOT_COMMANDS": commands,
        "ISOFORM_SNAPSHOT_TOOL": tool,
        "ISOFORM_SNAPSHOT_PANEL": panel,
    }
    for key, value in options.items():
        if value:
            env[key] = value
        else:
            env.pop(key, None)
    # a window that is hidden or minimized while the editor captures can leave an unreadable file; one retry
    for attempt in range(2):
        subprocess.run([str(editor), str(scene)], env=env, check=True, timeout=420)
        try:
            image = Image.open(bmp).convert("RGB")
            break
        except (OSError, Image.UnidentifiedImageError):
            if attempt == 1:
                raise
            print(name, "unreadable, taking it again")
    bmp.unlink()
    print(name, f"{image.width}x{image.height}")
    return image


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--build-dir", default=str(repo / "build"))
    parser.add_argument("--editor", help="the editor program, when it is not the one in the build folder")
    parser.add_argument("--editor-only", action="store_true", help="only the editor screenshots, not the renders")
    parser.add_argument("--out", default=str(repo / "docs/images"))
    args = parser.parse_args()
    build = Path(args.build_dir)
    editor = Path(args.editor) if args.editor else build / "src/editor/isoform.exe"
    cli = build / "src/cli/isoform_cli.exe"
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory() as temporary:
        folder = Path(temporary)
        shots = [
            ("toy_plane_editor", plane, {"select": plane_wings}),
            ("toy_plane_primitives", plane, {"select": plane_tyre, "commands": "zoom_selected"}),
            ("toy_plane_modifier_stack", plane, {"select": plane_bubble, "commands": "zoom_selected", "panel": "modifiers"}),
            ("toy_plane_outline", plane, {"select": plane_wing_outline, "commands": "top,zoom", "tool": "edit_points"}),
            ("toy_plane_materials", plane, {"select": plane_hull, "panel": "material"}),
            ("steam_deck_lights_editor", deck, {"select": deck_rim_spot, "commands": "front,zoom"}),
            ("skeleton_bear_balls", bear, {"select": bear_body, "commands": "front,zoom", "tool": "edit_balls"}),
        ]
        for name, scene, options in shots:
            snapshot(editor, folder, name, scene, **options).save(out / f"{name}.png")

        draft = snapshot(editor, folder, "draft", plane, commands="maximize,draft").crop(plane_crop)
        full = snapshot(editor, folder, "full", plane, commands="maximize").crop(plane_crop)
        gap = 6
        pair = Image.new("RGB", (draft.width * 2 + gap, draft.height), (16, 16, 18))
        pair.paste(draft, (0, 0))
        pair.paste(full, (draft.width + gap, 0))
        pair.save(out / "toy_plane_draft_vs_full.png")

        if args.editor_only:
            return

        renders = folder / "renders"
        subprocess.run(
            [str(cli), "render", str(deck), "--out", str(renders), "--views", "three_quarter,top", "--size", "900"], check=True
        )
        # the temporary folder may be on another drive, where a rename fails
        shutil.move(renders / "steam_deck_three_quarter.png", out / "steam_deck_lights.png")
        shutil.move(renders / "steam_deck_top.png", out / "steam_deck_lights_top.png")

        subprocess.run([str(cli), "render", str(car), "--out", str(renders), "--views", "three_quarter", "--size", "1500"], check=True)
        # the car without most of the floor, as a JPEG (a fraction of a PNG's size)
        car_shot = Image.open(renders / "decal_car_three_quarter.png").convert("RGB")
        car_shot.crop(car_crop).save(out / "decal_car.jpg", quality=88)


if __name__ == "__main__":
    main()
