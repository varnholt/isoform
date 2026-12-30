#include <algorithm>

#include "check.h"
#include "core/workpieces.h"

namespace
{

constexpr std::size_t picture_pixels = 640 * 480;

/// draws a picture whose pixels take the given time, and returns how long its longest piece took
template <typename MsPerPixel>
float longestPieceMs(MsPerPixel ms_per_pixel)
{
   WorkPieces pieces({.least = 16, .first = 64, .most = 65536});
   auto longest = 0.0f;
   for (std::size_t first = 0; first < picture_pixels;)
   {
      const auto pixels = std::min(pieces.size(), picture_pixels - first);
      const auto milliseconds = static_cast<float>(pixels) * ms_per_pixel(first);
      pieces.finished(pixels, milliseconds);
      longest = std::max(longest, milliseconds);
      first += pixels;
   }
   return longest;
}

}  // namespace

TEST_CASE(work_pieces_stay_short_in_a_heavy_picture)
{
   // the first pieces of the picture are as slow as the others
   CHECK(longestPieceMs([](std::size_t) { return 1.0f; }) < 100.0f);
   // the pixels get ten times slower in the middle of the picture
   CHECK(longestPieceMs([](std::size_t pixel) { return pixel < picture_pixels / 2 ? 0.05f : 0.5f; }) < 1000.0f);
}
