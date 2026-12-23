"""Compiles the generated shaders with glslangValidator to catch GLSL errors.

Usage: python tools/check_glsl.py [--build-dir build] [--validator path] [--library] [files ...]

Without files it runs the core tests with SHADER_DUMP_DIR set, which makes them write the code they
generate (a scene using every library node), and compiles that:
  *.glsl  a Shadertoy image tab, compiled as GLSL ES 3.00 with Shadertoy's uniforms around it
  *.frag  scene code plus shaders/shading.glsl, compiled as GLSL 4.50 like the viewport uses it

With --library it compiles every node file under library/ on its own instead, as GLSL 4.50 and as
GLSL ES 3.00: the parameters from the file's header become uniforms, lifts get a stub profile(), and a
main() calls the entry points. Files given after --library are checked instead of the whole folder.

The compiler is glslangValidator when one is found (Vulkan SDK, or
https://github.com/KhronosGroup/glslang/releases; on PATH, in GLSLANG_VALIDATOR or via --validator).
Otherwise the OpenGL driver compiles the shaders in a hidden window: pip install glfw PyOpenGL.
The driver path is less strict than glslangValidator about GLSL ES, since desktop drivers accept
some desktop-only constructs in ES shaders.
"""

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
VALIDATOR_NAMES = ("glslangValidator", "glslang")

SHADERTOY_HEADER = """#version 300 es
precision highp float;
precision highp int;
uniform vec3 iResolution;
uniform float iTime;
uniform float iTimeDelta;
uniform int iFrame;
uniform vec4 iMouse;
uniform vec4 iDate;
out vec4 shadertoy_color;
"""
SHADERTOY_FOOTER = """
void main()
{
   mainImage(shadertoy_color, gl_FragCoord.xy);
}
"""

VIEWPORT_HEADER = """#version 450
layout(location = 0) out vec4 viewport_color;
"""
VIEWPORT_FOOTER = """
void main()
{
   vec3 rd = normalize(vec3(gl_FragCoord.xy - 0.5, 1.0));
   vec3 ro = vec3(0.0, -150.0, 50.0);
   float t = raymarch(ro, rd, 0.0, 1000.0);
   vec3 p = ro + rd * max(t, 0.0);
   vec3 color = (t > 0.0) ? shadeSurface(p, sceneNormal(p, t), rd, mapSurface(p), hitTolerance(t)) : background(rd);
   viewport_color = vec4(toDisplay(color), 1.0);
}
"""


LIBRARY_HEADERS = {
    "es300": "#version 300 es\nprecision highp float;\nprecision highp int;\nout vec4 library_color;\n",
    "glsl450": "#version 450\nlayout(location = 0) out vec4 library_color;\n",
}
PARAMETER_TYPES = {"float": "float", "vec2": "vec2", "vec3": "vec3", "bool": "int", "points": "int", "balls": "int"}
# what the generator defines for nodes with a points parameter (a point list starts at an index into P)
POINT_LIST_STUB = """uniform float P[97];
int pointListCount(int list)
{
   return int(P[list] + 0.5);
}
vec3 pointListPoint(int list, int i)
{
   int k = list + 2 + 3 * i;
   return vec3(P[k], P[k + 1], P[k + 2]);
}
int pointListPieceCount(int list)
{
   return int(P[int(P[list + 1] + 0.5)] + 0.5);
}
void pointListPiece(int list, int i, out vec2 start, out vec2 tangent, out vec2 end, out vec3 bound)
{
   int k = int(P[list + 1] + 0.5) + 1 + 9 * i;
   start = vec2(P[k], P[k + 1]);
   tangent = vec2(P[k + 2], P[k + 3]);
   end = vec2(P[k + 4], P[k + 5]);
   bound = vec3(P[k + 6], P[k + 7], P[k + 8]);
}
"""
# what the generator defines for nodes with a balls parameter (a ball list starts at an index into P)
BALL_LIST_STUB = """uniform float P[97];
int ballListLinkCount(int list)
{
   return int(P[list] + 0.5);
}
void ballListLink(int list, int i, out vec4 a, out vec4 b, out vec4 bound)
{
   int k = list + 1 + 12 * i;
   a = vec4(P[k], P[k + 1], P[k + 2], P[k + 3]);
   b = vec4(P[k + 4], P[k + 5], P[k + 6], P[k + 7]);
   bound = vec4(P[k + 8], P[k + 9], P[k + 10], P[k + 11]);
}
"""
PROFILE_STUB = "float profile(vec2 q)\n{\n   return length(q) - 1.0;\n}\n"
# entry point -> expression that calls it in the stub main()
ENTRY_CALLS = {
    "sdf": "sdf(vec3(0.5))",
    "warp": "warp(vec3(0.5)).x",
    "adjust": "adjust(0.5, vec3(0.5))",
    "combine": "combine(0.5, 0.25)",
    "weight": "weight(0.5, 0.25)",
    "sdf2d": "sdf2d(vec2(0.5))",
    "warp2d": "warp2d(vec2(0.5)).x",
    "adjust2d": "adjust2d(0.5, vec2(0.5))",
    "lift": "lift(vec3(0.5))",
}


