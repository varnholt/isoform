"""Export the measured Steam Deck example as separate OBJ parts with an MTL sidecar.

Run from the repository root. Broad panels and sticks use their analytic profiles
instead of sampling a sub-millimetre grid over the entire assembly.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile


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
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        files = []
        for name, ids, spacing in [
            ("shell", [2], 0.46),
            ("buttons", [10, 11], 0.18),
            ("ports", [16, 17, 18, 19], 0.085),
            ("profiles", [4, 5, 6, 7, 8, 9, 12, 13, 14, 15], None),
        ]:
            target = root / (name + ".obj")
            command = [args.cli, "sdf-obj", source, "--resolution", str(spacing)] if spacing else [args.cli, "profile-obj", source]
            for part in ids:
                command.extend(["--part", str(part)])
            subprocess.run([*command, "--out", target], check=True)
            files.append(target)
        combine(files, args.out)


if __name__ == "__main__":
    main()
