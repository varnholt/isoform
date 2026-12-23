#include "gpu/skeletonfit.h"

#include "gpu/sculptbake.h"

std::optional<SkeletonConversion> convertToSkeleton(
   VolumeSampler& sampler,
   Scene& scene,
   const NodeLibrary& library,
   int object_id,
   float cell_size,
   const autoskeleton::Settings& settings,
   std::string& error
)
{
   const SceneObject* object = scene.find(object_id);
   if (object == nullptr)
   {
      error = "Select a part or a group to convert.";
      return std::nullopt;
   }
   // a sculpt object already is a grid of distances in its own space
   std::shared_ptr<const VoxelVolume> volume =
      (object->kind == SceneObject::Kind::Volume) ? object->volume : bakeObjectVolume(sampler, scene, library, object_id, cell_size, error);
   if (!volume)
   {
      return std::nullopt;
   }
   SkeletonConversion conversion;
   conversion.cell_size = volume->cell_size;
   conversion.fit = autoskeleton::fit(*volume, settings);
   if (conversion.fit.balls.empty())
   {
      error = "Nothing is inside the object at this sampling detail, so there is no skeleton to fit.";
      return std::nullopt;
   }
   conversion.object_id = autoskeleton::insertSkeleton(scene, library, object_id, conversion.fit);
   if (conversion.object_id == 0)
   {
      error = "The node library has no Skeleton shape.";
      return std::nullopt;
   }
   return conversion;
}
