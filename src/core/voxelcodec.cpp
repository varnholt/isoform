#include "core/voxelcodec.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <glm/vector_relational.hpp>
#include <limits>
#include <vector>

// stb's deflate and inflate, private to this file (the editor and the command line tool have their own copies)
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include <stb_image_write.h>
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#include <stb_image.h>

namespace voxelcodec
{
namespace
{
constexpr float steps_per_cell = 256.0f;  // near the surface, distances are rounded to this share of a cell
// Beyond this many cells from the surface, steps grow coarse_factor times: far samples only guide the ray marching, and
// fine steps there would cost most of the file.
constexpr float fine_band_cells = 4.0f;
constexpr float coarse_factor = 64.0f;
constexpr float largest_code = 32767.0f;
constexpr float largest_exact_code = 16777215.0f;  // 65536 cells at Precision::Everywhere: never reached
constexpr int deflate_quality = 8;
constexpr unsigned char near_surface_version = 2;
constexpr unsigned char exact_version = 3;
constexpr int max_samples_per_axis = 1024;  // keeps a damaged file from asking for an enormous grid

uint32_t zigzag(int32_t value)
{
   return (static_cast<uint32_t>(value) << 1) ^ static_cast<uint32_t>(value >> 31);
}

int32_t unzigzag(uint32_t value)
{
   return static_cast<int32_t>(value >> 1) ^ -static_cast<int32_t>(value & 1);
}

int32_t toExactCode(float distance, float cell_size)
{
   const float code = std::min(std::round(std::abs(distance) / cell_size * steps_per_cell), largest_exact_code);
   return static_cast<int32_t>(std::copysign(code, distance));
}

float fromExactCode(int32_t code, float cell_size)
{
   return static_cast<float>(code) / steps_per_cell * cell_size;
}

int32_t toCode(float distance, float cell_size)
{
   const float cells = std::abs(distance) / cell_size;
   const float squeezed = (cells <= fine_band_cells) ? cells : fine_band_cells + (cells - fine_band_cells) / coarse_factor;
   const float code = std::min(std::round(squeezed * steps_per_cell), largest_code);
   return static_cast<int32_t>(std::copysign(code, distance));
}

float fromCode(int32_t code, float cell_size)
{
   const float squeezed = static_cast<float>(std::abs(code)) / steps_per_cell;
   const float cells = (squeezed <= fine_band_cells) ? squeezed : fine_band_cells + (squeezed - fine_band_cells) * coarse_factor;
   return std::copysign(cells * cell_size, static_cast<float>(code));
}

int32_t predict(const int32_t* row, int x)
{
   if (x == 0)
   {
      return 0;
   }
   if (x == 1)
   {
      return row[0];
   }
   return 2 * row[x - 1] - row[x - 2];
}
}  // namespace

std::string encode(const VoxelVolume& volume, Precision precision)
{
   const bool exact = (precision == Precision::Everywhere);
   const std::vector<float> values = volume.distances();
   std::vector<unsigned char> packed;
   packed.reserve(values.size());
   packed.push_back(exact ? exact_version : near_surface_version);
   std::vector<int32_t> row(static_cast<std::size_t>(volume.size.x));
   for (std::size_t first = 0; first < values.size(); first += row.size())
   {
      for (std::size_t x = 0; x < row.size(); ++x)
      {
         row[x] = exact ? toExactCode(values[first + x], volume.cell_size) : toCode(values[first + x], volume.cell_size);
      }
      for (int x = 0; x < static_cast<int>(row.size()); ++x)
      {
         uint32_t code = zigzag(row[static_cast<std::size_t>(x)] - predict(row.data(), x));
         while (code >= 0x80)
         {
            packed.push_back(static_cast<unsigned char>(code | 0x80));
            code >>= 7;
         }
         packed.push_back(static_cast<unsigned char>(code));
      }
   }
   int length = 0;
   unsigned char* deflated = stbi_zlib_compress(packed.data(), static_cast<int>(packed.size()), &length, deflate_quality);
   if (deflated == nullptr)
   {
      return {};
   }
   std::string result(reinterpret_cast<const char*>(deflated), static_cast<std::size_t>(length));
   STBIW_FREE(deflated);
   return result;
}

std::optional<VoxelVolume> decode(const std::string& bytes, const glm::ivec3& size, const glm::vec3& origin, float cell_size)
{
   if (glm::any(glm::lessThanEqual(size, glm::ivec3(0))) || glm::any(glm::greaterThan(size, glm::ivec3(max_samples_per_axis))) ||
       (roundUpToBricks(size) != size) || !(cell_size > 0.0f) || (bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())))
   {
      return std::nullopt;
   }
   const auto count = static_cast<std::size_t>(size.x) * size.y * size.z;
   int length = 0;
   char* inflated = stbi_zlib_decode_malloc_guesssize_headerflag(
      bytes.data(), static_cast<int>(bytes.size()), static_cast<int>(std::min<std::size_t>(count * 2, 1u << 30)), &length, 1
   );
   if (inflated == nullptr)
   {
      return std::nullopt;
   }
   const std::vector<unsigned char> packed(inflated, inflated + length);
   STBI_FREE(inflated);
   if (packed.empty() || ((packed[0] != near_surface_version) && (packed[0] != exact_version)))
   {
      return std::nullopt;
   }
   const bool exact = (packed[0] == exact_version);
   const int32_t largest = static_cast<int32_t>(exact ? largest_exact_code : largest_code);

   std::vector<float> values(count);
   std::vector<int32_t> row(static_cast<std::size_t>(size.x));
   std::size_t at = 1;
   for (std::size_t first = 0; first < count; first += row.size())
   {
      for (int x = 0; x < size.x; ++x)
      {
         uint32_t code = 0;
         int shift = 0;
         while (true)
         {
            if ((at >= packed.size()) || (shift > 28))
            {
               return std::nullopt;
            }
            const unsigned char byte = packed[at++];
            code |= static_cast<uint32_t>(byte & 0x7f) << shift;
            shift += 7;
            if ((byte & 0x80) == 0)
            {
               break;
            }
         }
         row[static_cast<std::size_t>(x)] = predict(row.data(), x) + unzigzag(code);
         const int32_t value = row[static_cast<std::size_t>(x)];
         if (std::abs(value) > largest)
         {
            return std::nullopt;
         }
         values[first + static_cast<std::size_t>(x)] = exact ? fromExactCode(value, cell_size) : fromCode(value, cell_size);
      }
   }
   if (at != packed.size())
   {
      return std::nullopt;
   }
   return makeVoxelVolume(size, origin, cell_size, values);
}
}  // namespace voxelcodec
