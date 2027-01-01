#include "core/partobject.h"

#include <algorithm>
#include <array>
#include <glm/common.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <string_view>
#include <utility>

namespace
{
constexpr float wrap_round = 3.0f;          // the last choice of a pattern's wrap parameter
constexpr float covers_facing_side = 1.0f;  // a Pattern Displacement choice: the other sides keep their size

void setValue(NodeInstance& node, const NodeType& type, std::string_view name, float value)
{
   if (const int index = type.parameterIndex(std::string(name)); index >= 0)
   {
      node.values[static_cast<std::size_t>(index)] = glm::vec3(value, 0.0f, 0.0f);
   }
}

float defaultValue(const NodeType& type, std::string_view name, float otherwise)
{
   const int index = type.parameterIndex(std::string(name));
   return (index >= 0) ? type.parameters[static_cast<std::size_t>(index)].default_value.x : otherwise;
}
}  // namespace

void dressPart(SceneObject& object, const NodeLibrary& library, const std::map<std::string, float>& values)
{
   const auto* type = library.find(object.shape.type_id);
   for (const auto& [name, value] : values)
   {
      if (const int index = (type != nullptr) ? type->parameterIndex(name) : -1; index >= 0)
      {
         object.shape.values[static_cast<std::size_t>(index)] = glm::vec3(value, 0.0f, 0.0f);
      }
   }
   const bool dressed = (type != nullptr) && !type->dress.material.empty();
   const auto* look = library.find(dressed ? type->dress.material : "basic");
   if (look == nullptr)
   {
      return;
   }
   if (object.material.empty())
   {
      object.material.emplace_back();
   }
   auto& base = object.material.front();
   base.setLook(*look, library);
   const auto set = [&](const char* name, const glm::vec3& value)
   {
      if (const int index = look->parameterIndex(name); index >= 0)
      {
         base.look.values[static_cast<std::size_t>(index)] = value;
      }
   };
   if (dressed)
   {
      for (const auto& [name, value] : type->dress.values)
      {
         set(name.c_str(), value);
      }
      return;
   }
   set("color", {0.42f, 0.43f, 0.45f});
   set("roughness", glm::vec3(0.32f, 0.0f, 0.0f));
   set("metallic", glm::vec3(0.9f, 0.0f, 0.0f));
}

void dressClay(SceneObject& object, const NodeLibrary& library)
{
   const auto* look = library.find("basic");
   if (look == nullptr)
   {
      return;
   }
   if (object.material.empty())
   {
      object.material.emplace_back();
   }
   auto& base = object.material.front();
   base.setLook(*look, library);
   if (const int index = look->parameterIndex("color"); index >= 0)
   {
      base.look.values[static_cast<std::size_t>(index)] = {0.27f, 0.115f, 0.06f};
   }
   setValue(base.look, *look, "roughness", 0.55f);
   setValue(base.look, *look, "metallic", 0.0f);
}

bool applyRelief(SceneObject& object, const NodeType& pattern, const NodeLibrary& library)
{
   const auto* displacement = library.find("pattern_displacement");
   if ((displacement == nullptr) || (object.kind != SceneObject::Kind::Shape))
   {
      return false;
   }
   auto relief = NodeInstance::fromType(*displacement);
   setValue(relief, *displacement, "strength", pattern.relief.strength);
   setValue(relief, *displacement, "detail", pattern.relief.detail);
   setValue(relief, *displacement, "covers", covers_facing_side);
   auto& node = relief.pattern.emplace_back(NodeInstance::fromType(pattern));
   constexpr std::array<std::string_view, 3> round_shapes{"cylinder", "chamfer_cyl", "tube"};
   if (std::ranges::find(round_shapes, object.shape.type_id) != round_shapes.end())
   {
      setValue(node, pattern, "wrap", wrap_round);
      setValue(node, pattern, "radius", object.shape.values.front().x);  // the outer radius comes first in all three
   }
   else
   {
      setValue(node, pattern, "wrap", 0.0f);
   }
   if (!object.modifiers.empty() && (object.modifiers.back().type_id == displacement->id))
   {
      object.modifiers.pop_back();
   }
   object.modifiers.push_back(std::move(relief));
   return true;
}

std::string reliefProblem(const SceneObject& object)
{
   if (object.kind != SceneObject::Kind::Shape)
   {
      return "Only a single shape can carry a pattern. Select one inside the group.";
   }
   constexpr std::array<std::string_view, 5> thin_shapes{"rope", "chain", "spring", "compression_spring", "hairspring"};
   if (std::ranges::find(thin_shapes, object.shape.type_id) != thin_shapes.end())
   {
      return "It is too thin and winding: a pattern would only cut it up.";
   }
   return {};
}

SceneObject cutterSample(Scene& scene, const NodeType& cutter, const NodeLibrary& library, const std::map<std::string, float>& values)
{
   auto hole = scene.makeShape(cutter, *library.find("subtract"));
   dressPart(hole, library, values);
   const auto value = [&](std::string_view name)
   {
      const int index = cutter.parameterIndex(name);
      return (index >= 0) ? hole.shape.values[static_cast<std::size_t>(index)].x : 0.0f;
   };
   glm::vec2 reach{0.5f * std::max(value("width"), value("travel")), 0.5f * value("panel_length")};
   for (const auto& point : hole.shape.points)
   {
      reach = glm::max(reach, glm::abs(glm::vec2(point)));
   }
   constexpr float margin = 14.0f;          // room for the widest screw head beside what the values say
   constexpr float floor_thickness = 3.0f;  // what is left below the cut
   constexpr float thinnest = 6.0f;
   constexpr float longest_insert = 13.0f;  // a hole for an insert takes its depth from the insert
   const float depth = (cutter.parameterIndex("depth") >= 0) ? value("depth") : longest_insert;
   const float height = std::max(thinnest, depth + value("step_depth") + value("recess") + value("extra") + floor_thickness);
   auto plate = scene.makeShape(*library.find("chamfer_box"), *library.find("union"));
   plate.name = "Plate";
   dressPart(
      plate,
      library,
      {{"box_length", 2.0f * (reach.y + margin)}, {"width", 2.0f * (reach.x + margin)}, {"height", height}, {"fillet", 1.0f}}
   );
   hole.transform.position.z = height;
   auto group = scene.makeGroup(cutter.name + " sample", *library.find("union"));
   group.children.push_back(std::move(plate));
   group.children.push_back(std::move(hole));
   return group;
}

SceneObject reliefSample(Scene& scene, const NodeType& pattern, const NodeLibrary& library)
{
   const bool round = defaultValue(pattern, "wrap", 0.0f) == wrap_round;
   auto object = scene.makeShape(*library.find(round ? "chamfer_cyl" : "chamfer_box"), *library.find("union"));
   object.name = pattern.name;
   if (round)
   {
      dressPart(object, library, {{"radius", defaultValue(pattern, "radius", 10.0f)}, {"height", 24.0f}, {"fillet", 1.5f}});
   }
   else
   {
      dressPart(object, library, {{"box_length", 40.0f}, {"width", 40.0f}, {"height", 6.0f}, {"fillet", 1.0f}});
   }
   applyRelief(object, pattern, library);
   return object;
}
