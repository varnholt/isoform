#ifndef SCULPTMASK_H
#define SCULPTMASK_H

#include <cstdint>
#include <glm/vec3.hpp>
#include <memory>

#include "core/sculpt.h"
#include "core/sparsegrid.h"
#include "core/voxelvolume.h"

/// \brief the mask of a sculpt object, as in ZBrush: masked parts of the surface are protected from the brushes.
///
/// A mask holds 0 (free) to 255 (fully protected) per sample of the object's grid. Only the samples near the surface
/// matter, so the functions that fill a whole mask (invert, cavity, edges, facing) leave the bricks far from the surface
/// empty. All positions are in the volume's own (object) space.
namespace sculptmask
{
using Mask = SparseGrid<std::uint8_t>;

/// \brief true when one of the brick's samples lies close enough to the surface for the whole-mask functions.
bool nearSurface(const VoxelVolume& volume, std::size_t brick_index);

/// \brief returns the mask with one dab painted in (or erased with settings.invert), mirrored like the brushes.
Mask painted(const Mask& mask, const VoxelVolume& volume, const sculpt::BrushSettings& settings, const glm::vec3& center);

/// \brief paints a mask along a path: a dab every sculpt::dabSpacing, like a brush stroke.
class MaskStroke
{
public:
   MaskStroke(std::shared_ptr<const VoxelVolume> volume, const sculpt::BrushSettings& settings);

   /// \brief moves the brush to a point; the first call places the first dab.
   void moveTo(Mask& mask, const glm::vec3& point);

private:
   std::shared_ptr<const VoxelVolume> _volume;
   sculpt::BrushSettings _settings;
   sculpt::DabPath _path;
};

/// \brief returns the mask turned over near the surface: protected parts become free and the other way round.
Mask inverted(const Mask& mask, const VoxelVolume& volume);

/// \brief returns the mask with its edges softened (each sample averaged with its neighbours).
Mask blurred(const Mask& mask, const VoxelVolume& volume);

/// \brief returns a mask of the hollows of the surface (creases, dents, the space between bumps).
Mask fromCavity(const VoxelVolume& volume);

/// \brief returns a mask of the sharp parts of the surface: creases and ridges alike.
Mask fromEdges(const VoxelVolume& volume);

/// \brief returns a mask of the surface that faces a direction (e.g. the camera), fading over the side.
Mask fromFacing(const VoxelVolume& volume, const glm::vec3& direction);

/// \brief returns the mask as a volume of distances (a protected sample holds one cell), so it can be saved with the
/// volume codec.
VoxelVolume toVolume(const Mask& mask, const VoxelVolume& layout);

/// \brief returns the mask held by toVolume's result.
Mask fromVolume(const VoxelVolume& volume);
}  // namespace sculptmask

#endif  // SCULPTMASK_H
