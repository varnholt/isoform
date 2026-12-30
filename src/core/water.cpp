#include "core/water.h"

#include <glm/common.hpp>

#include <algorithm>
#include <cmath>

namespace
{
/// \brief the same direction as a value from 0 to 360.
float fullTurn(float degrees)
{
   const auto turn = std::remainder(degrees, 360.0f);
   return (turn < 0.0f) ? (turn + 360.0f) : turn;
}
}  // namespace

void water::clamp(Water& water)
{
   water.wave_length = std::max(water.wave_length, 1.0f);
   // higher waves would topple over
   water.wave_height = std::clamp(water.wave_height, 0.0f, 0.08f * water.wave_length);
   water.wave_turn_degrees = fullTurn(water.wave_turn_degrees);
   water.color = glm::clamp(water.color, 0.0f, 1.0f);
   water.clear_depth = std::max(water.clear_depth, 1.0f);
   water.foam = std::max(water.foam, 0.0f);
   water.splash = std::max(water.splash, 0.0f);
   water.wave_stretch = std::clamp(water.wave_stretch, 1.0f, 20.0f);
   water.stretch_turn_degrees = fullTurn(water.stretch_turn_degrees);
   water.breaker_distance = std::max(water.breaker_distance, 1.0f);
   water.breaker_height = std::clamp(water.breaker_height, 0.0f, 0.1f * water.breaker_distance);  // the lines stay apart
   water.breaker_gaps = std::clamp(water.breaker_gaps, 0.0f, 1.0f);
   water.breaker_lines = std::clamp(water.breaker_lines, 1, Water::max_breaker_lines);
   water.deep_color = glm::clamp(water.deep_color, 0.0f, 1.0f);
   water.deep_depth = std::max(water.deep_depth, 0.0f);
   water.ripples = std::clamp(water.ripples, 0.0f, 0.4f);
}
