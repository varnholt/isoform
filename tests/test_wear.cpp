#include "check.h"
#include "core/nodelibrary.h"
#include "core/scene.h"
#include "core/scenejson.h"
#include "core/wear.h"

#include <cmath>
#include <string>

namespace
{
SceneObject paintedBox(const NodeLibrary& library)
{
   SceneObject box;
   box.shape = NodeInstance::fromType(*library.find("box"));
   MaterialLayer paint;
   paint.setLook(*library.find("lacquer"), library);
   box.material.push_back(paint);
   return box;
}

float maskValue(const NodeLibrary& library, const MaterialLayer& layer, const char* name)
{
   const int index = library.find(layer.mask.type_id)->parameterIndex(name);
   return layer.mask.values.at(static_cast<std::size_t>(index)).x;
}
}  // namespace

// Every entry of Add wear leaves the paint alone and puts masked layers on top that grow with the shape.
TEST_CASE(wearGoesOnTopOfTheMaterialAndFollowsTheSizeOfTheShape)
{
   NodeLibrary library;
   library.loadEmbedded();
   for (const auto& kind : wear::kinds())
   {
      auto small = paintedBox(library);
      auto big = paintedBox(library);
      const auto first = wear::add(small, kind, 20.0f, {}, library);
      wear::add(big, kind, 2000.0f, {}, library);
      CHECK(first == 1);
      CHECK(small.material.size() > first);
      CHECK(small.material.front().look.type_id == "lacquer");
      for (auto i = first; i < small.material.size(); ++i)
      {
         const auto ratio = maskValue(library, big.material[i], "size") / maskValue(library, small.material[i], "size");
         CHECK(std::abs(ratio - 100.0f) < 0.1f);
      }
   }
}

// Values the user gives win over the ready-made ones, and a shape without material keeps its grey below the wear.
TEST_CASE(wearTakesTheGivenValues)
{
   NodeLibrary library;
   library.loadEmbedded();
   SceneObject bare;
   bare.shape = NodeInstance::fromType(*library.find("sphere"));
   const auto first =
      wear::add(bare, *wear::findKind("dust"), 50.0f, {.amount = 0.9f, .size = 7.0f, .unevenness = 0.2f, .seed = 4.0f}, library);
   CHECK((first == 1) && (bare.material.size() == 2));
   const auto& dust = bare.material.back();
   CHECK(maskValue(library, dust, "amount") == 0.9f);
   CHECK(maskValue(library, dust, "size") == 7.0f);
   CHECK(maskValue(library, dust, "unevenness") == 0.2f);
   CHECK(maskValue(library, dust, "seed") == 4.0f);
}
