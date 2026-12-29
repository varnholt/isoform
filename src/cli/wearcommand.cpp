#include "cli/commandhelpers.h"
#include "cli/commands.h"
#include "cli/offscreencontext.h"
#include "core/scenejson.h"
#include "core/wear.h"
#include "gpu/gl.h"
#include "gpu/scenebounds.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>

namespace
{
void printKinds()
{
   for (const auto& kind : wear::kinds())
   {
      std::printf("%-20s %s\n", kind.id, kind.description);
   }
}

// the longest side of the shape, which the wear is sized by; nothing when it cannot be measured
std::optional<float> longestSide(const Scene& scene, const NodeLibrary& library, int part, std::string& error)
{
   OffscreenContext context;
   if (!context.create(error) || !loadGlFunctions(error))
   {
      return std::nullopt;
   }
   SceneBounds bounds;
   bounds.measureAll(scene, library);
   const auto box = bounds.boundsOf(part);
   if (!box)
   {
      error = "part " + std::to_string(part) + " could not be measured: give the pattern size with --size";
      return std::nullopt;
   }
   const auto size = box->max - box->min;
   return std::max({size.x, size.y, size.z});
}
}  // namespace

int runWear(const Arguments& arguments, const NodeLibrary& library)
{
   if (arguments.wear_kind == "list")
   {
      printKinds();
      return EXIT_SUCCESS;
   }
   const WearKind* kind = wear::findKind(arguments.wear_kind);
   if (kind == nullptr)
   {
      std::fprintf(stderr, "--kind must be one of these:\n");
      printKinds();
      return exit_usage;
   }
   if (arguments.parts.empty() || arguments.scene.empty())
   {
      std::fprintf(stderr, "%s", usage_text);
      return exit_usage;
   }
   if (kind->is_set && arguments.wear.size)
   {
      std::fprintf(stderr, "%s adds several layers that each have their own size: leave --size out\n", kind->id);
      return exit_usage;
   }
   auto loaded = loadAndCheck(arguments.scene, library);
   if (!loaded.loaded)
   {
      printProblems(loaded.problems);
      return exit_problems;
   }
   auto result = nlohmann::json::array();
   for (const int id : arguments.parts)
   {
      SceneObject* part = loaded.scene.find(id);
      if ((part == nullptr) || (part->kind != SceneObject::Kind::Shape))
      {
         std::fprintf(stderr, "no shape with id %d\n", id);
         return exit_problems;
      }
      std::string error;
      // a given size needs no measuring, so it also works without a graphics card
      const auto shape_size = arguments.wear.size ? arguments.wear.size : longestSide(loaded.scene, library, id, error);
      if (!shape_size)
      {
         std::fprintf(stderr, "%s\n", error.c_str());
         return exit_problems;
      }
      const auto first = wear::add(*part, *kind, *shape_size, arguments.wear, library);
      result.push_back({{"part", id}, {"first_layer", first}, {"layers", part->material.size() - first}});
   }
   std::string error;
   if (!saveToolScene(arguments.out.empty() ? arguments.scene : arguments.out, loaded.scene, library, error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   if (arguments.json_output)
   {
      std::cout << nlohmann::json{{"ok", true}, {"kind", kind->id}, {"parts", result}}.dump(1) << "\n";
      return EXIT_SUCCESS;
   }
   for (const auto& part : result)
   {
      std::printf(
         "%s on part %d: %d new layer(s) from layer %d\n",
         kind->name,
         part["part"].get<int>(),
         part["layers"].get<int>(),
         part["first_layer"].get<int>()
      );
   }
   return EXIT_SUCCESS;
}
