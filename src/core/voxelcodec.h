#ifndef VOXELCODEC_H
#define VOXELCODEC_H

#include <optional>
#include <string>

#include "core/voxelvolume.h"

/// \brief the compact form of a voxel volume's distances in scene files.
///
/// Distances are rounded to 1/256 of a cell within 4 cells of the surface and to 1/4 of a cell farther out (those only
/// guide the ray marching), each sample predicted from the two before it in its row, and the small differences that
/// remain packed and deflated.
namespace voxelcodec
{
/// \brief returns the volume's distances in compact binary form.
std::string encode(const VoxelVolume& volume);

/// \brief rebuilds a volume from encode()'s bytes and the grid's placement; nothing when the bytes do not fit the size.
std::optional<VoxelVolume> decode(const std::string& bytes, const glm::ivec3& size, const glm::vec3& origin, float cell_size);
}  // namespace voxelcodec

#endif  // VOXELCODEC_H
