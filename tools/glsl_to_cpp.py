"""Turns the distance nodes of the library (primitives, modifiers, operations, profiles) into C++ that compiles with
glm, so the CPU evaluates the same functions the shaders do (src/cpusdf).

Each node becomes a struct deriving from glslcpu::CpuNode: parameters are members, GLSL functions member functions.
The shared helpers (shaders/sdf.glsl, machineparts.glsl, fasteners.glsl) become free functions in a header.

usage: glsl_to_cpp.py <repo root> <output folder> [--exclude file] [--only id,id]
Writes node_<kind>_<id>.cpp per node, helpers.h and registry.cpp (which lists the nodes not excluded).
"""

import pathlib
import re
import sys

KINDS = ["primitives", "modifiers", "operations", "profiles", "patterns"]
# the pattern helpers of shaders/surface.glsl that reliefs (pattern displacement) need; the rest is for looks
SURFACE_HELPERS = {"surfaceHash", "reliefLayout", "noise", "fbm"}
HELPERS = ["shaders/sdf.glsl", "shaders/machineparts.glsl", "shaders/fasteners.glsl"]
# the readers of point, text and ball lists (SceneCodeBuilder::pointListCode): members of the nodes that take a list,
# reading SOURCE, the node's own packed values (CpuNode::SOURCE)
POINT_LIST_READERS = """int pointListCount(int list)
{
   return int(SOURCE[list] + 0.5);
}

vec3 pointListPoint(int list, int i)
{
   int k = list + 2 + 3 * i;
   return vec3(SOURCE[k], SOURCE[k + 1], SOURCE[k + 2]);
}
"""
LIST_HELPERS = ["shaders/pointlistpieces.glsl", "shaders/textdistance.glsl", "shaders/balllist.glsl", "shaders/balllist_surface.glsl"]

# C++ words that GLSL code may use as names
CPP_ONLY_WORDS = {
    "new", "delete", "class", "template", "typename", "this", "operator", "friend", "namespace", "using", "public",
    "private", "protected", "virtual", "explicit", "register", "union", "auto", "char", "short", "long", "double",
    "signed", "unsigned", "near", "far", "small", "min_", "and", "or", "xor", "not", "bitand", "bitor", "compl",
    "catch", "try", "throw", "export", "static_cast", "typedef", "goto", "extern", "mutable", "sizeof", "default",
}
# names that carry meaning only for looks; functions that mention them are left out
LOOK_TYPES = re.compile(r"\b(SurfaceCoordinates|SurfaceInfo|Look|Surface|lamp|lampArea)\b")
# patterns read SurfaceInfo (glslcompat.h has it without surface coordinates); patterns that read coordinates are left out
PATTERN_LOOK_TYPES = re.compile(r"\b(SurfaceCoordinates|Look|Surface|lamp|lampArea|coordinates)\b")

FLOAT_LITERAL = re.compile(r"(?<![\w.])((?:\d+\.\d*|\.\d+)(?:[eE][+-]?\d+)?|\d+[eE][+-]?\d+)(?![\w.])")
PARAM_TYPES = {"float": "float", "vec2": "vec2", "vec3": "vec3", "bool": "bool", "points": "int", "balls": "int",
               "text": "int"}


def read_shader(path):
    """The live view's form of a shader file: without the lines of the Shadertoy export (src/core/shaderform.cpp)."""
    kept = []
    section = None  # "live" or "export" inside a marked section
    depth = 0  # of other conditions inside it
    for line in path.read_text(encoding="utf-8").splitlines(keepends=True):
        words = line.rstrip("\r\n")
        if section is None:
            if words in ("#ifdef SHADERTOY_EXPORT", "#ifndef SHADERTOY_EXPORT"):
                section = "export" if words.startswith("#ifdef") else "live"
                continue
        elif words.startswith("#if"):
            depth += 1
        elif depth == 0 and words == "#else":
            section = "live" if section == "export" else "export"
            continue
        elif words == "#endif":
            if depth == 0:
                section = None
                continue
            depth -= 1
        if section != "export":
            kept.append(line)
    return "".join(kept)


def strip_comments(code):
    code = re.sub(r"/\*.*?\*/", "", code, flags=re.S)
    return re.sub(r"//[^\n]*", "", code)


