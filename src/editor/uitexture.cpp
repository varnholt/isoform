#include "editor/uitexture.h"

#include <cstdint>

#include "gpu/gl.h"
#include "gpu/image.h"

ImTextureID uitexture::fromPicture(const std::string& bytes)
{
   GLuint texture = 0;
   const ImagePixels image = decodePixels(bytes);
   if (!image.rgba.empty())
   {
      glCreateTextures(GL_TEXTURE_2D, 1, &texture);
      glTextureStorage2D(texture, 1, GL_RGBA8, image.width, image.height);
      glTextureSubImage2D(texture, 0, 0, 0, image.width, image.height, GL_RGBA, GL_UNSIGNED_BYTE, image.rgba.data());
      glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
      glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
   }
   return static_cast<ImTextureID>(static_cast<std::intptr_t>(texture));
}
