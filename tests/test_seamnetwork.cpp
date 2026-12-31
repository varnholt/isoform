#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <set>
#include <vector>

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

#include "check.h"
#include "core/seamnetwork.h"
#include "seamtesthelpers.h"

namespace
{
const std::array<seamproto::Sphere, 3> threeBalls{{{{0.0f, 0.0f, 0.0f}, 1.0f}, {{1.1f, 0.0f, 0.1f}, 0.8f}, {{0.4f, 0.9f, 0.0f}, 0.7f}}};

std::size_t closedSeams(const seamproto::SeamNetwork& network)
{
   return static_cast<std::size_t>(std::ranges::count_if(network.seams, [](const auto& seam) { return seam.isClosed; }));
}

std::set<uint32_t> seamEnds(const seamproto::SeamNetwork& network)
{
   std::set<uint32_t> ends;
   for (const auto& seam : network.seams)
   {
      if (!seam.isClosed)
      {
         ends.insert({seam.vertices.front(), seam.vertices.back()});
      }
   }
   return ends;
}

/// \brief every seam must be walked once in each direction, or the two sides would not share it.
void checkSeamsAreShared(const seamproto::SeamNetwork& network)
{
   std::vector<std::array<int, 2>> uses(network.seams.size());
   for (const auto& region : network.regions)
   {
      for (const auto& outline : region.outlines)
      {
         for (const auto& use : outline)
         {
            ++uses[use.seam][use.isReversed ? 1 : 0];
         }
      }
   }
   CHECK(std::ranges::all_of(uses, [](const auto& use) { return (use[0] == 1) && (use[1] == 1); }));
}
}  // namespace

// Two boxes that overlap at a corner: seven corners of each stay, and the crease between them has six. Twelve flat faces
// and twenty corners leave thirty edges.
TEST_CASE(seam_network_of_two_boxes_has_every_edge_and_corner)
{
   const auto surface = trianglesOf(seamproto::unionOfBoxes({0, 0, 0}, {2, 2, 2}, {1, 1, 0.5f}, {3, 3, 2.5f}, 0.25f));
   const auto network = seamproto::findSeams(surface, testCreaseAngle, 0.1f);
   CHECK(network.has_value());
   if (!network)
   {
      return;
   }
   CHECK(network->regions.size() == 12);
   CHECK(network->seams.size() == 30);
   CHECK(closedSeams(*network) == 0);
   CHECK(seamEnds(*network).size() == 20);
   CHECK(std::ranges::all_of(network->regions, [](const auto& region) { return region.isDisc(); }));
   checkSeamsAreShared(*network);

   // The outlines run counter-clockwise seen from outside, so their area vector points along the face.
   std::vector<std::vector<glm::vec3>> seamPoints;
   for (const auto& seam : network->seams)
   {
      seamPoints.push_back(seamproto::pointsAlongSeam(surface, seam, seamproto::evenSeamCount(surface, seam, 0.25f)));
   }
   for (const auto& region : network->regions)
   {
      const auto loop = seamproto::pointsAlongOutline(network->seams, region.outlines.front(), seamPoints);
      glm::vec3 area{0.0f};
      for (std::size_t k = 0; k < loop.size(); ++k)
      {
         area += glm::cross(loop[k], loop[(k + 1) % loop.size()]);
         CHECK(glm::distance(loop[k], loop[(k + 1) % loop.size()]) > 0.1f);
      }
      const auto& [a, b, c] = surface.triangles[region.triangles.front()];
      const glm::vec3 facing = glm::cross(surface.positions[b] - surface.positions[a], surface.positions[c] - surface.positions[a]);
      CHECK(glm::dot(area, facing) > 0.0f);
      CHECK(loop.size() % 2 == 0);
   }
}

