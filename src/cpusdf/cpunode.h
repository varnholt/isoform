#ifndef CPUNODE_H
#define CPUNODE_H

#include "cpusdf/glslcompat.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace glslcpu
{
/// \brief one library node compiled from its GLSL as C++ (tools/glsl_to_cpp.py): the node's parameters are members,
/// its functions member functions, so the GLSL bodies read their parameters by name as in the shader.
/// The entry points are virtual; a node overrides the ones its file defines.
struct CpuNode
{
   virtual ~CpuNode() = default;

   /// \brief takes the instance's values, one vec3 per parameter in the type's order (NodeInstance::values).
   virtual void setValues(const glm::vec3* values, std::size_t count) = 0;

   virtual float sdf(vec3)
   {
      return 1e9f;
   }
   virtual vec3 warp(vec3 p)
   {
      return p;
   }
   virtual float adjust(float d, vec3)
   {
      return d;
   }
   virtual float combine(float a, float b)
   {
      return glslcpu::min(a, b);
   }
   virtual float sdf2d(vec2)
   {
      return 1e9f;
   }
   virtual vec2 warp2d(vec2 p)
   {
      return p;
   }
   virtual float adjust2d(float d, vec2)
   {
      return d;
   }
   virtual float lift(vec3)
   {
      return 1e9f;
   }
   /// \brief reliefs: whether the pattern can still move the surface at distance d (GLSL near(), renamed for C++)
   virtual bool near_(float)
   {
      return true;
   }
   virtual float adjust(float d, vec3, float)
   {
      return d;
   }
   /// \brief pattern nodes: the relief height, 0..1
   virtual float pattern(SurfaceInfo)
   {
      return 0.0f;
   }

   /// \brief the packed values of the node's point, text or ball list, laid out as the shader's list readers read them
   /// (core/scenecodelists.h); its list parameter holds where the list starts.
   std::vector<float> SOURCE;

   /// \brief lifts call profile(q): the 2D shape below them on the stack.
   std::function<float(vec2)> profile_function;
   float profile(vec2 q)
   {
      return profile_function ? profile_function(q) : 1e9f;
   }
};

/// \brief creates the compiled node for a library id, or nothing when it has no C++ version.
std::unique_ptr<CpuNode> makeCpuNode(const std::string& id);

/// \brief how many library nodes have a C++ version.
std::size_t cpuNodeCount();
}  // namespace glslcpu

#endif  // CPUNODE_H
