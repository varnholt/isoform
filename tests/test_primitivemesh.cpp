#include <algorithm>
#include <cmath>
#include <functional>
#include <glm/glm.hpp>
#include <numbers>
#include "check.h"
#include "core/revolvemesh.h"

// Each primitive's exact mesh is closed, wound outward, all quads, holds the solid's volume and has every vertex on
// the surface the primitive's GLSL draws (the distance functions below are copied from library/primitives).
namespace
{
constexpr float pi = std::numbers::pi_v<float>;

SceneObject shape(const std::string& type, std::vector<glm::vec3> values)
{
   SceneObject part;
   part.shape.type_id = type;
   part.shape.values = std::move(values);
   return part;
}

void checkExact(const SceneObject& part, double volume, const std::function<float(glm::vec3)>& sdf, float size)
{
   for (int segments : {32, 128})
   {
      auto result = profileMesh(part, segments);
      CHECK(result.has_value());
      if (!result)
      {
         return;
      }
      const auto mesh = result->triangulate();
      CHECK(mesh.isWatertight());
      CHECK(std::ranges::all_of(result->faces, [](const auto& face) { return face.quad(); }));
      // the facets cut inside a curved surface, so the coarse mesh may hold less: a thin bar is only twelve sided
      const double tolerance = (segments == 32) ? 0.1 : 0.02;
      CHECK(std::abs(mesh.volume() - volume) < tolerance * volume);
      CHECK(std::ranges::all_of(result->positions, [&](glm::vec3 p) { return std::abs(sdf(p)) < 1e-3f * size; }));
   }
}

float extrudedRing(glm::vec2 w)
{
   return std::min(std::max(w.x, w.y), 0.f) + glm::length(glm::max(w, 0.f));
}
}  // namespace

TEST_CASE(ellipsoidMeshIsAStretchedCubeSphere)
{
   const glm::vec3 radii(29, 18, 13);
   checkExact(
      shape("ellipsoid", {radii}),
      4.0 / 3 * pi * radii.x * radii.y * radii.z,
      [&](glm::vec3 p) { return (glm::length(p / radii) - 1) * radii.z; },
      29
   );
}

TEST_CASE(tubeMeshHasBothWallsAndFlatEnds)
{
   const float outer = 9, inner = 5.5f, height = 12;
   checkExact(
      shape("tube", {{inner, 0, 0}, {outer, 0, 0}, {height, 0, 0}}),
      pi * (outer * outer - inner * inner) * height,
      [&](glm::vec3 p)
      {
         const float ring = std::abs(glm::length(glm::vec2(p)) - 0.5f * (outer + inner)) - 0.5f * (outer - inner);
         return extrudedRing({ring, std::abs(p.z - 0.5f * height) - 0.5f * height});
      },
      outer
   );
}

TEST_CASE(cutSphereMeshKeepsTheTopAndSitsOnThePivot)
{
   const float radius = 10;
   for (float hemisphere : {0.3f, 0.5f, 0.9f})
   {
      const float cut = radius * (2 * hemisphere - 1), cap = radius - cut;
      checkExact(
         shape("sphere", {{radius, 0, 0}, {hemisphere, 0, 0}, {1, 0, 0}}),
         pi * cap * cap * (3 * radius - cap) / 3,
         [&](glm::vec3 p)
         {
            p.z += cut;
            return std::max(glm::length(p) - radius, cut - p.z);
         },
         radius
      );
   }
}

TEST_CASE(gengonMeshFollowsTheRoundedPolygon)
{
   for (float fillet : {0.f, 2.25f})
   {
      const int sides = 6;
      const float radius = 9.5f, height = 9.375f;
      const float half = pi / sides, inradius = radius * std::cos(half);
      const float corner = (inradius - fillet) / std::cos(half);
      const double area = 0.5 * sides * corner * corner * std::sin(2 * half) + 2 * sides * corner * std::sin(half) * fillet +
                          pi * fillet * fillet;
      checkExact(
         shape("gengon", {{sides, 0, 0}, {radius, 0, 0}, {fillet, 0, 0}, {height, 0, 0}}),
         area * height,
         [&](glm::vec3 p)
         {
            // gengon.glsl's polygon: corners towards +y
            const float bn = std::fmod(std::atan2(p.x, p.y) + 4 * pi, 2 * half) - half;
            glm::vec2 q = glm::length(glm::vec2(p)) * glm::vec2(std::cos(bn), std::abs(std::sin(bn)));
            q -= corner * glm::vec2(std::cos(half), std::sin(half));
            q.y += std::clamp(-q.y, 0.f, corner * std::sin(half));
            const float d = glm::length(q) * (q.x < 0 ? -1.f : 1.f) - fillet;
            return extrudedRing({d, std::abs(p.z - 0.5f * height) - 0.5f * height});
         },
         radius
      );
   }
}

