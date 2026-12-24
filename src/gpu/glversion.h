#pragma once

// The OpenGL version the editor and isoform_cli ask for. Desktop default is 4.5 core. ISOFORM_GL=41 (or isoform_cli
// --gl 41) asks for 4.1 core instead, the newest version macOS offers and the only one used there; that path does
// without compute shaders and replaces newer functions with 4.1 ones (see glportable.h). The browser build always
// takes that path and asks for WebGL 2 (OpenGL ES 3.0).
namespace glversion
{
int major();
int minor();

// true on the 4.1 path
bool isPortable();

// first line for every GLSL source, with a trailing newline
const char* glslHeader();

// GLSL version string for Dear ImGui's OpenGL backend
const char* imguiGlslVersion();

// forces the 4.1 path for this process and the helper processes it starts
void forcePortable();
}  // namespace glversion
