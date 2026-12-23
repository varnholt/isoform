#ifndef VIEWPORTOVERLAY_H
#define VIEWPORTOVERLAY_H

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <optional>
#include <vector>

class Scene;
struct SceneObject;

/// \brief helpers shared by the drawings that sit on top of the viewport image.
namespace viewportoverlay
{
/// \brief returns the lights that are visible, for the light icons and for zoom extents.
std::vector<const SceneObject*> visibleLights(const Scene& scene);

/// \brief returns the screen position of a world point, or nothing when it is behind the eye.
std::optional<glm::vec2>
worldToScreen(const glm::mat4& view_projection, const glm::vec2& origin, const glm::vec2& size, const glm::vec3& point);
}  // namespace viewportoverlay

#endif  // VIEWPORTOVERLAY_H
