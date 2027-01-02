#include "cli/partscommand.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <iostream>
#include <nlohmann/json.hpp>
#include <optional>
#include <sstream>

#include "cli/arguments.h"
#include "cli/commandhelpers.h"
#include "cli/pointtext.h"
#include "core/linepart.h"
#include "core/numbertext.h"
#include "core/partobject.h"
#include "core/partsearch.h"
#include "core/scenecheck.h"
#include "core/scenejson.h"

namespace
{
std::optional<float> parseNumber(const std::string& text)
{
   float value = 0.0f;
   return parseFloat(text, value) ? std::optional(value) : std::nullopt;
}

std::optional<glm::vec3> parseVector(const std::string& text)
{
   std::istringstream fields(text);
   std::string field;
   glm::vec3 result{0.0f};
   int count = 0;
   while (std::getline(fields, field, ','))
   {
      const auto number = parseNumber(field);
      if (!number || (count == 3))
      {
         return std::nullopt;
      }
      result[count++] = *number;
   }
   return (count == 3) ? std::optional(result) : std::nullopt;
}

bool sameText(const std::string& a, const std::string& b)
{
   return std::ranges::equal(a, b, [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
}

/// \brief sets one "parameter=value"; returns what is wrong with it, or an empty text.
std::string applySetting(const NodeType& type, NodeInstance& shape, const std::string& setting)
{
   const auto equals = setting.find('=');
   const int index = (equals == std::string::npos) ? -1 : type.parameterIndex(setting.substr(0, equals));
   if (index < 0)
   {
      std::string known;
      for (const auto& parameter : type.parameters)
      {
         known += (known.empty() ? "" : ", ") + parameter.name;
      }
      return "bad setting: " + setting + " (expected parameter=value; " + type.id + " has " + known + ")";
   }
   const auto& spec = type.parameters[static_cast<std::size_t>(index)];
   const auto text = setting.substr(equals + 1);
   if (spec.type == ParameterType::Points)
   {
      const auto points = parseOutline(text);
      const int count = points ? static_cast<int>(points->size()) : 0;
      if ((count < min_list_points) || (count > max_list_points))
      {
         return "bad value for " + spec.name + ": " + text + " (expected " + std::to_string(min_list_points) + " to " +
                std::to_string(max_list_points) + " points as x,y[,rounding];x,y[,rounding];...)";
      }
      shape.points = clampPoints(spec, *points);
      return {};
   }
   auto value = parseNumber(text);
   for (std::size_t i = 0; i < spec.choices.size(); ++i)
   {
      if (sameText(spec.choices[i], text))
      {
         value = static_cast<float>(i);
      }
   }
   if (spec.type == ParameterType::Bool)
   {
      value = (sameText(text, "on") || sameText(text, "true")) ? 1.0f : ((sameText(text, "off") || sameText(text, "false")) ? 0.0f : value);
   }
   if (!value)
   {
      return "bad value for " + spec.name + ": " + text;
   }
   const glm::vec3 wanted(*value, 0.0f, 0.0f);
   if (clampToSpec(spec, wanted).x != wanted.x)
   {
      return spec.name + " = " + text + " is outside its range";
   }
   shape.values[static_cast<std::size_t>(index)] = wanted;
   return {};
}

int fail(const std::string& message, int code)
{
   std::fprintf(stderr, "%s\n", message.c_str());
   return code;
}

/// \brief sets a pattern's own parameters, or the strength and detail of the relief it makes.
std::string applyReliefSetting(const NodeType& pattern, SceneObject& object, const NodeLibrary& library, const std::string& setting)
{
   auto& relief = object.modifiers.back();
   const auto& displacement = *library.find(relief.type_id);
   const bool own = pattern.parameterIndex(setting.substr(0, setting.find('='))) >= 0;
   const bool other = displacement.parameterIndex(setting.substr(0, setting.find('='))) >= 0;
   return (own || !other) ? applySetting(pattern, relief.pattern.front(), setting) : applySetting(displacement, relief, setting);
}

int report(const AddPartRequest& request, const std::string& name, int id)
{
   if (request.json_output)
   {
      std::cout << nlohmann::json{{"ok", true}, {"id", id}, {"name", name}, {"scene", request.out}}.dump(1) << "\n";
   }
   else
   {
      std::printf("added %s as object %d to %s\n", name.c_str(), id, request.out.c_str());
   }
   return 0;
}
}  // namespace

int runPartList(const PartListRequest& request, const NodeLibrary& library)
{
   auto parts = nlohmann::json::array();
   for (const auto& match : partsearch::find(library, request.search, request.group))
   {
      auto parameters = nlohmann::json::array();
      for (const auto& spec : match.part->parameters)
      {
         nlohmann::json entry{{"name", spec.name}, {"label", spec.label}, {"default", spec.default_value.x}};
         if (spec.type == ParameterType::Bool)
         {
            entry["default"] = spec.default_value.x != 0.0f;
         }
         if (!spec.choices.empty())
         {
            entry["choices"] = spec.choices;
            entry["default"] = spec.choices[static_cast<std::size_t>(spec.default_value.x)];
         }
         if (!spec.zero_name.empty())
         {
            entry["zero"] = spec.zero_name;  // what 0 stands for
         }
         const auto preset = match.preset.find(spec.name);
         if (preset != match.preset.end())
         {
            entry["asked_for"] = spec.choices[static_cast<std::size_t>(preset->second)];
         }
         parameters.push_back(entry);
      }
      parts.push_back(
         {{"id", match.part->id},
          {"name", match.part->name},
          {"group", match.part->category},
          {"tags", match.part->tags},
          {"cuts", match.part->cutter},
          {"relief", match.part->kind == NodeKind::Pattern},
          {"parameters", parameters}}
      );
   }
   if (request.json_output)
   {
      std::cout << nlohmann::json{{"ok", true}, {"groups", partsearch::groups(library)}, {"parts", parts}}.dump(1) << "\n";
      return 0;
   }
   for (const auto& part : parts)
   {
      std::printf(
         "%-22s %s (%s)\n",
         part["id"].get<std::string>().c_str(),
         part["name"].get<std::string>().c_str(),
         part["group"].get<std::string>().c_str()
      );
   }
   if (parts.empty())
   {
      std::printf("no part fits this search\n");
   }
   return 0;
}

int runAddPart(const AddPartRequest& request, const NodeLibrary& library)
{
   if (request.out.empty() || request.type.empty())
   {
      return fail("add-part needs --type <part> and --out <scene>", exit_usage);
   }
   const auto* type = library.find(request.type);
   if ((type == nullptr) || type->tags.empty())
   {
      return fail("no part called " + request.type + "; isoform_cli parts lists them", exit_usage);
   }
   const auto position = parseVector(request.position.empty() ? "0,0,0" : request.position);
   const auto rotation = parseVector(request.rotation.empty() ? "0,0,0" : request.rotation);
   if (!position || !rotation)
   {
      return fail("--at and --rotation need x,y,z", exit_usage);
   }
   const bool drawn = !request.from.empty() || !request.to.empty();
   const auto from = parseVector(request.from);
   const auto to = parseVector(request.to);
   if (drawn && (!from || !to || !request.position.empty() || !request.rotation.empty() || !linepart::isLine(*type)))
   {
      return fail("--from and --to need x,y,z each, a rope or chain, and no --at or --rotation", exit_usage);
   }
   Scene scene;
   std::string error;
   if (!request.scene.empty() && !loadScene(request.scene, library, scene, error))
   {
      return fail(error, exit_problems);
   }
   const bool pattern = type->kind == NodeKind::Pattern;
   if (!request.on.empty())
   {
      const auto id = parseNumber(request.on);
      auto* object = id ? scene.find(static_cast<int>(*id)) : nullptr;
      if (!pattern || (object == nullptr) || !applyRelief(*object, *type, library))
      {
         return fail("--on: needs a pattern and the id of a shape, not " + request.on, exit_usage);
      }
      for (const auto& setting : request.settings)
      {
         if (const auto problem = applyReliefSetting(*type, *object, library, setting); !problem.empty())
         {
            return fail(problem, exit_usage);
         }
      }
      if (!saveToolScene(request.out, scene, library, error))
      {
         return fail(error, exit_problems);
      }
      return report(request, type->name, object->id);
   }
   auto* parent = &scene.root();
   auto index = parent->children.size();
   if (!request.after.empty())
   {
      const auto id = parseNumber(request.after);
      const auto* before = id ? scene.find(static_cast<int>(*id)) : nullptr;
      parent = (before != nullptr) ? scene.parentOf(before->id) : nullptr;
      if (parent == nullptr)
      {
         return fail("--after: the scene has no object " + request.after, exit_usage);
      }
      index = static_cast<std::size_t>(before - parent->children.data()) + 1;
   }
   auto object = pattern ? reliefSample(scene, *type, library) : scene.makeShape(*type, *library.find(type->cutter ? "subtract" : "union"));
   if (!pattern)
   {
      dressPart(object, library);
   }
   for (const auto& setting : request.settings)
   {
      const auto problem = pattern ? applyReliefSetting(*type, object, library, setting) : applySetting(*type, object.shape, setting);
      if (!problem.empty())
      {
         return fail(problem, exit_usage);
      }
   }
   object.transform.position = *position;
   object.transform.rotation_degrees = *rotation;
   if (drawn)
   {
      const auto placed = linepart::drawBetween(object.shape, *type, *from, *to);
      if (!placed)
      {
         return fail("--from and --to are the same point", exit_usage);
      }
      object.transform = Transform::fromMatrix(placed->matrix);
   }
   if (!request.name.empty())
   {
      object.name = request.name;
   }
   const auto name = object.name;
   const int id = scene.insert(std::move(object), parent->id, static_cast<int>(index));
   if (!saveToolScene(request.out, scene, library, error))
   {
      return fail(error, exit_problems);
   }
   return report(request, name, id);
}
