#include "core/surfaceframe.h"

#include <cmath>
#include <glm/geometric.hpp>

namespace
{
constexpr float min_length = 1e-6f;
constexpr float near_vertical = 0.999f;  // a normal this close to world X keeps world Y as the reference instead

/// \brief the offset from centre to a neighbour, or the negated offset to the opposite one when the first is unusable.
std::optional<glm::vec3>
step(const glm::vec3& centre, const std::optional<glm::vec3>& forward, const std::optional<glm::vec3>& backward, float max_step)
{
   const auto usable = [&](const std::optional<glm::vec3>& point)
   {
      if (!point)
      {
         return false;
      }
      const float length = glm::length(*point - centre);
      return (length > min_length) && (length <= max_step);
   };
   if (usable(forward))
   {
      return *forward - centre;
   }
   if (usable(backward))
   {
      return centre - *backward;
   }
   return std::nullopt;
}
}  // namespace

namespace surfaceframe
{
std::optional<glm::vec3> normalFromNeighbours(
   const glm::vec3& centre,
   const std::optional<glm::vec3>& right,
   const std::optional<glm::vec3>& left,
   const std::optional<glm::vec3>& up,
   const std::optional<glm::vec3>& down,
   const glm::vec3& view_direction,
   float max_step
)
{
   const auto along_x = step(centre, right, left, max_step);
   const auto along_y = step(centre, up, down, max_step);
   if (!along_x || !along_y)
   {
      return std::nullopt;
   }
   glm::vec3 normal = glm::cross(*along_x, *along_y);
   const float length = glm::length(normal);
   if (length < min_length * min_length)
   {
      return std::nullopt;
   }
   normal /= length;
   return (glm::dot(normal, view_direction) > 0.0f) ? -normal : normal;
}

glm::mat3 frameFromNormal(const glm::vec3& normal)
{
   const glm::vec3 z = glm::normalize(normal);
   const glm::vec3 reference = (std::abs(z.x) < near_vertical) ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
   const glm::vec3 x = glm::normalize(reference - z * glm::dot(reference, z));
   const glm::vec3 y = glm::cross(z, x);
   return {x, y, z};
}
}  // namespace surfaceframe
