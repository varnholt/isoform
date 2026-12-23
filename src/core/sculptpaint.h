#ifndef SCULPTPAINT_H
#define SCULPTPAINT_H

#include <cstdint>
#include <glm/vec3.hpp>
#include <memory>

#include "core/sculpt.h"
#include "core/sculptmask.h"
#include "core/sparsegrid.h"
#include "core/voxelvolume.h"

/// \brief colour painted onto a sculpt object, as in ZBrush's Polypaint, but per sample of the grid instead of per
/// vertex.
///
/// Each sample holds red, green, blue and how much the paint covers the material (0: not painted), one byte each.
/// The paint replaces the material's colour by that share; roughness, metal and the rest stay the material's.
namespace sculptpaint
{
using Paint = SparseGrid<std::uint32_t>;

/// \brief packs a colour (0..1 per channel) and coverage into a sample's value, and unpacks it.
std::uint32_t pack(const glm::vec3& color, float cover);
glm::vec3 color(std::uint32_t value);
float cover(std::uint32_t value);

/// \brief returns the paint with one dab painted in (or wiped off with settings.invert), mirrored like the brushes;
/// masked parts are left as they are.
Paint painted(
   const Paint& paint,
   const VoxelVolume& volume,
   const sculpt::BrushSettings& settings,
   const glm::vec3& center,
   const glm::vec3& color,
   const sculptmask::Mask& mask
);

/// \brief paints along a path: a dab every sculpt::dabSpacing, like a brush stroke.
class PaintStroke
{
public:
   PaintStroke(std::shared_ptr<const VoxelVolume> volume, const sculpt::BrushSettings& settings, const glm::vec3& color);

   /// \brief moves the brush to a point; the first call places the first dab.
   void moveTo(Paint& paint, const glm::vec3& point, const sculptmask::Mask& mask);

private:
   std::shared_ptr<const VoxelVolume> _volume;
   sculpt::BrushSettings _settings;
   glm::vec3 _color;
   sculpt::DabPath _path;
};

/// \brief returns the whole surface painted with one colour (except where masked, which keeps its paint).
Paint filled(const Paint& paint, const VoxelVolume& volume, const glm::vec3& color, const sculptmask::Mask& mask);

/// \brief returns one channel (0 red, 1 green, 2 blue, 3 coverage) as its own grid, and the paint built from four.
sculptmask::Mask channel(const Paint& paint, int index);
Paint fromChannels(const sculptmask::Mask& red, const sculptmask::Mask& green, const sculptmask::Mask& blue, const sculptmask::Mask& cover);
}  // namespace sculptpaint

#endif  // SCULPTPAINT_H
