#ifndef SURFACESAMPLER_H
#define SURFACESAMPLER_H

#include <glm/vec3.hpp>
#include <glm/vec4.hpp>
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

/// \brief where a point lies in its shape's surface coordinates (SurfaceCoordinates in shaders/surface_coordinates.glsl):
/// used to unwrap a mesh part by part.
struct SurfaceCoordinateSample
{
   glm::vec3 normal{0.0f, 0.0f, 1.0f};  //!< outward unit normal from the distance field's gradient
   float occlusion = 1.0f;              //!< ambient occlusion, 1 is fully open
   int object_id = -1;                  //!< the object whose surface is nearest
   int part = -1;                       //!< the piece of that shape, -1 when the shape does not say how it is built
   float around = 0.0f;                 //!< 0..1 round the part, the seam at 0 and 1
   float along = 0.0f;                  //!< mm from the part's start ring
   float ring = 0.0f;                   //!< mm: the length of the row through the point
   float part_length = 0.0f;            //!< mm from the start ring to the end ring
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

   /// \brief like sample(), for code from generateObjectSurfaceCheckCode: tells for each point where it lies in its
   /// shape's surface coordinates, and how open the surface is there.
   bool sampleCoordinates(
      const GeneratedScene& scene,
      const std::vector<glm::vec3>& points,
      const std::vector<glm::vec3>& normals,
      float occlusion_distance,
      std::vector<SurfaceCoordinateSample>& samples,
      std::string& error
   );

private:
   /// three vec4 per point, as shaders/surfacebake.glsl writes them
   bool run(
      const GeneratedScene& scene,
      bool coordinates,
      const std::vector<glm::vec3>& points,
      const std::vector<glm::vec3>& normals,
      float occlusion_distance,
      float curvature_step,
      std::vector<glm::vec4>& output,
      std::string& error
   );

   struct Impl;
   Impl* _impl = nullptr;
};

#endif  // SURFACESAMPLER_H
