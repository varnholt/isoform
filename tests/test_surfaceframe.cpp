#include <cmath>
#include <optional>

#include <glm/geometric.hpp>

#include "check.h"
#include "core/surfaceframe.h"

TEST_CASE(shapePlacedOnASlopeStandsAlongItsNormalAndOnTheGroundStaysUpright)
{
   // a 45 degree ramp rising along X, seen from above; the left neighbour sits across a depth jump and is ignored
   const glm::vec3 centre(10.0f, 0.0f, 10.0f);
   const glm::vec3 view(0.0f, 0.0f, -1.0f);
   const auto normal = surfaceframe::normalFromNeighbours(
      centre, glm::vec3(11.0f, 0.0f, 11.0f), glm::vec3(0.0f, 0.0f, -40.0f), glm::vec3(10.0f, 1.0f, 10.0f), std::nullopt, view, 5.0f
   );
   CHECK(normal.has_value());
   const glm::vec3 expected = glm::normalize(glm::vec3(-1.0f, 0.0f, 1.0f));
   CHECK(glm::length(*normal - expected) < 1e-4f);

   const glm::mat3 frame = surfaceframe::frameFromNormal(*normal);
   CHECK(glm::length(frame[2] - expected) < 1e-4f);
   CHECK(std::abs(glm::dot(frame[0], frame[2])) < 1e-4f);

   // on flat ground nothing turns, so creating on the floor behaves as before
   const glm::mat3 ground = surfaceframe::frameFromNormal(glm::vec3(0.0f, 0.0f, 1.0f));
   for (int axis = 0; axis < 3; ++axis)
   {
      glm::vec3 unit(0.0f);
      unit[axis] = 1.0f;
      CHECK(glm::length(ground[axis] - unit) < 1e-6f);
   }
}
