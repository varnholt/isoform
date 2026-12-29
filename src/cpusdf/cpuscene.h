#ifndef CPUSCENE_H
#define CPUSCENE_H

#include <functional>

#include "core/nodelibrary.h"
#include "core/scene.h"

#include <glm/vec3.hpp>

#include <memory>
#include <string>
#include <vector>

/// \brief the exact signed distance of one scene object (with its subtree, placed in the world by its ancestors),
/// evaluated on the CPU with the library nodes compiled as C++ (src/cpusdf/cpunode.h), so it matches map() of
/// generateObjectCode without sampling.
///
/// Spike scope: shapes (primitives, profiles with a lift and 2D modifiers), local-space 3D modifiers, groups with
/// their operations, transforms with the shader's distance scaling. Not yet: parent-space modifiers, pattern reliefs,
/// sculpted volumes, point and ball lists, the box floor of distance-shrinking modifiers. Unsupported parts make
/// valid() false and are named in errors().
class CpuObjectSdf
{
public:
   CpuObjectSdf(const Scene& scene, const NodeLibrary& library, int object_id);
   ~CpuObjectSdf();

   bool valid() const;
   const std::vector<std::string>& errors() const;

   /// \brief signed distance in millimetres at a world point. Safe to call from several threads at once.
   float distance(const glm::vec3& world) const;

   struct Object;

private:
   std::unique_ptr<Object> _root;
   std::vector<std::string> _errors;
};

/// \brief the signed distance of a lone shape with its own modifiers, in its local space (its transform and any
/// parents left out); empty when the CPU code cannot evaluate it. The returned function keeps what it needs alive.
std::function<float(glm::vec3)> localObjectDistance(const SceneObject& object, const NodeLibrary& library);

#endif  // CPUSCENE_H