TEST_CASE(seam_network_of_three_balls_meets_in_two_corners)
{
   const auto surface = trianglesOf(seamproto::unionOfThreeSpheres(threeBalls, 0.1f));
   const auto network = seamproto::findSeams(surface, testCreaseAngle, 0.1f);
   CHECK(network.has_value());
   if (!network)
   {
      return;
   }
   CHECK(network->regions.size() == 3);
   CHECK(network->seams.size() == 3);
   CHECK(seamEnds(*network).size() == 2);
   CHECK(std::ranges::all_of(network->regions, [](const auto& region) { return region.isDisc(); }));
   checkSeamsAreShared(*network);
}

// The cylinder's side is a tube between the curved seam and the rim of its cap: one part, two regions, no corner anywhere.
TEST_CASE(seam_network_of_ball_with_cylinder_has_two_closed_seams)
{
   const auto surface = trianglesOf(seamproto::sphereWithCylinder(1.0f, 0.4f, 0.3f, 1.6f, 0.05f));
   const auto network = seamproto::findSeams(surface, testCreaseAngle, 0.1f);
   CHECK(network.has_value());
   if (!network)
   {
      return;
   }
   CHECK(network->regions.size() == 3);
   CHECK(network->seams.size() == 2);
   CHECK(closedSeams(*network) == 2);
   CHECK(std::ranges::count_if(network->regions, [](const auto& region) { return region.isDisc(); }) == 2);
   checkSeamsAreShared(*network);
}

TEST_CASE(seam_points_are_evenly_spaced_and_even_in_number)
{
   constexpr float target = 0.17f;
   const auto surface = trianglesOf(seamproto::sphereWithCylinder(1.0f, 0.4f, 0.3f, 1.6f, 0.05f));
   const auto network = seamproto::findSeams(surface, testCreaseAngle, 0.1f);
   CHECK(network.has_value());
   if (!network)
   {
      return;
   }
   for (const auto& seam : network->seams)
   {
      const int count = seamproto::evenSeamCount(surface, seam, target);
      const auto points = seamproto::pointsAlongSeam(surface, seam, count);
      CHECK(count % 2 == 0);
      CHECK(points.size() == static_cast<std::size_t>(count));
      for (std::size_t k = 0; k < points.size(); ++k)
      {
         const float edge = glm::distance(points[k], points[(k + 1) % points.size()]);
         CHECK(edge > 0.85f * target);
         CHECK(edge < 1.15f * target);
      }
   }
}

TEST_CASE(seam_network_refuses_a_surface_that_is_not_closed)
{
   auto surface = trianglesOf(seamproto::unionOfBoxes({0, 0, 0}, {2, 2, 2}, {1, 1, 0.5f}, {3, 3, 2.5f}, 0.5f));
   auto flipped = surface;
   std::swap(flipped.triangles.front()[0], flipped.triangles.front()[1]);
   CHECK(!seamproto::findSeams(flipped, testCreaseAngle, 0.1f));

   surface.triangles.pop_back();
   surface.triangleParts.pop_back();
   CHECK(!seamproto::findSeams(surface, testCreaseAngle, 0.1f));
   CHECK(!seamproto::findSeams({}, testCreaseAngle, 0.1f));
}

// A sampled surface has small dents whose sides are steep enough to look like hard edges.
TEST_CASE(seam_network_ignores_a_dent_smaller_than_a_quad)
{
   auto surface = trianglesOf(seamproto::unionOfBoxes({0, 0, 0}, {2, 2, 2}, {1, 1, 0.5f}, {3, 3, 2.5f}, 0.25f));
   for (auto& p : surface.positions)
   {
      if (glm::distance(p, glm::vec3{0.5f, 0.5f, 0.0f}) < 0.01f)
      {
         p.z += 0.4f;
      }
   }
   const auto rough = seamproto::findSeams(surface, testCreaseAngle, 0.1f);
   const auto smooth = seamproto::findSeams(surface, testCreaseAngle, 0.1f, 0.8f);
   CHECK(rough.has_value() && (rough->regions.size() > 12));
   CHECK(smooth.has_value() && (smooth->regions.size() == 12));
}
