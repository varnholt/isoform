#include <algorithm>
#include <string>

#include "check.h"
#include "core/mainvalues.h"
#include "core/partobject.h"

namespace
{
bool lists(const std::vector<MainValues>& all, const std::string& node, const std::string& name)
{
   return std::ranges::any_of(
      all,
      [&](const MainValues& values)
      {
         return (values.type->id == node) &&
                std::ranges::any_of(
                   values.parameters, [&](int index) { return values.type->parameters[static_cast<std::size_t>(index)].name == name; }
                );
      }
   );
}
}  // namespace

TEST_CASE(everyPartWithValuesOffersSomeRightAway)
{
   NodeLibrary library;
   library.loadEmbedded();
   Scene scene;
   for (const NodeType* part : library.offered(NodeKind::Primitive))
   {
      const bool has_fields = std::ranges::any_of(
         part->parameters,
         [](const ParameterSpec& spec) { return (spec.type != ParameterType::Points) && (spec.type != ParameterType::Balls); }
      );
      auto object = scene.makeShape(*part, *library.find("union"));
      const auto values = mainValues(object, library);
      CHECK(values.empty() != has_fields);
      CHECK(values.empty() || (values.front().parameters.size() <= 5));
   }
}

TEST_CASE(aRopeOffersLengthAndDiameterFirst)
{
   NodeLibrary library;
   library.loadEmbedded();
   Scene scene;
   auto rope = scene.makeShape(*library.find("rope"), *library.find("union"));
   auto values = mainValues(rope, library);
   CHECK(lists(values, "rope", "span"));
   CHECK(lists(values, "rope", "diameter"));
   CHECK(values.front().left_out > 0);
   // the values belong to the object itself, so changing one changes the rope
   values.front().node->values[static_cast<std::size_t>(values.front().parameters.front())].x = 250.0f;
   CHECK(rope.shape.values[static_cast<std::size_t>(library.find("rope")->parameterIndex("span"))].x == 250.0f);
}

TEST_CASE(aPatternOffersItsOwnValuesAndItsStrength)
{
   NodeLibrary library;
   library.loadEmbedded();
   Scene scene;
   auto sample = reliefSample(scene, *library.find("weave"), library);
   const auto values = mainValues(sample, library);
   CHECK(lists(values, "weave", "size"));
   CHECK(!lists(values, "weave", "wrap"));
   CHECK(lists(values, "pattern_displacement", "strength"));
   CHECK(!lists(values, sample.shape.type_id, "width"));
}

TEST_CASE(aProfileOffersItsHeightToo)
{
   NodeLibrary library;
   library.loadEmbedded();
   Scene scene;
   auto disc = scene.makeShape(*library.find("circle"), *library.find("union"));
   disc.modifiers.push_back(NodeInstance::fromType(*library.find("extrude")));
   const auto values = mainValues(disc, library);
   CHECK(lists(values, "circle", "radius"));
   CHECK(lists(values, "extrude", "height"));
}
