#ifndef VOLUMESAMPLER_H
#define VOLUMESAMPLER_H

#include <glm/vec3.hpp>
#include <optional>
#include <string>

#include "core/marchingtetrahedra.h"
#include "core/shadergenerator.h"

/// \brief an axis-aligned box in millimetres.
struct Bounds
{
   glm::vec3 min{0.0f};
   glm::vec3 max{0.0f};
};

/// \brief evaluates a scene's distance function on the GPU over a regular grid.
///
/// Used for meshing (STL export, asset meshes) and for finding the scene's extent. It is also the
/// basis for voxel nodes later: a sampled grid is exactly what a voxel volume stores.
class VolumeSampler
{
public:
   VolumeSampler();
   ~VolumeSampler();

   /// \brief creates the GL objects; needs a current OpenGL 4.5 context.
   bool initialize(std::string& error);

   /// \brief samples map(p) for every grid point. grid.size, grid.origin and grid.cell_size must be set;
   /// grid.values is filled. Large grids are processed in slabs, so memory on the GPU stays small.
   bool sample(const GeneratedScene& scene, DistanceGrid& grid, std::string& error);

   /// \brief finds a box around everything inside the surface by sampling a coarse grid within search_box,
   /// then refining. Returns nothing for an empty scene.
   std::optional<Bounds> findBounds(const GeneratedScene& scene, const Bounds& search_box, std::string& error);

private:
   struct Impl;
   Impl* _impl = nullptr;
};

#endif  // VOLUMESAMPLER_H
