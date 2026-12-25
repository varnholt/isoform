#ifndef STORAGELAYOUT_H
#define STORAGELAYOUT_H

#include <array>
#include <string_view>

// Where the OpenGL 4.1 path and WebGL 2 read storage buffers from: as textures, one texture unit per binding and
// element type. Shared by the GL stand-ins (glportable.cpp), which fill the textures, and the shader rewriter
// (glsl410.cpp), which reads them.
namespace glportable
{
/// \brief an element type a read-only storage buffer may hold, and the sampler it is read through.
struct StorageElementType
{
   std::string_view glsl_type;
   std::string_view sampler_type;
   std::string_view swizzle;  //!< turns the texel into the element
};

#ifdef __EMSCRIPTEN__
// WebGL 2 has neither buffer textures nor more than 32 texture units: a storage buffer is copied into 2D textures of
// storage_row_texels texels a row, read from the last units (the browser build shows fewer sculpted objects to make
// room, see max_volume_textures)
constexpr int first_storage_unit = 20;
constexpr int storage_bindings = 3;
constexpr int storage_row_texels = 1024;
constexpr int storage_row_shift = 10;  // log2(storage_row_texels)
constexpr std::array<StorageElementType, 4> storage_element_types = {{
   {"float", "sampler2D", ".r"},
   {"vec4", "sampler2D", ""},
   {"int", "isampler2D", ".r"},
   {"uint", "usampler2D", ".r"},
}};
#else
// storage buffers are read as buffer textures from texture units after the ones the scene code uses (16 to 31 hold
// sculpted objects)
constexpr int first_storage_unit = 32;
constexpr int storage_bindings = 8;
constexpr std::array<StorageElementType, 4> storage_element_types = {{
   {"float", "samplerBuffer", ".r"},
   {"vec4", "samplerBuffer", ""},
   {"int", "isamplerBuffer", ".r"},
   {"uint", "usamplerBuffer", ".r"},
}};
#endif
}  // namespace glportable

#endif  // STORAGELAYOUT_H
