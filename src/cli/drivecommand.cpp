#include "cli/commandhelpers.h"
#include "cli/commands.h"
#include "core/geartrain.h"
#include "core/scenejson.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <nlohmann/json.hpp>
#include <string>

int runDrive(const Arguments& arguments, const NodeLibrary& library)
{
   const DriveRequest& request = arguments.drive;
   if ((arguments.parts.size() != 1) || ((request.free ? 1 : 0) + ((request.by > 0) ? 1 : 0) + (request.clock_seconds ? 1 : 0) != 1))
   {
      std::fprintf(stderr, "drive needs --part <id> and one of --by <id>, --clock <seconds> and --free\n");
      return exit_usage;
   }
   auto loaded = loadAndCheck(arguments.scene, library);
   if (!loaded.loaded)
   {
      printProblems(loaded.problems);
      return exit_problems;
   }
   Scene& scene = loaded.scene;
   const int part = arguments.parts.front();
   Drive drive;
   if (request.clock_seconds)
   {
      drive.kind = DriveKind::Clock;
      drive.period_seconds = *request.clock_seconds;
      drive.ticks_per_second = request.ticks_per_second;
      drive.flipped = request.flipped;
   }
   if (request.by > 0)
   {
      drive = {request.kind, request.by};
      drive.placed_by_hand = isPlacedByDriver(drive);
      drive.swing_degrees = request.swing_degrees.value_or(drive.swing_degrees);
   }
   auto problem = geartrain::connect(scene, library, part, drive);
   if (problem.empty() && (request.by > 0))
   {
      // now angle and offset hold where the part stood; the given ones replace them
      drive = scene.find(part)->drive;
      drive.angle_degrees = request.angle_degrees.value_or(drive.angle_degrees);
      drive.offset = request.offset.value_or(drive.offset);
      drive.flipped = drive.flipped != request.flipped;
      problem = geartrain::connect(scene, library, part, drive);
   }
   std::string error;
   if (problem.empty() && !saveToolScene(arguments.out.empty() ? arguments.scene : arguments.out, scene, library, error))
   {
      problem = error;
   }
   if (!problem.empty())
   {
      if (arguments.json_output)
      {
         std::cout << nlohmann::json{{"ok", false}, {"problem", problem}}.dump(1) << "\n";
      }
      std::fprintf(stderr, "%s\n", problem.c_str());
      return exit_problems;
   }
   const SceneObject& object = *scene.find(part);
   const std::string words = geartrain::describe(scene, library, part);
   const auto law = geartrain::turnLaw(scene, library, part);
   if (arguments.json_output)
   {
      const auto& position = object.transform.position;
      std::cout << nlohmann::json{
                      {"ok", true},
                      {"part", part},
                      {"turns", words},
                      {"first_wheel", law ? law->root_id : part},
                      {"turns_per_turn_of_first_wheel", law ? law->ratio : 1.0},
                      {"angle_degrees", object.drive.angle_degrees},
                      {"offset", object.drive.offset},
                      {"position", {position.x, position.y, position.z}}}
                      .dump(1)
                << "\n";
   }
   else
   {
      std::printf("%s %s\n", object.name.c_str(), words.c_str());
   }
   return EXIT_SUCCESS;
}
