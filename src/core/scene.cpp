#include "core/scene.h"

#include <algorithm>
#include <charconv>
#include <glm/common.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/euler_angles.hpp>
#include <map>

namespace
{
constexpr auto root_id = 0;
constexpr auto root_name = "Root";
constexpr auto group_base_name = "Group";
constexpr auto light_base_name_directional = "Sun";
constexpr auto light_base_name_point = "Omni";
constexpr auto light_base_name_spot = "Spot";

const glm::vec3 x_axis{1.0f, 0.0f, 0.0f};
const glm::vec3 y_axis{0.0f, 1.0f, 0.0f};
const glm::vec3 z_axis{0.0f, 0.0f, 1.0f};

template <typename Object>
Object* findIn(Object& object, int id)
{
   if (object.id == id)
   {
      return &object;
   }
   for (auto& child : object.children)
   {
      if (auto* found = findIn(child, id))
      {
         return found;
      }
   }
   return nullptr;
}

SceneObject* parentIn(SceneObject& group, int id)
{
   for (auto& child : group.children)
   {
      if (child.id == id)
      {
         return &group;
      }
      if (auto* found = parentIn(child, id))
      {
         return found;
      }
   }
   return nullptr;
}

/// collects the objects from the root down to the one with the id; false when it is not below this object
bool collectPath(const SceneObject& object, int id, std::vector<const SceneObject*>& path)
{
   path.push_back(&object);
   if (object.id == id)
   {
      return true;
   }
   for (const auto& child : object.children)
   {
      if (collectPath(child, id, path))
      {
         return true;
      }
   }
   path.pop_back();
   return false;
}

int indexIn(const SceneObject& group, int id)
{
   for (auto i = 0u; i < group.children.size(); ++i)
   {
      if (group.children[i].id == id)
      {
         return static_cast<int>(i);
      }
   }
   return -1;
}

/// returns the number after "<base> " in a name like "Box 12", or 0 when the name has another form
int numberAfter(const std::string& name, const std::string& base)
{
   const auto prefix = base + " ";
   if (!name.starts_with(prefix) || (name.size() == prefix.size()))
   {
      return 0;
   }
   auto number = 0;
   const auto* first = name.data() + prefix.size();
   const auto* last = name.data() + name.size();
   const auto result = std::from_chars(first, last, number);
   return ((result.ec == std::errc()) && (result.ptr == last)) ? number : 0;
}

int highestNumber(const SceneObject& object, const std::string& base)
{
   auto highest = numberAfter(object.name, base);
   for (const auto& child : object.children)
   {
      highest = std::max(highest, highestNumber(child, base));
   }
   return highest;
}

/// strips a trailing " <number>" so a copy of "Box 3" is named after "Box"
std::string baseName(const std::string& name)
{
   const auto space = name.find_last_of(' ');
   if ((space == std::string::npos) || (space == 0) || (numberAfter(name, name.substr(0, space)) == 0))
   {
      return name;
   }
   return name.substr(0, space);
}

/// \brief gives an object and everything below it new ids and remembers which became which.
void numberAnew(SceneObject& object, int& next_id, std::map<int, int>& fresh_id_of)
{
   const int old_id = object.id;
   object.id = next_id++;
   fresh_id_of[old_id] = object.id;
   for (SceneObject& child : object.children)
   {
      numberAnew(child, next_id, fresh_id_of);
   }
}

/// \brief lets a copied gear train run by itself: whatever was driven from inside it is driven by the copy.
void followCopiedDrivers(SceneObject& object, const std::map<int, int>& fresh_id_of)
{
   if (const auto found = fresh_id_of.find(object.drive.driver_id); found != fresh_id_of.end())
   {
      object.drive.driver_id = found->second;
   }
   for (SceneObject& child : object.children)
   {
      followCopiedDrivers(child, fresh_id_of);
   }
}
}  // namespace

