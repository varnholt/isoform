#include <algorithm>
#include <array>
#include <functional>
#include <glm/glm.hpp>
#include <iterator>
#include "check.h"
#include "contourfield.h"
#include "core/marchingtetrahedra.h"
#include "core/quadremesh.h"
#include "core/thinparts.h"

namespace
{
constexpr size_t budget = 2000;  // quads of about 3 mm on the body, twice as big as the thin parts are thick
constexpr float wing_height = 24.f;

float distanceToBox(glm::vec3 p, glm::vec3 centre, glm::vec3 half, float rounding)
{
   const auto q = glm::abs(p - centre) - (half - rounding);
   return glm::length(glm::max(q, 0.f)) + std::min(0.f, std::max({q.x, q.y, q.z})) - rounding;
}

float distanceToBody(glm::vec3 p)
{
   return distanceToBox(p, glm::vec3(0), {30, 20, 12}, 4);
}

/// a plate of 1.6 mm beside the body, touching nothing
float distanceToBodyAndPlate(glm::vec3 p)
{
   return std::min(distanceToBody(p), distanceToBox(p, {37, 0, 0}, {0.8f, 12, 9}, 0.5f));
}

/// a plate of 0.3 mm beside the body, at a slight angle to samples 0.6 mm apart: they see it as separate strips
float distanceToBodyAndStrips(glm::vec3 p)
{
   constexpr float slope = 0.1f;
   const glm::vec3 across = glm::normalize(glm::vec3(1, slope, 0));
   const glm::vec3 along(-across.y, across.x, 0);
   const glm::vec3 from = p - glm::vec3(37, 0, 0);
   const float plate = distanceToBox({glm::dot(from, across), glm::dot(from, along), p.z}, glm::vec3(0), {0.15f, 12, 9}, 0.1f);
   return std::min(distanceToBody(p), plate);
}

/// a wing of 1.6 mm on two struts of 1.2 mm above the body
float distanceToBodyWithWing(glm::vec3 p)
{
   const float wing = distanceToBox(p, {-10, 0, wing_height}, {7, 22, 0.8f}, 0.5f);
   const float struts = distanceToBox({p.x, std::abs(p.y), p.z}, {-10, 9, 17}, {3, 0.6f, 7}, 0.4f);
   return std::min({distanceToBody(p), wing, struts});
}

struct Sampled
{
   DistanceGrid grid;
   Mesh surface;
};

Sampled sampled(const std::function<float(const glm::vec3&)>& distance)
{
   Sampled result;
   auto& grid = result.grid;
   grid.cell_size = 0.6f;
   grid.origin = {-42.13f, -26.07f, -16.11f};
   grid.size = {142, 88, 74};
   for (int z = 0; z < grid.size.z; ++z)
   {
      for (int y = 0; y < grid.size.y; ++y)
      {
         for (int x = 0; x < grid.size.x; ++x)
         {
            grid.values.push_back(distance(grid.origin + grid.cell_size * glm::vec3(x, y, z)));
         }
      }
   }
   result.surface = contourField(grid, distance);
   return result;
}

/// the volume enclosed by the faces whose corners all pass the test
template <typename Test>
double volumeWhere(const PolygonMesh& mesh, const Test& passes)
{
   PolygonMesh part{mesh.positions, {}};
   std::ranges::copy_if(
      mesh.faces,
      std::back_inserter(part.faces),
      [&](const auto& face) { return std::ranges::all_of(face.corners, [&](auto c) { return passes(mesh.positions[c]); }); }
   );
   return part.triangulate().volume();
}
}  // namespace

TEST_CASE(mendThinPartsLeavesIntactMeshesAlone)
{
   const auto body = sampled(distanceToBody);
   const QuadRemeshSettings settings{budget, 40.f, 2};
   const auto quads = quadRemesh(body.surface, body.grid, settings);
   CHECK(quads.has_value());
   if (!quads)
   {
      return;
   }
   const auto mended = mendThinParts(body.surface, body.grid, *quads, settings, budget);
   CHECK((mended.mesh.positions == quads->positions) && (mended.mesh.faces == quads->faces));
   CHECK((mended.rebuilt == 0) && (mended.removed == 0) && !mended.lost);
}