def top_level_items(code):
    """splits code into top-level items: functions (with bodies) and statements ending in ';'"""
    items, depth, start, i = [], 0, 0, 0
    while i < len(code):
        c = code[i]
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                items.append(code[start:i + 1])
                start = i + 1
        elif c == ";" and depth == 0:
            items.append(code[start:i + 1])
            start = i + 1
        i += 1
    rest = code[start:].strip()
    if rest:
        items.append(rest)
    return [item.strip() for item in items if item.strip()]


def matching_paren(text, open_index):
    depth = 0
    for i in range(open_index, len(text)):
        if text[i] == "(":
            depth += 1
        elif text[i] == ")":
            depth -= 1
            if depth == 0:
                return i
    return -1


def top_level_commas(text):
    depth, count = 0, 0
    for c in text:
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
        elif c == "," and depth == 0:
            count += 1
    return count


def convert_arrays(code):
    # constructors: float[3](a, b, c) and float[](a, b)
    pattern = re.compile(r"\b(float|int|vec2|vec3|vec4|bool)\s*\[\s*(\w*)\s*\]\s*\(")
    while True:
        m = pattern.search(code)
        if not m:
            break
        close = matching_paren(code, m.end() - 1)
        inner = code[m.end():close]
        size = m.group(2) or str(top_level_commas(inner) + 1)
        code = code[:m.start()] + f"std::array<{m.group(1)}, {size}>{{{inner}}}" + code[close + 1:]
    # declarations: float name[3]
    code = re.sub(r"\b(float|int|vec2|vec3|vec4|bool)\s+(\w+)\s*\[\s*(\w+)\s*\]", r"std::array<\1, \3> \2", code)
    return code


SWIZZLE = re.compile(r"\.([xyzw]{2,4}|[rgba]{2,4})(?![\w])")
SWIZZLE_INDEX = {c: i for i, c in enumerate("xyzw")} | {c: i for i, c in enumerate("rgba")}


def primary_start(code, end):
    """where the postfix expression ending just before end starts: names, member chains, calls and indexing"""
    i = end
    while True:
        if i > 0 and code[i - 1] in ")]":
            depth, j = 0, i - 1
            while j >= 0:
                if code[j] in ")]":
                    depth += 1
                elif code[j] in "([":
                    depth -= 1
                    if depth == 0:
                        break
                j -= 1
            i = j
            continue
        j = i
        while j > 0 and (code[j - 1].isalnum() or code[j - 1] == "_"):
            j -= 1
        if j == i:
            return i
        i = j
        if i > 0 and code[i - 1] == ".":
            i -= 1
            continue
        return i


def statement_end(code, start):
    depth = 0
    for i in range(start, len(code)):
        if code[i] in "([{":
            depth += 1
        elif code[i] in ")]}":
            depth -= 1
        elif code[i] == ";" and depth == 0:
            return i
    return len(code)


def convert_swizzles(code):
    """glm's swizzle proxies do not work with templates, so multi-component swizzles become calls of sw<...>() and,
    when written, swset<...>()"""
    position = 0
    while True:
        m = SWIZZLE.search(code, position)
        if not m:
            return code
        start = primary_start(code, m.start())
        if start == m.start() or code[start].isdigit():
            position = m.end()
            continue
        operand = code[start:m.start()]
        indices = ", ".join(str(SWIZZLE_INDEX[c]) for c in m.group(1))
        after = m.end()
        while after < len(code) and code[after] == " ":
            after += 1
        assignment = re.match(r"([-+*/]?)=(?!=)", code[after:])
        if assignment:
            rhs_start = after + assignment.end()
            end = statement_end(code, rhs_start)
            rhs = code[rhs_start:end]
            value = f"sw<{indices}>({operand}) {assignment.group(1)} ({rhs})" if assignment.group(1) else rhs
            replacement = f"swset<{indices}>({operand}, {value})"
            code = code[:start] + replacement + code[end:]
        else:
            replacement = f"sw<{indices}>({operand})"
            code = code[:start] + replacement + code[m.end():]
        position = start + len("sw<")


def convert_code(code):
    code = strip_comments(code)
    code = convert_swizzles(code)
    code = FLOAT_LITERAL.sub(lambda m: m.group(1) + "f", code)
    code = re.sub(r"\binout\s+(const\s+)?(\w+)\s+(\w+)", r"\2& \3", code)
    code = re.sub(r"\bout\s+(\w+)\s+(\w+)", r"\1& \2", code)
    code = re.sub(r"\b(const\s+)?in\s+(\w+)\s+(\w+)", r"\2 \3", code)
    code = re.sub(r"\bnot\s*\(", "glm::not_(", code)
    code = convert_arrays(code)
    code = re.sub(r"\b(\w+)\b", lambda m: m.group(1) + "_" if m.group(1) in CPP_ONLY_WORDS else m.group(1), code)
    return code