void MaterialLayer::setLook(const NodeType& material, const NodeLibrary& library)
{
   const NodeType* previous = library.find(look.type_id);
   const bool brought_along = (previous != nullptr) && !previous->bump.pattern.empty() && (bump.pattern.type_id == previous->bump.pattern);
   look = NodeInstance::fromType(material);
   const NodeType* pattern = material.bump.pattern.empty() ? nullptr : library.find(material.bump.pattern);
   if ((pattern != nullptr) && (pattern->kind == NodeKind::Pattern))
   {
      bump.pattern = NodeInstance::fromType(*pattern);
      bump.strength = material.bump.strength;
      bump.shade = material.bump.shade;
   }
   else if (brought_along)
   {
      bump = {};
   }
}

NodeInstance NodeInstance::fromType(const NodeType& type)
{
   NodeInstance instance;
   instance.type_id = type.id;
   for (const auto& parameter : type.parameters)
   {
      instance.values.push_back(parameter.default_value);
      if (parameter.type == ParameterType::Points)
      {
         instance.points = parameter.default_points;
      }
      if (parameter.type == ParameterType::Balls)
      {
         instance.balls = parameter.default_balls;
      }
      if (parameter.type == ParameterType::Text)
      {
         instance.text = parameter.default_text;
      }
   }
   return instance;
}

glm::mat4 Transform::toParent() const
{
   auto matrix = glm::translate(glm::mat4(1.0f), position);
   matrix = glm::rotate(matrix, glm::radians(rotation_degrees.z), z_axis);
   matrix = glm::rotate(matrix, glm::radians(rotation_degrees.y), y_axis);
   matrix = glm::rotate(matrix, glm::radians(rotation_degrees.x), x_axis);
   if (const float turn = turn_degrees + tick_degrees; turn != 0.0f)
   {
      matrix = glm::rotate(matrix, glm::radians(turn), z_axis);
   }
   return glm::scale(matrix, scale);
}

Transform Transform::fromMatrix(const glm::mat4& matrix, float turn_degrees)
{
   Transform transform;
   transform.position = glm::vec3(matrix[3]);
   glm::mat3 rotation(matrix);
   for (int axis = 0; axis < 3; ++axis)
   {
      transform.scale[axis] = glm::length(rotation[axis]);
      if (transform.scale[axis] > 0.0f)
      {
         rotation[axis] /= transform.scale[axis];
      }
   }
   if (turn_degrees != 0.0f)
   {
      transform.turn_degrees = turn_degrees;
      rotation = rotation * glm::mat3(glm::rotate(glm::mat4(1.0f), glm::radians(-turn_degrees), z_axis));
   }
   // toParent applies X, then Y, then Z, so the rotation is Rz * Ry * Rx.
   float z = 0.0f;
   float y = 0.0f;
   float x = 0.0f;
   glm::extractEulerAngleZYX(glm::mat4(rotation), z, y, x);
   transform.rotation_degrees = glm::degrees(glm::vec3(x, y, z));
   return transform;
}

Scene::Scene()
{
   _root.id = root_id;
   _root.name = root_name;
   _root.kind = SceneObject::Kind::Group;
}

SceneObject& Scene::root()
{
   return _root;
}

const SceneObject& Scene::root() const
{
   return _root;
}

SceneObject* Scene::find(int id)
{
   return findIn(_root, id);
}

const SceneObject* Scene::find(int id) const
{
   return findIn(_root, id);
}

SceneObject* Scene::parentOf(int id)
{
   return parentIn(_root, id);
}

std::vector<const SceneObject*> Scene::pathTo(int id) const
{
   std::vector<const SceneObject*> path;
   collectPath(_root, id, path);
   return path;
}

glm::mat4 Scene::worldMatrix(int id) const
{
   glm::mat4 matrix(1.0f);
   for (const auto* object : pathTo(id))
   {
      matrix = matrix * object->transform.toParent();
   }
   return matrix;
}

SceneObject Scene::makeShape(const NodeType& primitive, const NodeType& operation)
{
   SceneObject object;
   object.id = _next_id++;
   object.kind = SceneObject::Kind::Shape;
   object.name = primitive.name + " " + std::to_string(highestNumber(_root, primitive.name) + 1);
   object.shape = NodeInstance::fromType(primitive);
   object.operation = NodeInstance::fromType(operation);
   return object;
}

