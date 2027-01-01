#include "cli/nodelisting.h"

#include "core/colortext.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <string>

namespace
{
using json = nlohmann::json;

constexpr std::array<std::pair<NodeKind, const char*>, 7> kind_names{{
   {NodeKind::Primitive, "primitive"},
   {NodeKind::Profile, "profile"},
   {NodeKind::Modifier, "modifier"},
   {NodeKind::Operation, "operation"},
   {NodeKind::Material, "material"},
   {NodeKind::Mask, "mask"},
   {NodeKind::Pattern, "pattern"},
}};

const char* typeName(ParameterType type)
{
   switch (type)
   {
      case ParameterType::Float:
         return "float";
      case ParameterType::Vec2:
         return "vec2";
      case ParameterType::Vec3:
         return "vec3";
      case ParameterType::Bool:
         return "bool";
      case ParameterType::Points:
         return "points";
      case ParameterType::Balls:
         return "balls";
      case ParameterType::Text:
         return "text";
   }
   return "float";
}

const char* unitName(ParameterUnit unit)
{
   switch (unit)
   {
      case ParameterUnit::Length:
         return "length_mm";
      case ParameterUnit::Angle:
         return "angle_degrees";
      case ParameterUnit::Scalar:
         return "scalar";
      case ParameterUnit::Count:
         return "count";
      case ParameterUnit::Color:
         return "color_linear_rgb";
   }
   return "scalar";
}

const char* modeName(BooleanMode mode)
{
   switch (mode)
   {
      case BooleanMode::Union:
         return "union";
      case BooleanMode::Subtract:
         return "subtract";
      case BooleanMode::Intersect:
         return "intersect";
   }
   return "union";
}

// floats as their shortest text, so 0.99 is listed as 0.99 and not as 0.9900000095367432
double shortest(float value)
{
   std::array<char, 32> text{};
   std::snprintf(text.data(), text.size(), "%.6g", static_cast<double>(value));
   return std::stod(text.data());
}

// the value as a scene file writes it: a number, a bool, an array of 2 or 3 numbers, or a list of [x, y, rounding]
json valueJson(const ParameterSpec& spec)
{
   switch (spec.type)
   {
      case ParameterType::Points:
      {
         auto points = json::array();
         for (const auto& point : spec.default_points)
         {
            points.push_back({shortest(point.x), shortest(point.y), shortest(point.z)});
         }
         return points;
      }
      case ParameterType::Balls:
      {
         auto balls = json::array();
         for (const auto& ball : spec.default_balls)
         {
            balls.push_back(
               {shortest(ball.position.x), shortest(ball.position.y), shortest(ball.position.z), shortest(ball.radius), ball.parent}
            );
         }
         return balls;
      }
      case ParameterType::Text:
         return spec.default_text;
      case ParameterType::Bool:
         return spec.default_value.x != 0.0f;
      case ParameterType::Float:
         return shortest(spec.default_value.x);
      case ParameterType::Vec2:
         return {shortest(spec.default_value.x), shortest(spec.default_value.y)};
      case ParameterType::Vec3:
         break;
   }
   return {shortest(spec.default_value.x), shortest(spec.default_value.y), shortest(spec.default_value.z)};
}

json parameterJson(const ParameterSpec& spec)
{
   json result{{"name", spec.name}, {"label", spec.label}, {"type", typeName(spec.type)}, {"unit", unitName(spec.unit)}};
   result["default"] = valueJson(spec);
   if (spec.unit == ParameterUnit::Color)
   {
      // the default as a colour picker shows it; a scene may give a colour as such a hex text too
      result["default_hex"] = colortext::hexFromLinear(spec.default_value);
   }
   if (std::isfinite(spec.min_value))
   {
      result["min"] = shortest(spec.min_value);
   }
   if (std::isfinite(spec.max_value))
   {
      result["max"] = shortest(spec.max_value);
   }
   if (!spec.choices.empty())
   {
      result["choices"] = spec.choices;  // names of the values 0, 1, ...
   }
   if (!spec.zero_name.empty())
   {
      result["zero"] = spec.zero_name;  // what 0 stands for
   }
   if (spec.type == ParameterType::Points)
   {
      result["min_points"] = min_list_points;
      result["max_points"] = max_list_points;
   }
   if (spec.type == ParameterType::Balls)
   {
      result["min_balls"] = min_skeleton_balls;
      result["max_balls"] = max_skeleton_balls;
   }
   return result;
}

json nodeJson(const NodeType& type, const char* kind)
{
   json result{{"id", type.id}, {"name", type.name}, {"kind", kind}, {"category", type.category}};
   if (type.kind == NodeKind::Operation)
   {
      result["mode"] = modeName(type.mode);
      result["blend"] = type.blend;
   }
   if ((type.kind == NodeKind::Material) || (type.kind == NodeKind::Mask) || (type.kind == NodeKind::Pattern))
   {
      // set per material layer as "space", for the look and the mask together
      result["layer_spaces"] = {"object", "follow_modifiers", "world", "along_surface"};
   }
   if (type.kind == NodeKind::Modifier)
   {
      result["works_on"] = type.isLift() ? "profile, makes a solid" : (type.isProfileModifier() ? "profile" : "solid");
   }
   auto parameters = json::array();
   for (const auto& spec : type.parameters)
   {
      parameters.push_back(parameterJson(spec));
   }
   result["parameters"] = parameters;
   return result;
}
}  // namespace

nlohmann::json nodeListingJson(const NodeLibrary& library)
{
   auto nodes = json::array();
   for (const auto& [kind, kind_name] : kind_names)
   {
      for (const auto* type : library.offered(kind))
      {
         nodes.push_back(nodeJson(*type, kind_name));
      }
   }
   return nodes;
}

std::string nodeListingText(const NodeLibrary& library)
{
   std::ostringstream text;
   for (const auto& node : nodeListingJson(library))
   {
      text << node["kind"].get<std::string>() << " " << node["id"].get<std::string>();
      if (node.contains("mode"))
      {
         text << " (" << node["mode"].get<std::string>() << ", " << node["blend"].get<std::string>() << ")";
      }
      if (node.contains("works_on"))
      {
         text << " (on " << node["works_on"].get<std::string>() << ")";
      }
      if (node.contains("layer_spaces"))
      {
         text << " (layer space: object, follow_modifiers, world or along_surface)";
      }
      text << "  [" << node["category"].get<std::string>() << "]\n";
      for (const auto& parameter : node["parameters"])
      {
         text << "   " << parameter["name"].get<std::string>() << " " << parameter["type"].get<std::string>() << " "
              << parameter["unit"].get<std::string>() << " default " << parameter["default"].dump();
         if (parameter.contains("default_hex"))
         {
            text << " (" << parameter["default_hex"].get<std::string>() << ")";
         }
         if (parameter.contains("min"))
         {
            text << " min " << parameter["min"].dump();
         }
         if (parameter.contains("max"))
         {
            text << " max " << parameter["max"].dump();
         }
         text << "\n";
      }
   }
   return text.str();
}
