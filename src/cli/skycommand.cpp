#include "cli/commandhelpers.h"
#include "cli/commands.h"
#include "core/scenejson.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <nlohmann/json.hpp>
#include <string>

int runSky(const Arguments& arguments, const NodeLibrary& library)
{
   auto loaded = loadAndCheck(arguments.scene, library);
   if (!loaded.loaded)
   {
      printProblems(loaded.problems);
      return exit_problems;
   }
   Sky& sky = loaded.scene.picture.sky;
   arguments.sky.applyTo(sky);
   std::string error;
   const bool saved = saveToolScene(arguments.out.empty() ? arguments.scene : arguments.out, loaded.scene, library, error);
   if (arguments.json_output)
   {
      std::cout
         << nlohmann::
               json{{"ok", saved}, {"problem", error}, {"enabled", sky.enabled}, {"sun_turn", sky.sun_turn_degrees}, {"sun_height", sky.sun_height_degrees}, {"brightness", sky.brightness}, {"haze", sky.haze}, {"clouds", sky.clouds}, {"cloud_variation", sky.cloud_variation}, {"cloud_direction", sky.cloud_direction_degrees}, {"cloud_stretch", sky.cloud_stretch}, {"horizon_clouds", sky.horizon_clouds}, {"blue", sky.blue}, {"horizon_blue", sky.horizon_blue}}
                  .dump(1)
         << "\n";
   }
   else if (!saved)
   {
      std::fprintf(stderr, "%s\n", error.c_str());
   }
   else if (sky.enabled)
   {
      std::printf(
         "sky on: sun at %.0f degrees, %.0f above the horizon, brightness %.2f, haze %.2f, clouds %.2f (variation %.2f, direction "
         "%.0f, stretch %.2f), clouds at the horizon %.2f, blue %.2f, blue at the horizon %.2f\n",
         sky.sun_turn_degrees,
         sky.sun_height_degrees,
         sky.brightness,
         sky.haze,
         sky.clouds,
         sky.cloud_variation,
         sky.cloud_direction_degrees,
         sky.cloud_stretch,
         sky.horizon_clouds,
         sky.blue,
         sky.horizon_blue
      );
   }
   else
   {
      std::printf("sky off\n");
   }
   return saved ? EXIT_SUCCESS : exit_problems;
}
