#ifndef SURFACEFRAME_H
#define SURFACEFRAME_H

#include <glm/mat3x3.hpp>
#include <glm/vec3.hpp>
#include <optional>

/// \brief the frame a shape gets when it is placed on a surface, as 3ds Max's AutoGrid: its Z axis along the surface
/// normal, its X axis as close to world X as the surface allows.
namespace surfaceframe
{
/// \brief returns the outward normal of the surface through centre from neighbouring surface points one step to the
/// right and one step up on screen (either may be missing, then the opposite side is used). Points across a depth jump
/// (further from centre than max_step) are ignored. The normal faces against view_direction. Nothing when the
/// neighbours do not span a plane.
std::optional<glm::vec3> normalFromNeighbours(
   const glm::vec3& centre,
   const std::optional<glm::vec3>& right,
   const std::optional<glm::vec3>& left,
   const std::optional<glm::vec3>& up,
   const std::optional<glm::vec3>& down,
   const glm::vec3& view_direction,
   float max_step
);

/// \brief returns the axes (columns X, Y, Z) of a frame whose Z is normal; on the ground (normal +Z) the identity.
glm::mat3 frameFromNormal(const glm::vec3& normal);
}  // namespace surfaceframe

#endif  // SURFACEFRAME_H
