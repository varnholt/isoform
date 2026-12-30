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
/// Covers shapes (primitives, profiles with a lift and 2D modifiers), 3D and parent-space modifiers (mirror), reliefs
/// whose pattern does not read surface coordinates, sculpted volumes, groups with their operations, ancestors with
/// their transforms and modifiers, and the shader's distance scaling, at the scene's shown (rest) pose, and point, text and ball
/// lists. Not yet: patterns that read surface coordinates,
/// scattered copies, rock cuts and heaped ground (excluded_nodes.txt). Unsupported parts make valid() false and are named in
/// errors(). Like generateObjectCode it has no box floor and skips no far members.
class CpuObjectSdf
{
public:
   CpuObjectSdf(const Scene& scene, const NodeLibrary& library, int object_id);
   ~CpuObjectSdf();

   bool valid() const;
   const std::vector<std::string>& errors() const;

   /// \brief signed distance in millimetres at a world point. Safe to call from several threads at once.
   float distance(const glm::vec3& world) const;

   /// \brief how far the GPU may differ through its texture filtering alone: sculpt volumes are blended with 8-bit
   /// weights by the texture unit, which the CPU follows only approximately. 0 without sculpt volumes.
   float filterTolerance() const;

   struct Object;

private:
   std::unique_ptr<Object> _root;
   std::vector<std::string> _errors;
   float _filter_tolerance = 0.0f;
};

/// \brief the signed distance of a lone shape with its own modifiers, in its local space (its transform and any
/// parents left out); empty when the CPU code cannot evaluate it. The returned function keeps what it needs alive.
std::function<float(glm::vec3)> localObjectDistance(const SceneObject& object, const NodeLibrary& library);

#endif  // CPUSCENE_H
