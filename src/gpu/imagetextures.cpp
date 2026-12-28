#include "gpu/imagetextures.h"

#include "gpu/gl.h"
#include "gpu/image.h"

namespace
{
constexpr GLuint first_image_unit = 2;  // layer_image_0 (see SceneCodeBuilder)
}

ImageTextures::~ImageTextures()
{
   upload({});
}

void ImageTextures::upload(const Images& images)
{
   if (_images == images)
   {
      return;
   }
   if (!_textures.empty())
   {
      glDeleteTextures(static_cast<GLsizei>(_textures.size()), _textures.data());
   }
   _textures.clear();
   _images = images;
   for (const auto& bytes : images)
   {
      auto image = decodePixels(*bytes);
      if (image.rgba.empty())
      {
         image = {1, 1, {0, 0, 0, 0}};
      }
      auto& texture = _textures.emplace_back();
      glCreateTextures(GL_TEXTURE_2D, 1, &texture);
      glTextureStorage2D(texture, 1, GL_SRGB8_ALPHA8, image.width, image.height);
      glTextureSubImage2D(texture, 0, 0, 0, image.width, image.height, GL_RGBA, GL_UNSIGNED_BYTE, image.rgba.data());
      glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
      glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
   }
}

void ImageTextures::bind() const
{
   for (GLuint i = 0; i < _textures.size(); ++i)
   {
      glBindTextureUnit(first_image_unit + i, _textures[i]);
   }
}
