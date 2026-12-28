#include "core/assemblies.h"

#include <nlohmann/json.hpp>

#include "core/embeddedfiles.h"
#include "core/scenejson.h"

const std::vector<Assembly>& assemblies::all()
{
   static const std::vector<Assembly> list = {
      {"steam_deck",
       "Steam Deck",
       "Showcase",
       "examples/steam_deck.isoform",
       "Steam Deck\n\nThe whole handheld in one step: shell, screen, sticks, trackpads, buttons and their materials, as in the "
       "Steam Deck example. It comes as a group, so it moves as one; open the group to change a part."},
   };
   return list;
}

std::vector<const Assembly*> assemblies::inCategory(const std::string& category)
{
   std::vector<const Assembly*> result;
   for (const Assembly& assembly : all())
   {
      if (assembly.category == category)
      {
         result.push_back(&assembly);
      }
   }
   return result;
}

std::optional<SceneObject> assemblies::load(const Assembly& assembly, const NodeLibrary& library, std::string& error)
{
   const std::string text = embeddedText(assembly.scene_path);
   if (text.empty())
   {
      error = assembly.scene_path + " is not part of the program";
      return std::nullopt;
   }
   const nlohmann::json json = nlohmann::json::parse(text, nullptr, false);
   Scene scene;
   if (json.is_discarded() || !sceneFromJson(json, library, scene, error))
   {
      error = assembly.scene_path + ": " + (error.empty() ? "not a scene" : error);
      return std::nullopt;
   }
   for (const SceneObject& object : scene.root().children)
   {
      if ((object.kind == SceneObject::Kind::Group) && (object.name == assembly.name))
      {
         SceneObject group = object;
         group.id = 0;  // 0 is the root's id, so inserting the group hands out fresh ids for it and all its parts
         return group;
      }
   }
   error = assembly.scene_path + " has no group named '" + assembly.name + "'";
   return std::nullopt;
}
