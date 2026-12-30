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
   if (option == "--field")
   {
      as_field = (value == "on");
      return (value == "on") || (value == "off");
   }
   if (option == "--area")
   {
      const std::map<std::string, scatter::AreaShape> shapes{
         {"whole", scatter::AreaShape::WholeGround}, {"rectangle", scatter::AreaShape::Rectangle}, {"circle", scatter::AreaShape::Circle}
      };
      const auto found = shapes.find(value);
      settings.area.shape = (found != shapes.end()) ? found->second : settings.area.shape;
      return found != shapes.end();
   }
   if ((option == "--area-center") || (option == "--area-size"))
   {
      const auto comma = value.find(',');
      const auto x = numberFrom(value.substr(0, comma));
      const auto y = (comma != std::string::npos) ? numberFrom(value.substr(comma + 1)) : std::nullopt;
      if (!x || !y)
      {
         return false;
      }
      ((option == "--area-center") ? settings.area.center : settings.area.size) = glm::vec2(*x, *y);
      return true;
   }
   const auto number = numberFrom(value);
   if (!number)
   {
      return false;
   }
   const std::map<std::string, int*> whole_numbers{
      {"--on", &target}, {"--count", &settings.count}, {"--seed", &settings.seed}, {"--ground-points", &settings.ground_points}
   };
   const std::map<std::string, float*> numbers{
      {"--density", &settings.density},
      {"--min-size", &settings.min_size},
      {"--max-size", &settings.max_size},
      {"--turn", &settings.turn_degrees},
      {"--tilt", &settings.tilt_degrees},
      {"--max-slope", &settings.max_slope_degrees},
      {"--spacing", &settings.spacing},
      {"--sink", &settings.sink},
      {"--soft-edge", &settings.area.soft_edge_mm},
      {"--disorder", &settings.disorder},
      {"--brightness-variation", &settings.brightness_variation},
      {"--hue-variation", &settings.hue_variation_degrees},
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
   std::string notes;
   const int group =
      request.as_field
         ? placement::scatterField(
              loaded.scene, library, request.parts, request.target, request.settings, &boxes.objectBounds(), placed, notes, error
           )
         : placement::scatterOver(
              loaded.scene, library, request.parts, request.target, request.settings, &boxes.objectBounds(), placed, error
           );
   if ((group == 0) || !save(request, loaded.scene, library, error))
   {
      return fail(error);
   }
   if (request.json_output)
   {
      json result{{"ok", true}, {"group", group}, {"copies", placed}};
      if (!notes.empty())
      {
         result["notes"] = notes;
      }
      std::cout << result.dump(1) << "\n";
   }
   else
   {
      std::printf("group %d: %s%d copies on part %d\n", group, request.as_field ? "a field of about " : "", placed, request.target);
      if (!notes.empty())
      {
         std::printf("%s\n", notes.c_str());
      }
   }
   return EXIT_SUCCESS;
}
