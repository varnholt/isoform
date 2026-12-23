#include "core/samplingregion.h"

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
      for (const auto& ball : child.shape.balls)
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
