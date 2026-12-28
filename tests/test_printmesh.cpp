#include <algorithm>
#include <cmath>
#include <functional>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <vector>

#include "check.h"
#include "core/printmesh.h"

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

/// the print export as the GPU runs it: exact crossings by bisection, normals from the gradient
Mesh printField(DistanceGrid grid, const Field& sdf, printmesh::Report& report)
{
   const auto edges = printmesh::crossingEdges(grid, &report);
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
   return printmesh::contour(grid, edges, crossings, &report);
}

float boxDistance(const glm::vec3& p, const glm::vec3& half)
{
   const glm::vec3 q = glm::abs(p) - half;
   return glm::length(glm::max(q, glm::vec3(0.0f))) + std::min(std::max(q.x, std::max(q.y, q.z)), 0.0f);
}

/// what a slicer needs: closed, one solid, no face through another
void checkPrintable(const Mesh& mesh, const printmesh::Report& report)
{
   CHECK(mesh.triangleCount() > 0);
   CHECK(mesh.isWatertight());
   CHECK(printmesh::countCrossingTriangles(mesh) == 0);
   CHECK(printmesh::countShells(mesh) == 1);
   CHECK(printmesh::countSolids(mesh) == 1);
   CHECK(report.crossing_triangles == 0);
   CHECK(report.open_edges == 0);
   CHECK(mesh.volume() > 0.0);
}
}  // namespace

TEST_CASE(printMeshKeepsSharpEdgesAndCorners)
{
   // a box turned off the grid axes, and a rounded edge meeting a flat face: where dual contouring folded faces
   const glm::vec3 half(6.0f, 4.0f, 3.0f);
   const glm::mat4 turn = glm::rotate(glm::rotate(glm::mat4(1.0f), 0.4f, glm::vec3(0, 0, 1)), 0.3f, glm::vec3(1, 0, 0));
   const glm::mat4 to_box = glm::inverse(turn);
   const Field box = [&](const glm::vec3& p) { return boxDistance(glm::vec3(to_box * glm::vec4(p, 1.0f)), half); };
   for (const float cell : {0.5f, 0.2f})
   {
      printmesh::Report report;
      const auto mesh = printField(sampleField(glm::vec3(-9.0f), cell, glm::ivec3(static_cast<int>(18.0f / cell) + 1), box), box, report);
      checkPrintable(mesh, report);
      // every vertex on the surface, edges and corners included; only a vertex pulled back from a fold may sit
      // a little off it
      std::vector<float> distances;
      for (const auto& p : mesh.positions)
      {
         distances.push_back(std::abs(box(p)));
      }
      std::ranges::sort(distances);
      CHECK(distances[distances.size() * 99 / 100] < 0.01f * cell);
      CHECK(distances.back() < 0.3f * cell);
      const double expected = 8.0 * half.x * half.y * half.z;
      CHECK(std::abs(mesh.volume() - expected) < 0.002 * expected);
   }

   const Field plate_and_knob = [](const glm::vec3& p)
   {
      const float plate = boxDistance(p - glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(8.0f, 8.0f, 1.0f));
      const float knob = boxDistance(p - glm::vec3(0.3f, 0.2f, 2.0f), glm::vec3(2.5f, 2.5f, 2.5f)) - 0.7f;
      // a smooth fillet where the knob meets the plate
      const float k = 1.0f;
      const float h = glm::clamp(0.5f + 0.5f * (knob - plate) / k, 0.0f, 1.0f);
      return glm::mix(knob, plate, h) - k * h * (1.0f - h);
   };
   for (const float cell : {0.5f, 0.2f})
   {
      printmesh::Report report;
      checkPrintable(
         printField(
            sampleField(glm::vec3(-9.1f), cell, glm::ivec3(static_cast<int>(18.0f / cell) + 1), plate_and_knob), plate_and_knob, report
         ),
         report
      );
   }
}

TEST_CASE(printMeshThickensPartsThinnerThanTheGrid)
{
   // a ring and a fan blade thinner than a cell: dual contouring tore them into crumbs and spikes
   const Field ring = [](const glm::vec3& p) { return glm::length(glm::vec2(glm::length(glm::vec2(p.x, p.y)) - 6.0f, p.z)) - 0.3f; };
   printmesh::Report report;
   const auto thin = printField(sampleField(glm::vec3(-7.3f), 0.5f, glm::ivec3(31), ring), ring, report);
   checkPrintable(thin, report);
   CHECK(report.samples_filled > 0);

   const Field blade = [](const glm::vec3& p)
   {
      const glm::vec3 q(glm::rotate(glm::mat4(1.0f), 0.5f, glm::normalize(glm::vec3(1, 1, 0))) * glm::vec4(p, 1.0f));
      return boxDistance(q, glm::vec3(5.0f, 2.0f, 0.1f));
   };
   const auto fan = printField(sampleField(glm::vec3(-6.1f), 0.5f, glm::ivec3(25), blade), blade, report);
   checkPrintable(fan, report);
}

TEST_CASE(printMeshHandlesDetailFinerThanTheGrid)
{
   // a rock with bumps smaller than a cell: dual contouring folded thousands of faces and left loose crumbs
   const Field rock = [](const glm::vec3& p)
   {
      float bumps = 0.0f;
      float scale = 1.3f;
      float amplitude = 0.6f;
      for (int octave = 0; octave < 5; ++octave)
      {
         bumps += amplitude * std::sin(scale * p.x + 1.7f * octave) * std::sin(scale * p.y + 0.3f) * std::sin(scale * p.z + 2.1f * octave);
         scale *= 2.1f;
         amplitude *= 0.55f;
      }
      return glm::length(p) - 7.0f + bumps;
   };
   for (const float cell : {0.5f, 0.25f})
   {
      printmesh::Report report;
      const auto mesh = printField(sampleField(glm::vec3(-9.2f), cell, glm::ivec3(static_cast<int>(18.4f / cell) + 1), rock), rock, report);
      checkPrintable(mesh, report);
   }
}
