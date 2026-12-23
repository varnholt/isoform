#include "gpu/sculptbake.h"

#include "core/samplingregion.h"
#include "core/sculpt.h"
#include "core/shadergenerator.h"

std::shared_ptr<const VoxelVolume>
bakeObjectVolume(VolumeSampler& sampler, const Scene& scene, const NodeLibrary& library, int object_id, float cell_size, std::string& error)
{
   const SceneObject* object = scene.find(object_id);
   if ((object == nullptr) || (object->id == scene.root().id) || (object->kind == SceneObject::Kind::Light))
   {
      error = "Select a part or a group to convert.";
      return nullptr;
   }
   const Scene local = sculpt::objectSpaceScene(*object, library);
   const GeneratedScene code = generateSceneCode(local, library, ParameterBinding::Live, nullptr, GroupLayout::Unrolled);
   if (!code.errors.empty())
   {
      error = code.errors.front();
      return nullptr;
   }
   const auto bounds = sampler.findBounds(code, surfaceSearchBox(local), error);
   if (!bounds)
   {
      if (error.empty())
      {
         error = "The object is empty or has no outer limit, so it cannot be sampled.";
      }
      return nullptr;
   }
   const float cell = (cell_size > 0.0f) ? cell_size : sculpt::defaultCellSize(*bounds);
   const sculpt::GridPlacement placement = sculpt::gridAround(*bounds, cell);
   DistanceGrid grid;
   grid.size = placement.size;
   grid.origin = placement.origin;
   grid.cell_size = placement.cell_size;
   if (!sampler.sample(code, grid, error))
   {
      return nullptr;
   }
   return std::make_shared<const VoxelVolume>(makeVoxelVolume(grid.size, grid.origin, grid.cell_size, grid.values));
}

bool convertToSculpt(VolumeSampler& sampler, Scene& scene, const NodeLibrary& library, int object_id, float cell_size, std::string& error)
{
   auto volume = bakeObjectVolume(sampler, scene, library, object_id, cell_size, error);
   if (!volume)
   {
      return false;
   }
   SceneObject* object = scene.find(object_id);
   *object = sculpt::sculptObjectFrom(*object, std::move(volume), library);
   return true;
}
