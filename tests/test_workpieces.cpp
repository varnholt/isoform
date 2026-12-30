#include <algorithm>

#include "check.h"
#include "core/workpieces.h"

namespace
{

constexpr std::size_t picture_pixels = 640 * 480;

// even a single pixel of a heavy scene takes this long
constexpr float slowest_pixel_ms = 100.0f;

/// draws a picture whose pixels add the given time, and returns how long its longest piece took
template <typename MsPerPixel>
float longestPieceMs(MsPerPixel ms_per_pixel, std::size_t& piece_count)
{
   WorkPieces pieces({.least = 1024, .first = 1024, .most = 65536});
   auto longest = 0.0f;
   piece_count = 0;
   for (std::size_t first = 0; first < picture_pixels; ++piece_count)
   {
      const auto pixels = std::min(pieces.size(), picture_pixels - first);
      const auto milliseconds = slowest_pixel_ms + static_cast<float>(pixels) * ms_per_pixel(first);
      pieces.finished(pixels, milliseconds);
      longest = std::max(longest, milliseconds);
      first += pixels;
   }
   return longest;
}

}  // namespace

TEST_CASE(work_pieces_stay_short_but_keep_the_gpu_busy)
{
   std::size_t piece_count = 0;
   CHECK(longestPieceMs([](std::size_t) { return 0.02f; }, piece_count) < 600.0f);
   CHECK(piece_count < 60);
   // the pixels get five times slower in the middle of the picture
   CHECK(longestPieceMs([](std::size_t pixel) { return pixel < picture_pixels / 2 ? 0.02f : 0.1f; }, piece_count) < 1200.0f);
}