def member_item(item):
    """a top-level item as a struct member: constants become static, functions stay as they are"""
    m = re.match(r"const\s+(float|int|bool)\s+(\w+)\s*=", item)
    if m:
        return "static constexpr " + item[len("const "):]
    if item.startswith("const "):
        return "inline static const " + item[len("const "):]
    return item


def parse_header(text):
    node_id, params = None, []
    for line in text.splitlines():
        m = re.match(r"\s*//\s*@node\s+(\w+)", line)
        if m:
            node_id = m.group(1)
        m = re.match(r"\s*//\s*@param\s+(\w+)\s+(\w+)", line)
        if m:
            params.append((m.group(1), m.group(2)))
    return node_id, params


def list_reader_items(root):
    code = POINT_LIST_READERS + "\n".join(read_shader(root / helper) for helper in LIST_HELPERS)
    return top_level_items(convert_code(code))


def node_source(kind, path, root):
    text = read_shader(path)
    node_id, params = parse_header(text)
    reads_list = any(ptype in ("points", "balls", "text") for _, ptype in params)
    items = (list_reader_items(root) if reads_list else []) + top_level_items(convert_code(text))
    look_types = PATTERN_LOOK_TYPES if kind == "patterns" else LOOK_TYPES
    body_items = [item for item in items if not look_types.search(item)]
    names = [name + "_" if name in CPP_ONLY_WORDS else name for name, _ in params]
    members = []
    setters = []
    for index, ((_, ptype), name) in enumerate(zip(params, names)):
        ctype = PARAM_TYPES.get(ptype, "float")
        members.append(f"   {ctype} {name}{{}};")
        if ctype == "vec2":
            setters.append(f"      if (count_ > {index}) {name} = vec2(values_[{index}]);")
        elif ctype == "vec3":
            setters.append(f"      if (count_ > {index}) {name} = values_[{index}];")
        elif ctype == "bool":
            setters.append(f"      if (count_ > {index}) {name} = values_[{index}].x > 0.5f;")
        elif ctype == "int":
            setters.append(f"      if (count_ > {index}) {name} = int(values_[{index}].x + 0.5f);  // where the list starts in SOURCE")
        else:
            setters.append(f"      if (count_ > {index}) {name} = values_[{index}].x;")
    symbol = f"make_{kind}_{node_id}"
    body = "\n\n".join("   " + member_item(item).replace("\n", "\n   ") for item in body_items)
    source = f"""// generated by tools/glsl_to_cpp.py from {kind}/{path.name}; do not edit
#include "cpusdf/cpunode.h"
#include "helpers.h"

namespace glslcpu
{{
namespace
{{
struct Node final : CpuNode
{{
{chr(10).join(members)}

   void setValues(const glm::vec3* values_, std::size_t count_) override
   {{
      (void)values_;
      (void)count_;
{chr(10).join(setters)}
   }}

{body}
}};
}}  // namespace

CpuNode* {symbol}()
{{
   return new Node();
}}
}}  // namespace glslcpu
"""
    return node_id, symbol, source


def metric_shim(root):
    text = (root / "src/core/metricsizes.cpp").read_text(encoding="utf-8")
    lines = ['#include "core/metricsizes.h"', "namespace glslcpu", "{"]
    for name, member in re.findall(r'\{"(metric\w+)", &MetricSize::(\w+)\}', text):
        lines.append(f"inline float {name}(float choice) {{ int i = int(choice + 0.5f); i = i < 0 ? 0 : "
                     f"(i >= int(metric_sizes.size()) ? int(metric_sizes.size()) - 1 : i); "
                     f"return metric_sizes[std::size_t(i)].{member}; }}")
    lines.append("}  // namespace glslcpu")
    return "\n".join(lines) + "\n"


