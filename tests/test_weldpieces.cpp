#include <algorithm>
#include <cmath>
#include <functional>
#include <glm/glm.hpp>
#include "check.h"
#include "core/marchingtetrahedra.h"
#include "core/meshmetrics.h"
#include "core/quadremesh.h"
#include "core/weldpieces.h"

namespace
{
DistanceGrid sampled(const std::function<float(glm::vec3)>& distance, glm::vec3 low, glm::vec3 high, float step)
{
   DistanceGrid grid;
   grid.cell_size = step;
   grid.origin = low;
   grid.size = glm::ivec3((high - low) / step) + 1;
   for (int z = 0; z < grid.size.z; ++z)
   {
      for (int y = 0; y < grid.size.y; ++y)
      {
         for (int x = 0; x < grid.size.x; ++x)
         {
            grid.values.push_back(distance(low + step * glm::vec3(x, y, z)));
         }
      }
   }
   return grid;
}

float slab(glm::vec3 p)
{
   // a 24 x 24 x 4 mm plate with rims rounded by 1 mm
   const auto q = glm::abs(p) - glm::vec3(11, 11, 1);
   return glm::length(glm::max(q, 0.f)) + std::min(std::max({q.x, q.y, q.z}), 0.f) - 1.f;
}

float peg(glm::vec3 p)
{
   // a round peg standing in the slab and poking 4 mm out of its top
   const glm::vec2 d(glm::length(glm::vec2(p)) - 3.f, std::abs(p.z - 3.f) - 3.f);
   return std::min(std::max(d.x, d.y), 0.f) + glm::length(glm::max(d, 0.f));
}
}  // namespace

TEST_CASE(weldingJoinsAPegToAPlateWithClosedQuads)
{
   const auto slab_grid = sampled(slab, glm::vec3(-14, -14, -4), glm::vec3(14, 14, 4), 0.5f);
   const auto peg_grid = sampled(peg, glm::vec3(-5, -5, -2), glm::vec3(5, 5, 8), 0.25f);
   const auto plate = quadRemesh(polygonize(slab_grid), slab_grid, {2400});
   const auto stick = quadRemesh(polygonize(peg_grid), peg_grid, {600});
   CHECK(plate && stick);
   if (!plate || !stick)
   {
      return;
   }
   const WeldPiece a{1, *plate, {&slab_grid}}, b{2, *stick, {&peg_grid}};
   const auto welded = weldOverlap(a, b);
   CHECK(welded.has_value());
   if (!welded)
   {
      return;
   }
   const auto triangles = welded->triangulate();
   CHECK(triangles.isWatertight());
   const auto quads = std::ranges::count_if(welded->faces, [](const PolygonFace& face) { return face.quad(); });
   CHECK(quads * 10 >= static_cast<long long>(welded->faces.size()) * 9);
   // One closed surface: the peg's foot inside the plate is gone, so the volume is the union's, not the sum.
   const double expected = plate->triangulate().volume() + stick->triangulate().volume() * 4.0 / 6.0;
   CHECK(std::abs(triangles.volume() - expected) < 0.03 * expected);
}
