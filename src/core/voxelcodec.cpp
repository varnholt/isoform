#include "core/voxelcodec.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <glm/vector_relational.hpp>
#include <limits>
#include <string_view>
#include <vector>

#include "core/differencecoder.h"

// stb's inflate, private to this file (the editor and the command line tool have their own copies)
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
constexpr float largest_exact_code = 16777215.0f;      // 65536 cells at Precision::Everywhere: never reached
constexpr unsigned char near_surface_row_version = 2;  // the first files: predicted from their row alone, and deflated
constexpr unsigned char exact_row_version = 3;
constexpr unsigned char near_surface_version = 4;
constexpr unsigned char exact_version = 5;
constexpr int max_samples_per_axis = 1024;  // keeps a damaged file from asking for an enormous grid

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

// what the files of versions 2 and 3 predict a sample from
int32_t predictFromRow(const int32_t* row, int x)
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

/// \brief whole numbers on the grid of a volume's samples, with a border of zeros before the first along each axis.
class Codes
{
public:
   explicit Codes(const glm::ivec3& size)
       : _row(static_cast<std::size_t>(size.x) + 1),
         _slice(_row * (static_cast<std::size_t>(size.y) + 1)),
         _values(_slice * (static_cast<std::size_t>(size.z) + 1))
   {
   }

   std::size_t index(int x, int y, int z) const
   {
      return static_cast<std::size_t>(x) + 1 + _row * (static_cast<std::size_t>(y) + 1) + _slice * (static_cast<std::size_t>(z) + 1);
   }

   int32_t& operator[](std::size_t index)
   {
      return _values[index];
   }

   /// \brief predicts a sample from the seven before it that share a small cube with it. Distances change almost evenly
   /// from sample to sample, so this is nearly right away from edges.
   int32_t fromCorner(std::size_t i) const
   {
      return _values[i - 1] + _values[i - _row] + _values[i - _slice] - _values[i - 1 - _row] - _values[i - 1 - _slice] -
             _values[i - _row - _slice] + _values[i - 1 - _row - _slice];
   }

   /// \brief tells how large the values beside and before a sample are, as a group for its code.
   int groupOf(std::size_t i) const
   {
      const auto around = static_cast<uint32_t>(std::abs(_values[i - 1])) + static_cast<uint32_t>(std::abs(_values[i - _row])) +
                          static_cast<uint32_t>(std::abs(_values[i - _slice]));
      return std::min(static_cast<int>(std::bit_width(around)), differencecoder::groups - 1);
   }

private:
   std::size_t _row;
   std::size_t _slice;
   std::vector<int32_t> _values;
};

template <typename Use>
void forEachSample(const glm::ivec3& size, const Use& use)
{
   for (int z = 0; z < size.z; ++z)
   {
      for (int y = 0; y < size.y; ++y)
      {
         for (int x = 0; x < size.x; ++x)
         {
            use(x, y, z);
         }
      }
   }
}

/// \brief reads the numbers of a file of version 2 or 3; empty when they do not fit the size.
std::vector<int32_t> readRows(const std::vector<unsigned char>& packed, const glm::ivec3& size, int32_t largest)
{
   std::vector<int32_t> codes(static_cast<std::size_t>(size.x) * size.y * size.z);
   std::size_t at = 1;
   for (std::size_t sample = 0; sample < codes.size(); ++sample)
   {
      uint32_t code = 0;
      int shift = 0;
      while (true)
      {
         if ((at >= packed.size()) || (shift > 28))
         {
            return {};
         }
         const unsigned char byte = packed[at++];
         code |= static_cast<uint32_t>(byte & 0x7f) << shift;
         shift += 7;
         if ((byte & 0x80) == 0)
         {
            break;
         }
      }
      const auto x = static_cast<int>(sample % size.x);
      codes[sample] = predictFromRow(&codes[sample - x], x) + unzigzag(code);
      if (std::abs(codes[sample]) > largest)
      {
         return {};
      }
   }
   return (at == packed.size()) ? codes : std::vector<int32_t>();
}

