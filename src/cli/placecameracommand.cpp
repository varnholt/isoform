#include "cli/commandhelpers.h"
#include "cli/commands.h"
#include "cli/offscreencontext.h"
#include "core/cameraguides.h"
#include "core/camerashot.h"
#include "core/scenejson.h"
#include "gpu/gl.h"
#include "gpu/retopologyrun.h"
#include "gpu/scenebounds.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>
#include <iostream>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>

namespace
{
// a scene without a camera is looked at like the three-quarter view, the object filling about this share of the height
constexpr glm::vec3 start_direction{0.75f, -1.0f, 0.45f};
constexpr float start_height_share = 0.4f;

std::optional<Bounds> measureObject(const Scene& scene, const NodeLibrary& library, int id, std::string& problem)
{
   OffscreenContext context;
   if (!context.create(problem) || !loadGlFunctions(problem))
   {
      return std::nullopt;
   }
   SceneBounds bounds;
   bounds.measureAll(scene, library);
   const auto box = bounds.boundsOf(id);
   if (!box)
   {
      problem = "part " + std::to_string(id) + " is missing, hidden or endless, so it has no middle to place";
   }
   return box;
}

ShotCamera startCamera(const Arguments& arguments, const Scene& scene, const Bounds& box)
{
   if (!arguments.free_camera.empty())
   {
      return shotCameraFrom(arguments.free_camera);
   }
   if (!scene.animation.camera.empty())
   {
      return scene.animation.camera.front().camera;
   }
   ShotCamera camera;
   const auto half_height = std::tan(0.5f * glm::radians(camera.horizontal_degrees)) / shot_aspect;
   const auto distance = 0.5f * glm::length(box.max - box.min) / (start_height_share * half_height);
   camera.target = 0.5f * (box.min + box.max);
   camera.eye = camera.target + glm::normalize(start_direction) * distance;
   return camera;
}

// the number as --camera of render takes it
std::string cameraText(const ShotCamera& camera)
{
   char text[200];
   std::snprintf(
      text,
      sizeof(text),
      "%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f",
      camera.eye.x,
      camera.eye.y,
      camera.eye.z,
      camera.target.x,
      camera.target.y,
      camera.target.z,
      camera.horizontal_degrees,
      camera.roll_degrees
   );
   return text;
}
}  // namespace

int runPlaceCamera(const Arguments& arguments, const NodeLibrary& library)
{
   if (arguments.parts.size() != 1)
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
   auto& keys = loaded.scene.animation.camera;
   ShotCamera camera;
   std::string problem;
   if (keys.size() > 1)
   {
      problem = "the camera of this scene moves; place-camera only sets a camera that stands still";
   }
   else if (const auto box = measureObject(loaded.scene, library, arguments.parts.front(), problem))
   {
      const auto start = startCamera(arguments, loaded.scene, *box);
      const auto middle = 0.5f * (box->min + box->max);
      camera = placeInPicture(start, middle, cameraguides::crossingAt(arguments.crossing), cameraguides::horizonAt(arguments.horizon));
      keys = {CameraKey{0.0f, camera}};
      saveToolScene(arguments.out.empty() ? arguments.scene : arguments.out, loaded.scene, library, problem);
   }
   if (arguments.json_output)
   {
      std::cout << json{{"ok", problem.empty()}, {"problem", problem}, {"camera", cameraText(camera)}}.dump(1) << "\n";
   }
   else if (problem.empty())
   {
      std::printf("camera: %s\n", cameraText(camera).c_str());
   }
   else
   {
      std::fprintf(stderr, "%s\n", problem.c_str());
   }
   return problem.empty() ? EXIT_SUCCESS : exit_problems;
}