TEST_CASE(pointedConeClosesItsTipWithAGrid)
{
   const float radius = 10, height = 20;
   checkExact(
      shape("cone", {{radius, 0, 0}, {0, 0, 0}, {height, 0, 0}}),
      pi * radius * radius * height / 3,
      [&](glm::vec3 p)
      {
         const glm::vec2 slope = glm::normalize(glm::vec2(height, radius));
         return std::max(-p.z, glm::dot(glm::vec2(glm::length(glm::vec2(p)), p.z) - glm::vec2(radius, 0), slope));
      },
      radius
   );
}

TEST_CASE(flatSidedPrimitivesKeepTheirEdges)
{
   const float width = 20, depth = 14, height = 15;
   checkExact(
      shape("pyramid", {{width, 0, 0}, {depth, 0, 0}, {height, 0, 0}}),
      width * depth * height / 3,
      [&](glm::vec3 p)
      {
         const glm::vec2 a = glm::abs(glm::vec2(p));
         const float side_x = glm::dot(glm::vec2(a.x, p.z) - glm::vec2(width / 2, 0), glm::normalize(glm::vec2(height, width / 2)));
         const float side_y = glm::dot(glm::vec2(a.y, p.z) - glm::vec2(depth / 2, 0), glm::normalize(glm::vec2(height, depth / 2)));
         return std::max(-p.z, std::max(side_x, side_y));
      },
      width
   );
   const float radius = 10;
   checkExact(
      shape("octahedron", {{radius, 0, 0}}),
      4.0 / 3 * radius * radius * radius,
      [&](glm::vec3 p) { return (std::abs(p.x) + std::abs(p.y) + std::abs(p.z) - radius) / std::sqrt(3.f); },
      radius
   );
}

TEST_CASE(chainLinkAndArcAreRoundBars)
{
   const float straight = 10, bend = 6, thickness = 2;
   checkExact(
      shape("link", {{straight, 0, 0}, {bend, 0, 0}, {thickness, 0, 0}}),
      pi * thickness * thickness * (2 * pi * bend + 2 * straight),
      [&](glm::vec3 p)
      {
         const glm::vec3 q(p.x, std::max(std::abs(p.y) - 0.5f * straight, 0.f), p.z);
         return glm::length(glm::vec2(glm::length(glm::vec2(q)) - bend, q.z)) - thickness;
      },
      bend
   );
   const float radius1 = 10, radius2 = 3, angle = 180;
   checkExact(
      shape("arc", {{radius1, 0, 0}, {radius2, 0, 0}, {angle, 0, 0}}),
      pi * radius2 * radius2 * radius1 * glm::radians(angle) + 4.0 / 3 * pi * radius2 * radius2 * radius2,
      [&](glm::vec3 p)
      {
         const float half = 0.5f * glm::radians(angle);
         const glm::vec2 direction(std::sin(half), std::cos(half));
         p.x = std::abs(p.x);
         const float k = (direction.y * p.x > direction.x * p.y) ? glm::dot(glm::vec2(p), direction) : glm::length(glm::vec2(p));
         return std::sqrt(std::max(glm::dot(p, p) + radius1 * radius1 - 2 * radius1 * k, 0.f)) - radius2;
      },
      radius1
   );
}

TEST_CASE(roundedDiscAndSlotExtrusionsHaveExactMeshes)
{
   auto extruded = [](const std::string& profile, std::vector<glm::vec3> values, float height, float rounding)
   {
      auto part = shape(profile, std::move(values));
      NodeInstance extrude;
      extrude.type_id = "extrude";
      extrude.values = {{height, 0, 0}, {rounding, 0, 0}, {0, 0, 0}, {0, 0, 0}};
      part.modifiers.push_back(extrude);
      return part;
   };
   const float radius = 4.5f, height = 3, rounding = 0.6f;
   checkExact(
      extruded("circle", {{radius, 0, 0}}, height, rounding),
      // a cylinder less its two rounded rims: a square of the rounding's size less its quarter circle, turned (Pappus)
      pi * radius * radius * height -
         2 * 2 * pi * (radius * rounding * rounding * (1 - pi / 4) + rounding * rounding * rounding * (pi / 4 - 5.0 / 6)),
      [&](glm::vec3 p)
      {
         const glm::vec2 d(glm::length(glm::vec2(p)) - radius + rounding, std::abs(p.z - 0.5f * height) - 0.5f * height + rounding);
         return extrudedRing(d) - rounding;
      },
      radius
   );
   const float span = 24.8f, width = 11.2f;
   checkExact(
      extruded("slot", {{span, 0, 0}, {width, 0, 0}}, height, 0),
      ((span - width) * width + pi * width * width / 4) * height,
      [&](glm::vec3 p)
      {
         const float h = 0.5f * (span - width);
         const float d = glm::length(glm::vec2(p.x - std::clamp(p.x, -h, h), p.y)) - 0.5f * width;
         return extrudedRing({d, std::abs(p.z - 0.5f * height) - 0.5f * height});
      },
      span
   );
}
