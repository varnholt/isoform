#include "cli/shadowboxcommand.h"

#include "cli/commandhelpers.h"

#include <cstdio>
#include <iostream>
#include <nlohmann/json.hpp>
#include <vector>

#include "cli/arguments.h"
#include "cli/pointtext.h"
#include "core/scenecheck.h"
#include "core/scenejson.h"
#include "core/shadowbox.h"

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
      const auto parsed = parseOutline(*text);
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
      const auto parsed = parseOutline(request.position);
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
   if (!saveToolScene(request.out, scene, library, error))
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
