#include "editor/viewportoverlay.h"

#include <glm/vec4.hpp>

#include "core/scene.h"

namespace viewportoverlay
{
std::vector<const SceneObject*> visibleLights(const Scene& scene)
{
   std::vector<const SceneObject*> lights;
   std::vector<const SceneObject*> pending{&scene.root()};
   while (!pending.empty())
   {
      const SceneObject* object = pending.back();
      pending.pop_back();
      if (!object->visible)
      {
         continue;
      }
      if (object->kind == SceneObject::Kind::Light)
      {
         lights.push_back(object);
         continue;
      }
      for (const auto& child : object->children)
      {
         pending.push_back(&child);
      }
   }
   return lights;
}

std::optional<glm::vec2>
worldToScreen(const glm::mat4& view_projection, const glm::vec2& origin, const glm::vec2& size, const glm::vec3& point)
{
   const glm::vec4 clip = view_projection * glm::vec4(point, 1.0f);
   if (clip.w <= 0.0f)
   {
      return std::nullopt;
   }
   const glm::vec2 ndc = glm::vec2(clip) / clip.w;
   return origin + glm::vec2((ndc.x + 1.0f) * 0.5f * size.x, (1.0f - ndc.y) * 0.5f * size.y);
}
}  // namespace viewportoverlay
