#include "core/boundsrefinement.h"

#include <algorithm>
#include <cmath>
#include <glm/common.hpp>
#include <glm/vector_relational.hpp>

namespace
{
// the first level splits the search cube into this many cells along each side, later levels halve the cells of interest
constexpr int first_split = 32;
constexpr int later_split = 2;
// it stops once a cell is this fine compared to the box found so far, about 1.5 per cent
constexpr float resolution = 64.0f;
// before any point is known to be inside, the box may still be mostly halo, so it must get much finer than that
constexpr float resolution_without_inside = 1024.0f;
// and stops early, keeping the safe but looser box, when this many cells are still of interest
constexpr std::size_t max_cells = 1000000;
// a box closer to the search edge than this share of the search size may be cut off by it
constexpr float search_edge_fraction = 1.0f / 64.0f;

// half the diagonal of a unit cube: a cell holds surface only if its centre reads at most this many cell sizes
const float half_cell_diagonal = 0.5f * std::sqrt(3.0f);

void include(std::optional<Bounds>& box, const glm::vec3& lo, const glm::vec3& hi)
{
   if (!box)
   {
      box = Bounds{lo, hi};
      return;
   }
   box->min = glm::min(box->min, lo);
   box->max = glm::max(box->max, hi);
}

}  // namespace

Bounds searchCube(const Bounds& search_box)
{
   const auto extent = search_box.max - search_box.min;
   const auto half_side = 0.5f * std::max({extent.x, extent.y, extent.z});
   const auto centre = 0.5f * (search_box.min + search_box.max);
   return {centre - glm::vec3(half_side), centre + glm::vec3(half_side)};
}

bool mayBeCutOff(const Bounds& box, const Bounds& search_cube)
{
   const auto edge = search_edge_fraction * (search_cube.max.x - search_cube.min.x);
   return glm::any(glm::lessThan(box.min, search_cube.min + edge)) || glm::any(glm::greaterThan(box.max, search_cube.max - edge));
}

bool holds(const Bounds& box, const Bounds& other)
{
   return glm::all(glm::greaterThanEqual(other.min, box.min)) && glm::all(glm::lessThanEqual(other.max, box.max));
}

BoundsRefinement::BoundsRefinement(const Bounds& search_box)
{
   const auto extent = search_box.max - search_box.min;
   const auto longest_side = std::max({extent.x, extent.y, extent.z});
   if (longest_side <= 0.0f)
   {
      _done = true;
      return;
   }
   _cells.push_back({0.5f * (search_box.min + search_box.max), longest_side});
   _split = first_split;
}

const std::vector<BoundsRefinement::Cell>& BoundsRefinement::cells() const
{
   return _cells;
}

int BoundsRefinement::split() const
{
   return _split;
}

std::size_t BoundsRefinement::sampleCount() const
{
   const auto split = static_cast<std::size_t>(_split);
   return _cells.size() * split * split * split;
}

void BoundsRefinement::feed(const std::vector<float>& distances)
{
   if (_done || (distances.size() < sampleCount()))
   {
      return;
   }
   const auto per_cell = static_cast<std::size_t>(_split * _split * _split);
   std::vector<Cell> candidates;
   for (std::size_t i = 0; i < sampleCount(); ++i)
   {
      const auto& parent = _cells[i / per_cell];
      const auto child = static_cast<int>(i % per_cell);
      const glm::ivec3 k{child % _split, (child / _split) % _split, child / (_split * _split)};
      const auto size = parent.size / static_cast<float>(_split);
      const auto centre = parent.centre - glm::vec3(0.5f * parent.size) + (glm::vec3(k) + 0.5f) * size;
      if (distances[i] <= 0.0f)
      {
         include(_inner, centre, centre);
      }
      if (distances[i] <= half_cell_diagonal * size)
      {
         candidates.push_back({centre, size});
      }
   }

   std::optional<Bounds> found = _inner;
   std::vector<Cell> remaining;
   for (const auto& cell : candidates)
   {
      const auto lo = cell.centre - glm::vec3(0.5f * cell.size);
      const auto hi = cell.centre + glm::vec3(0.5f * cell.size);
      if (_inner && holds(*_inner, {lo, hi}))
      {
         continue;
      }
      include(found, lo, hi);
      remaining.push_back(cell);
   }
   if (!found)
   {
      _cells.clear();
      _done = true;
      return;
   }

   // the size of what is surely inside sets the precision, since the found box may still be mostly halo
   const auto found_extent = _inner ? (_inner->max - _inner->min) : (found->max - found->min);
   const auto target = std::max({found_extent.x, found_extent.y, found_extent.z}) / (_inner ? resolution : resolution_without_inside);
   if (remaining.empty() || (remaining.front().size <= target) || (remaining.size() > max_cells))
   {
      _result = found;
      _cells.clear();
      _done = true;
      return;
   }
   _cells = std::move(remaining);
   _split = later_split;
}

bool BoundsRefinement::isDone() const
{
   return _done;
}

const std::optional<Bounds>& BoundsRefinement::result() const
{
   return _result;
}

const std::optional<Bounds>& BoundsRefinement::surelyInside() const
{
   return _inner;
}
