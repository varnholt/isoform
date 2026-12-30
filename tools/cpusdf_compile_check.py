"""Compiles every node that tools/glsl_to_cpp.py generates on its own and lists the ones that fail, with their first
error, so src/cpusdf/excluded_nodes.txt can be refreshed. Run from a Visual Studio developer prompt.

usage: cpusdf_compile_check.py <repo root> <glm include folder> <work folder>
"""

import concurrent.futures
import pathlib
import re
import subprocess
import sys


def main():
    root, glm, work = (pathlib.Path(a) for a in sys.argv[1:4])
    subprocess.run([sys.executable, str(root / "tools/glsl_to_cpp.py"), str(root), str(work)], check=True)
    sources = sorted(work.glob("node_*.cpp"))

    def compile_one(source):
        result = subprocess.run(
            ["cl", "/nologo", "/c", "/std:c++20", "/EHsc", "/O2", "/W0", f"/I{root / 'src'}", f"/I{glm}",
             f"/I{work}", f"/Fo{work / (source.stem + '.obj')}", str(source)],
            capture_output=True, text=True)
        errors = [line for line in result.stdout.splitlines() if re.search(r"error C\d+", line)]
        return source.stem, result.returncode == 0, errors

    failed = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
        for stem, ok, errors in pool.map(compile_one, sources):
            if not ok:
                failed.append((stem, errors))
    print(f"compiled {len(sources) - len(failed)} of {len(sources)}")
    for stem, errors in failed:
        first = errors[0].split(": ", 1)[-1] if errors else "?"
        print(f"FAIL {stem}: {len(errors)} errors; {first[:200]}")


if __name__ == "__main__":
    main()
