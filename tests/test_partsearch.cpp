#include <algorithm>
#include <string>

#include "check.h"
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
