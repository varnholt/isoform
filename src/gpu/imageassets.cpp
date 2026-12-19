#include "gpu/imageassets.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <memory>

#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#include <stb_image.h>
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace
{
constexpr int channels = 4;
constexpr int maximum_image_dimension = 16384;
constexpr std::size_t maximum_image_bytes = 256u * 1024u * 1024u;

FILE* openImageFile(const std::filesystem::path& path)
{
#if defined(_WIN32)
   return _wfopen(path.c_str(), L"rb");
#else
   return std::fopen(path.c_str(), "rb");
#endif
}

std::string imageError(const std::filesystem::path& path)
{
   const char* reason = stbi_failure_reason();
   return "cannot decode image " + path.generic_string() + (reason == nullptr ? std::string() : ": " + std::string(reason));
}

bool validDimensions(int width, int height, const std::filesystem::path& path, std::string& error)
{
   if ((width <= 0) || (height <= 0) || (width > maximum_image_dimension) || (height > maximum_image_dimension))
   {
      error = "image dimensions are unsupported for " + path.generic_string();
      return false;
   }
   const auto pixels = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
   if (pixels > maximum_image_bytes / channels)
   {
      error = "image is too large: " + path.generic_string();
      return false;
   }
   return true;
}
}  // namespace

bool imageSize(const std::filesystem::path& path, ImageSize& size, std::string& error)
{
   error.clear();
   int width = 0;
   int height = 0;
   int source_channels = 0;
   FILE* file = openImageFile(path);
   if (file == nullptr)
   {
      error = "cannot open image " + path.generic_string();
      return false;
   }
   const auto success = stbi_info_from_file(file, &width, &height, &source_channels) != 0;
   std::fclose(file);
   if (!success)
   {
      error = imageError(path);
      return false;
   }
   if (!validDimensions(width, height, path, error))
   {
      return false;
   }
   size = {width, height};
   return true;
}

bool loadImagePixels(const std::filesystem::path& path, ImagePixels& image, std::string& error)
{
   error.clear();
   ImageSize size;
   if (!imageSize(path, size, error))
   {
      return false;
   }

   int width = 0;
   int height = 0;
   int source_channels = 0;
   FILE* file = openImageFile(path);
   if (file == nullptr)
   {
      error = "cannot open image " + path.generic_string();
      return false;
   }
   std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> decoded(
      stbi_load_from_file(file, &width, &height, &source_channels, channels), stbi_image_free
   );
   std::fclose(file);
   if (decoded == nullptr)
   {
      error = imageError(path);
      return false;
   }
   if ((width != size.width) || (height != size.height))
   {
      error = "image changed while it was being loaded: " + path.generic_string();
      return false;
   }

   const auto row_bytes = static_cast<std::size_t>(width) * channels;
   const auto byte_count = row_bytes * static_cast<std::size_t>(height);
   image.width = width;
   image.height = height;
   image.rgba.assign(decoded.get(), decoded.get() + byte_count);
   for (int row = 0; row < height / 2; ++row)
   {
      auto first = image.rgba.begin() + static_cast<std::ptrdiff_t>(row) * static_cast<std::ptrdiff_t>(row_bytes);
      auto last = image.rgba.begin() + static_cast<std::ptrdiff_t>(height - row - 1) * static_cast<std::ptrdiff_t>(row_bytes);
      std::swap_ranges(first, first + static_cast<std::ptrdiff_t>(row_bytes), last);
   }
   return true;
}
