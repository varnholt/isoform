#include <glm/geometric.hpp>
#include <set>
#include <vector>

#include "check.h"
#include "core/nodelibrary.h"
#include "core/scatter.h"

TEST_CASE(scatteredCopiesAreSeparateObjectsInPatchesOfNeighbours)
{
   NodeLibrary library;
   library.loadEmbedded();
   const NodeType* add = library.findOperation(BooleanMode::Union, "sharp");
   Scene scene;
   const int stone = scene.insert(scene.makeShape(*library.find("sphere"), *add), 0, 0);

   std::vector<scatter::Copy> copies;
   for (int i = 0; i < 200; ++i)
   {
      glm::mat4 world(1.0f);
      world[3] = glm::vec4(10.0f * static_cast<float>(i % 20), 10.0f * static_cast<float>(i / 20), static_cast<float>(i), 1.0f);
      copies.push_back({stone, world});
   }
   const SceneObject* group = scene.find(scatter::insertCopies(scene, copies, *add, library));

   // every copy is an object of its own at its place; a patch is small in number and in size, so a renderer can skip it
   std::set<int> ids;
   std::set<int> heights;
   CHECK(group != nullptr);
   for (const auto& patch : group->children)
   {
      CHECK(patch.children.size() <= 16);
      for (const auto& copy : patch.children)
      {
         ids.insert(copy.id);
         heights.insert(static_cast<int>(copy.transform.position.z + 0.5f));
         const glm::vec3 apart = copy.transform.position - patch.children.front().transform.position;
         CHECK(glm::length(glm::vec2(apart)) < 80.0f);
      }
   }
   CHECK(ids.size() == copies.size());
   CHECK(heights.size() == copies.size());
}
