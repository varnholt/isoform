#ifndef SKELETONFIT_H
#define SKELETONFIT_H

#include <optional>
#include <string>

#include "core/autoskeleton.h"
#include "core/scene.h"
#include "gpu/volumesampler.h"

/// \brief what Convert to skeleton made.
struct SkeletonConversion
{
   autoskeleton::Result fit;
   int object_id = 0;
   float cell_size = 0.0f;  //!< of the sampled grid, millimetres
};

/// \brief Convert to skeleton: samples a part or group (or takes a sculpt object's own grid), fits a skeleton to it
/// (core/autoskeleton.h) and puts the Skeleton shape next to it, hiding the original.
/// \param cell_size millimetres between samples; 0 picks the same default as Convert to sculpt
/// \return the fit, with the new object's id, or nothing with a message when sampling fails or nothing is inside
std::optional<SkeletonConversion> convertToSkeleton(
   VolumeSampler& sampler,
   Scene& scene,
   const NodeLibrary& library,
   int object_id,
   float cell_size,
   const autoskeleton::Settings& settings,
   std::string& error
);

#endif  // SKELETONFIT_H
