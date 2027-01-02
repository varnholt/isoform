#include <cmath>
#include <glm/geometric.hpp>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/linepart.h"
#include "core/nodelibrary.h"
#include "core/partobject.h"
#include "core/scene.h"
#include "cpusdf/cpuscene.h"

TEST_CASE(ropeAndChainReachFromPointToPoint)
{
   NodeLibrary library;
   library.loadEmbedded();
   const glm::vec3 from{10, -5, 30};
   const std::vector<glm::vec3> ends{{110, -5, 30}, {-60, 40, 30}, {50, 60, 90}, {10, -5, -70}, {22, -5, 30}};
   for (const std::string id : {"rope", "chain"})
   {
      const NodeType& type = *library.find(id);
      CHECK(linepart::isLine(type));
      for (const float hang : {0.0f, 60.0f, 200.0f})
      {
         for (const glm::vec3& to : ends)
         {
            Scene scene;
            auto object = scene.makeShape(type, *library.find("union"));
            dressPart(object, library, {{"curve", hang}});
            const auto placed = linepart::drawBetween(object.shape, type, from, to);
            CHECK(placed.has_value());
            if (!placed)
            {
               continue;
            }
            object.transform = Transform::fromMatrix(placed->matrix);
            const float middle = object.transform.position.z;
            const int drawn = scene.insert(std::move(object), scene.root().id, 0);
            const CpuObjectSdf sdf(scene, library, drawn);
            CHECK(sdf.valid());
            // both ends lie on its surface, and the far one where it was asked for: a chain misses by half a link at most
            CHECK(std::abs(sdf.distance(from)) < 0.05f);
            CHECK(std::abs(sdf.distance(placed->end)) < 0.05f);
            CHECK(glm::distance(placed->end, to) < ((id == "rope") ? 0.01f : 5.0f));
            if ((hang > 0.0f) && (from.z == to.z) && (glm::distance(from, to) > 50.0f))
            {
               CHECK(middle < from.z - 5.0f);
            }
         }
      }
   }
   auto shape = NodeInstance::fromType(*library.find("rope"));
   CHECK(!linepart::drawBetween(shape, *library.find("rope"), from, from).has_value());
   CHECK(!linepart::isLine(*library.find("washer")));
}
