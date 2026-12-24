#ifndef SURFACESAMPLER_H
#define SURFACESAMPLER_H

#include <glm/vec3.hpp>
#include <string>
#include <vector>

#include "core/shadergenerator.h"

/// \brief what the surface looks like at one point: used to bake texture maps.
struct SurfaceSample
{
   glm::vec3 normal{0.0f, 0.0f, 1.0f};  //!< outward unit normal from the distance field's gradient
   float occlusion = 1.0f;              //!< ambient occlusion, 1 is fully open
   glm::vec3 color{1.0f};               //!< material colour with sculpt paint mixed in by its coverage
   float roughness = 0.5f;
   float metallic = 0.0f;
   float curvature = 0.0f;  //!< twice the mean curvature (1/mm): positive on convex surfaces, negative in creases
};

/// \brief evaluates a scene's surface on the GPU at points near it (texels of an unwrapped mesh): moves each point
/// onto the surface and measures normal, ambient occlusion and the material there. Needs a current OpenGL 4.5 context
/// with loaded functions (VolumeSampler::initialize loads them).
class SurfaceSampler
{
public:
   SurfaceSampler();
   ~SurfaceSampler();
   SurfaceSampler(const SurfaceSampler&) = delete;
   SurfaceSampler& operator=(const SurfaceSampler&) = delete;

   /// \brief samples the surface near each point; \p normals give the mesh's normals there, \p occlusion_distance
   /// how far (millimetres) the ambient occlusion looks out, \p curvature_step how far apart (millimetres) the
   /// curvature's samples lie. Fills \p samples, one per point.
   bool sample(
      const GeneratedScene& scene,
      const std::vector<glm::vec3>& points,
      const std::vector<glm::vec3>& normals,
      float occlusion_distance,
      float curvature_step,
      std::vector<SurfaceSample>& samples,
      std::string& error
   );

private:
   struct Impl;
   Impl* _impl = nullptr;
};

#endif  // SURFACESAMPLER_H
