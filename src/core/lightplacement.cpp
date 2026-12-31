#include "core/lightplacement.h"

#include <algorithm>
#include <glm/geometric.hpp>
#include <glm/mat4x4.hpp>

namespace
{
const glm::vec3 from_subject = glm::normalize(glm::vec3(0.35f, -0.8f, 0.9f));
constexpr float distance_in_radii = 3.5f;
constexpr float min_distance_mm = 30.0f;
constexpr float range_in_distances = 4.0f;
}  // namespace

void lightplacement::aimAt(SceneObject& light, const Bounds& subject)
{
   const glm::vec3 middle = 0.5f * (subject.min + subject.max);
   const float radius = 0.5f * glm::length(subject.max - subject.min);
   const float distance = std::max(distance_in_radii * radius, min_distance_mm);

   // a light shines along its own -Z axis
   const glm::vec3 z = from_subject;
   const glm::vec3 x = glm::normalize(glm::cross(glm::vec3(0.0f, 0.0f, 1.0f), z));
   const glm::vec3 y = glm::cross(z, x);
   light.transform = Transform::fromMatrix(
      glm::mat4(glm::vec4(x, 0.0f), glm::vec4(y, 0.0f), glm::vec4(z, 0.0f), glm::vec4(middle + distance * from_subject, 1.0f))
   );
   light.light.range = std::max(light.light.range, range_in_distances * distance);
}
