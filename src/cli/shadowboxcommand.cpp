#include "cli/shadowboxcommand.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <nlohmann/json.hpp>
#include <optional>
#include <sstream>
#include <vector>

#include "core/scenecheck.h"
#include "core/scenejson.h"
#include "core/shadowbox.h"

namespace
{
constexpr int exit_problems = 1;
constexpr int exit_usage = 2;

/// parses "a,b[,rounding];a,b[,rounding];..."; a point without a rounding is a sharp corner
std::optional<std::vector<glm::vec3>> parsePoints(const std::string& text)
{
   std::vector<glm::vec3> points;
   std::istringstream list(text);
   std::string item;
   while (std::getline(list, item, ';'))
   {
      if (item.find_first_not_of(" \t") == std::string::npos)
      {
         continue;
      }
      std::istringstream fields(item);
      std::string field;
      std::vector<float> numbers;
      while (std::getline(fields, field, ','))
      {
         char* end = nullptr;
         numbers.push_back(std::strtof(field.c_str(), &end));
         if ((end == field.c_str()) || (field.find_first_not_of(" \t", static_cast<std::size_t>(end - field.c_str())) != std::string::npos))
         {
            return std::nullopt;
         }
      }
      if ((numbers.size() < 2) || (numbers.size() > 3))
      {
         return std::nullopt;
      }
      points.emplace_back(numbers[0], numbers[1], (numbers.size() == 3) ? numbers[2] : 0.0f);
   }
   return points;
}
}  // namespace

int runShadowBox(const ShadowBoxRequest& request, const NodeLibrary& library)
{
   if (request.out.empty())
   {
      std::fprintf(stderr, "shadowbox needs --out <scene>\n");
      return exit_usage;
   }
   shadowbox::Silhouettes silhouettes = shadowbox::defaultSilhouettes();
   const std::pair<const std::string*, std::vector<glm::vec3>*> inputs[] = {
      {&request.front, &silhouettes.front}, {&request.side, &silhouettes.side}, {&request.top, &silhouettes.top}
   };
   for (const auto& [text, points] : inputs)
   {
      if (text->empty())
      {
         continue;
      }
      const auto parsed = parsePoints(*text);
      if (!parsed)
      {
         std::fprintf(stderr, "bad point list: %s (expected a,b[,rounding];a,b[,rounding];...)\n", text->c_str());
         return exit_usage;
      }
      *points = *parsed;
   }
   glm::vec3 position{0.0f};
   if (!request.position.empty())
   {
      const auto parsed = parsePoints(request.position);
      if (!parsed || (parsed->size() != 1))
      {
         std::fprintf(stderr, "bad position: %s (expected x,y,z)\n", request.position.c_str());
         return exit_usage;
      }
      position = parsed->front();
   }

   Scene scene;
   std::string error;
   if (!request.scene.empty() && !loadScene(request.scene, library, scene, error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   auto group = shadowbox::make(scene, library, silhouettes, error);
   if (!group)
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   group->transform.position = position;
   const int id = scene.insert(std::move(*group), scene.root().id, static_cast<int>(scene.root().children.size()));
   if (!saveScene(request.out, scene, library, error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   const SceneObject& made = *scene.find(id);
   if (request.json_output)
   {
      nlohmann::json silhouette_ids;
      for (const auto& child : made.children)
      {
         silhouette_ids.push_back({{"id", child.id}, {"name", child.name}});
      }
      std::cout << nlohmann::json{{"ok", true}, {"id", id}, {"silhouettes", silhouette_ids}}.dump(1) << "\n";
   }
   else
   {
      std::printf("ShadowBox %d added to %s\n", id, request.out.c_str());
   }
   return EXIT_SUCCESS;
}
