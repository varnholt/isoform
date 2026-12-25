#include "gpu/texturepixels.h"

#include "gpu/gl.h"

namespace
{
constexpr int rgba_channels = 4;
}

std::vector<unsigned char> readTextureRgba(unsigned int texture, int width, int height)
{
   std::vector<unsigned char> pixels(static_cast<std::size_t>(width) * height * rgba_channels);
   glPixelStorei(GL_PACK_ALIGNMENT, 1);
   glGetTextureImage(texture, 0, GL_RGBA, GL_UNSIGNED_BYTE, static_cast<GLsizei>(pixels.size()), pixels.data());
   return pixels;
}
