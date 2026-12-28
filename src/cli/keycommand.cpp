
#include "cli/commands.h"

#include "cli/animationcommands.h"
#include "cli/commandhelpers.h"
#include "core/nodelibrary.h"
#include "core/scenejson.h"
#include "gpu/retopologyrun.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <nlohmann/json.hpp>
#include <string>

int runKey(const Arguments& arguments, const NodeLibrary& library)
{
   if (arguments.out.empty() || (arguments.parts.size() > 1))
   {
      std::fprintf(stderr, "%s", usage_text);
      return exit_usage;
   }
   auto loaded = loadAndCheck(arguments.scene, library);
   if (!loaded.loaded)
   {
      printProblems(loaded.problems);
      return exit_problems;
   }
   KeyRequest request = arguments.key;
   request.part = arguments.parts.empty() ? 0 : arguments.parts.front();
   auto problem = applyKeyRequest(loaded.scene, library, request);
   std::string error;
   if (problem.empty() && !saveToolScene(arguments.out, loaded.scene, library, error))
   {
      problem = error;
   }
   const Animation& animation = loaded.scene.animation;
   std::size_t keys = 0;
   for (const auto& track : animation.tracks)
   {
      keys += track.keys.size();
   }
   if (arguments.json_output)
   {
      std::cout << json{{"ok", problem.empty()},
                        {"problem", problem},
                        {"tracks", animation.tracks.size()},
                        {"keys", keys},
                        {"duration", animation.duration},
                        {"loop", animation.loop}}
                      .dump(1)
                << "\n";
   }
   else if (!problem.empty())
   {
      std::fprintf(stderr, "%s\n", problem.c_str());
   }
   else
   {
      std::printf("%zu tracks, %zu keys, %.2f s%s\n", animation.tracks.size(), keys, animation.duration, animation.loop ? ", looping" : "");
   }
   return problem.empty() ? EXIT_SUCCESS : exit_problems;
}