def library_stub_source(path, target):
    """Returns one library node file as a complete fragment shader for a target."""
    import re

    text = path.read_text()
    declarations = []
    code_lines = []
    in_header = True
    for line in text.splitlines():
        stripped = line.strip()
        if in_header and (not stripped or stripped.startswith("// @")):
            if stripped.startswith("// @param "):
                name, kind = stripped[len("// @param "):].split()[:2]
                declarations.append(f"uniform {PARAMETER_TYPES[kind]} {name};")
            continue
        in_header = False
        code_lines.append(line)
    code = "\n".join(code_lines)
    calls = [call for entry, call in ENTRY_CALLS.items() if re.search(r"\b" + entry + r"\s*\(", code)]
    stub = PROFILE_STUB if re.search(r"\bfloat\s+lift\s*\(", code) else ""
    if any(declaration.startswith("uniform int ") for declaration in declarations) and ("pointListPoint" in code or "pointListPiece" in code):
        stub += POINT_LIST_STUB
    elif any(declaration.startswith("uniform int ") for declaration in declarations) and "ballListLink" in code:
        stub += BALL_LIST_STUB
    main = "void main()\n{\n   float v = 0.0;\n" + "".join(f"   v += {call};\n" for call in calls)
    main += "   library_color = vec4(v);\n}\n"
    return LIBRARY_HEADERS[target] + "\n".join(declarations) + "\n" + stub + code + "\n" + main


def check_library(compiler, files):
    results = []
    for path in files:
        for target in LIBRARY_HEADERS:
            ok, log = compiler.compile(f"{path.stem}_{target}", library_stub_source(path, target))
            relative = path.resolve().relative_to(ROOT) if path.resolve().is_relative_to(ROOT) else path
            print(f"{'ok  ' if ok else 'FAIL'}  {target:8} {relative}")
            if not ok and log.strip():
                print(log)
            results.append(ok)
    return results


def find_validator(explicit):
    candidates = [explicit, os.environ.get("GLSLANG_VALIDATOR")]
    candidates += [shutil.which(name) for name in VALIDATOR_NAMES]
    for candidate in candidates:
        if candidate and Path(candidate).exists():
            return candidate
    return None


def find_test_program(build_dir):
    for name in ("core_tests.exe", "core_tests"):
        matches = sorted(build_dir.rglob(name))
        if matches:
            return matches[0]
    return None


def dump_generated_shaders(build_dir, folder):
    program = find_test_program(build_dir)
    if program is None:
        print(f"no core_tests program in {build_dir}; build it first (python tools/build.py --target core_tests)")
        return False
    environment = dict(os.environ, SHADER_DUMP_DIR=str(folder))
    return subprocess.call([str(program)], env=environment, stdout=subprocess.DEVNULL) == 0


def wrapped(path):
    """Returns the file as a complete fragment shader for its target."""
    text = path.read_text()
    if path.suffix == ".frag":
        return VIEWPORT_HEADER + text + VIEWPORT_FOOTER
    return SHADERTOY_HEADER + text + SHADERTOY_FOOTER


