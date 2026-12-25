#ifndef GLSL410_H
#define GLSL410_H

#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Shader text for the OpenGL 4.1 path (glversion::isPortable) and WebGL 2: needs no GPU.
namespace glportable
{
/// \brief GLSL 4.50 source turned into GLSL 4.10, with the texture units and uniform block bindings that 4.10
/// cannot state in the source; ProgramBuild sets them after linking.
struct Glsl410
{
   std::string source;
   std::vector<std::pair<std::string, int>> sampler_units;   //!< sampler uniform name, texture unit
   std::vector<std::pair<std::string, int>> block_bindings;  //!< uniform block name, binding
};

/// \brief rewrites shader source for GLSL 4.10: replaces the #version line, defines ISOFORM_GL41, moves
/// `binding =` out of sampler and uniform block declarations, drops `location =` from uniforms, and turns read-only
/// storage buffers of one unsized array (`layout(std430, binding = N) readonly buffer B { float values[]; };`) into
/// buffer textures, rewriting `values[i]` to a texelFetch. Code that needs more (writable buffers, atomics, images)
/// must be left out with `#ifndef ISOFORM_GL41`.
Glsl410 toGlsl410(std::string_view source);
}  // namespace glportable

#endif  // GLSL410_H
