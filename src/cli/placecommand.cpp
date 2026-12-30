#include "cli/placecommand.h"

#include "cli/commandhelpers.h"
#include "cli/offscreencontext.h"
#include "gpu/placement.h"
#include "gpu/scenebounds.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>
#include <optional>

namespace
{
std::optional<float> numberFrom(const std::string& text)
{
   char* end = nullptr;
   const float number = std::strtof(text.c_str(), &end);
   return (text.empty() || (*end != '\0')) ? std::nullopt : std::optional(number);
}

int fail(const std::string& error)
{
   std::fprintf(stderr, "%s\n", error.c_str());
   return exit_problems;
}

bool save(const PlaceRequest& request, const Scene& scene, const NodeLibrary& library, std::string& error)
{
   return saveToolScene(request.out.empty() ? request.scene : request.out, scene, library, error);
}
}  // namespace

bool PlaceRequest::readOption(const std::string& option, const std::string& value)
{
   if ((option == "--follow-slope") || (option == "--avoid-others"))
   {
      ((option == "--follow-slope") ? settings.follow_slope : settings.avoid_others) = (value == "on");
      return (value == "on") || (value == "off");
   }
   const auto number = numberFrom(value);
   if (!number)
   {
      return false;
   }
   const std::map<std::string, int*> whole_numbers{{"--on", &target}, {"--count", &settings.count}, {"--seed", &settings.seed}};
   const std::map<std::string, float*> numbers{
      {"--density", &settings.density},
      {"--min-size", &settings.min_size},
      {"--max-size", &settings.max_size},
      {"--turn", &settings.turn_degrees},
      {"--tilt", &settings.tilt_degrees},
      {"--max-slope", &settings.max_slope_degrees},
      {"--spacing", &settings.spacing},
      {"--sink", &settings.sink},
      {"--patches", &settings.patches},
      {"--patch-size", &settings.patch_size}
   };
   if (const auto found = whole_numbers.find(option); found != whole_numbers.end())
   {
      *found->second = static_cast<int>(*number);
      return true;
   }
   if (const auto found = numbers.find(option); found != numbers.end())
   {
      *found->second = *number;
      return true;
   }
   return false;
}

int runDrop(const PlaceRequest& request, const NodeLibrary& library)
{
   auto loaded = loadAndCheck(request.scene, library);
   if (!loaded.loaded)
   {
      printProblems(loaded.problems);
      return exit_problems;
   }
   std::string error;
   OffscreenContext context;
   std::vector<placement::Drop> drops;
   if (!context.create(error))
   {
      return fail(error);
   }
   SceneBounds boxes;
   boxes.measureAll(loaded.scene, library);
   if (!placement::dropToGround(loaded.scene, library, request.parts, request.settings.sink, &boxes.objectBounds(), drops, error) ||
       !save(request, loaded.scene, library, error))
   {
      return fail(error);
   }
   json parts = json::array();
   for (const auto& drop : drops)
   {
      parts.push_back({{"part", drop.object_id}, {"moved_mm", drop.moved_mm}, {"rests_on", drop.on_floor ? "floor" : "objects"}});
      if (!request.json_output)
      {
         std::printf(
            "part %d: moved %.2f mm, rests on %s\n", drop.object_id, drop.moved_mm, drop.on_floor ? "the floor (z = 0)" : "what was below"
         );
      }
   }
   if (request.json_output)
   {
      std::cout << json{{"ok", true}, {"parts", parts}}.dump(1) << "\n";
   }
   return EXIT_SUCCESS;
}

int runScatter(const PlaceRequest& request, const NodeLibrary& library)
{
   auto loaded = loadAndCheck(request.scene, library);
   if (!loaded.loaded)
   {
      printProblems(loaded.problems);
      return exit_problems;
   }
   std::string error;
   OffscreenContext context;
   if (!context.create(error))
   {
      return fail(error);
   }
   SceneBounds boxes;
   boxes.measureAll(loaded.scene, library);
   int placed = 0;
   const int group =
      placement::scatterOver(loaded.scene, library, request.parts, request.target, request.settings, &boxes.objectBounds(), placed, error);
   if ((group == 0) || !save(request, loaded.scene, library, error))
   {
      return fail(error);
   }
   if (request.json_output)
   {
      std::cout << json{{"ok", true}, {"group", group}, {"copies", placed}}.dump(1) << "\n";
   }
   else
   {
      std::printf("group %d: %d copies on part %d\n", group, placed, request.target);
   }
   return EXIT_SUCCESS;
}
