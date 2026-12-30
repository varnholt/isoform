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
      result["wave_stretch"] = water.wave_stretch;
      result["stretch_turn"] = water.stretch_turn_degrees;
      result["breaker_distance"] = water.breaker_distance;
      result["breaker_height"] = water.breaker_height;
      result["breaker_gaps"] = water.breaker_gaps;
      result["breaker_lines"] = water.breaker_lines;
      result["deep_color"] = colortext::hexFromLinear(water.deep_color);
      result["deep_depth"] = water.deep_depth;
      result["ripples"] = water.ripples;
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
      if (water.wave_stretch > 1.0f)
      {
         std::printf("waves stretched %.1f times along %.0f degrees\n", water.wave_stretch, water.stretch_turn_degrees);
      }
      if (water.breaker_height > 0.0f)
      {
         std::printf(
            "%d breaking line(s) %.1f mm high, %.0f mm from the shore, gaps %.2f\n",
            water.breaker_lines,
            water.breaker_height,
            water.breaker_distance,
            water.breaker_gaps
         );
      }
      if (water.ripples > 0.0f)
      {
         std::printf("fine ripples, steepness %.2f\n", water.ripples);
      }
      if (water.deep_depth > 0.0f)
      {
         std::printf("deep colour %s from %.0f mm down\n", colortext::hexFromLinear(water.deep_color).c_str(), water.deep_depth);
      }
   }
   else
   {
      std::printf("water off\n");
   }
   return saved ? EXIT_SUCCESS : exit_problems;
}
