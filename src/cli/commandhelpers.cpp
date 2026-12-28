#include "cli/commandhelpers.h"

#include "core/nodelibrary.h"
#include "core/scenecheck.h"
#include "core/scenehistory.h"
#include "core/scenejson.h"
#include "core/shadergenerator.h"

#include <cstdio>
#include <string>
#include <vector>

LoadedScene loadAndCheck(const std::string& path, const NodeLibrary& library)
{
   LoadedScene result;
   const auto data = readSceneJson(path);
   if (!data)
   {
      result.problems.push_back(data.error());
      return result;
   }
   result.problems = checkSceneJson(*data, library);
   std::string error;
   result.loaded = sceneFromJson(*data, library, result.scene, error);
   if (!result.loaded)
   {
      result.problems.push_back(error);
      return result;
   }
   for (const auto& message : generateSceneCode(result.scene, library, ParameterBinding::Live).errors)
   {
      result.problems.push_back(message);
   }
   for (const auto& track : result.scene.animation.tracks)
   {
      if (const auto problem = animation::checkTarget(result.scene, library, track.object_id, track.target); !problem.empty())
      {
         result.problems.push_back("animation track: " + problem);
      }
   }
   return result;
}

void printProblems(const std::vector<std::string>& problems)
{
   for (const auto& problem : problems)
   {
      std::printf("problem: %s\n", problem.c_str());
   }
}

bool saveToolScene(const std::string& path, const Scene& scene, const NodeLibrary& library, std::string& error)
{
   error = scenehistory::keep(path);
   return error.empty() && saveScene(path, scene, library, error);
}
