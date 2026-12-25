#include "core/bmpwriter.h"

#include <cstddef>
#include <fstream>

namespace
{
constexpr int header_size = 54;  // file header and BITMAPINFOHEADER
constexpr int info_size = 40;
constexpr int bytes_per_pixel = 3;
constexpr int row_alignment = 4;

void putLittleEndian(std::vector<unsigned char>& bytes, std::size_t offset, unsigned int value, int size)
{
   for (int i = 0; i < size; ++i)
   {
      bytes[offset + static_cast<std::size_t>(i)] = static_cast<unsigned char>((value >> (8 * i)) & 0xFFu);
   }
}
}  // namespace

bool writeBmp(const std::filesystem::path& path, int width, int height, const std::vector<unsigned char>& pixels, int channels)
{
   const auto row_size = ((width * bytes_per_pixel) + row_alignment - 1) / row_alignment * row_alignment;
   const auto image_size = row_size * height;
   std::vector<unsigned char> bytes(static_cast<std::size_t>(header_size + image_size), 0);
   bytes[0] = 'B';
   bytes[1] = 'M';
   putLittleEndian(bytes, 2, static_cast<unsigned int>(bytes.size()), 4);
   putLittleEndian(bytes, 10, header_size, 4);
   putLittleEndian(bytes, 14, info_size, 4);
   putLittleEndian(bytes, 18, static_cast<unsigned int>(width), 4);
   putLittleEndian(bytes, 22, static_cast<unsigned int>(height), 4);
   putLittleEndian(bytes, 26, 1, 2);
   putLittleEndian(bytes, 28, bytes_per_pixel * 8, 2);
   putLittleEndian(bytes, 34, static_cast<unsigned int>(image_size), 4);
   // BMP wants blue, green, red
   for (int y = 0; y < height; ++y)
   {
      for (int x = 0; x < width; ++x)
      {
         const auto source = (static_cast<std::size_t>(y) * width + x) * channels;
         const auto target = static_cast<std::size_t>(header_size + y * row_size + x * bytes_per_pixel);
         bytes[target + 0] = pixels[source + 2];
         bytes[target + 1] = pixels[source + 1];
         bytes[target + 2] = pixels[source + 0];
      }
   }
   std::ofstream file(path, std::ios::binary);
   file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
   return file.good();
}
