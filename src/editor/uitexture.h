#ifndef UITEXTURE_H
#define UITEXTURE_H

#include <imgui.h>

#include <string>

/// \brief pictures shown by the interface itself, such as MatCap thumbnails and the program's icon.
namespace uitexture
{
/// \brief decodes a PNG or JPEG file's bytes into a texture that lives as long as the program; 0 when it is no picture.
ImTextureID fromPicture(const std::string& bytes);
}  // namespace uitexture

#endif  // UITEXTURE_H
