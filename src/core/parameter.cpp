#include "core/parameter.h"

#include <algorithm>
#include <cmath>

#include "core/outlinecurve.h"

int componentCount(ParameterType type)
{
   switch (type)
   {
      case ParameterType::Float:
      case ParameterType::Bool:
      case ParameterType::Text:
         return 1;
      case ParameterType::Vec2:
         return 2;
      case ParameterType::Vec3:
      case ParameterType::Points:
         return 3;
      case ParameterType::Balls:
         return 5;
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
      case ParameterType::Balls:
      case ParameterType::Text:
         return "int";
   }
   return "float";
}

glm::vec3 clampToSpec(const ParameterSpec& spec, const glm::vec3& value)
{
   constexpr auto bool_threshold = 0.5f;

   glm::vec3 result{0.0f};
   if (isListType(spec.type))
   {
      return result;  // the lists live in NodeInstance::points and NodeInstance::balls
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

float stepSize(ParameterUnit unit, float min_value, float max_value, float explicit_step, const StepSnap& snap)
{
   constexpr float length_step_mm = 1.0f;
   constexpr float angle_step_degrees = 1.0f;
   constexpr float count_step = 1.0f;
   constexpr float fraction_step = 0.05f;
   constexpr float scalar_step = 0.1f;

   if (explicit_step > 0.0f)
   {
      return explicit_step;
   }
   switch (unit)
   {
      case ParameterUnit::Length:
         return (snap.length_mm > 0.0f) ? snap.length_mm : length_step_mm;
      case ParameterUnit::Angle:
         return (snap.angle_degrees > 0.0f) ? snap.angle_degrees : angle_step_degrees;
      case ParameterUnit::Count:
         return count_step;
      case ParameterUnit::Scalar:
      case ParameterUnit::Color:
         break;
   }
   const bool small_range = std::isfinite(min_value) && std::isfinite(max_value) && ((max_value - min_value) <= 1.0f);
   return small_range ? fraction_step : scalar_step;
}

float stepSize(const ParameterSpec& spec, const StepSnap& snap)
{
   return stepSize(spec.unit, spec.min_value, spec.max_value, spec.step, snap);
}
