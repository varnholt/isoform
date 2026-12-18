#ifndef VOXELVOLUME_H
#define VOXELVOLUME_H

#include <cstdint>
#include <glm/vec3.hpp>
#include <vector>

/// \brief a sampled distance field owned by a voxel object: the result of baking a subtree, then sculpted.
///
/// Values are signed distances in millimetres in the object's own space (negative inside), x fastest, then y,
/// then z. Scene objects share a volume through a pointer to const, so undo snapshots stay cheap: an edit makes
/// a new volume with a higher revision instead of changing the old one.
struct VoxelVolume
{
   glm::ivec3 size{0};      //!< samples along each axis
   glm::vec3 origin{0.0f};  //!< object-space position of sample (0, 0, 0) in millimetres
   float cell_size = 1.0f;  //!< millimetres between neighbouring samples
   std::vector<float> distances;
   uint64_t revision = 0;  //!< changes whenever the values change, so GPU copies know when to update
};

#endif  // VOXELVOLUME_H