/// \brief reads the numbers of a file of version 4 or 5; empty when they do not fit the size.
std::vector<int32_t> readCorners(std::string_view packed, const glm::ivec3& size, int32_t largest)
{
   auto reader = differencecoder::Reader::open(packed);
   if (!reader)
   {
      return {};
   }
   std::vector<int32_t> result;
   result.reserve(static_cast<std::size_t>(size.x) * size.y * size.z);
   Codes codes(size);
   Codes missed(size);
   bool sound = true;
   forEachSample(
      size,
      [&](int x, int y, int z)
      {
         const auto i = codes.index(x, y, z);
         missed[i] = reader->read(missed.groupOf(i));
         const auto value = int64_t{codes.fromCorner(i)} + missed[i];
         sound = sound && (std::abs(value) <= largest);
         codes[i] = sound ? static_cast<int32_t>(value) : 0;
         result.push_back(codes[i]);
      }
   );
   return (sound && reader->finished()) ? result : std::vector<int32_t>();
}
}  // namespace

std::string encode(const VoxelVolume& volume, Precision precision)
{
   const bool exact = (precision == Precision::Everywhere);
   const std::vector<float> values = volume.distances();
   Codes codes(volume.size);
   Codes missed(volume.size);  // by the prediction
   differencecoder::Writer writer;
   std::size_t sample = 0;
   forEachSample(
      volume.size,
      [&](int x, int y, int z)
      {
         const auto i = codes.index(x, y, z);
         const float value = values[sample++];
         codes[i] = exact ? toExactCode(value, volume.cell_size) : toCode(value, volume.cell_size);
         missed[i] = codes[i] - codes.fromCorner(i);
         writer.count(missed.groupOf(i), missed[i]);
      }
   );
   forEachSample(
      volume.size,
      [&](int x, int y, int z)
      {
         const auto i = missed.index(x, y, z);
         writer.write(missed.groupOf(i), missed[i]);
      }
   );
   return static_cast<char>(exact ? exact_version : near_surface_version) + writer.finish();
}

std::optional<VoxelVolume> decode(const std::string& bytes, const glm::ivec3& size, const glm::vec3& origin, float cell_size)
{
   if (glm::any(glm::lessThanEqual(size, glm::ivec3(0))) || glm::any(glm::greaterThan(size, glm::ivec3(max_samples_per_axis))) ||
       (roundUpToBricks(size) != size) || !(cell_size > 0.0f) || (bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())))
   {
      return std::nullopt;
   }
   const auto read = [&](unsigned char version, const auto& numbers) -> std::optional<VoxelVolume>
   {
      const bool exact = (version == exact_version) || (version == exact_row_version);
      const std::vector<int32_t> codes = numbers(static_cast<int32_t>(exact ? largest_exact_code : largest_code));
      if (codes.empty())
      {
         return std::nullopt;
      }
      std::vector<float> values(codes.size());
      std::transform(
         codes.begin(),
         codes.end(),
         values.begin(),
         [&](int32_t code) { return exact ? fromExactCode(code, cell_size) : fromCode(code, cell_size); }
      );
      return makeVoxelVolume(size, origin, cell_size, values);
   };
   const auto version = static_cast<unsigned char>(bytes.empty() ? '\0' : bytes[0]);
   if ((version == near_surface_version) || (version == exact_version))
   {
      return read(version, [&](int32_t largest) { return readCorners(std::string_view(bytes).substr(1), size, largest); });
   }

   // older files are deflated as a whole, and the version is inside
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
   if (packed.empty() || ((packed[0] != near_surface_row_version) && (packed[0] != exact_row_version)))
   {
      return std::nullopt;
   }
   return read(packed[0], [&](int32_t largest) { return readRows(packed, size, largest); });
}
}  // namespace voxelcodec
