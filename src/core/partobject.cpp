#include "core/partobject.h"

#include <glm/vec3.hpp>

void dressPart(SceneObject& object, const NodeLibrary& library, const std::map<std::string, float>& values)
{
   const auto* type = library.find(object.shape.type_id);
   for (const auto& [name, value] : values)
   {
      if (const int index = (type != nullptr) ? type->parameterIndex(name) : -1; index >= 0)
      {
         object.shape.values[static_cast<std::size_t>(index)] = glm::vec3(value, 0.0f, 0.0f);
      }
   }
   const auto* look = library.find("basic");
   if (look == nullptr)
   {
      return;
   }
   if (object.material.empty())
   {
      object.material.emplace_back();
   }
   auto& base = object.material.front();
   base.setLook(*look, library);
   const auto set = [&](const char* name, const glm::vec3& value)
   {
      if (const int index = look->parameterIndex(name); index >= 0)
      {
         base.look.values[static_cast<std::size_t>(index)] = value;
      }
   };
   set("color", {0.42f, 0.43f, 0.45f});
   set("roughness", glm::vec3(0.32f, 0.0f, 0.0f));
   set("metallic", glm::vec3(0.9f, 0.0f, 0.0f));
}
