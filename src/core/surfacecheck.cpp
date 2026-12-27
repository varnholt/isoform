#include "core/surfacecheck.h"

#include <glm/geometric.hpp>

#include <array>
#include <cmath>

namespace
{
constexpr float squares_across = 24.0f;
constexpr float smallest_square_mm = 0.1f;
constexpr std::array<float, 3> round_steps = {1.0f, 2.0f, 5.0f};
}  // namespace

namespace surfacecheck
{
float squareSizeFor(const Bounds& model)
{
   const float wanted = std::max(glm::length(model.max - model.min) / squares_across, smallest_square_mm);
   const float decade = std::pow(10.0f, std::floor(std::log10(wanted)));
   float best = decade;
   for (const float step : round_steps)
   {
      if (std::abs(std::log(step * decade / wanted)) < std::abs(std::log(best / wanted)))
      {
         best = step * decade;
      }
   }
   // the next decade's 1 can be nearer than this decade's 5
   if (std::abs(std::log(10.0f * decade / wanted)) < std::abs(std::log(best / wanted)))
   {
      best = 10.0f * decade;
   }
   return best;
}
}  // namespace surfacecheck
