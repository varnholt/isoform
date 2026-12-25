#ifndef VIEWPORTCOLORS_H
#define VIEWPORTCOLORS_H

#include <glm/vec3.hpp>

/// \brief the backdrop and grid colours, linear RGB. The defaults are the look of rendered pictures; the editor passes
/// its colour theme's.
struct ViewportColors
{
   bool operator==(const ViewportColors&) const = default;
   glm::vec3 backdrop_below{0.012f, 0.013f, 0.016f};  //!< the sweep's colour straight below
   glm::vec3 backdrop_above{0.16f, 0.17f, 0.20f};     //!< and straight above
   glm::vec3 grid_minor{0.55f, 0.57f, 0.62f};
   glm::vec3 grid_major{0.68f, 0.7f, 0.75f};
};

#endif  // VIEWPORTCOLORS_H
