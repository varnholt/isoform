#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include "check.h"
#include "core/refinemesh.h"

namespace
{

/// \brief a closed box of six quads, `size` long on each axis, wound outward.
PolygonMesh box(glm::vec3 size)
{
   PolygonMesh mesh;
   for (int i = 0; i < 8; ++i)
   {
      mesh.positions.push_back(size * glm::vec3((i & 1) ? 0.5f : -0.5f, (i & 2) ? 0.5f : -0.5f, (i & 4) ? 0.5f : -0.5f));
   }
   mesh.faces = {
      {{0, 2, 3, 1}},
      {{4, 5, 7, 6}},
      {{0, 1, 5, 4}},
      {{2, 6, 7, 3}},
      {{0, 4, 6, 2}},
      {{1, 3, 7, 5}},
   };
   return mesh;
}

float longestEdge(const PolygonMesh& mesh)
{
   float longest = 0;
   for (const auto& face : mesh.faces)
   {
      for (int k = 0; k < face.cornerCount(); ++k)
      {
         longest =
            std::max(longest, glm::distance(mesh.positions[face.corners[k]], mesh.positions[face.corners[(k + 1) % face.cornerCount()]]));
      }
   }
   return longest;
}

}  // namespace

TEST_CASE(refinedBoxStaysClosedAllQuadsAndKeepsItsVolume)
{
   const auto before = box({4, 2, 1});
   const auto after = refineToEdgeLength(before, 0.5f);
   const auto triangles = after.triangulate();
   CHECK(triangles.isWatertight());
   CHECK(std::abs(triangles.volume() - 8.0) < 1e-4);
   CHECK(std::ranges::all_of(after.faces, [](const PolygonFace& face) { return face.quad(); }));
   CHECK(longestEdge(after) <= 0.5f + 1e-5f);
   // 8 x 4 x 2 quads across the sides: 2 * (8*4 + 8*2 + 4*2)
   CHECK(after.faces.size() == 112);
}

TEST_CASE(refiningKeepsShortEdgesAndTrianglesClosed)
{
   auto mesh = box({1, 1, 1});
   CHECK(refineToEdgeLength(mesh, 2.f).faces.size() == 6);
   // split one side into two triangles: the mesh stays closed after refining
   mesh.faces[0] = {{0, 2, 3, 3}};
   mesh.faces.push_back({{0, 3, 1, 1}});
   const auto refined = refineToEdgeLength(mesh, 0.3f);
   CHECK(refined.triangulate().isWatertight());
   CHECK(std::abs(refined.triangulate().volume() - 1.0) < 1e-4);
}
