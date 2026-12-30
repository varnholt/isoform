#include "core/sky.h"

#include <glm/exponential.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <cmath>

namespace
{
// the same numbers as in shaders/sky.glsl
constexpr float sun_above_air = 8.0f;
constexpr glm::vec3 air{0.046f, 0.108f, 0.265f};
constexpr glm::vec3 ozone{0.020f, 0.050f, 0.002f};

float airMass(float height_degrees)
{
   return 1.0f / (std::sin(glm::radians(height_degrees)) + 0.15f * std::pow(height_degrees + 3.885f, -1.253f));
}

float wholeTurn(float degrees)
{
   const auto turn = std::remainder(degrees, 360.0f);
   return turn + ((turn < 0.0f) ? 360.0f : 0.0f);
}
}  // namespace

void sky::clamp(Sky& sky)
{
   sky.sun_turn_degrees = wholeTurn(sky.sun_turn_degrees);
   sky.sun_height_degrees = std::clamp(sky.sun_height_degrees, 0.0f, 90.0f);
   sky.brightness = std::clamp(sky.brightness, 0.0f, Sky::max_brightness);
   sky.haze = std::clamp(sky.haze, 0.0f, 1.0f);
   sky.clouds = std::clamp(sky.clouds, 0.0f, 1.0f);
   sky.cloud_variation = std::clamp(sky.cloud_variation, 0.0f, Sky::max_variation);
   sky.cloud_direction_degrees = wholeTurn(sky.cloud_direction_degrees);
   sky.cloud_stretch = std::clamp(sky.cloud_stretch, 0.0f, 1.0f);
   sky.horizon_clouds = std::clamp(sky.horizon_clouds, 0.0f, 1.0f);
   sky.blue = std::clamp(sky.blue, 0.0f, 1.0f);
   sky.horizon_blue = std::clamp(sky.horizon_blue, 0.0f, 1.0f);
}

glm::vec3 sky::toSun(const Sky& sky)
{
   const auto turn = glm::radians(sky.sun_turn_degrees);
   const auto height = glm::radians(sky.sun_height_degrees);
   return {std::cos(height) * std::cos(turn), std::cos(height) * std::sin(turn), std::sin(height)};
}

glm::vec3 sky::sunlight(const Sky& sky)
{
   const auto haze = 0.01f + 0.4f * sky.haze * sky.haze;
   return sky.brightness * sun_above_air * glm::exp(-(air + ozone + haze) * airMass(sky.sun_height_degrees));
}
