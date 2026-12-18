#ifndef MARCHINGTETRAHEDRA_H
#define MARCHINGTETRAHEDRA_H

#include <glm/vec3.hpp>
#include <vector>

#include "core/mesh.h"

/// \brief signed distances sampled on a regular grid (negative inside).
struct DistanceGrid
{
   glm::ivec3 size{0};         //!< number of samples along each axis
   glm::vec3 origin{0.0f};     //!< world position of sample (0, 0, 0) in millimetres
   float cell_size = 1.0f;     //!< distance between neighbouring samples in millimetres
   std::vector<float> values;  //!< x fastest, then y, then z

   /// \brief returns the value at a sample index (no bounds check).
   float at(int x, int y, int z) const;
};

/// \brief turns the zero surface of a distance grid into a closed triangle mesh.
///
/// Uses marching tetrahedra with one fixed split of every cube, so neighbouring cells always agree and the
/// result is watertight and manifold wherever the shape lies inside the grid. Shapes touching the grid border
/// are closed off at the border. Vertices shared between triangles are welded.
Mesh polygonize(const DistanceGrid& grid);

#endif  // MARCHINGTETRAHEDRA_H
