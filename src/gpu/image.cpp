#include "gpu/image.h"
#include "core/scene.h"
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_MAX_DIMENSIONS 8192
#define STBI_NO_STDIO
#include <stb_image.h>

ImagePixels decodePixels(const std::string& bytes)
{
   constexpr int max_pixels = 16 * 1024 * 1024;
   if (bytes.empty() || bytes.size() > ImageReference::max_bytes)
   {
      return {};
   }
   const auto* data = reinterpret_cast<const stbi_uc*>(bytes.data());
   const auto length = static_cast<int>(bytes.size());
   int w = 0, h = 0, channels = 0;
   if (!stbi_info_from_memory(data, length, &w, &h, &channels) || w <= 0 || h <= 0 || w > max_pixels / h)
   {
      return {};
   }
   auto* pixels = stbi_load_from_memory(data, length, &w, &h, &channels, 4);
   if (!pixels)
   {
      return {};
   }
   ImagePixels result{w, h, {pixels, pixels + 4 * w * h}};
   stbi_image_free(pixels);
   return result;
}
