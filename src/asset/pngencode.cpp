// stb's PNG writer, private to this file (the editor and the command line tool have their own copies)
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include <stb_image_write.h>

#include "asset/mapbake.h"

std::vector<std::uint8_t> encodePng(const BakedImage& image)
{
   std::vector<std::uint8_t> png;
   auto append = [](void* context, void* data, int size)
   {
      auto* bytes = static_cast<std::uint8_t*>(data);
      static_cast<std::vector<std::uint8_t>*>(context)->insert(
         static_cast<std::vector<std::uint8_t>*>(context)->end(), bytes, bytes + size
      );
   };
   stbi_write_png_to_func(append, &png, image.size, image.size, 4, image.rgba.data(), image.size * 4);
   return png;
}
