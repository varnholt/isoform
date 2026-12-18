#include "core/parameter.h"

#include <algorithm>

#include "core/outlinecurve.h"

int componentCount(ParameterType type)
{
   switch (type)
   {
      case ParameterType::Float:
      case ParameterType::Bool:
         return 1;
      case ParameterType::Vec2:
         return 2;
      case ParameterType::Vec3:
      case ParameterType::Points:
         return 3;
   }
   return 1;
}

const char* glslTypeName(ParameterType type)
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
      case ParameterType::Points:
         return "int";
   }
   return "float";
}

glm::vec3 clampToSpec(const ParameterSpec& spec, const glm::vec3& value)
{
   constexpr auto bool_threshold = 0.5f;

   glm::vec3 result{0.0f};
   if (spec.type == ParameterType::Points)
   {
      return result;  // the points live in NodeInstance::points
   }
   const auto count = componentCount(spec.type);
   for (auto i = 0; i < count; ++i)
   {
      if (spec.type == ParameterType::Bool)
      {
         result[i] = (value[i] >= bool_threshold) ? 1.0f : 0.0f;
      }
      else
      {
         result[i] = std::clamp(value[i], spec.min_value, spec.max_value);
      }
   }
   return result;
}

std::vector<glm::vec3> clampPoints(const ParameterSpec& spec, std::vector<glm::vec3> points)
{
   if (static_cast<int>(points.size()) < min_list_points)
   {
      return spec.default_points;
   }
   if (static_cast<int>(points.size()) > max_list_points)
   {
      points.resize(max_list_points);
   }
   for (auto& point : points)
   {
      // any negative rounding means smooth; one value for it keeps files and comparisons simple
      point.z = (point.z < 0.0f) ? outlinecurve::smooth : point.z;
   }
   return points;
}
