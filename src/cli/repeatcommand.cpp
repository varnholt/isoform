#include "cli/repeatcommand.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <nlohmann/json.hpp>
#include <sstream>
#include <vector>

#include "cli/offscreencontext.h"
#include "core/scenejson.h"
#include "core/shadergenerator.h"
#include "gpu/surfacesampler.h"

namespace
{
constexpr int exit_problems = 1;
constexpr int exit_usage = 2;

bool parseStroke(const std::string& text, std::vector<glm::vec3>& points)
{
   std::istringstream list(text);
   std::string item;
   while (std::getline(list, item, ';'))
   {
      glm::vec3 point{0.0f};
      char comma = 0;
      std::istringstream fields(item);
      if (!(fields >> point.x >> comma >> point.y >> comma >> point.z))
      {
         return false;
      }
      points.push_back(point);
   }
   return points.size() >= 2;
}

/// the surface normal at each stroke point, measured on the scene without the part (the copies stand on the rest)
bool surfaceNormals(
   const Scene& scene,
   const NodeLibrary& library,
   int part,
   const std::vector<glm::vec3>& stroke,
   std::vector<glm::vec3>& normals,
   std::string& error
)
{
   Scene surface = scene;
   if (SceneObject* object = surface.find(part))
   {
      object->visible = false;
   }
   OffscreenContext context;
   if (!context.create(error))
   {
      return false;
   }
   SurfaceSampler sampler;
   std::vector<SurfaceSample> samples;
   const std::vector<glm::vec3> guesses(stroke.size(), glm::vec3(0.0f, 0.0f, 1.0f));
   const GeneratedScene code = generateSceneCode(surface, library, ParameterBinding::Baked);
   if (!sampler.sample(code, stroke, guesses, 1.0f, 0.1f, samples, error))
   {
      return false;
   }
   normals.clear();
   for (const SurfaceSample& sample : samples)
   {
      normals.push_back(sample.normal);
   }
   return true;
}
}  // namespace

int runRepeatAlong(const RepeatRequest& request, const NodeLibrary& library)
{
   std::vector<glm::vec3> stroke;
   if (request.out.empty() || (request.part <= 0) || !parseStroke(request.stroke, stroke))
   {
      std::fprintf(
         stderr, "repeat-along needs <scene>, --part <id>, --out <scene> and --stroke x,y,z;x,y,z;... with at least two points\n"
      );
      return exit_usage;
   }
   Scene scene;
   std::string error;
   if (!loadScene(request.scene, library, scene, error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   const SceneObject* part = scene.find(request.part);
   if ((part == nullptr) || (part->kind == SceneObject::Kind::Light))
   {
      std::fprintf(stderr, "part %d is not a shape or group of the scene\n", request.part);
      return exit_problems;
   }
   std::vector<glm::vec3> normals;
   if (!surfaceNormals(scene, library, request.part, stroke, normals, error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   const NodeType* operation = library.findOperation(request.subtract ? BooleanMode::Subtract : BooleanMode::Union, "sharp");
   const auto places = curverepeat::placements(stroke, normals, request.settings);
   const int group = (operation != nullptr) ? curverepeat::repeat(scene, request.part, places, *operation) : 0;
   if (group == 0)
   {
      std::fprintf(stderr, "the stroke has no length\n");
      return exit_problems;
   }
   if (!saveScene(request.out, scene, library, error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   if (request.json_output)
   {
      std::cout << nlohmann::json{{"ok", true}, {"group", group}, {"copies", places.size()}}.dump(1) << "\n";
   }
   else
   {
      std::printf("group %d: %zu copies of part %d, added to %s\n", group, places.size(), request.part, request.out.c_str());
   }
   return EXIT_SUCCESS;
}
