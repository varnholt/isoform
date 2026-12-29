#include "cli/commandhelpers.h"
#include "cli/commands.h"
#include "core/colortext.h"
#include "core/scenejson.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <nlohmann/json.hpp>
#include <string>

int runWater(const Arguments& arguments, const NodeLibrary& library)
{
   auto loaded = loadAndCheck(arguments.scene, library);
   if (!loaded.loaded)
   {
      printProblems(loaded.problems);
      return exit_problems;
   }
   Water& water = loaded.scene.picture.water;
   arguments.water.applyTo(water);
   std::string error;
   const bool saved = saveToolScene(arguments.out.empty() ? arguments.scene : arguments.out, loaded.scene, library, error);
   if (arguments.json_output)
   {
      nlohmann::json result{{"ok", saved}, {"problem", error}, {"enabled", water.enabled}, {"level", water.level}};
      result["wave_height"] = water.wave_height;
      result["wave_length"] = water.wave_length;
      result["wave_turn"] = water.wave_turn_degrees;
      result["color"] = colortext::hexFromLinear(water.color);
      result["clear_depth"] = water.clear_depth;
      result["foam"] = water.foam;
      result["splash"] = water.splash;
      std::cout << result.dump(1) << "\n";
   }
   else if (!saved)
   {
      std::fprintf(stderr, "%s\n", error.c_str());
   }
   else if (water.enabled)
   {
      std::printf(
         "water on: level %.1f mm, waves %.1f mm high and %.0f mm long, colour %s after %.0f mm, foam %.0f mm, wet %.0f mm above it\n",
         water.level,
         water.wave_height,
         water.wave_length,
         colortext::hexFromLinear(water.color).c_str(),
         water.clear_depth,
         water.foam,
         water.splash
      );
   }
   else
   {
      std::printf("water off\n");
   }
   return saved ? EXIT_SUCCESS : exit_problems;
}