TEST_CASE(mendThinPartsRebuildsCollapsedPlate)
{
   const auto model = sampled(distanceToBodyAndPlate);
   const auto body = sampled(distanceToBody);
   const QuadRemeshSettings settings{budget, 40.f, 2};
   // the plate is missing from the quads altogether
   const auto quads = quadRemesh(body.surface, body.grid, settings);
   CHECK(quads.has_value());
   if (!quads)
   {
      return;
   }
   const auto mended = mendThinParts(model.surface, model.grid, *quads, settings, budget);
   CHECK((mended.rebuilt == 1) && !mended.lost);
   const auto triangles = mended.mesh.triangulate();
   CHECK(triangles.isWatertight() && (triangles.triangleCount() <= budget));
   const double plate = volumeWhere(mended.mesh, [](glm::vec3 p) { return p.x > 33; });
   constexpr double true_volume = 1.6 * 24 * 18;
   CHECK((plate > 0.5 * true_volume) && (plate < 1.5 * true_volume));
}

TEST_CASE(mendThinPartsLeavesOutStripsThinnerThanTheSamplesWhenAsked)
{
   const auto model = sampled(distanceToBodyAndStrips);
   const auto body = sampled(distanceToBody);
   const QuadRemeshSettings settings{budget, 40.f, 2};
   const auto quads = quadRemesh(body.surface, body.grid, settings);
   CHECK(quads.has_value());
   if (!quads)
   {
      return;
   }
   const auto isBesideBody = [](glm::vec3 p) { return p.x > 33; };
   const auto rebuilt = mendThinParts(model.surface, model.grid, *quads, settings, 2 * budget);
   CHECK((rebuilt.rebuilt > 0) && std::ranges::any_of(rebuilt.mesh.positions, isBesideBody));
   const auto mended = mendThinParts(model.surface, model.grid, *quads, settings, 2 * budget, {}, BelowSampleStep::LeaveOut);
   CHECK((mended.rebuilt == 0) && mended.lost);
   CHECK(std::ranges::none_of(mended.mesh.positions, isBesideBody));
}

TEST_CASE(mendThinPartsReplacesTornWing)
{
   const auto model = sampled(distanceToBodyWithWing);
   const auto body = sampled(distanceToBody);
   const QuadRemeshSettings settings{budget, 40.f, 2};
   auto quads = quadRemesh(body.surface, body.grid, settings);
   CHECK(quads.has_value());
   if (!quads)
   {
      return;
   }
   // what the lattice leaves of a wing: a thin closed scrap where its end was
   const auto first = static_cast<uint32_t>(quads->positions.size());
   for (const float z : {wing_height - 0.3f, wing_height + 0.3f})
   {
      for (const auto& corner : {glm::vec2(-16, 14), glm::vec2(-4, 15), glm::vec2(-5, 21), glm::vec2(-15, 20)})
      {
         quads->positions.emplace_back(corner, z);
      }
   }
   for (const auto& corners :
        {std::array{0u, 3u, 2u, 1u}, {4u, 5u, 6u, 7u}, {0u, 1u, 5u, 4u}, {1u, 2u, 6u, 5u}, {2u, 3u, 7u, 6u}, {3u, 0u, 4u, 7u}})
   {
      quads->faces.push_back({{first + corners[0], first + corners[1], first + corners[2], first + corners[3]}});
   }
   const auto mended = mendThinParts(model.surface, model.grid, *quads, settings, budget);
   CHECK((mended.removed >= 1) && (mended.rebuilt == 1) && !mended.lost);
   const auto triangles = mended.mesh.triangulate();
   CHECK(triangles.isWatertight() && (triangles.triangleCount() <= budget));
   // the wing is back over its whole length, and its struts reach the body
   float low = wing_height, left = 0, right = 0;
   for (const auto& p : mended.mesh.positions)
   {
      if (distanceToBody(p) > 5)
      {
         left = std::min(left, p.y);
         right = std::max(right, p.y);
      }
      else if ((p.z > 9) && (distanceToBody(p) > -1.5f) && (std::abs(std::abs(p.y) - 9) < 1.5f) && (std::abs(p.x + 10) < 4))
      {
         low = std::min(low, p.z);
      }
   }
   CHECK((left < -20) && (right > 20) && (low < 12.5f));
}