SceneObject Scene::makeGroup(const std::string& name, const NodeType& operation)
{
   SceneObject object;
   object.id = _next_id++;
   object.kind = SceneObject::Kind::Group;
   object.name = name;
   object.operation = NodeInstance::fromType(operation);
   return object;
}

SceneObject Scene::makeLight(LightType type)
{
   SceneObject object;
   object.id = _next_id++;
   object.kind = SceneObject::Kind::Light;
   const std::string base = (type == LightType::Directional) ? light_base_name_directional
                            : (type == LightType::Point)     ? light_base_name_point
                                                             : light_base_name_spot;
   object.name = base + " " + std::to_string(highestNumber(_root, base) + 1);
   object.light = defaultLight(type);
   return object;
}

int Scene::insert(SceneObject object, int parent_id, int index)
{
   auto* parent = find(parent_id);
   if ((parent == nullptr) || (parent->kind != SceneObject::Kind::Group))
   {
      return 0;
   }

   // an object without an id, or one whose id is taken, would break id lookups
   if ((object.id == root_id) || (find(object.id) != nullptr))
   {
      assignFreshIds(object);
   }

   const auto id = object.id;
   const auto clamped = std::clamp(index, 0, static_cast<int>(parent->children.size()));
   parent->children.insert(parent->children.begin() + clamped, std::move(object));
   return id;
}

bool Scene::remove(int id)
{
   auto* parent = parentOf(id);
   if (parent == nullptr)
   {
      return false;
   }
   parent->children.erase(parent->children.begin() + indexIn(*parent, id));
   return true;
}

bool Scene::move(int id, int new_parent_id, int index)
{
   auto* old_parent = parentOf(id);
   const auto* moving = find(id);
   if ((old_parent == nullptr) || (moving == nullptr))
   {
      return false;
   }

   // the new parent must not be the object itself or anything below it
   if (findIn(*moving, new_parent_id) != nullptr)
   {
      return false;
   }
   const auto* new_parent = find(new_parent_id);
   if ((new_parent == nullptr) || (new_parent->kind != SceneObject::Kind::Group))
   {
      return false;
   }

   // the index is a position in the new parent as it is now; taking the object out first shifts later siblings up
   const auto old_index = indexIn(*old_parent, id);
   auto target_index = index;
   if ((old_parent->id == new_parent_id) && (old_index < index))
   {
      --target_index;
   }

   auto object = std::move(old_parent->children[old_index]);
   old_parent->children.erase(old_parent->children.begin() + old_index);

   auto* target = find(new_parent_id);
   const auto clamped = std::clamp(target_index, 0, static_cast<int>(target->children.size()));
   target->children.insert(target->children.begin() + clamped, std::move(object));
   return true;
}

int Scene::groupObjects(const std::vector<int>& ids, const NodeType& operation)
{
   if (ids.empty())
   {
      return 0;
   }
   auto* parent = parentOf(ids.front());
   if (parent == nullptr)
   {
      return 0;
   }

   std::vector<int> indices;
   for (const auto id : ids)
   {
      const auto index = indexIn(*parent, id);
      if (index < 0)
      {
         return 0;
      }
      indices.push_back(index);
   }
   std::sort(indices.begin(), indices.end());
   indices.erase(std::unique(indices.begin(), indices.end()), indices.end());

   auto group = makeGroup(std::string(group_base_name) + " " + std::to_string(highestNumber(_root, group_base_name) + 1), operation);
   for (const auto index : indices)
   {
      group.children.push_back(std::move(parent->children[index]));
   }

   // erase back to front so the remaining indices stay valid
   for (auto it = indices.rbegin(); it != indices.rend(); ++it)
   {
      parent->children.erase(parent->children.begin() + *it);
   }

   const auto group_id = group.id;
   parent->children.insert(parent->children.begin() + indices.front(), std::move(group));
   return group_id;
}

SceneObject Scene::duplicate(int id)
{
   const auto* original = find(id);
   if (original == nullptr)
   {
      return {};
   }
   auto copy = *original;
   assignFreshIds(copy);
   const auto base = baseName(copy.name);
   copy.name = base + " " + std::to_string(highestNumber(_root, base) + 1);
   return copy;
}