class ValidatorCompiler:
    """Compiles with glslangValidator."""

    def __init__(self, validator, work_folder):
        self.validator = validator
        self.work_folder = work_folder

    def compile(self, name, source):
        shader = self.work_folder / (name + "_wrapped.frag")
        shader.write_text(source)
        result = subprocess.run([self.validator, str(shader)], capture_output=True, text=True)
        return result.returncode == 0, result.stdout + result.stderr


class DriverCompiler:
    """Compiles with the OpenGL driver of this machine, in a hidden window."""

    def __init__(self):
        import glfw
        from OpenGL import GL

        self.glfw = glfw
        self.gl = GL
        if not glfw.init():
            raise RuntimeError("glfw could not start")
        glfw.window_hint(glfw.VISIBLE, glfw.FALSE)
        glfw.window_hint(glfw.CONTEXT_VERSION_MAJOR, 4)
        glfw.window_hint(glfw.CONTEXT_VERSION_MINOR, 5)
        glfw.window_hint(glfw.OPENGL_PROFILE, glfw.OPENGL_CORE_PROFILE)
        self.window = glfw.create_window(64, 64, "glsl check", None, None)
        if not self.window:
            glfw.terminate()
            raise RuntimeError("no OpenGL 4.5 context")
        glfw.make_context_current(self.window)

    def compile(self, name, source):
        gl = self.gl
        shader = gl.glCreateShader(gl.GL_FRAGMENT_SHADER)
        gl.glShaderSource(shader, source)
        gl.glCompileShader(shader)
        ok = bool(gl.glGetShaderiv(shader, gl.GL_COMPILE_STATUS))
        log = gl.glGetShaderInfoLog(shader)
        gl.glDeleteShader(shader)
        return ok, log.decode(errors="replace") if isinstance(log, bytes) else str(log)

    def close(self):
        self.glfw.destroy_window(self.window)
        self.glfw.terminate()


def make_compiler(explicit_validator, work_folder):
    validator = find_validator(explicit_validator)
    if validator:
        print(f"compiling with {validator}")
        return ValidatorCompiler(validator, work_folder)
    try:
        compiler = DriverCompiler()
    except (ImportError, RuntimeError) as error:
        print(f"no GLSL compiler: glslangValidator not found and the OpenGL driver path failed ({error}).")
        print("Install glslangValidator, or run: pip install glfw PyOpenGL")
        return None
    print("compiling with the OpenGL driver: " + compiler.gl.glGetString(compiler.gl.GL_RENDERER).decode())
    return compiler


def compile_file(compiler, path):
    ok, log = compiler.compile(path.stem, wrapped(path))
    print(f"{'ok  ' if ok else 'FAIL'}  {path.name}")
    if log.strip():
        print(log)
    return ok


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--build-dir", default="build")
    parser.add_argument("--validator", help="path to glslangValidator")
    parser.add_argument("--library", action="store_true", help="compile each library node file on its own")
    parser.add_argument("files", nargs="*", type=Path, help="shaders to check instead of the generated ones")
    args = parser.parse_args()

    build_dir = Path(args.build_dir)
    if not build_dir.is_absolute():
        build_dir = ROOT / build_dir

    with tempfile.TemporaryDirectory() as temporary:
        work_folder = Path(temporary)
        files = args.files
        if args.library:
            compiler = make_compiler(args.validator, work_folder)
            if compiler is None:
                return 2
            results = check_library(compiler, files or sorted((ROOT / "library").rglob("*.glsl")))
            if isinstance(compiler, DriverCompiler):
                compiler.close()
            print(f"{results.count(True)} of {len(results)} compiled")
            return 0 if all(results) else 1
        if not files:
            dump_folder = work_folder / "generated"
            if not dump_generated_shaders(build_dir, dump_folder):
                return 1
            files = sorted(dump_folder.iterdir())
        compiler = make_compiler(args.validator, work_folder)
        if compiler is None:
            return 2
        results = [compile_file(compiler, path) for path in files]
        if isinstance(compiler, DriverCompiler):
            compiler.close()
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
