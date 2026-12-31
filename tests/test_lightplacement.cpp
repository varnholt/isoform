#include <glm/geometric.hpp>
#include <glm/mat4x4.hpp>

#include "check.h"
#include "core/lightplacement.h"

TEST_CASE(aNewLightShinesOnTheSubjectWhateverItsSize)
{
   for (const float size : {2.0f, 20.0f, 5000.0f})
   {
      Scene scene;
      SceneObject light = scene.makeLight(LightType::Spot);
      const Bounds subject{{10.0f, 10.0f, 0.0f}, {10.0f + size, 10.0f + size, size}};
      lightplacement::aimAt(light, subject);

      const glm::mat4 matrix = light.transform.toParent();
      const glm::vec3 position(matrix[3]);
      const glm::vec3 to_subject = 0.5f * (subject.min + subject.max) - position;
      CHECK(glm::dot(glm::normalize(to_subject), -glm::vec3(matrix[2])) > 0.999f);
      CHECK(position.z > subject.max.z);
      CHECK(light.light.range > glm::length(to_subject) + size);
   }
}
