"""Packs the icons drawn by make_icons into one picture per style, which the editor has built in.

Usage: python tools/pack_icons.py <drawn icons> <output folder>, normally through the target "icons".

Writes <style>.png (256 colours) and icons.json with the icon names and sizes, in the order they are placed: one block
per size, each filled row by row. Needs Pillow: pip install Pillow.
"""

import json
import sys
from pathlib import Path

from PIL import Image

SHEET_WIDTH = 1024
COLORS = 256
# larger ones are for looking at, not for the interface
LARGEST_SIZE = 64


def pack(folder, names, sizes):
    rows = [-(-len(names) // (SHEET_WIDTH // size)) for size in sizes]
    sheet = Image.new("RGBA", (SHEET_WIDTH, sum(count * size for count, size in zip(rows, sizes))))
    top = 0
    for count, size in zip(rows, sizes):
        columns = SHEET_WIDTH // size
        for index, name in enumerate(names):
            with Image.open(folder / str(size) / f"{name}.png") as icon:
                sheet.paste(icon.convert("RGBA"), (index % columns * size, top + index // columns * size))
        top += count * size
    return sheet.quantize(COLORS, method=Image.Quantize.FASTOCTREE)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    drawn, output = Path(sys.argv[1]), Path(sys.argv[2])
    root = Path(__file__).resolve().parent.parent / "resources" / "icons"
    description = json.loads((root / "styles.json").read_text(encoding="utf-8"))
    sizes = [size for size in description["sizes"] if size <= LARGEST_SIZE]
    names = sorted(scene.stem for folder in ("symbols", "shapes") for scene in (root / folder).glob("*.isoform"))
    output.mkdir(parents=True, exist_ok=True)
    for style in description["styles"]:
        pack(drawn / style["name"], names, sizes).save(output / f"{style['name']}.png", optimize=True)
    content = json.dumps({"width": SHEET_WIDTH, "sizes": sizes, "names": names}, indent=1)
    (output / "icons.json").write_text(content + "\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
