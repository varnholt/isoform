#ifndef SKY_H
#define SKY_H

#include <glm/vec3.hpp>

/// \brief a sky with a sun that lights the whole scene; off by default.
struct Sky
{
   static constexpr float max_brightness = 20.0f;
   static constexpr float max_variation = 20.0f;

   bool enabled = false;
   float sun_turn_degrees = 225.0f;       //!< where the sun stands: 0 towards +X, 90 towards +Y
   float sun_height_degrees = 40.0f;      //!< above the horizon, 0..90
   float brightness = 1.0f;               //!< of the sky and the sun together
   float haze = 0.25f;                    //!< 0 clear mountain air, 1 a milky day
   float clouds = 0.3f;                   //!< 0 none, 1 overcast
   float cloud_variation = 0.0f;          //!< every number gives other clouds, those in between pass from one to the next
   float cloud_direction_degrees = 0.0f;  //!< the way stretched clouds run: 0 along X, 90 along Y; turns all clouds
   float cloud_stretch = 0.0f;            //!< 0 heaped, 1 long flat bands
   float horizon_clouds = 0.0f;           //!< a bank of clouds low over the horizon: 0 none, 1 closed
   float blue = 0.0f;                     //!< 0 natural, 1 the deepest blue
   float horizon_blue = 0.0f;             //!< 0 pale at the horizon, 1 blue all the way down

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
