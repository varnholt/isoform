"""Export the measured Steam Deck example as separate OBJ parts with an MTL sidecar.

Run from the repository root. Broad panels and sticks use their analytic profiles
instead of sampling a sub-millimetre grid over the entire assembly.
"""
import argparse
import json
import math
from pathlib import Path
import subprocess
import tempfile


def adapt_profiles(node):
    """Match the dimensions in library/primitives/steam_deck_*.glsl."""
    for child in node.get("children", []):
        adapt_profiles(child)
    kind = node.get("shape", {}).get("type", "")
    panels = {
        # width, depth, corner radius, lower and upper Z, cap rounding
        "steam_deck_glass": (173.8, 106.7, 3.95, -1, 0, 0.15),
        "steam_deck_display": (151.7, 95.2, 1.2, -0.2, 0.05, 0.02),
        "steam_deck_trackpad": (32.3, 32.3, 3.2, -1, 0.8, 0.22),
        "steam_deck_pill_small": (8.6, 3.4, 1.7, -3.5, 1.24, 0.35),
        "steam_deck_pill_wide": (16.04, 6.4, 3.2, -1.5, 0.40, 0.15),
    }
    if kind in panels:
        x, y, radius, bottom, top, bevel = panels[kind]
        node["shape"] = {"type": "rectangle", "values": {"size": [x, y], "rounding": radius}}
        node["modifiers"] = [{"type": "extrude", "values": {"height": top-bottom, "rounding": bevel}}]
        node.setdefault("transform", {}).setdefault("position", [0, 0, 0])[2] += bottom
    if kind == "steam_deck_stick":
        # Piecewise linear samples of the boot, narrow stem, flare, lip and dish.
        points = [(-0.5, -1.2), (14.45, -1.2), (14.45, 0)]
        for i in range(7):
            t = i / 6
            points.append((14.2 - 4.5*t, 4.4*t*t*(3-2*t)))
        points += [(9.4, 4.4), (9, 3.99), (8.6, 3.58), (7.609, 3.58),
                   (6.565, 4.3), (6.275, 4.5), (4.775, 5.25), (4.7285, 5.25), (4.7285, 8.0642)]
        for z in [8.14, 8.26, 8.45, 8.7, 9.45]:
            points.append((4.7285+3.3056*(1-math.exp(-2.907*(z-8.0642))), z))
        points += [(8.05, 9.45), (7.4, 11.4), (7.175, 11.901), (6.95, 12.14),
                   (6.5, 12.16), (4.5, 11.8163), (2.5, 11.5976), (0, 11.5)]
        node["shape"] = {"type": "outline", "values": {"points": [[r,z,0] for r,z in points]}}
        node["modifiers"] = [{"type": "revolve", "values": {}}]


def combine(files, output):
    """Rebase independent OBJ vertex and normal indices into one assembly."""
    with output.open("w", encoding="utf-8") as obj, output.with_suffix(".mtl").open("w", encoding="utf-8") as mtl:
        obj.write(f"mtllib {output.with_suffix('.mtl').name}\n")
        vertices = normals = 0
        for path in files:
            mtl.write(path.with_suffix(".mtl").read_text(encoding="utf-8"))
            v0, n0 = vertices, normals
            with path.open(encoding="utf-8") as src:
                for line in src:
                    if line.startswith("mtllib "):
                        continue
                    vertices += line.startswith("v ")
                    normals += line.startswith("vn ")
                    if line.startswith("f ") and v0:
                        pairs = [ref.split("//") for ref in line.split()[1:]]
                        line = "f " + " ".join(f"{int(v)+v0}//{int(n)+n0}" for v,n in pairs) + "\n"
                    obj.write(line)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, default=Path("build/src/cli/isoform_cli"))
    parser.add_argument("--out", type=Path, default=Path("build/Steam-Deck.obj"))
    args = parser.parse_args()
    source = Path("examples/steam_deck.isoform")
    scene = json.loads(source.read_text(encoding="utf-8"))
    adapt_profiles(scene["objects"][0])
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        profiles = root / "profiles.isoform"
        profiles.write_text(json.dumps(scene), encoding="utf-8")
        files = []
        for name, ids, spacing in [
            ("shell", [2], 0.46),
            ("buttons", [10, 11], 0.18),
            ("ports", [16, 17, 18, 19], 0.085),
            ("profiles", [4, 5, 6, 7, 8, 9, 12, 13, 14, 15], None),
        ]:
            target = root / (name + ".obj")
            command = [args.cli, "sdf-obj", source, "--resolution", str(spacing)] if spacing else [args.cli, "profile-obj", profiles]
            for part in ids:
                command.extend(["--part", str(part)])
            subprocess.run([*command, "--out", target], check=True)
            files.append(target)
        combine(files, args.out)


if __name__ == "__main__":
    main()
