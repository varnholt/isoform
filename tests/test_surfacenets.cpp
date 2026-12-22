#include <glm/glm.hpp>
#include "check.h"
#include "core/surfacenets.h"

TEST_CASE(surfaceNetsClosedSphereAndPadding)
{
   DistanceGrid grid;
   grid.origin = glm::vec3(-4);
   grid.cell_size = 1;
   grid.size = glm::ivec3(9);
   for (int z = -4; z <= 4; z++)
   {
      for (int y = -4; y <= 4; y++)
      {
         for (int x = -4; x <= 4; x++)
         {
            grid.values.push_back(glm::length(glm::vec3(x, y, z)) - 3);
         }
      }
   }
   size_t edits = 0;
   const auto result = surfaceNets(grid, &edits);
   CHECK(result && edits == 0);
   if (!result)
   {
      return;
   }
   CHECK(result->triangulate().isWatertight());
   CHECK(result->triangulate().volume() > 0);
   CHECK(result->positions.size() == result->faces.size() + 2);
   grid.values.front() = -1;
   CHECK(!surfaceNets(grid));
   grid.values.pop_back();
   CHECK(!surfaceNets(grid));
}

TEST_CASE(surfaceNetsResolveDiagonalContact)
{
   DistanceGrid grid;
   grid.size = glm::ivec3(5);
   grid.values.assign(125, 1.f);
   grid.values[31] = -0.25f;
   grid.values[37] = -0.75f;
   size_t edits = 0;
   auto m = surfaceNets(grid, &edits);
   CHECK(edits == 1);
   CHECK(m && m->faces.size() == 6 && m->triangulate().isWatertight());
}
