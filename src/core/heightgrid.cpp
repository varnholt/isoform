#include "core/heightgrid.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
// every second point of the grid
HeightGrid halved(const HeightGrid& grid)
{
   HeightGrid coarse;
   coarse.columns = (grid.columns + 1) / 2;
   coarse.rows = (grid.rows + 1) / 2;
   coarse.origin = grid.origin;
   coarse.spacing = 2.0f * grid.spacing;
   for (int row = 0; row < grid.rows; row += 2)
   {
      for (int column = 0; column < grid.columns; column += 2)
      {
         coarse.heights.push_back(grid.at(column, row));
      }
   }
   return coarse;
}

// true when the coarse grid gives the heights of the fine one, and has ground in the same places
bool standsFor(const HeightGrid& coarse, const HeightGrid& fine, float tolerance_mm)
{
   for (int row = 0; row < fine.rows; ++row)
   {
      for (int column = 0; column < fine.columns; ++column)
      {
         const int left = column / 2;
         const int below = row / 2;
         const int right = left + (column % 2);
         const int above = below + (row % 2);
         const bool ground =
            coarse.isGround(left, below) && coarse.isGround(right, below) && coarse.isGround(left, above) && coarse.isGround(right, above);
         if (ground != fine.isGround(column, row))
         {
            return false;
         }
         const float between =
            0.25f * (coarse.at(left, below) + coarse.at(right, below) + coarse.at(left, above) + coarse.at(right, above));
         if (ground && (std::abs(between - fine.at(column, row)) > tolerance_mm))
         {
            return false;
         }
      }
   }
   return true;
}
}  // namespace

bool HeightGrid::isGround(int column, int row) const
{
   return at(column, row) > 0.5f * no_ground;
}

float HeightGrid::at(int column, int row) const
{
   return heights[static_cast<std::size_t>(row * columns + column)];
}

bool HeightGrid::isValid() const
{
   return (columns >= 2) && (rows >= 2) && (columns <= max_points) && (rows <= max_points) && (spacing.x > 0.0f) && (spacing.y > 0.0f) &&
          (heights.size() == static_cast<std::size_t>(columns * rows)) &&
          std::ranges::all_of(heights, [](float height) { return std::isfinite(height); });
}

void HeightGrid::simplify(float tolerance_mm)
{
   // the error adds up over the rounds, so each may only use its part
   float left = tolerance_mm;
   while ((columns > 2) && (rows > 2) && (columns % 2 == 1) && (rows % 2 == 1))
   {
      left *= 0.5f;
      HeightGrid coarse = halved(*this);
      if (!standsFor(coarse, *this, left))
      {
         return;
      }
      *this = std::move(coarse);
   }
}

std::vector<float> HeightGrid::shaderValues() const
{
   if (columns == 0)
   {
      return {0.0f};
   }
   float low = std::numeric_limits<float>::max();
   float high = std::numeric_limits<float>::lowest();
   float steepest = 0.0f;
   for (int row = 0; row < rows; ++row)
   {
      for (int column = 0; column < columns; ++column)
      {
         if (!isGround(column, row))
         {
            continue;
         }
         const float height = at(column, row);
         low = std::min(low, height);
         high = std::max(high, height);
         const float along = ((column + 1 < columns) && isGround(column + 1, row)) ? (at(column + 1, row) - height) / spacing.x : 0.0f;
         const float across = ((row + 1 < rows) && isGround(column, row + 1)) ? (at(column, row + 1) - height) / spacing.y : 0.0f;
         steepest = std::max({steepest, std::abs(along), std::abs(across)});
      }
   }
   if (low > high)
   {
      low = high = 0.0f;
   }
   // both directions may be as steep at once
   const float slope = std::sqrt(2.0f) * steepest;
   const float steepness = slope / std::sqrt(1.0f + slope * slope);
   std::vector<float> values{
      static_cast<float>(columns), static_cast<float>(rows), origin.x, origin.y, spacing.x, spacing.y, low, high, steepness
   };
   values.insert(values.end(), heights.begin(), heights.end());
   return values;
}
