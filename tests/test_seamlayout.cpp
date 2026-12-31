#include <array>
#include <cstdio>

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

#include "check.h"
#include "core/seamlayout.h"
#include "seamtesthelpers.h"

namespace
{
const std::array<seamproto::Sphere, 3> threeBalls{{{{0.0f, 0.0f, 0.0f}, 1.0f}, {{1.1f, 0.0f, 0.1f}, 0.8f}, {{0.4f, 0.9f, 0.0f}, 0.7f}}};

/// \brief turns a case laid out by formula into triangles, and lays it out again without the formula.
Metrics layOutAgain(const char* name, const seamproto::Layout& byFormula, float targetEdge)
{
   const auto layout = seamproto::layOutParts(trianglesOf(byFormula), testCreaseAngle, targetEdge);
   if (!layout)
   {
      std::printf("  %s: %s\n", name, layout.error().c_str());
   }
   CHECK(layout.has_value());
   return layout ? checkClosedAllQuads(name, *layout) : Metrics{};
}
}  // namespace

TEST_CASE(seam_layout_of_two_boxes_from_triangles)
{
   layOutAgain("two boxes", seamproto::unionOfBoxes({0, 0, 0}, {2, 2, 2}, {1, 1, 0.5f}, {3, 3, 2.5f}, 0.1f), 0.25f);
}

// No side is a whole number of edges long here. Rounding every seam alone leaves L-shaped faces whose opposite sides do not
// add up, and their quads fold.
TEST_CASE(seam_layout_balances_boxes_of_uneven_size)
{
   struct Boxes
   {
      glm::vec3 maxA, minB, maxB;
      float targetEdge;
   };
   const std::array<Boxes, 3> cases{{
      {{1.51f, 2.34f, 1.38f}, {0.66f, 1.65f, 0.93f}, {3.14f, 2.59f, 2.10f}, 0.29f},
      {{1.10f, 2.02f, 2.14f}, {0.78f, 1.49f, 1.31f}, {2.13f, 2.37f, 3.12f}, 0.23f},
      {{1.12f, 1.19f, 1.56f}, {0.27f, 0.66f, 0.38f}, {2.41f, 2.52f, 2.49f}, 0.34f},
   }};
   for (const auto& [maxA, minB, maxB, targetEdge] : cases)
   {
      const auto m = layOutAgain("uneven boxes", seamproto::unionOfBoxes({0, 0, 0}, maxA, minB, maxB, 0.1f), targetEdge);
      CHECK(m.edgeRatio < 2.5);
      CHECK(m.angleDevMax < 45.0);
   }
}

// The faces of a real model do not line up with the axes.
TEST_CASE(seam_layout_does_not_depend_on_the_direction_of_the_model)
{
   auto boxes = seamproto::unionOfBoxes({0, 0, 0}, {2, 2, 2}, {1, 1, 0.5f}, {3, 3, 2.5f}, 0.1f);
   const glm::vec3 x = glm::normalize(glm::vec3{1.0f, 0.4f, -0.3f});
   const glm::vec3 y = glm::normalize(glm::cross(glm::vec3{0.2f, -0.5f, 1.0f}, x));
   const glm::vec3 z = glm::cross(x, y);
   for (auto& p : boxes.mesh.positions)
   {
      p = p.x * x + p.y * y + p.z * z;
   }
   const auto m = layOutAgain("rotated boxes", boxes, 0.25f);
   CHECK(m.angleDevMax < 1.0);
   CHECK(m.edgeRatio < 1.1);
}

TEST_CASE(seam_layout_of_ball_with_cylinder_from_triangles)
{
   for (const float offset : {0.0f, 0.3f})
   {
      layOutAgain("ball with cylinder", seamproto::sphereWithCylinder(1.0f, 0.4f, offset, 1.6f, 0.05f), 0.15f);
   }
}

TEST_CASE(seam_layout_does_not_depend_on_the_size_of_the_model)
{
   for (const float scale : {0.001f, 1.0f, 1000.0f})
   {
      auto ball = seamproto::sphereWithCylinder(1.0f, 0.4f, 0.3f, 1.6f, 0.05f);
      for (auto& p : ball.mesh.positions)
      {
         p *= scale;
      }
      const auto m = layOutAgain("scaled ball with cylinder", ball, 0.15f * scale);
      CHECK(m.faces == 272);
      CHECK(m.angleDevMax < 40.0);
   }
}

TEST_CASE(seam_layout_of_three_balls_from_triangles)
{
   layOutAgain("three balls", seamproto::unionOfThreeSpheres(threeBalls, 0.08f), 0.15f);
}

// A round hole of any size needs its own count, and the lattice around it keeps its density.
TEST_CASE(seam_layout_of_plate_with_hole_from_triangles)
{
   for (const float radius : {0.15f, 0.4f, 0.7f})
   {
      const auto m = layOutAgain("plate with hole", seamproto::plateWithCylinder(1.0f, 0.5f, radius, 0.06f), 0.15f);
      CHECK(m.edgeRatio < 4.0);
      CHECK(m.angleDevMax < 60.0);
   }
}

// A beam through a plate: the plate's two large faces get a hole with four corners.
TEST_CASE(seam_layout_of_beam_through_plate_from_triangles)
{
   const auto cross = seamproto::unionOfBoxes({0, 0, 0}, {3, 2.5f, 0.5f}, {0.9f, 0.8f, -1}, {1.7f, 1.6f, 1.4f}, 0.1f);
   const auto m = layOutAgain("beam through plate", cross, 0.2f);
   CHECK(m.edgeRatio < 2.0);
   CHECK(m.angleDevMax < 30.0);
}

// The parts of a real model are painted onto triangles that do not follow the border between them, so the border is jagged.
TEST_CASE(seam_layout_of_a_jagged_part_border)
{
   for (const float height : {0.0f, -0.45f})
   {
      auto surface = trianglesOf(seamproto::sphereWithCylinder(1.0f, 0.4f, 0.0f, 1.6f, 0.05f));
      const glm::vec3 across = glm::normalize(glm::vec3{0.3f, 0.2f, 1.0f});
      for (std::size_t t = 0; t < surface.triangles.size(); ++t)
      {
         const auto& [a, b, c] = surface.triangles[t];
         const glm::vec3 middle = (surface.positions[a] + surface.positions[b] + surface.positions[c]) / 3.0f;
         if ((surface.triangleParts[t] == 0) && (glm::dot(middle, across) < height))
         {
            surface.triangleParts[t] = 2;
         }
      }
      const auto layout = seamproto::layOutParts(surface, testCreaseAngle, 0.2f);
      CHECK(layout.has_value());
      if (layout)
      {
         CHECK(layout->seamCounts.size() == 3);
         checkClosedAllQuads("jagged border", *layout);
      }
   }
}

TEST_CASE(seam_layout_says_what_it_cannot_do)
{
   auto open = trianglesOf(seamproto::plateWithCylinder(1.0f, 0.5f, 0.4f, 0.2f));
   open.triangles.pop_back();
   open.triangleParts.pop_back();
   const auto layout = seamproto::layOutParts(open, testCreaseAngle, 0.2f);
   CHECK(!layout.has_value());
   CHECK(!layout.has_value() && !layout.error().empty());
}
