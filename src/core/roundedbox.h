#ifndef ROUNDEDBOX_H
#define ROUNDEDBOX_H

#include <glm/glm.hpp>

#include "core/partbuilder.h"

/// \brief rings with the outline of a rectangle with rounded corners, all with the same number of vertices. They start in
/// the middle of the corner at the lower left.
struct RoundedBox
{
   glm::vec2 half;
   float radius;
   int corner;           //!< quads on half of a corner
   glm::ivec2 straight;  //!< quads on the straight part of the sides

   int segments() const
   {
      return 2 * (straight.x + straight.y) + 8 * corner;
   }

   /// \brief adds the ring `inset` inside the outline, which has to be less than the radius.
   Ring ring(PartBuilder& builder, float inset, float z) const;

   /// \brief closes the ring `inset` inside the outline with a grid.
   void cap(PartBuilder& builder, const Ring& rim, float inset, float z, bool bottom) const;
};

#endif  // ROUNDEDBOX_H
