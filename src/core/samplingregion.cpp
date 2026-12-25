#include "core/samplingregion.h"
#include "core/skeleton.h"

#include <algorithm>
#include <cmath>
#include <glm/common.hpp>

namespace
{
// Objects reach this far from their origins at most, as far as the bounds search is concerned. A larger box makes
// the coarse search cells larger, and modifiers that shrink distances (Twist, Bend) then read as surface far away.
constexpr float search_margin_mm = 300.0f;
// Empty cells around the shape, so the surface never touches the grid border and stays closed.
constexpr int border_cells = 2;

void include(Bounds& box, const glm::vec3& point)
{
   box.min = glm::min(box.min, point);
   box.max = glm::max(box.max, point);
}

void collectOrigins(const Scene& scene, const SceneObject& group, Bounds& box)
{
   for (const auto& child : group.children)
   {
      if (!hasVisibleGeometry(child))
      {
         continue;
      }
      const auto transform = scene.worldMatrix(child.id);
      include(box, glm::vec3(transform[3]));
      for (const auto& point : child.shape.points)
      {
         include(box, glm::vec3(transform * glm::vec4(point.x, point.y, 0.0f, 1.0f)));
      }
      if (child.volume)
      {
         // a sculpted object reaches as far as its grid
         for (int corner = 0; corner < 8; ++corner)
         {
            const glm::vec3 lo = child.volume->boxMin();
            const glm::vec3 hi = child.volume->boxMax();
            const glm::vec3 point{(corner & 1) ? hi.x : lo.x, (corner & 2) ? hi.y : lo.y, (corner & 4) ? hi.z : lo.z};
            include(box, glm::vec3(transform * glm::vec4(point, 1.0f)));
         }
      }
      for (const auto& ball : skeleton::posed(child.shape.balls))
      {
         include(box, glm::vec3(transform * glm::vec4(ball.position, 1.0f)));
      }
      collectOrigins(scene, child, box);
   }
}
}  // namespace

Bounds surfaceSearchBox(const Scene& scene)
{
   Bounds box{glm::vec3(0.0f), glm::vec3(0.0f)};
   collectOrigins(scene, scene.root(), box);
   box.min -= glm::vec3(search_margin_mm);
   box.max += glm::vec3(search_margin_mm);
   return box;
}

DistanceGrid gridAround(const Bounds& bounds, float cell_size)
{
   DistanceGrid grid;
   grid.cell_size = cell_size;
   grid.origin = bounds.min - glm::vec3(static_cast<float>(border_cells) * cell_size);
   const glm::vec3 extent = bounds.max - bounds.min;
   for (int axis = 0; axis < 3; ++axis)
   {
      grid.size[axis] = static_cast<int>(std::ceil(extent[axis] / cell_size)) + 1 + 2 * border_cells;
   }
   return grid;
}

double sampleCount(const DistanceGrid& grid)
{
   return static_cast<double>(grid.size.x) * grid.size.y * grid.size.z;
}

DistanceGrid gridWithinSamples(const Bounds& bounds, float cell_size, double max_samples)
{
   // Small steps, so the cells end up barely coarser than the limit needs.
   constexpr float coarsening_step = 1.02f;
   const glm::vec3 extent = bounds.max - bounds.min;
   // the cell at which the box alone, without its border, holds the samples: no finer cell can fit
   const double box_volume = static_cast<double>(extent.x) * extent.y * extent.z;
   float cell = std::max(cell_size, static_cast<float>(std::cbrt(box_volume / max_samples)));
   DistanceGrid grid = gridAround(bounds, cell);
   while (sampleCount(grid) > max_samples)
   {
      cell *= coarsening_step;
      grid = gridAround(bounds, cell);
   }
   return grid;
}
