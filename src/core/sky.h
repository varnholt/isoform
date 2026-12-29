#ifndef SKY_H
#define SKY_H

#include <glm/vec3.hpp>

/// \brief a sky with a sun that lights the whole scene; off by default.
struct Sky
{
   static constexpr float max_brightness = 20.0f;

   bool enabled = false;
   float sun_turn_degrees = 225.0f;   //!< where the sun stands: 0 towards +X, 90 towards +Y
   float sun_height_degrees = 40.0f;  //!< above the horizon, 0..90
   float brightness = 1.0f;           //!< of the sky and the sun together
   float haze = 0.25f;                //!< 0 clear mountain air, 1 a milky day
   float clouds = 0.3f;               //!< 0 none, 1 overcast

   bool operator==(const Sky&) const = default;
};

namespace sky
{
/// \brief brings values from files, the command line or a dialog into the ranges the sky is made for.
void clamp(Sky& sky);

/// \brief returns the direction towards the sun.
glm::vec3 toSun(const Sky& sky);

/// \brief returns the sunlight that reaches the ground through air and haze: white high up, red near the horizon.
glm::vec3 sunlight(const Sky& sky);
}  // namespace sky

#endif  // SKY_H
