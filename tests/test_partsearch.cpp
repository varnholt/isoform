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
