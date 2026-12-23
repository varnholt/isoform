#include <glm/geometric.hpp>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "core/scenejson.h"
#include "core/sculpt.h"
#include "core/sculptmask.h"

namespace
{
constexpr float ball_radius = 10.0f;

std::shared_ptr<const VoxelVolume> maskBall()
{
   const glm::ivec3 size(64);
   const glm::vec3 origin(-16.0f);
   const float cell = 0.5f;
   std::vector<float> values(static_cast<std::size_t>(size.x) * size.y * size.z);
   std::size_t i = 0;
   for (int z = 0; z < size.z; ++z)
   {
      for (int y = 0; y < size.y; ++y)
      {
         for (int x = 0; x < size.x; ++x)
         {
            values[i++] = glm::length(origin + glm::vec3(x, y, z) * cell) - ball_radius;
         }
      }
   }
   return std::make_shared<const VoxelVolume>(makeVoxelVolume(size, origin, cell, values));
}
}  // namespace

// a user masks one side of the ball and strokes across it: the masked side keeps its shape, and the mask is saved
TEST_CASE(sculpt_mask_protects_from_brushes_and_is_saved)
{
   const auto volume = maskBall();
   // the surface facing +x is masked; the top (facing +z) is free
   const sculptmask::Mask mask = sculptmask::fromFacing(*volume, {1.0f, 0.0f, 0.0f});
   const glm::vec3 side(ball_radius, 0.0f, 0.0f);
   const glm::vec3 top(0.0f, 0.0f, ball_radius);
   CHECK(sculpt::brushMask(mask, *volume).freedom(side) < 0.01f);
   CHECK(sculpt::brushMask(mask, *volume).freedom(top) > 0.99f);

   sculpt::BrushSettings settings;
   settings.brush = sculpt::Brush::Inflate;
   settings.radius_mm = 14.0f;  // reaches both the top and the side
   settings.strength = 1.0f;
   sculpt::Stroke stroke(volume, settings, mask);
   const glm::vec3 corner = glm::normalize(glm::vec3(1.0f, 0.0f, 1.0f)) * ball_radius;
   stroke.moveTo(corner);
   stroke.moveTo(corner + glm::vec3(0.0f, 2.0f, 0.0f));
   const VoxelVolume& after = *stroke.volume();
   CHECK(after.sample(top) < -0.2f);             // the free top swelled
   CHECK(std::abs(after.sample(side)) < 0.05f);  // the masked side stayed

   NodeLibrary library;
   library.loadEmbedded();
   Scene scene;
   SceneObject object = scene.makeGroup("Ball", *library.findOperation(BooleanMode::Union, "sharp"));
   object.kind = SceneObject::Kind::Volume;
   object.volume = volume;
   object.sculpt_mask = mask;
   const int id = scene.insert(object, 0, 0);
   Scene loaded;
   std::string error;
   CHECK(sceneFromJson(sceneToJson(scene, library), library, loaded, error));
   const SceneObject* found = loaded.find(id);
   CHECK((found != nullptr) && found->sculpt_mask.matches(*found->volume));
   if ((found != nullptr) && found->sculpt_mask.matches(*found->volume))
   {
      const glm::ivec3 sample(52, 32, 32);  // on the +x side
      CHECK(std::abs(static_cast<int>(found->sculpt_mask.at(sample)) - static_cast<int>(mask.at(sample))) <= 1);
   }
}
