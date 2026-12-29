#include "core/scenecheck.h"
#include "core/colortext.h"

#include <algorithm>
#include <set>

#include "core/scene.h"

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

      const auto kind = object.value("kind", std::string("shape"));
      if (kind == "light")
      {
         checkLight(object, where);
         return;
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
            if (const auto pattern = modifier.find("pattern"); (pattern != modifier.end()) && pattern->is_object())
            {
               checkNode(*pattern, NodeKind::Pattern, where + " modifier pattern");
            }
         }
      }
      if (kind == "group")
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

      if (kind == "volume")
      {
         // a sculpted object carries its sampled distances instead of a shape
         if (const auto found = object.find("volume"); (found == object.end()) || !found->is_object())
         {
            _messages.push_back(where + ": a sculpted object needs its \"volume\"");
         }
      }
      else if (const auto found = object.find("shape"); found != object.end())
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
            if (const auto bump = layer.find("bump"); (bump != layer.end()) && !bump->value("type", std::string()).empty())
            {
               checkNode(*bump, NodeKind::Pattern, where + " bump");
            }
            if (const auto space = layer.find("space");
                (space != layer.end()) && (!space->is_string() || !materialSpaceFromName(space->get<std::string>())))
            {
               _messages.push_back(where + " material: \"space\" must be \"object\", \"follow_modifiers\", \"world\" or \"along_surface\"");
            }
         }
      }
   }

   std::vector<std::string> takeMessages()
   {
      return std::move(_messages);
   }

private:
   void checkLight(const json& object, const std::string& where)
   {
      const auto found = object.find("light");
      if ((found == object.end()) || !found->is_object())
      {
         _messages.push_back(where + ": needs a \"light\" (e.g. {\"type\": \"directional\"})");
         return;
      }
      const auto type = found->value("type", std::string());
      if (!lightTypeFromName(type).has_value())
      {
         _messages.push_back(where + " light: \"type\" must be \"directional\", \"point\" or \"spot\"");
      }
      if (const auto color = found->find("color"); (color != found->end()) && !colortext::isColorJson(*color))
      {
         _messages.push_back(where + " light \"color\": " + colortext::color_forms);
      }
   }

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
            const auto index = type->parameterIndex(name);
            if (index < 0)
            {
               _messages.push_back(where + ": \"" + type_id + "\" has no parameter \"" + name + "\"");
            }
            else if (type->parameters[static_cast<std::size_t>(index)].type == ParameterType::Points)
            {
               checkPoints(value, where + " \"" + name + "\"");
            }
            else if (type->parameters[static_cast<std::size_t>(index)].type == ParameterType::Balls)
            {
               checkBalls(value, where + " \"" + name + "\"");
            }
            else if ((type->parameters[static_cast<std::size_t>(index)].unit == ParameterUnit::Color) && !colortext::isColorJson(value))
            {
               _messages.push_back(where + " \"" + name + "\": " + colortext::color_forms);
            }
         }
      }
   }

   void checkPoints(const json& points, const std::string& where)
   {
      const auto count = points.is_array() ? static_cast<int>(points.size()) : 0;
      if ((count < min_list_points) || (count > max_list_points))
      {
         _messages.push_back(
            where + ": needs a list of " + std::to_string(min_list_points) + " to " + std::to_string(max_list_points) +
            " points, each [x, y] or [x, y, rounding] (rounding -1: smooth)"
         );
         return;
      }
      for (const auto& point : points)
      {
         const auto valid = point.is_array() && (point.size() >= 2) && (point.size() <= 3) &&
                            std::all_of(point.begin(), point.end(), [](const json& number) { return number.is_number(); });
         if (!valid)
         {
            _messages.push_back(where + ": every point must be [x, y] or [x, y, rounding], found " + point.dump());
            return;
         }
      }
   }

   void checkBalls(const json& balls, const std::string& where)
   {
      const auto count = balls.is_array() ? static_cast<int>(balls.size()) : 0;
      if ((count < min_skeleton_balls) || (count > max_skeleton_balls))
      {
         _messages.push_back(
            where + ": needs a list of " + std::to_string(min_skeleton_balls) + " to " + std::to_string(max_skeleton_balls) +
            " balls, each [x, y, z, radius, parent]"
         );
         return;
      }
      for (auto i = 0; i < count; ++i)
      {
         const auto& ball = balls[static_cast<std::size_t>(i)];
         const auto valid = ball.is_array() && (ball.size() == 5) &&
                            std::all_of(ball.begin(), ball.end(), [](const json& number) { return number.is_number(); });
         if (!valid)
         {
            _messages.push_back(where + ": every ball must be [x, y, z, radius, parent], found " + ball.dump());
            return;
         }
         const auto parent = ball[4].get<double>();
         if ((i == 0) ? (parent != -1.0) : ((parent < 0.0) || (parent >= i)))
         {
            _messages.push_back(
               where + ": ball " + std::to_string(i) + " needs an earlier ball as its parent (the first ball is the root, parent -1)"
            );
            return;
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