int Scene::nextId() const
{
   return _next_id;
}

void Scene::setNextId(int next_id)
{
   _next_id = next_id;
}

void Scene::assignFreshIds(SceneObject& object)
{
   std::map<int, int> fresh_id_of;
   numberAnew(object, _next_id, fresh_id_of);
   followCopiedDrivers(object, fresh_id_of);
}

namespace
{
constexpr std::pair<MaterialSpace, const char*> material_space_names[] = {
   {MaterialSpace::Object, "object"},
   {MaterialSpace::FollowModifiers, "follow_modifiers"},
   {MaterialSpace::World, "world"},
   {MaterialSpace::AlongSurface, "along_surface"},
};

constexpr std::pair<LightType, const char*> light_type_names[] = {
   {LightType::Directional, "directional"},
   {LightType::Point, "point"},
   {LightType::Spot, "spot"},
};
}  // namespace

Light defaultLight(LightType type)
{
   Light light;
   light.type = type;
   // 3ds Max's default multiplier is 1, but its renderer counts differently; these match how bright the
   // studio key was, so a new light lights the scene about as much as the old fixed one.
   light.intensity = (type == LightType::Point) ? 2.0f : 2.5f;
   return light;
}

void clampLight(Light& light)
{
   light.hotspot_degrees = std::clamp(light.hotspot_degrees, 0.0f, Light::max_hotspot_degrees);
   light.falloff_degrees = std::clamp(light.falloff_degrees, light.hotspot_degrees + 0.1f, Light::max_falloff_degrees);
   light.range = std::max(light.range, 0.001f);
   light.softness = std::max(light.softness, 1.0f);
   light.intensity = std::max(light.intensity, 0.0f);
   light.color = glm::max(light.color, glm::vec3(0.0f));
}

bool hasVisibleGeometry(const SceneObject& object)
{
   if (!object.visible || (object.kind == SceneObject::Kind::Light))
   {
      return false;
   }
   if (object.kind != SceneObject::Kind::Group)
   {
      return true;
   }
   return std::any_of(object.children.begin(), object.children.end(), [](const SceneObject& child) { return hasVisibleGeometry(child); });
}

const char* lightTypeName(LightType type)
{
   for (const auto& [value, name] : light_type_names)
   {
      if (value == type)
      {
         return name;
      }
   }
   return "directional";
}

std::optional<LightType> lightTypeFromName(const std::string& name)
{
   for (const auto& [value, text] : light_type_names)
   {
      if (name == text)
      {
         return value;
      }
   }
   return std::nullopt;
}

const char* materialSpaceName(MaterialSpace space)
{
   for (const auto& [value, name] : material_space_names)
   {
      if (value == space)
      {
         return name;
      }
   }
   return "object";
}

std::optional<MaterialSpace> materialSpaceFromName(const std::string& name)
{
   for (const auto& [value, text] : material_space_names)
   {
      if (name == text)
      {
         return value;
      }
   }
   return std::nullopt;
}

MaterialLayer basicMaterial(const NodeLibrary& library, const glm::vec3& color, float roughness, float metallic)
{
   MaterialLayer layer;
   const NodeType* basic = library.find("basic");
   if (basic == nullptr)
   {
      // keep the values in the file's order so a library that has the node later reads them back
      layer.look.type_id = "basic";
      layer.look.values = {color, glm::vec3(roughness, 0.0f, 0.0f), glm::vec3(metallic, 0.0f, 0.0f)};
      return layer;
   }
   layer.look = NodeInstance::fromType(*basic);
   const auto set = [&](const char* name, const glm::vec3& value)
   {
      if (const int index = basic->parameterIndex(name); index >= 0)
      {
         layer.look.values[static_cast<std::size_t>(index)] = value;
      }
   };
   set("color", color);
   set("roughness", glm::vec3(roughness, 0.0f, 0.0f));
   set("metallic", glm::vec3(metallic, 0.0f, 0.0f));
   return layer;
}
