#include "core/water.h"

#include <glm/common.hpp>

#include <algorithm>
#include <cmath>

void water::clamp(Water& water)
{
   water.wave_length = std::max(water.wave_length, 1.0f);
   // higher waves would topple over
   water.wave_height = std::clamp(water.wave_height, 0.0f, 0.08f * water.wave_length);
   water.wave_turn_degrees = std::remainder(water.wave_turn_degrees, 360.0f);
   water.wave_turn_degrees += (water.wave_turn_degrees < 0.0f) ? 360.0f : 0.0f;
   water.color = glm::clamp(water.color, 0.0f, 1.0f);
   water.clear_depth = std::max(water.clear_depth, 1.0f);
   water.foam = std::max(water.foam, 0.0f);
   water.splash = std::max(water.splash, 0.0f);
}
