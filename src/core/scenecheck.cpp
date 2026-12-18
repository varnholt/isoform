#include "core/scenecheck.h"

#include <set>

namespace
{
using json = nlohmann::json;

class SceneChecker
{
public:
   explicit SceneChecker(const NodeLibrary& library) : _library(library)
   {
   }

   void checkObject(const json& object, const std::string& path)
   {
      if (!object.is_object())
      {
         _messages.push_back(path + ": not a JSON object");
         return;
      }
      const auto name = object.value("name", std::string());
      const auto where = name.empty() ? path : (path + " \"" + name + "\"");

      const auto id = object.value("id", 0);
      if (id <= 0)
      {
         _messages.push_back(where + ": needs a positive \"id\"");
      }
      else if (!_ids.insert(id).second)
      {
         _messages.push_back(where + ": id " + std::to_string(id) + " is used twice");
      }

      if (const auto found = object.find("operation"); found != object.end())
      {
         checkNode(*found, NodeKind::Operation, where + " operation");
      }
      else
      {
         _messages.push_back(where + ": needs an \"operation\" (e.g. {\"type\": \"union\"})");
      }
      if (const auto found = object.find("modifiers"); (found != object.end()) && found->is_array())
      {
         for (const auto& modifier : *found)
         {
            checkNode(modifier, NodeKind::Modifier, where + " modifier");
         }
      }

      if (object.value("kind", std::string("shape")) == "group")
      {
         if (const auto found = object.find("children"); (found != object.end()) && found->is_array())
         {
            for (auto i = 0u; i < found->size(); ++i)
            {
               checkObject((*found)[i], where + " child " + std::to_string(i));
            }
         }
         return;
      }

      if (const auto found = object.find("shape"); found != object.end())
      {
         // a shape is a primitive, or a profile that a lift modifier turns into a solid
         const auto* type = _library.find(found->value("type", std::string()));
         checkNode(
            *found, ((type != nullptr) && (type->kind == NodeKind::Profile)) ? NodeKind::Profile : NodeKind::Primitive, where + " shape"
         );
      }
      else
      {
         _messages.push_back(where + ": needs a \"shape\"");
      }
      if (const auto found = object.find("material"); (found != object.end()) && found->is_array())
      {
         for (const auto& layer : *found)
         {
            checkNode(layer.value("look", json()), NodeKind::Material, where + " material");
            if (const auto mask = layer.find("mask"); (mask != layer.end()) && !mask->value("type", std::string()).empty())
            {
               checkNode(*mask, NodeKind::Mask, where + " mask");
            }
         }
      }
   }

   std::vector<std::string> takeMessages()
   {
      return std::move(_messages);
   }

private:
   void checkNode(const json& node, NodeKind kind, const std::string& where)
   {
      if (!node.is_object())
      {
         _messages.push_back(where + ": not a JSON object");
         return;
      }
      const auto type_id = node.value("type", std::string());
      const auto* type = _library.find(type_id);
      if (type == nullptr)
      {
         _messages.push_back(where + ": unknown node type \"" + type_id + "\"");
         return;
      }
      if (type->kind != kind)
      {
         _messages.push_back(where + ": \"" + type_id + "\" is not the right kind of node here");
      }
      if (const auto values = node.find("values"); (values != node.end()) && values->is_object())
      {
         for (const auto& [name, value] : values->items())
         {
            if (type->parameterIndex(name) < 0)
            {
               _messages.push_back(where + ": \"" + type_id + "\" has no parameter \"" + name + "\"");
            }
         }
      }
   }

   const NodeLibrary& _library;
   std::set<int> _ids;
   std::vector<std::string> _messages;
};
}  // namespace

std::vector<std::string> checkSceneJson(const nlohmann::json& scene, const NodeLibrary& library)
{
   if (!scene.is_object())
   {
      return {"the scene is not a JSON object"};
   }
   SceneChecker checker(library);
   if (const auto found = scene.find("objects"); (found != scene.end()) && found->is_array())
   {
      for (auto i = 0u; i < found->size(); ++i)
      {
         checker.checkObject((*found)[i], "object " + std::to_string(i));
      }
   }
   return checker.takeMessages();
}
