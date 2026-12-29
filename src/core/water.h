#ifndef WATER_H
#define WATER_H

#include <glm/vec3.hpp>

/// \brief water that fills a scene up to one level: a sea, a lake or puddles in uneven ground; off by default.
struct Water
{
   bool enabled = false;
   float level = 0.0f;                    //!< height of the calm surface, mm
   float wave_height = 20.0f;             //!< of the crests above the level, mm
   float wave_length = 1500.0f;           //!< from crest to crest of the longest waves, mm
   float wave_turn_degrees = 90.0f;       //!< where the waves run: 0 towards +X, 90 towards +Y
   glm::vec3 color{0.10f, 0.62f, 0.66f};  //!< what something white looks like through clear_depth of water
   float clear_depth = 3000.0f;           //!< mm of water that give things its colour: more is clearer
   float foam = 60.0f;                    //!< how far foam reaches from whatever the water touches, mm
   float splash = 60.0f;                  //!< how far things are wet above the waves, mm

   bool operator==(const Water&) const = default;
};

namespace water
{
/// \brief brings values from files, the command line or a dialog into the ranges the water is made for.
void clamp(Water& water);
}  // namespace water

#endif  // WATER_H
