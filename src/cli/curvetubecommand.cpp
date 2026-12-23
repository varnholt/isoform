#include "cli/curvetubecommand.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <nlohmann/json.hpp>
#include <sstream>
#include <vector>

#include "core/scenejson.h"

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
}  // namespace

int runCurveTube(const CurveTubeRequest& request, const NodeLibrary& library)
{
   std::vector<glm::vec3> stroke;
   if (request.out.empty() || !parseStroke(request.stroke, stroke))
   {
      std::fprintf(stderr, "curve-tube needs --out <scene> and --stroke x,y,z;x,y,z;... with at least two points\n");
      return exit_usage;
   }
   Scene scene;
   std::string error;
   if (!request.scene.empty() && !loadScene(request.scene, library, scene, error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   const NodeType* type = library.find("skeleton");
   const NodeType* operation = library.findOperation(request.subtract ? BooleanMode::Subtract : BooleanMode::Union, "sharp");
   auto balls = curvetube::balls(stroke, request.settings);
   if ((type == nullptr) || (operation == nullptr) || (balls.size() < 2))
   {
      std::fprintf(stderr, "the stroke has no length, or the node library lacks the skeleton shape\n");
      return exit_problems;
   }
   SceneObject object = scene.makeShape(*type, *operation);
   object.name = "Curve tube " + std::to_string(object.id);
   // the object sits at the stroke's start, the balls relative to it
   object.transform.position = balls.front().position;
   for (auto& ball : balls)
   {
      ball.position -= object.transform.position;
   }
   object.shape.balls = balls;
   const int blend = type->parameterIndex("blend");
   if ((blend >= 0) && (blend < static_cast<int>(object.shape.values.size())))
   {
      // a chain of round cones is already smooth where they meet
      object.shape.values[static_cast<std::size_t>(blend)].x = 0.0f;
   }
   const int id = scene.insert(std::move(object), scene.root().id, static_cast<int>(scene.root().children.size()));
   if (!saveScene(request.out, scene, library, error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   if (request.json_output)
   {
      std::cout << nlohmann::json{{"ok", true}, {"id", id}, {"balls", balls.size()}}.dump(1) << "\n";
   }
   else
   {
      std::printf("curve tube %d: %zu balls, added to %s\n", id, balls.size(), request.out.c_str());
   }
   return EXIT_SUCCESS;
}
