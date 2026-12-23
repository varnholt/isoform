#ifndef VOXELVOLUME_H
#define VOXELVOLUME_H

#include <array>
#include <cstdint>
#include <glm/vec3.hpp>
#include <memory>
#include <vector>

#include "core/bounds.h"

/// \brief a sampled distance field owned by a voxel object: the result of baking a subtree, then sculpted.
///
/// Values are signed distances in millimetres in the object's own space (negative inside). The grid is stored in
/// bricks of brick_size^3 samples, so its size is always a multiple of brick_size. Scene objects share a volume through
/// a pointer to const, so undo snapshots stay cheap: an edit makes a new volume with a new revision instead of
/// changing the old one, and the new volume shares every brick the edit did not touch.
struct VoxelVolume
{
   static constexpr int brick_size = 16;
   static constexpr int brick_samples = brick_size * brick_size * brick_size;
   using Brick = std::array<float, brick_samples>;  //!< x fastest, then y, then z

   glm::ivec3 size{0};                                //!< samples along each axis, a multiple of brick_size
   glm::vec3 origin{0.0f};                            //!< object-space position of sample (0, 0, 0) in millimetres
   float cell_size = 1.0f;                            //!< millimetres between neighbouring samples
   std::vector<std::shared_ptr<const Brick>> bricks;  //!< brick x fastest, then y, then z
   uint64_t revision = 0;                             //!< unique per content (nextVoxelRevision), so GPU copies know when to update
   /// object-space box around every sample inside the surface, grown by a cell; it may be larger than needed but never
   /// smaller. min > max when nothing is inside.
   Bounds inside{glm::vec3(1.0f), glm::vec3(-1.0f)};

   /// \brief returns the number of bricks along each axis.
   glm::ivec3 brickCount() const;

   /// \brief returns the value at a sample index; indices outside the grid are clamped to its border.
   float at(const glm::ivec3& index) const;

   /// \brief returns the distance at an object-space point: trilinear inside the grid; outside, the border value plus
   /// the distance to the grid's box, which never overestimates for a field that is positive at the border.
   float sample(const glm::vec3& point) const;

   /// \brief returns the normalised gradient (the outward surface normal near the surface) at an object-space point.
   glm::vec3 normal(const glm::vec3& point) const;

   /// \brief returns the object-space position of the first and the last sample.
   glm::vec3 boxMin() const;
   glm::vec3 boxMax() const;

   /// \brief returns all values in one array, x fastest, then y, then z.
   std::vector<float> distances() const;
};

/// \brief returns a revision number no volume had before, so an undone volume never looks like a newer one.
uint64_t nextVoxelRevision();

/// \brief rounds a number of samples up to whole bricks.
glm::ivec3 roundUpToBricks(const glm::ivec3& samples);

/// \brief grows the volume's inside box by the samples from lo to hi (indices) that are inside the surface.
void includeInside(VoxelVolume& volume, const glm::ivec3& lo, const glm::ivec3& hi, const float* values);

/// \brief grows the volume's inside box by the samples from first to last (indices), all of them counted as inside;
/// nothing when first is past last.
void includeInsideSamples(VoxelVolume& volume, const glm::ivec3& first, const glm::ivec3& last);

/// \brief builds a volume from values x fastest, then y, then z; size must be a multiple of brick_size.
/// The volume gets a new revision and its inside box.
VoxelVolume makeVoxelVolume(const glm::ivec3& size, const glm::vec3& origin, float cell_size, const std::vector<float>& distances);

#endif  // VOXELVOLUME_H
