
#include "cli/commands.h"

#include "cli/animationcommands.h"
#include "cli/commandhelpers.h"
#include "cli/offscreencontext.h"
#include "core/nodelibrary.h"
#include "gpu/gl.h"
#include "gpu/scenebounds.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <nlohmann/json.hpp>
#include <string>

int runShadertoy(const Arguments& arguments, const NodeLibrary& library)
{
   if (arguments.out.empty())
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
   // measured boxes, as the render command and the editor use them: far parts are skipped and Twist or Taper do not
   // darken the floor's shadows. Without a graphics driver the export works without them.
   std::string error;
   OffscreenContext context;
   SceneBounds bounds;
   const auto measured = context.create(error) && loadGlFunctions(error);
   if (measured)
   {
      bounds.measureAll(loaded.scene, library);
   }
   else
   {
      std::fprintf(stderr, "exporting without measured boxes, which makes the shader slower: %s\n", error.c_str());
   }
   const auto problem = writeShadertoy(
      loaded.scene,
      library,
      arguments.camera,
      arguments.out,
      measured ? &bounds.objectBounds() : nullptr,
      bounds.sceneBounds(),
      arguments.path_traced_shadertoy ? ShadertoyForm::PathTraced : ShadertoyForm::Quick
   );
   if (!problem.empty())
   {
      std::fprintf(stderr, "%s\n", problem.c_str());
      return exit_problems;
   }
   if (arguments.json_output)
   {
      std::cout << json{{"path", arguments.out}, {"animated", animation::moves(loaded.scene)}, {"problems", loaded.problems}}.dump(1)
                << "\n";
   }
   else
   {
      printProblems(loaded.problems);
      std::printf("%s%s\n", arguments.out.c_str(), animation::moves(loaded.scene) ? " (animated)" : "");
   }
   return loaded.problems.empty() ? EXIT_SUCCESS : exit_problems;
}
