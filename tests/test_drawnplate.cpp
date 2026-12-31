#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <glm/glm.hpp>
#include <random>
#include <vector>

#include "check.h"
#include "core/machinemesh.h"
#include "core/outlinecurve.h"
#include "meshchecks.h"

namespace
{
using Outline = std::vector<glm::vec3>;

struct Plate
{
   Outline points;
   float height;
   float bevel;
};

SceneObject plateObject(const Plate& plate)
{
   SceneObject part;
   part.shape.type_id = "raised_outline";
   part.shape.values = {{}, {plate.height, 0.f, 0.f}, {plate.bevel, 0.f, 0.f}};
   part.shape.points = plate.points;
   return part;
}

/// \brief the distance of library/primitives/raised_outline.glsl.
float distanceTo(const Plate& plate, const std::vector<outlinecurve::Piece>& pieces, const glm::vec3& point)
{
   const float side = outlinecurve::signedDistance(pieces, glm::vec2(point));
   const float bevel = std::min(plate.bevel, 0.9f * plate.height);
   return std::max(
      {side, std::abs(point.z - 0.5f * plate.height) - 0.5f * plate.height, 0.7071068f * (side + point.z - plate.height + bevel)}
   );
}

bool isCleanQuadMesh(const PolygonMesh& mesh)
{
   return std::ranges::all_of(mesh.faces, [&](const PolygonFace& face) { return face.quad() && !isFolded(mesh, face); }) &&
          isClosed(mesh) && (mesh.triangulate().volume() > 0);
}

float farthestFromSurface(const PolygonMesh& mesh, const Plate& plate)
{
   const auto pieces = outlinecurve::pieces(plate.points);
   float farthest = 0.f;
   for (const auto& point : mesh.positions)
   {
      farthest = std::max(farthest, std::abs(distanceTo(plate, pieces, point)));
   }
   return farthest;
}

std::vector<Plate> plates()
{
   return {
      {{{-30, -20, 0}, {14, -20, 0}, {30, -4, 0}, {30, 20, 4}, {-14, 20, 4}, {-30, 6, 4}}, 2, 0.6f},
      {{{0, 0, 0}, {60, 0, 0}, {60, 15, 0}, {20, 15, 0}, {20, 50, 0}, {0, 50, 0}}, 3, 1},
      {{{0, 0, 3}, {70, 0, 3}, {70, 50, 3}, {52, 50, 3}, {52, 18, 4}, {18, 18, 4}, {18, 50, 3}, {0, 50, 3}}, 3, 1},
      {{{30, 0, 0}, {9, 7, 0}, {9, 29, 0}, {-4, 11, 0}, {-24, 18, 0}, {-12, 0, 0}, {-24, -18, 0}, {-4, -11, 0}, {9, -29, 0}, {9, -7, 0}},
       3,
       0.8f},
      {{{12, 18, 1.5f}, {58, 18, 1.5f}, {76, 32, 1.5f}, {58, 46, 1.5f}, {12, 46, 1.5f}, {26, 32, 1.5f}}, 2.5f, 0.8f},
      {{{-20, -10, 0.5f}, {20, -10, 0.5f}, {20, 10, 0.5f}, {-20, 10, 0.5f}}, 4, 2},  // corners tighter than the bevel
      {{{-20, -10, 0}, {20, -10, 0}, {20, 10, 0}, {-20, 10, 0}}, 2, 0},
      {{{0, 0, 0}, {50, 0, 0}, {20, 40, 0}}, 1, 100},
      {{{10, -12, -1}, {40, -46, -1}, {78, -26, -1}, {68, 0, -1}, {36, -2, -1}}, 3, 1.2f},
      {{{25, 0, -1}, {8, 12, -1}, {-12, 24, -1}, {-15, 0, -1}, {-12, -24, -1}, {8, -12, -1}}, 4, 1},
      {{{-30, 0, 0}, {-30, 25, -2}, {30, 25, -2}, {30, 0, 0}, {10, -15, 0}, {-10, -15, 0}}, 2, 0.6f}
   };
}
}  // namespace

