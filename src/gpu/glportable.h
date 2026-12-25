#ifndef GLPORTABLE_H
#define GLPORTABLE_H

#include <cstddef>
#include <string>
#include <string_view>

// The OpenGL 4.1 path (glversion::isPortable): OpenGL 4.1 core lacks the direct state access functions, storage
// buffers, compute shaders and several GLSL 4.20+ layout qualifiers the renderer uses. This file covers the gap, so
// the renderer's code stays the same on both paths.
namespace glportable
{
/// \brief replaces the loaded functions newer than OpenGL 4.1 with versions built on 4.1 calls: textures, buffers
/// and framebuffers are bound to edit them, a storage buffer bound with glBindBufferBase is read as a buffer
/// texture (see storageTextureUnit), and compute functions do nothing. Needs a current context.
/// \return false when the driver lacks a 4.1 function they need; missing then lists their names
bool install(std::string& missing);

/// \brief runs a program built by ProgramBuild::startCompute on the 4.1 path once for each of count points, in place of
/// a compute dispatch, and writes the outputs it captures, one point after another, into size bytes of buffer from
/// offset on. The vertex shader numbers its point with gl_VertexID.
void capturePoints(unsigned int program, unsigned int buffer, std::ptrdiff_t offset, std::ptrdiff_t size, int count);

/// \brief the texture unit where a storage buffer bound to binding is read as a buffer texture with elements of the
/// given GLSL type (float, vec4, int, uint, ivec4 or uvec4); -1 for other types.
int storageTextureUnit(int binding, std::string_view element_type);
}  // namespace glportable

#endif  // GLPORTABLE_H
