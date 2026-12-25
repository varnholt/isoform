#include "core/gridsurface.h"
#include <cmath>
#include <glm/glm.hpp>

std::optional<GridSample> sampleGrid(const DistanceGrid& g, glm::vec3 p)
{
   using V = glm::vec3;
   const V u = (p - g.origin) / g.cell_size;
   if (!glm::all(glm::greaterThanEqual(u, V(0))) || !glm::all(glm::lessThan(u, V(g.size - 1))))
   {
      return {};
   }
   const glm::ivec3 cell(u);
   const V f = u - V(cell);
   GridSample s;
   for (int i = 0; i < 8; i++)
   {
      const glm::ivec3 corner(i & 1, (i >> 1) & 1, i >> 2);
      const auto q = cell + corner;
      const float d = g.at(q.x, q.y, q.z);
      const V sign = 2.f * V(corner) - 1.f;
      const V w = V(1) - V(corner) + sign * f;
      s.value += d * w.x * w.y * w.z;
      s.gradient += d * sign * V(w.y * w.z, w.x * w.z, w.x * w.y);
   }
   s.gradient /= g.cell_size;
   return s;
}

bool isOffSurface(const DistanceGrid& grid, glm::vec3 point, float limit)
{
   const auto sample = sampleGrid(grid, point);
   return !sample || (std::abs(sample->value) > limit);
}

std::optional<glm::vec3> projectToSurface(const DistanceGrid& grid, glm::vec3 start)
{
   glm::vec3 p = start;
   for (int i = 0; i < 5; ++i)
   {
      const auto s = sampleGrid(grid, p);
      if (!s || glm::dot(s->gradient, s->gradient) < 0.0625f)
      {
         return {};
      }
      if (std::abs(s->value) < grid.cell_size * 0.0001f)
      {
         return p;
      }
      p -= s->gradient * (s->value / glm::dot(s->gradient, s->gradient));
      if (glm::distance(p, start) > 0.35f * grid.cell_size)
      {
         return {};
      }
   }
   return {};
}
