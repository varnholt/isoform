#ifndef VOLUMESAMPLER_H
#define VOLUMESAMPLER_H

#include <glm/vec3.hpp>
#include <optional>
#include <string>
#include <vector>

#include "core/bounds.h"
#include "core/dualcontouring.h"
#include "core/marchingtetrahedra.h"
#include "core/printmesh.h"
#include "core/shadergenerator.h"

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

   /// \brief samples the object id of mapSurface(p) for every grid point into grid.values, in the same order
   /// and slab layout as sample(). grid.size, grid.origin and grid.cell_size must be set.
   bool sampleObjectIds(const GeneratedScene& scene, DistanceGrid& grid, std::string& error);

   /// \brief measures where the surface crosses each edge and its normal there, with the real distance function
   /// instead of the grid's linear guess; crossings[i] belongs to edges[i]. Border edges get the estimate.
   bool measureCrossings(
      const GeneratedScene& scene,
      const std::vector<dualcontouring::GridEdge>& edges,
      std::vector<dualcontouring::Crossing>& crossings,
      std::string& error
   );

   /// \brief samples the grid and builds a mesh that keeps the model's sharp edges and corners: sample(),
   /// measureCrossings() and dualcontouring::contour() in one call. The grid's values are filled as by sample().
   bool mesh(const GeneratedScene& scene, DistanceGrid& grid, Mesh& mesh, std::string& error);

   /// \brief like mesh(), but builds the mesh for a print file with printmesh::contour(): closed, no face crossing
   /// another, no loose bits. report, when given, says what the repair changed.
   bool printMesh(const GeneratedScene& scene, DistanceGrid& grid, Mesh& mesh, std::string& error, printmesh::Report* report = nullptr);

   /// \brief finds a box around everything inside the surface by sampling a coarse grid within search_box,
   /// then refining. Where the surface runs into the edge of the search box, it searches larger boxes until the
   /// surface keeps clear of the edge. Returns nothing for an empty scene, and nothing with an error for a surface
   /// that never ends.
   std::optional<Bounds> findBounds(const GeneratedScene& scene, const Bounds& search_box, std::string& error);

private:
   struct Impl;
   Impl* _impl = nullptr;
};

#endif  // VOLUMESAMPLER_H
