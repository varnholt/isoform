#ifndef SCULPTBAKE_H
#define SCULPTBAKE_H

#include <memory>
#include <string>

#include "core/scene.h"
#include "gpu/volumesampler.h"

/// \brief samples an object and its subtree, in the object's own space, into a volume to sculpt (Convert to sculpt).
/// \param cell_size millimetres between samples; 0 picks sculpt::defaultCellSize for the object's size
/// \return nothing, with a message, when the object is empty, unbounded or its code does not build
std::shared_ptr<const VoxelVolume> bakeObjectVolume(
   VolumeSampler& sampler,
   const Scene& scene,
   const NodeLibrary& library,
   int object_id,
   float cell_size,
   std::string& error
);

/// \brief replaces an object of the scene with a sculpt object holding its baked volume, keeping its id, placement,
/// operation and material. Returns false with a message when baking fails; the scene is unchanged then.
bool convertToSculpt(VolumeSampler& sampler, Scene& scene, const NodeLibrary& library, int object_id, float cell_size, std::string& error);

#endif  // SCULPTBAKE_H
