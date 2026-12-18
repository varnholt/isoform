#include "core/parameter.h"

#include <algorithm>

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
         return "int";
   }
   return "float";
}

glm::vec3 clampToSpec(const ParameterSpec& spec, const glm::vec3& value)
{
   constexpr auto bool_threshold = 0.5f;

   glm::vec3 result{0.0f};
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
