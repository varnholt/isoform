#include "core/scenejson.h"
#include "core/outlinecurve.h"

#include <algorithm>
#include <fstream>
#include <system_error>

namespace
{
constexpr auto format_name = "isoform-scene";
constexpr auto format_version = 1;
constexpr auto json_indent = 2;
constexpr auto vec3_components = 3;

constexpr auto kind_shape = "shape";
constexpr auto kind_group = "group";

using json = nlohmann::json;

std::string storedAssetPath(
   const std::filesystem::path& asset,
   const std::filesystem::path& source_directory,
   const std::filesystem::path& output_directory
)
{
   if (asset.empty())
   {
      return {};
   }
   if (asset.is_relative() && source_directory.empty())
   {
      return asset.generic_string();
   }
   const auto absolute_asset = asset.is_absolute() ? asset : source_directory / asset;
   if (output_directory.empty())
   {
      return absolute_asset.generic_string();
   }
   std::error_code error;
   const auto relative = std::filesystem::relative(absolute_asset, output_directory, error);
   return error ? absolute_asset.generic_string() : relative.generic_string();
}

json vectorToJson(const glm::vec3& value)
{
   return json::array({value.x, value.y, value.z});
}

glm::vec3 vectorFromJson(const json& value, const glm::vec3& fallback)
{
   if (!value.is_array())
   {
      return fallback;
   }
   auto result = fallback;
   for (auto i = 0; (i < vec3_components) && (i < static_cast<int>(value.size())); ++i)
   {
      if (value[i].is_number())
      {
         result[i] = value[i].get<float>();
      }
   }
   return result;
}

json pointsToJson(const std::vector<glm::vec3>& points)
{
   auto list = json::array();
   for (const auto& point : points)
   {
      list.push_back(vectorToJson(point));
   }
   return list;
}

/// a list of [x, y] or [x, y, rounding] entries; anything else gives an empty list
std::vector<glm::vec3> pointsFromJson(const json& value)
{
   std::vector<glm::vec3> points;
   if (!value.is_array())
   {
      return points;
   }
   for (const auto& entry : value)
   {
      points.push_back(vectorFromJson(entry, glm::vec3(0.0f)));
   }
   return points;
}

json parameterToJson(const ParameterSpec& spec, const glm::vec3& value)
{
   switch (spec.type)
   {
      case ParameterType::Float:
         return value.x;
      case ParameterType::Vec2:
         return json::array({value.x, value.y});
      case ParameterType::Vec3:
         return vectorToJson(value);
      case ParameterType::Bool:
         return value.x != 0.0f;
      case ParameterType::Points:
         break;  // written from NodeInstance::points by the caller
   }
   return value.x;
}

/// accepts a number, a bool or an array, so hand-edited files and changed parameter types still load
glm::vec3 parameterFromJson(const json& value, const glm::vec3& fallback)
{
   if (value.is_boolean())
   {
      return glm::vec3(value.get<bool>() ? 1.0f : 0.0f, 0.0f, 0.0f);
   }
   if (value.is_number())
   {
      return glm::vec3(value.get<float>(), 0.0f, 0.0f);
   }
   return vectorFromJson(value, fallback);
}

json nodeToJson(const NodeInstance& node, const NodeLibrary& library)
{
   json result;
   result["type"] = node.type_id;
   result["enabled"] = node.enabled;

   const auto* type = library.find(node.type_id);
   if (type == nullptr)
   {
      // without the type there are no names; keep the raw values so a later load with the type restores them
      auto values = json::array();
      for (const auto& value : node.values)
      {
         values.push_back(vectorToJson(value));
      }
      result["values_by_index"] = values;
      return result;
   }

   auto values = json::object();
   for (auto i = 0u; (i < type->parameters.size()) && (i < node.values.size()); ++i)
   {
      const auto& spec = type->parameters[i];
      values[spec.name] = (spec.type == ParameterType::Points) ? pointsToJson(node.points) : parameterToJson(spec, node.values[i]);
   }
   for (std::size_t i = 0; i < node.points.size(); ++i)
   {
      if (node.points[i].z == outlinecurve::handle)
      {
         result["bezier_handles"].push_back(i);
      }
   }
   result["values"] = values;
   return result;
}

NodeInstance nodeFromJson(const json& data, const NodeLibrary& library)
{
   NodeInstance node;
   node.type_id = data.value("type", std::string());
   node.enabled = data.value("enabled", true);

   std::vector<glm::vec3> by_index;
   if (const auto found = data.find("values_by_index"); (found != data.end()) && found->is_array())
   {
      for (const auto& value : *found)
      {
         by_index.push_back(parameterFromJson(value, glm::vec3(0.0f)));
      }
   }
   const auto named = data.find("values");
   const auto has_named = (named != data.end()) && named->is_object();

   const auto* type = library.find(node.type_id);
   if (type == nullptr)
   {
      node.values = by_index;
      if (has_named)
      {
         // the order of named values is unknown without the type; keep them rather than drop them
         for (const auto& [name, value] : named->items())
         {
            node.values.push_back(parameterFromJson(value, glm::vec3(0.0f)));
         }
      }
      return node;
   }

   for (auto i = 0u; i < type->parameters.size(); ++i)
   {
      const auto& spec = type->parameters[i];
      if (spec.type == ParameterType::Points)
      {
         const auto found = has_named ? named->find(spec.name) : named;
         node.points = clampPoints(spec, (has_named && (found != named->end())) ? pointsFromJson(*found) : spec.default_points);
         if (data.contains("bezier_handles") && data["bezier_handles"].is_array())
         {
            for (const auto& entry : data["bezier_handles"])
            {
               if (entry.is_number_integer() && entry.get<std::size_t>() < node.points.size())
               {
                  node.points[entry.get<std::size_t>()].z = outlinecurve::handle;
               }
            }
         }
         node.values.emplace_back(0.0f);
         continue;
      }
      auto value = (i < by_index.size()) ? by_index[i] : spec.default_value;
      if (has_named)
      {
         if (const auto found = named->find(spec.name); found != named->end())
         {
            value = parameterFromJson(*found, spec.default_value);
         }
      }
      node.values.push_back(clampToSpec(spec, value));
   }
   return node;
}

json objectToJson(
   const SceneObject& object,
   const NodeLibrary& library,
   const std::filesystem::path& asset_directory,
   const std::filesystem::path& output_directory
)
{
   json result;
   result["id"] = object.id;
   result["name"] = object.name;
   result["kind"] = (object.kind == SceneObject::Kind::Group) ? kind_group : kind_shape;
   result["visible"] = object.visible;
   result["operation"] = nodeToJson(object.operation, library);

   auto modifiers = json::array();
   for (const auto& modifier : object.modifiers)
   {
      modifiers.push_back(nodeToJson(modifier, library));
   }
   result["modifiers"] = modifiers;

   result["transform"] = {
      {"position", vectorToJson(object.transform.position)},
      {"rotation_degrees", vectorToJson(object.transform.rotation_degrees)},
      {"scale", vectorToJson(object.transform.scale)},
   };

   if (object.kind == SceneObject::Kind::Shape)
   {
      result["shape"] = nodeToJson(object.shape, library);
      auto layers = json::array();
      for (const auto& layer : object.material)
      {
         json entry = {
            {"look", nodeToJson(layer.look, library)},
            {"amount", layer.amount},
            {"invert_mask", layer.invert_mask},
            {"space", materialSpaceName(layer.space)}
         };
         if (!layer.image_path.empty())
         {
            entry["image"] = storedAssetPath(layer.image_path, asset_directory, output_directory);
         }
         if (!layer.mask.type_id.empty())
         {
            entry["mask"] = nodeToJson(layer.mask, library);
         }
         layers.push_back(entry);
      }
      result["material"] = layers;
   }
   else
   {
      auto children = json::array();
      for (const auto& child : object.children)
      {
         children.push_back(objectToJson(child, library, asset_directory, output_directory));
      }
      result["children"] = children;
   }
   return result;
}

bool objectFromJson(const json& data, const NodeLibrary& library, SceneObject& object, std::string& error)
{
   if (!data.is_object())
   {
      error = "a scene object is not a JSON object";
      return false;
   }
   object.id = data.value("id", 0);
   object.name = data.value("name", std::string());
   object.kind = (data.value("kind", std::string(kind_shape)) == kind_group) ? SceneObject::Kind::Group : SceneObject::Kind::Shape;
   object.visible = data.value("visible", true);
   if (const auto found = data.find("operation"); found != data.end())
   {
      object.operation = nodeFromJson(*found, library);
   }
   if (const auto found = data.find("modifiers"); (found != data.end()) && found->is_array())
   {
      for (const auto& modifier : *found)
      {
         object.modifiers.push_back(nodeFromJson(modifier, library));
      }
   }

   const Transform identity;
   if (const auto found = data.find("transform"); (found != data.end()) && found->is_object())
   {
      object.transform.position = vectorFromJson(found->value("position", json()), identity.position);
      object.transform.rotation_degrees = vectorFromJson(found->value("rotation_degrees", json()), identity.rotation_degrees);
      object.transform.scale = vectorFromJson(found->value("scale", json()), identity.scale);
   }

   if (object.kind == SceneObject::Kind::Shape)
   {
      if (const auto found = data.find("shape"); found != data.end())
      {
         object.shape = nodeFromJson(*found, library);
      }
      if (const auto found = data.find("material"); (found != data.end()) && found->is_array())
      {
         for (const auto& entry : *found)
         {
            MaterialLayer layer;
            layer.look = nodeFromJson(entry.value("look", json()), library);
            if (const auto mask = entry.find("mask"); mask != entry.end())
            {
               layer.mask = nodeFromJson(*mask, library);
            }
            layer.amount = entry.value("amount", 1.0f);
            layer.invert_mask = entry.value("invert_mask", false);
            layer.image_path = entry.value("image", std::string());
            // layers from before the setting followed the modifiers; keep their look
            layer.space = materialSpaceFromName(entry.value("space", std::string())).value_or(MaterialSpace::FollowModifiers);
            object.material.push_back(std::move(layer));
         }
      }
      else if ((found != data.end()) && found->is_object())
      {
         // scenes from before material layers kept one colour, roughness and metallic per shape
         object.material = {basicMaterial(
            library,
            vectorFromJson(found->value("color", json()), glm::vec3(0.75f, 0.75f, 0.78f)),
            found->value("roughness", 0.45f),
            found->value("metallic", 0.0f)
         )};
      }
      return true;
   }

   if (const auto found = data.find("children"); (found != data.end()) && found->is_array())
   {
      for (const auto& child_data : *found)
      {
         SceneObject child;
         if (!objectFromJson(child_data, library, child, error))
         {
            return false;
         }
         object.children.push_back(std::move(child));
      }
   }
   return true;
}

void collectIds(const SceneObject& object, std::vector<int>& ids)
{
   ids.push_back(object.id);
   for (const auto& child : object.children)
   {
      collectIds(child, ids);
   }
}
}  // namespace