TEST_CASE(drawnPlatesAreClosedQuadMeshesOnTheirSurface)
{
   for (auto plate : plates())
   {
      for (const bool turned_round : {false, true})
      {
         if (turned_round)
         {
            std::ranges::reverse(plate.points);
         }
         for (const int segments : {8, 48, 96})
         {
            const auto mesh = machinePartMesh(plateObject(plate), segments);
            CHECK(mesh.has_value());
            if (!mesh)
            {
               std::printf("  no mesh: %zu points, %d segments\n", plate.points.size(), segments);
               continue;
            }
            const float off = farthestFromSurface(*mesh, plate);
            const bool good = isCleanQuadMesh(*mesh) && (off < 0.01f + 0.1f * std::min(plate.bevel, 0.9f * plate.height));
            if (!good)
            {
               std::printf("  %zu points, %d segments: %g mm off\n", plate.points.size(), segments, off);
            }
            CHECK(good);
         }
      }
   }
}

TEST_CASE(anLShapedPlateIsDividedStraightAcrossItsInnerCorner)
{
   const auto mesh = machinePartMesh(plateObject({{{0, 0, 0}, {60, 0, 0}, {60, 15, 0}, {20, 15, 0}, {20, 50, 0}, {0, 50, 0}}, 3, 0}), 48);
   CHECK(mesh.has_value());
   for (const glm::vec3 across : {glm::vec3(20, 0, 3), glm::vec3(0, 15, 3)})
   {
      CHECK(mesh && std::ranges::any_of(mesh->positions, [&](const auto& point) { return glm::distance(point, across) < 1e-3f; }));
   }
}

TEST_CASE(outlinesWithoutACleanPlateHaveNoPlannedMesh)
{
   const Outline crossing{{0, 0, 0}, {30, 20, 0}, {30, 0, 0}, {0, 25, 0}};
   const Outline narrow{{0, 0, 0}, {40, 0, 0}, {40, 3, 0}, {0, 3, 0}};
   CHECK(!machinePartMesh(plateObject({crossing, 2, 0.5f}), 48));
   CHECK(!machinePartMesh(plateObject({narrow, 4, 2}), 48));
   CHECK(!machinePartMesh(plateObject({{{0, 0, 0}, {10, 0, 0}}, 2, 0.5f}), 48));
}

// Whatever is drawn, a plate comes out clean or is left to the general mesher.
TEST_CASE(randomPlatesAreCleanOrRefused)
{
   constexpr int count = 150;
   std::mt19937 random(7);
   const auto between = [&](float low, float high) { return low + (high - low) * static_cast<float>(random() % 1000) / 999.f; };
   int built = 0;
   for (int k = 0; k < count; ++k)
   {
      Plate plate{{}, 3, between(0, 1.5f)};
      const int corners = 3 + static_cast<int>(random() % 10);
      for (int i = 0; i < corners; ++i)
      {
         const float angle = 6.2831853f * (static_cast<float>(i) + between(-0.3f, 0.3f)) / static_cast<float>(corners);
         const float radius = between(12, 40);
         const float rounding = std::array{0.f, -1.f, between(0.2f, 6)}[random() % 3];
         plate.points.emplace_back(radius * std::cos(angle), radius * std::sin(angle), rounding);
      }
      if (const auto mesh = machinePartMesh(plateObject(plate), 32))
      {
         ++built;
         const bool good = isCleanQuadMesh(*mesh) && (farthestFromSurface(*mesh, plate) < 0.01f + 0.5f * plate.bevel);
         if (!good)
         {
            std::printf("  random plate %d: %g mm off, bevel %g\n", k, farthestFromSurface(*mesh, plate), plate.bevel);
         }
         CHECK(good);
      }
   }
   std::printf("  random plates built: %d of %d\n", built, count);
   CHECK(built > count * 3 / 4);
}
