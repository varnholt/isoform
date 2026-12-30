#include <algorithm>
#include <string>

#include "check.h"
#include "core/metricsizes.h"
#include "core/partobject.h"
#include "core/partsearch.h"

namespace
{
bool finds(const NodeLibrary& library, const std::string& search, const std::string& id, const std::string& group = {})
{
   const auto found = partsearch::find(library, search, group);
   return std::ranges::any_of(found, [&](const partsearch::Match& match) { return match.part->id == id; });
}
}  // namespace

TEST_CASE(partsAreFoundByNameTagGroupAndSize)
{
   NodeLibrary library;
   library.loadEmbedded();
   CHECK(finds(library, "socket head", "socket_screw"));
   CHECK(finds(library, "ALLEN", "socket_screw"));
   CHECK(finds(library, "fasteners", "washer"));
   CHECK(finds(library, "", "washer", "Fasteners"));
   CHECK(!finds(library, "", "washer", "Panels"));
   CHECK(!finds(library, "allen", "washer"));
   CHECK(!finds(library, "washer allen", "socket_screw"));
   CHECK(!finds(library, "box", "box"));  // a plain shape is no part

   const auto sized = partsearch::find(library, "hex nut m8");
   CHECK(!sized.empty());
   CHECK(sized.front().part->id == "metric_nut");
   CHECK(sized.front().preset.at("size") == 6.0f);
}

TEST_CASE(partNamesComeBeforeTags)
{
   NodeLibrary library;
   library.loadEmbedded();
   const auto found = partsearch::find(library, "nut");
   CHECK(!found.empty() && (found.front().part->id == "metric_nut"));
}

TEST_CASE(newPartsAreSteelInTheWantedSize)
{
   NodeLibrary library;
   library.loadEmbedded();
   Scene scene;
   auto screw = scene.makeShape(*library.find("socket_screw"), *library.find("union"));
   dressPart(screw, library, {{"size", 6.0f}});
   CHECK(screw.shape.values.front().x == 6.0f);
   CHECK(!screw.material.empty());
   const auto metallic = static_cast<size_t>(library.find("basic")->parameterIndex("metallic"));
   CHECK(!screw.material.empty() && (screw.material.front().look.values.at(metallic).x > 0.5f));
}

TEST_CASE(aPartComesWithTheMaterialItNames)
{
   NodeLibrary library;
   library.loadEmbedded();
   const auto dressed = [&](const char* id)
   {
      Scene scene;
      auto part = scene.makeShape(*library.find(id), *library.find("union"));
      dressPart(part, library);
      return part.material.front().look;
   };
   CHECK(dressed("boards").type_id == "planks");
   const auto rope = dressed("rope");
   CHECK(rope.type_id == "basic");
   CHECK(rope.values.at(static_cast<size_t>(library.find("basic")->parameterIndex("metallic"))).x == 0.0f);
   CHECK(rope.values.at(static_cast<size_t>(library.find("basic")->parameterIndex("color"))) == glm::vec3(0.42f, 0.29f, 0.15f));

   // every material and value the library's parts name exists
   for (const auto* type : library.ofKind(NodeKind::Primitive))
   {
      const auto* material = type->dress.material.empty() ? nullptr : library.find(type->dress.material);
      CHECK(type->dress.material.empty() || ((material != nullptr) && (material->kind == NodeKind::Material)));
      for (const auto& [name, value] : type->dress.values)
      {
         CHECK((material != nullptr) && (material->parameterIndex(name) >= 0));
      }
   }
}

TEST_CASE(aPartOfTheUsersOwnBringsItsGroup)
{
   NodeLibrary library;
   library.loadEmbedded();
   NodeType thruster;
   thruster.id = "my_thruster";
   thruster.name = "Thruster";
   thruster.category = "Spaceship";
   thruster.tags = {"engine"};
   library.add(thruster);
   const auto groups = partsearch::groups(library);
   CHECK(std::ranges::find(groups, "Spaceship") != groups.end());
   CHECK(finds(library, "engine", "my_thruster", "Spaceship"));
}

TEST_CASE(holesCutAndLeaveRoomForTheirScrew)
{
   NodeLibrary library;
   library.loadEmbedded();
   const auto holes = partsearch::find(library, "", "Holes");
   CHECK(!holes.empty());
   CHECK(std::ranges::all_of(holes, [](const partsearch::Match& match) { return match.part->cutter; }));
   CHECK(!library.find("socket_screw")->cutter);
   for (const auto& size : metric_sizes)
   {
      CHECK((size.diameter < size.hole_fine) && (size.hole_fine < size.hole_medium) && (size.hole_medium < size.hole_coarse));
      CHECK((size.socket_head < size.counterbore) && (size.hole_coarse < size.counterbore));
   }
}

TEST_CASE(aPatternGoesOnAShapeAndRoundACylinder)
{
   NodeLibrary library;
   library.loadEmbedded();
   Scene scene;
   const auto& knurl = *library.find("diamond_knurl");
   const auto& holes = *library.find("round_holes");
   auto handle = scene.makeShape(*library.find("cylinder"), *library.find("union"));
   handle.shape.values.front().x = 7.0f;
   CHECK(applyRelief(handle, holes, library));
   CHECK(applyRelief(handle, knurl, library));
   CHECK(handle.modifiers.size() == 1);  // the second pattern takes the place of the first
   const auto& pattern = handle.modifiers.back().pattern.front();
   CHECK(pattern.type_id == "diamond_knurl");
   const auto& displacement = *library.find("pattern_displacement");
   const auto covers = handle.modifiers.back().values.at(static_cast<size_t>(displacement.parameterIndex("covers"))).x;
   CHECK(
      displacement.parameters.at(static_cast<size_t>(displacement.parameterIndex("covers"))).choices.at(static_cast<size_t>(covers)) ==
      "Facing side"
   );
   CHECK(pattern.values.at(static_cast<size_t>(knurl.parameterIndex("radius"))).x == 7.0f);
   CHECK(pattern.values.at(static_cast<size_t>(knurl.parameterIndex("wrap"))).x == 3.0f);

   auto group = scene.makeGroup("Group", *library.find("union"));
   CHECK(!applyRelief(group, knurl, library));
   CHECK(finds(library, "honeycomb", "honeycomb", "Patterns"));
}