nlohmann::json sceneToJson(
   const Scene& scene,
   const NodeLibrary& library,
   const std::filesystem::path& output_directory
)
{
   auto objects = json::array();
   for (const auto& child : scene.root().children)
   {
      objects.push_back(objectToJson(child, library, scene.asset_directory, output_directory));
   }

   json result;
   result["format"] = format_name;
   result["version"] = format_version;
   result["next_id"] = scene.nextId();
   result["objects"] = objects;
   return result;
}

bool sceneFromJson(const nlohmann::json& json_data, const NodeLibrary& library, Scene& scene, std::string& error)
{
   try
   {
      if (!json_data.is_object() || (json_data.value("format", std::string()) != format_name))
      {
         error = "this is not an isoform scene";
         return false;
      }
      const auto version = json_data.value("version", 0);
      if (version > format_version)
      {
         error = "the scene was saved by a newer version (format " + std::to_string(version) + ")";
         return false;
      }

      Scene loaded;
      if (const auto found = json_data.find("objects"); (found != json_data.end()) && found->is_array())
      {
         for (const auto& object_data : *found)
         {
            SceneObject object;
            if (!objectFromJson(object_data, library, object, error))
            {
               return false;
            }
            loaded.root().children.push_back(std::move(object));
         }
      }

      // ids must stay unique and stay below the counter, or new objects would collide with loaded ones
      std::vector<int> ids;
      for (const auto& child : loaded.root().children)
      {
         collectIds(child, ids);
      }
      std::sort(ids.begin(), ids.end());
      if ((!ids.empty() && (ids.front() <= 0)) || (std::adjacent_find(ids.begin(), ids.end()) != ids.end()))
      {
         error = "the scene has missing or duplicate object ids";
         return false;
      }
      const auto highest_id = ids.empty() ? 0 : ids.back();
      loaded.setNextId(std::max(json_data.value("next_id", 1), highest_id + 1));

      scene = std::move(loaded);
      return true;
   }
   catch (const json::exception& exception)
   {
      error = std::string("the scene file is damaged: ") + exception.what();
      return false;
   }
}

