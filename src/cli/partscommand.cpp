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
#include "cli/offscreencontext.h"
#include "cli/pointtext.h"
#include "core/filepaths.h"
#include "core/linepart.h"
#include "core/numbertext.h"
#include "core/partobject.h"
#include "core/partsearch.h"
#include "core/scenecheck.h"
#include "core/scenejson.h"
#include "gpu/scenebounds.h"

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
/// \brief adds a copy of one of the user's own parts. It has no parameters and stands by itself.
int addOwnPart(const AddPartRequest& request, const NodeLibrary& library, const UserPart& part)
{
   if (!request.settings.empty() || !request.on.empty() || !request.after.empty() || !request.from.empty() || !request.to.empty())
   {
      return fail(part.card.name + " is one of your own parts: it takes no --set, --on, --after, --from or --to", exit_usage);
   }
   const auto position = parseVector(request.position.empty() ? "0,0,0" : request.position);
   const auto rotation = parseVector(request.rotation.empty() ? "0,0,0" : request.rotation);
   if (!position || !rotation)
   {
      return fail("--at and --rotation need x,y,z", exit_usage);
   }
   Scene scene;
   std::string error;
   if (!request.scene.empty() && !loadScene(request.scene, library, scene, error))
   {
      return fail(error, exit_problems);
   }
   const int id = userparts::place(scene, part, glm::vec3(0.0f));
   auto& object = *scene.find(id);
   Transform placing;
   placing.position = *position;
   placing.rotation_degrees = *rotation;
   const float turn = object.transform.turn_degrees;
   const float tick = object.transform.tick_degrees;
   object.transform = Transform::fromMatrix(placing.toParent() * object.transform.toParent(), turn + tick);
   object.transform.turn_degrees = turn;
   object.transform.tick_degrees = tick;
   if (!request.name.empty())
   {
      object.name = request.name;
   }
   const auto name = object.name;
   return saveToolScene(request.out, scene, library, error) ? report(request, name, id) : fail(error, exit_problems);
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

}  // namespace

int runPartList(const PartListRequest& request, const NodeLibrary& library, const UserParts& own)
{
   auto parts = nlohmann::json::array();
   for (const auto& match : partsearch::find(library, request.search, request.group, own.cards()))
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
          {"own", userparts::isPartId(match.part->id)},
          {"parameters", parameters}}
      );
   }
   auto groups = partsearch::groups(library);
   if (!own.all().empty())
   {
      groups.emplace_back(UserParts::group);
   }
   if (request.json_output)
   {
      std::cout << nlohmann::json{{"ok", true}, {"groups", groups}, {"parts", parts}}.dump(1) << "\n";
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

int runAddPart(const AddPartRequest& request, const NodeLibrary& library, const UserParts& own)
{
   if (request.out.empty() || request.type.empty())
   {
      return fail("add-part needs --type <part> and --out <scene>", exit_usage);
   }
   if (const auto* part = own.find(request.type))
   {
      return addOwnPart(request, library, *part);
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

int runSavePart(const SavePartRequest& request, const NodeLibrary& library, UserParts& own)
{
   if (request.objects.empty())
   {
      return fail("save-part needs at least one --part <id>", exit_usage);
   }
   Scene scene;
   std::string error;
   if (!loadScene(request.scene, library, scene, error))
   {
      return fail(error, exit_problems);
   }
   for (const int id : request.objects)
   {
      if (scene.find(id) == nullptr)
      {
         return fail("--part: the scene has no object " + std::to_string(id), exit_usage);
      }
   }
   OffscreenContext context;
   SceneBounds boxes;
   if (!context.create(error))
   {
      return fail(error, exit_problems);
   }
   boxes.measureAll(scene, library);
   const auto pivot = userparts::pivotOf(scene, request.objects, [&](int id) { return boxes.boundsOf(id); });
   auto object = userparts::fromScene(scene, request.objects, pivot, library);
   if (!object)
   {
      return fail(object.error(), exit_problems);
   }
   const auto name = request.name.empty() ? own.freeName(scene.find(request.objects.front())->name) : request.name;
   const auto id = own.add(name, std::move(*object), library);
   if (!id)
   {
      return fail(id.error(), exit_problems);
   }
   if (request.json_output)
   {
      std::cout << nlohmann::json{{"ok", true}, {"id", *id}, {"name", name}, {"file", pathToUtf8(own.find(*id)->path)}}.dump(1) << "\n";
   }
   else
   {
      std::printf("saved %s as part %s\n", name.c_str(), id->c_str());
   }
   return 0;
}
