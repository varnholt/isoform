#ifndef VOXELCODEC_H
#define VOXELCODEC_H

#include <optional>
#include <string>

#include "core/voxelvolume.h"

/// \brief the compact form of a voxel volume's distances in scene files.
///
/// Distances are rounded to 1/256 of a cell, each sample predicted from its neighbours before it in all three
/// directions, and the small differences that remain are packed by differencecoder. By default, distances more than 4
/// cells from the surface are kept only to 1/4 of a cell: they just guide the ray marching.
namespace voxelcodec
{
enum class Precision
{
   NearSurface,  //!< fine within 4 cells of the volume's own surface, coarse farther out (the smallest files)
   Everywhere,   //!< fine at every distance: for values that are added to others, like a sculpt layer's change
};

/// \brief returns the volume's distances in compact binary form.
std::string encode(const VoxelVolume& volume, Precision precision = Precision::NearSurface);

/// \brief rebuilds a volume from encode()'s bytes and the grid's placement; nothing when the bytes do not fit the size.
std::optional<VoxelVolume> decode(const std::string& bytes, const glm::ivec3& size, const glm::vec3& origin, float cell_size);
}  // namespace voxelcodec

#endif  // VOXELCODEC_H
