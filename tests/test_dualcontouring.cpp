#include <algorithm>
#include <cmath>
#include <functional>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "check.h"
#include "core/dualcontouring.h"

namespace
{
using Field = std::function<float(const glm::vec3&)>;

DistanceGrid sampleField(const glm::vec3& origin, float cell_size, const glm::ivec3& size, const Field& sdf)
{
   DistanceGrid grid;
   grid.size = size;
   grid.origin = origin;
   grid.cell_size = cell_size;
   for (auto z = 0; z < size.z; ++z)
   {
      for (auto y = 0; y < size.y; ++y)
      {
         for (auto x = 0; x < size.x; ++x)
         {
            grid.values.push_back(sdf(origin + cell_size * glm::vec3(x, y, z)));
         }
      }
   }
   return grid;
}

/// what the GPU does for the editor: the exact crossing by bisection, the normal from the field's gradient
Mesh contourField(const DistanceGrid& grid, const Field& sdf)
{
   const auto edges = dualcontouring::crossingEdges(grid);
   std::vector<dualcontouring::Crossing> crossings;
   for (const auto& edge : edges)
   {
      glm::vec3 inside = (edge.from_value < 0.0f) ? edge.from : edge.to;
      glm::vec3 outside = (edge.from_value < 0.0f) ? edge.to : edge.from;
      for (int i = 0; i < 30; ++i)
      {
         const glm::vec3 middle = 0.5f * (inside + outside);
         (sdf(middle) < 0.0f ? inside : outside) = middle;
      }
      dualcontouring::Crossing crossing;
      crossing.position = 0.5f * (inside + outside);
      constexpr float h = 1e-3f;
      const auto& p = crossing.position;
      crossing.normal = glm::vec3(
         sdf(p + glm::vec3(h, 0, 0)) - sdf(p - glm::vec3(h, 0, 0)),
         sdf(p + glm::vec3(0, h, 0)) - sdf(p - glm::vec3(0, h, 0)),
         sdf(p + glm::vec3(0, 0, h)) - sdf(p - glm::vec3(0, 0, h))
      );
      crossings.push_back(crossing);
   }
   return dualcontouring::contour(grid, edges, crossings);
}

float worstDistance(const Mesh& mesh, const Field& sdf)
{
   float worst = 0.0f;
   for (const auto& position : mesh.positions)
   {
      worst = std::max(worst, std::abs(sdf(position)));
   }
   return worst;
}
}  // namespace

TEST_CASE(dualContouringKeepsSharpEdgesAndCorners)
{
   // a box turned off the grid axes: every edge and corner crosses cells at odd angles, where the grid mesher steps
   const glm::vec3 half(6.0f, 4.0f, 3.0f);
   const glm::mat4 turn = glm::rotate(glm::rotate(glm::mat4(1.0f), 0.4f, glm::vec3(0, 0, 1)), 0.3f, glm::vec3(1, 0, 0));
   const glm::mat4 to_box = glm::inverse(turn);
   const Field box = [&](const glm::vec3& p)
   {
      const glm::vec3 q = glm::abs(glm::vec3(to_box * glm::vec4(p, 1.0f))) - half;
      return glm::length(glm::max(q, glm::vec3(0.0f))) + std::min(std::max(q.x, std::max(q.y, q.z)), 0.0f);
   };
   constexpr float cell = 0.5f;
   const auto grid = sampleField(glm::vec3(-9.0f), cell, glm::ivec3(37), box);
   const auto mesh = contourField(grid, box);
   CHECK(mesh.isWatertight());
   // every vertex on the surface, also the ones at edges and corners: no steps, no chamfers
   CHECK(worstDistance(mesh, box) < 0.02f * cell);
   const double expected = 8.0 * half.x * half.y * half.z;
   CHECK(std::abs(mesh.volume() - expected) < 0.002 * expected);
   // and the eight corners are really there
   int corners_found = 0;
   for (int corner = 0; corner < 8; ++corner)
   {
      const glm::vec3 sign((corner & 1) ? 1.0f : -1.0f, (corner & 2) ? 1.0f : -1.0f, (corner & 4) ? 1.0f : -1.0f);
      const glm::vec3 target(turn * glm::vec4(sign * half, 1.0f));
      const auto closest = std::ranges::min(mesh.positions, {}, [&](const glm::vec3& p) { return glm::length(p - target); });
      corners_found += (glm::length(closest - target) < 0.05f * cell) ? 1 : 0;
   }
   CHECK(corners_found == 8);
}

TEST_CASE(dualContouringClosesRoundAndThinShapes)
{
   // a sphere cut by the grid border, and a thin ring whose faces cross cells on all four edges
   const Field sphere = [](const glm::vec3& p) { return glm::length(p) - 10.0f; };
   const auto cut = contourField(sampleField(glm::vec3(0.0f), 0.5f, glm::ivec3(30), sphere), sphere);
   CHECK(cut.isWatertight());
   CHECK(cut.volume() > 0.0);

   const Field ring = [](const glm::vec3& p) { return glm::length(glm::vec2(glm::length(glm::vec2(p.x, p.y)) - 6.0f, p.z)) - 0.35f; };
   const auto thin = contourField(sampleField(glm::vec3(-7.5f), 0.5f, glm::ivec3(31), ring), ring);
   CHECK(thin.isWatertight());
   CHECK(thin.volume() > 0.0);
}
