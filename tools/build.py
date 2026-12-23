"""Configures and builds the project with the Visual Studio C++ tools and Ninja.

Usage: python tools/build.py [--build-dir build] [--config Release] [--target name ...] [--test]
On other systems it runs plain cmake with Ninja.
"""

import argparse
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
VS_ROOTS = [Path(r"C:\Program Files\Microsoft Visual Studio\18"), Path(r"C:\Program Files\Microsoft Visual Studio\2022")]


def find_vcvars():
    for root in VS_ROOTS:
        for edition in ("Community", "Professional", "Enterprise", "Insiders"):
            candidate = root / edition / "VC" / "Auxiliary" / "Build" / "vcvars64.bat"
            if candidate.exists():
                return candidate
    return None


def run(commands):
    vcvars = find_vcvars() if os.name == "nt" else None
    joined = " && ".join(commands)
    if vcvars:
        # cmd quoting of a long && chain is fragile; a throwaway batch file is not
        script = ROOT / "build" / f"build_{os.getpid()}.bat"
        script.parent.mkdir(exist_ok=True)
        script.write_text("@echo off\r\n" + f'call "{vcvars}" >nul\r\n' + "\r\n".join(f"{c} || exit /b 1" for c in commands) + "\r\n")
        try:
            return subprocess.call(["cmd", "/c", str(script)], cwd=ROOT)
        finally:
            script.unlink(missing_ok=True)
    return subprocess.call(joined, shell=True, cwd=ROOT)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--build-dir", default="build")
    parser.add_argument("--config", default="Release")
    parser.add_argument("--target", action="append", default=[])
    parser.add_argument("--test", action="store_true", help="run the core tests after building")
    args = parser.parse_args()

    build_dir = Path(args.build_dir)
    if not build_dir.is_absolute():
        build_dir = ROOT / build_dir
    commands = []
    if not (build_dir / "CMakeCache.txt").exists():
        # a second build folder reuses the sources the main build folder already downloaded
        shared = ROOT / "build" / "_deps"
        reuse = ""
        if build_dir != ROOT / "build" and shared.exists():
            for source in shared.glob("*-src"):
                name = source.name[: -len("-src")].upper()
                reuse += f' -DFETCHCONTENT_SOURCE_DIR_{name}="{source}"'
        commands.append(f'cmake -S "{ROOT}" -B "{build_dir}" -G Ninja -DCMAKE_BUILD_TYPE={args.config}{reuse}')
    targets = " ".join(f"--target {t}" for t in args.target)
    commands.append(f'cmake --build "{build_dir}" {targets}')
    if args.test:
        tests = "core_tests.exe" if os.name == "nt" else "core_tests"
        commands.append(f'"{build_dir / "tests" / tests}"')
    return run(commands)


if __name__ == "__main__":
    sys.exit(main())
