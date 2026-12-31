#include "core/cutterfit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <optional>

namespace
{
constexpr float radius_share = 0.15f;     // of the target's narrower side
constexpr float beside_share = 0.33f;     // how far the places beside the middle are from it
constexpr float overshoot_share = 0.05f;  // sticks out at both ends, so no thin skin is left

/// \brief whole half millimetres, except for sizes too small for that.
float tidy(float length)
{
   return (length >= 2.0f) ? (0.5f * std::round(2.0f * length)) : length;
}
}  // namespace

glm::vec3 cutterfit::fit(NodeInstance& shape, const NodeType& type, const Bounds& target, float* lift, const std::vector<glm::vec3>& taken)
{
   const glm::vec3 size = target.max - target.min;
   const float radius = tidy(radius_share * std::min(size.x, size.y));
   const float overshoot = overshoot_share * size.z;
   const float height = tidy(size.z + 2.0f * overshoot);
   const auto value = [&](const ParameterTarget& at) -> float&
   { return shape.values[static_cast<std::size_t>(at.parameter)][at.component]; };
   const auto write = [&](const std::vector<ParameterTarget>& targets, float wanted)
   {
      for (const ParameterTarget& at : targets)
      {
         value(at) = wanted;
      }
   };
   bool goes_through = lift != nullptr;
   std::optional<float> ratio;
   for (const CreationStep& step : type.creation)
   {
      if (step.targets.empty())
      {
         continue;
      }
      if (step.kind == CreationStepKind::Height)
      {
         write(step.targets, height);
         goes_through = true;
         continue;
      }
      if (!ratio)
      {
         const float wanted = (step.kind == CreationStepKind::Radius) ? radius : 2.0f * radius;
         const float before = value(step.targets.front());
         ratio = (before > 0.0f) ? (wanted / before) : 1.0f;
         write(step.targets, wanted);
         write(step.second_targets, wanted);
         continue;
      }
      for (const auto* targets : {&step.targets, &step.second_targets})
      {
         for (const ParameterTarget& at : *targets)
         {
            value(at) *= *ratio;
         }
      }
   }
   if (lift != nullptr)
   {
      *lift = height;
   }
   const glm::vec3 middle = 0.5f * (target.min + target.max);
   const float z = goes_through ? (target.min.z - overshoot) : target.max.z;
   const std::array<glm::vec2, 5> places{{{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
   for (const glm::vec2& place : places)
   {
      const glm::vec3 at{middle.x + place.x * tidy(beside_share * size.x), middle.y + place.y * tidy(beside_share * size.y), z};
      const bool is_free =
         std::ranges::none_of(taken, [&](const glm::vec3& other) { return glm::distance(glm::vec2(other), glm::vec2(at)) < radius; });
      if (is_free)
      {
         return at;
      }
   }
   return {middle.x, middle.y, z};
}