def main():
    root = pathlib.Path(sys.argv[1])
    out = pathlib.Path(sys.argv[2])
    excluded, only = set(), None
    if "--exclude" in sys.argv:
        exclude_file = pathlib.Path(sys.argv[sys.argv.index("--exclude") + 1])
        excluded = {line.split("#")[0].strip() for line in exclude_file.read_text().splitlines()} - {""}
    if "--only" in sys.argv:
        only = set(sys.argv[sys.argv.index("--only") + 1].split(","))
    out.mkdir(parents=True, exist_ok=True)

    helpers = ["// generated by tools/glsl_to_cpp.py; do not edit", "#pragma once", '#include "cpusdf/glslcompat.h"',
               '#include "metric_shim.h"', "namespace glslcpu", "{"]
    # what shaders/surfacetracking.glsl shares for heaped ground, which is not ported: nothing is smoothed, and what a
    # node writes is not read. Per thread, because exports size pieces in parallel
    helpers += ["constexpr bool smooth_shapes = false;", "inline thread_local float distance_shortening = 1.0f;"]
    for helper in HELPERS:
        for item in top_level_items(convert_code(read_shader(root / helper))):
            if LOOK_TYPES.search(item):
                continue
            if re.match(r"const\s+(float|int|bool)\s", item):
                item = "constexpr " + item[len("const "):]
            elif re.match(r"\w+\s+\w+\s*\(", item):
                item = "inline " + item
            helpers.append(item)
    for item in top_level_items(convert_code(read_shader(root / "shaders/surface.glsl"))):
        # the pattern helpers' shared result (relief_facing): per thread, because exports size pieces in parallel
        if re.match(r"vec3\s+relief_facing\s*=", item):
            helpers.append("inline thread_local " + item)
            continue
        m = re.match(r"\w+\s+(\w+)\s*\(", item)
        if m and m.group(1) in SURFACE_HELPERS:
            # GPU compilers fuse a * b + c; the hash magnifies the difference, so the CPU fuses it too
            item = item.replace("p = fract(p * 0.3183099f + 0.1f);",
                                "p = fract(vec3(std::fma(p.x, 0.3183099f, 0.1f), std::fma(p.y, 0.3183099f, 0.1f), "
                                "std::fma(p.z, 0.3183099f, 0.1f)));")
            helpers.append("inline " + item)
    helpers.append("}  // namespace glslcpu")
    # GLSL files define helpers in any order across files: declare them all first
    declarations = [item.split("{", 1)[0].strip() + ";" for item in helpers if re.match(r"inline\s+\w+\s+\w+\s*\(", item)]
    helpers[6:6] = declarations
    write_if_changed(out / "helpers.h", "\n".join(helpers) + "\n")
    write_if_changed(out / "metric_shim.h", "#pragma once\n" + metric_shim(root))

    registered = []
    for kind in KINDS:
        for path in sorted((root / "library" / kind).glob("*.glsl")):
            node_id, symbol, source = node_source(kind, path, root)
            key = f"{kind}/{node_id}"
            if kind == "patterns" and re.search(r"\bcoordinates\b", strip_comments(read_shader(path))):
                continue  # surface coordinates are not ported
            if (only is not None) and (node_id not in only):
                continue
            write_if_changed(out / f"node_{kind}_{node_id}.cpp", source)
            if key not in excluded and node_id not in excluded:
                registered.append((node_id, symbol, f"node_{kind}_{node_id}.cpp"))

    declarations = "\n".join(f"CpuNode* {symbol}();" for _, symbol, _ in registered)
    entries = "\n".join(f'      {{"{node_id}", &{symbol}}},' for node_id, symbol, _ in registered)
    registry = f"""// generated by tools/glsl_to_cpp.py; do not edit
#include "cpusdf/cpunode.h"
#include <map>

namespace glslcpu
{{
{declarations}

namespace
{{
const std::map<std::string, CpuNode* (*)()>& factories()
{{
   static const std::map<std::string, CpuNode* (*)()> table{{
{entries}
   }};
   return table;
}}
}}  // namespace

std::unique_ptr<CpuNode> makeCpuNode(const std::string& id)
{{
   const auto found = factories().find(id);
   return (found == factories().end()) ? nullptr : std::unique_ptr<CpuNode>(found->second());
}}

std::size_t cpuNodeCount()
{{
   return factories().size();
}}
}}  // namespace glslcpu
"""
    write_if_changed(out / "registry.cpp", registry)
    write_if_changed(out / "sources.txt", "\n".join(file for _, _, file in registered) + "\n")


def write_if_changed(path, text):
    if path.exists() and path.read_text(encoding="utf-8") == text:
        return
    path.write_text(text, encoding="utf-8")


if __name__ == "__main__":
    main()
