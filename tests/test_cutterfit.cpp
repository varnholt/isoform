#include <cmath>

#include "check.h"
#include "core/cutterfit.h"
#include "core/nodelibrary.h"

TEST_CASE(aCutterGoesRightThroughTheMiddleAndTheNextOneBesideIt)
{
   NodeLibrary library;
   library.loadEmbedded();
   const NodeType& cylinder = *library.find("cylinder");
   const Bounds plate{{-30.0f, -10.0f, 5.0f}, {50.0f, 30.0f, 9.0f}};
   auto shape = NodeInstance::fromType(cylinder);
   const auto first = cutterfit::fit(shape, cylinder, plate, nullptr, {});
   const float radius = shape.values[static_cast<std::size_t>(cylinder.parameterIndex("radius"))].x;
   const float height = shape.values[static_cast<std::size_t>(cylinder.parameterIndex("height"))].x;
   CHECK(first.x == 10.0f && first.y == 10.0f);
   CHECK(first.z < plate.min.z);
   CHECK(first.z + height > plate.max.z);
   CHECK(2.0f * radius < 40.0f);

   const auto second = cutterfit::fit(shape, cylinder, plate, nullptr, {first});
   CHECK(second.x - first.x > 2.0f * radius);
}

TEST_CASE(aTubeCutterKeepsItsProportions)
{
   NodeLibrary library;
   library.loadEmbedded();
   const NodeType& tube = *library.find("tube");
   auto shape = NodeInstance::fromType(tube);
   const auto outer = static_cast<std::size_t>(tube.parameterIndex("radius1"));
   const auto inner = static_cast<std::size_t>(tube.parameterIndex("radius2"));
   const float ratio = shape.values[inner].x / shape.values[outer].x;
   cutterfit::fit(shape, tube, {{0.0f, 0.0f, 0.0f}, {200.0f, 200.0f, 10.0f}}, nullptr, {});
   CHECK(std::abs(shape.values[inner].x / shape.values[outer].x - ratio) < 0.001f);
}
