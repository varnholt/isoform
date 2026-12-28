
#include "cli/commands.h"

#include "cli/commandhelpers.h"
#include "cli/offscreencontext.h"
#include "core/nodelibrary.h"
#include "core/scenejson.h"
#include "core/sculpt.h"
#include "gpu/retopologyrun.h"
#include "gpu/skeletonfit.h"
#include "gpu/volumesampler.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <nlohmann/json.hpp>
#include <string>

/// fits a skeleton to a part and saves the scene with the Skeleton shape next to the hidden part
int runAutoSkeleton(const Arguments& arguments, const NodeLibrary& library)
{
   if ((arguments.parts.size() != 1) || arguments.out.empty() || (arguments.max_balls < min_skeleton_balls) ||
       (arguments.max_balls > max_skeleton_balls))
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
   std::string error;
   OffscreenContext context;
   VolumeSampler sampler;
   if (!context.create(error) || !sampler.initialize(error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   autoskeleton::Settings settings;
   settings.max_balls = arguments.max_balls;
   const auto start = std::chrono::steady_clock::now();
   const auto conversion = convertToSkeleton(
      sampler, loaded.scene, library, arguments.parts.front(), arguments.resolution_given ? arguments.resolution : 0.0f, settings, error
   );
   const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
   if (!conversion)
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   if (!saveToolScene(arguments.out, loaded.scene, library, error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   const auto& fit = conversion->fit;
   if (arguments.json_output)
   {
      std::cout << json{
                      {"ok", true},
                      {"id", conversion->object_id},
                      {"balls", fit.balls.size()},
                      {"blend_mm", fit.blend},
                      {"overlap", fit.overlap},
                      {"disconnected_parts", fit.disconnected_parts},
                      {"cell_size_mm", conversion->cell_size},
                      {"ms", ms},
                   }
                      .dump(1)
                << "\n";
   }
   else
   {
      std::printf(
         "skeleton %d: %zu balls, overlap with the part %.0f %%, %d gaps bridged, %.0f ms\n",
         conversion->object_id,
         fit.balls.size(),
         percent * fit.overlap,
         fit.disconnected_parts,
         ms
      );
   }
   return EXIT_SUCCESS;
}