bool saveScene(const std::filesystem::path& path, const Scene& scene, const NodeLibrary& library, std::string& error)
{
   std::ofstream stream(path, std::ios::binary);
   if (!stream)
   {
      error = "cannot write " + path.generic_string();
      return false;
   }
   std::error_code path_error;
   const auto output_directory = std::filesystem::absolute(path, path_error).parent_path();
   stream << sceneToJson(scene, library, path_error ? path.parent_path() : output_directory).dump(json_indent) << '\n';
   if (!stream)
   {
      error = "writing " + path.generic_string() + " failed";
      return false;
   }
   return true;
}

bool loadScene(const std::filesystem::path& path, const NodeLibrary& library, Scene& scene, std::string& error)
{
   std::ifstream stream(path, std::ios::binary);
   if (!stream)
   {
      error = "cannot open " + path.generic_string();
      return false;
   }
   const auto data = json::parse(stream, nullptr, false);
   if (data.is_discarded())
   {
      error = path.generic_string() + " is not valid JSON";
      return false;
   }
   if (!sceneFromJson(data, library, scene, error))
   {
      return false;
   }
   std::error_code path_error;
   scene.asset_directory = std::filesystem::absolute(path, path_error).parent_path();
   if (path_error)
   {
      scene.asset_directory = path.parent_path();
   }
   return true;
}
