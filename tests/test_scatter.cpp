#include <cmath>
#include <glm/geometric.hpp>
#include <set>
#include <vector>

#include "check.h"
#include "core/nodelibrary.h"
#include "core/scatter.h"
#include "core/scenejson.h"
#include "core/shadertoyexport.h"
#include "shadertesthelpers.h"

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

TEST_CASE(measuredGroundKeepsItsBumpsAndGetsSmallWhereItIsFlat)
{
   const auto measured = [](auto height)
   {
      HeightGrid grid;
      grid.columns = grid.rows = 33;
      for (int row = 0; row < grid.rows; ++row)
      {
         for (int column = 0; column < grid.columns; ++column)
         {
            grid.heights.push_back(height(column, row));
         }
      }
      return grid;
   };
   HeightGrid slope = measured([](int column, int row) { return 0.5f * static_cast<float>(column) + static_cast<float>(row); });
   slope.simplify(0.1f);
   CHECK(slope.heights.size() == 4);
   CHECK(std::abs(slope.heights.back() - 48.0f) < 1.0e-3f);

   HeightGrid bump = measured([](int column, int row) { return ((column == 17) && (row == 9)) ? 3.0f : 0.0f; });
   bump.simplify(0.1f);
   CHECK(bump.at(17, 9) == 3.0f);

   HeightGrid hole = measured([](int column, int row) { return ((column == 17) && (row == 9)) ? HeightGrid::no_ground : 0.0f; });
   hole.simplify(0.1f);
   CHECK(!hole.isGround(17, 9));
}

TEST_CASE(copiesThinOutOverTheSoftEdgeOfAnArea)
{
   const scatter::Area circle{
      .shape = scatter::AreaShape::Circle, .center = glm::vec2(50.0f, 0.0f), .size = glm::vec2(40.0f), .soft_edge_mm = 10.0f
   };
   CHECK(circle.share(glm::vec2(50.0f, 5.0f)) == 1.0f);
   CHECK(std::abs(circle.share(glm::vec2(65.0f, 0.0f)) - 0.5f) < 1.0e-3f);
   CHECK(circle.share(glm::vec2(65.0f, 15.0f)) == 0.0f);
}

TEST_CASE(aFieldSurvivesSavingAndLoadingWithItsGround)
{
   NodeLibrary library;
   library.loadEmbedded();
   const NodeType* add = library.findOperation(BooleanMode::Union, "sharp");
   Scene scene;
   const int stone = scene.insert(scene.makeShape(*library.find("sphere"), *add), 0, 0);
   scatter::Field field;
   field.originals.push_back({stone, glm::mat4(1.0f)});
   field.ground = HeightGrid{.columns = 2, .rows = 2, .heights = {0.0f, 1.0f, HeightGrid::no_ground, 2.5f}};
   const int id = scatter::insertField(scene, field, {}, *add, library);
   CHECK(id != 0);
   Scene loaded;
   std::string error;
   CHECK(sceneFromJson(sceneToJson(scene, library), library, loaded, error));
   CHECK(loaded.find(id)->modifiers.front().ground == field.ground);
   // the modifier repeats one shape as well as a group
   loaded.find(stone)->modifiers.push_back(NodeInstance::fromType(*library.find("scatter_field")));
   // tools/check_glsl.py compiles the export
   const auto exported = exportShadertoy(loaded, library, ShadertoyOptions{});
   dumpForValidation("field_shadertoy.glsl", exported);
   // a surface that takes another one's place brings its own tint along
   CHECK(exported.contains("surface_slot_tint[to] = surface_slot_tint[from];"));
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
