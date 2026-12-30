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
   const SceneObject* group = scene.find(scatter::insertCopies(scene, copies, *add));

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

TEST_CASE(patchesLeaveBareGroundBetweenThem)
{
   scatter::Settings settings;
   CHECK(scatter::patchShare(glm::vec2(12.0f, -340.0f), settings) == 1.0f);
   settings.patches = 1.0f;
   settings.patch_size = 95.0f;
   int bare = 0;
   int full = 0;
   int crossings = 0;
   constexpr int side = 200;
   constexpr float step = 10.0f;
   for (int row = 0; row < side; ++row)
   {
      bool was_in_patch = false;
      for (int column = 0; column < side; ++column)
      {
         const float share = scatter::patchShare(step * glm::vec2(column - side / 2, row - side / 2), settings);
         bare += (share == 0.0f) ? 1 : 0;
         full += (share > 0.9f) ? 1 : 0;
         crossings += ((column > 0) && ((share > 0.5f) != was_in_patch)) ? 1 : 0;
         was_in_patch = share > 0.5f;
      }
   }
   constexpr float places = side * side;
   CHECK(static_cast<float>(bare) > 0.25f * places);
   CHECK(static_cast<float>(full) > 0.05f * places);
   // patches and the gaps between them are about as wide as asked for, on average along a line
   const float mean_width = step * places / static_cast<float>(crossings);
   CHECK((mean_width > 0.6f * settings.patch_size) && (mean_width < 2.0f * settings.patch_size));
}
