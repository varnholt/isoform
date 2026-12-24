#include <algorithm>
#include <cmath>
#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include "check.h"
#include "core/marchingtetrahedra.h"
#include "core/printcheck.h"

namespace
{
float box(const glm::vec3& p, const glm::vec3& centre, const glm::vec3& half)
{
   const glm::vec3 q = glm::abs(p - centre) - half;
   return glm::length(glm::max(q, 0.0f)) + std::min(std::max(q.x, std::max(q.y, q.z)), 0.0f);
}

// a T on the build plate: a 4 x 4 mm post 10 mm high under a 20 x 20 x 2 mm slab, and a 0.4 mm fin on the slab
float tableWithFin(const glm::vec3& p)
{
   const float post = box(p, {0.0f, 0.0f, 5.0f}, {2.0f, 2.0f, 5.0f});
   const float slab = box(p, {0.0f, 0.0f, 11.0f}, {10.0f, 10.0f, 1.0f});
   const float fin = box(p, {0.0f, 0.0f, 15.0f}, {6.0f, 0.2f, 3.5f});
   return std::min(post, std::min(slab, fin));
}
}  // namespace

TEST_CASE(printCheckFindsTheSlabOverhangAndTheThinFin)
{
   DistanceGrid grid;
   grid.cell_size = 0.1f;
   grid.origin = glm::vec3(-11.0f, -11.0f, -1.0f);
   grid.size = glm::ivec3(221, 221, 201);
   grid.values.reserve(static_cast<std::size_t>(grid.size.x) * grid.size.y * grid.size.z);
   for (int z = 0; z < grid.size.z; ++z)
   {
      for (int y = 0; y < grid.size.y; ++y)
      {
         for (int x = 0; x < grid.size.x; ++x)
         {
            grid.values.push_back(tableWithFin(grid.origin + grid.cell_size * glm::vec3(x, y, z)));
         }
      }
   }
   const auto report = printcheck::check(polygonize(grid), grid, {});
   // the slab's underside outside the post: 20 x 20 - 4 x 4 mm; the post's foot rests on the plate
   constexpr float underside = 384.0f;
   CHECK(std::abs(report.overhang_area_mm2 - underside) < 0.1f * underside);
   CHECK(!report.overhangs.empty() && (std::abs(report.overhangs.front().centre.z - 10.0f) < 0.2f));
   // both faces of the fin, 12 x 7 mm each; the fin is 0.4 mm thick
   constexpr float fin_sides = 2.0f * 12.0f * 7.0f;
   CHECK(std::abs(report.thin_area_mm2 - fin_sides) < 0.2f * fin_sides);
   CHECK(!report.thin_walls.empty() && (std::abs(report.thin_walls.front().thinnest_mm - 0.4f) < 0.15f));
}
