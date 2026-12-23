#include <glm/geometric.hpp>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "core/scenejson.h"
#include "core/sculpt.h"
#include "core/sculptpaint.h"

namespace
{
constexpr float ball_radius = 10.0f;

std::shared_ptr<const VoxelVolume> paintBall()
{
   const glm::ivec3 size(48);
   const glm::vec3 origin(-12.0f);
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

glm::ivec3 sampleAt(const VoxelVolume& volume, const glm::vec3& point)
{
   return glm::ivec3(glm::round((point - volume.origin) / volume.cell_size));
}
}  // namespace

// a user paints a stripe, keeps one spot masked, sculpts so the grid grows, and saves: the colour stays where it was
// painted, the masked spot keeps its old colour
TEST_CASE(sculpt_paint_stays_on_the_surface_through_growth_and_saving)
{
   std::shared_ptr<const VoxelVolume> volume = paintBall();
   const glm::vec3 red(0.8f, 0.1f, 0.1f);
   const glm::vec3 top(0.0f, 0.0f, ball_radius);
   const glm::vec3 masked_spot(4.0f, 0.0f, std::sqrt(ball_radius * ball_radius - 16.0f));

   sculptmask::Mask mask = sculptmask::Mask::matching(*volume);
   sculpt::BrushSettings small;
   small.radius_mm = 1.5f;
   small.strength = 1.0f;
   small.falloff = sculpt::Falloff::Flat;
   mask = sculptmask::painted(mask, *volume, small, masked_spot);

   sculpt::BrushSettings brush;
   brush.radius_mm = 3.0f;
   brush.strength = 1.0f;
   brush.falloff = sculpt::Falloff::Flat;
   sculptpaint::Paint paint;
   sculptpaint::PaintStroke stroke(volume, brush, red);
   stroke.moveTo(paint, {-4.0f, 0.0f, top.z}, mask);
   stroke.moveTo(paint, {4.0f, 0.0f, top.z}, mask);
   const std::uint32_t at_top = paint.at(sampleAt(*volume, top));
   CHECK(sculptpaint::cover(at_top) > 0.95f);
   CHECK(glm::length(sculptpaint::color(at_top) - red) < 0.02f);
   CHECK(sculptpaint::cover(paint.at(sampleAt(*volume, masked_spot))) < 0.05f);

   // a stroke on the far side grows the grid downward; the paint moves with it
   NodeLibrary library;
   library.loadEmbedded();
   Scene scene;
   SceneObject object = scene.makeGroup("Ball", *library.findOperation(BooleanMode::Union, "sharp"));
   object.kind = SceneObject::Kind::Volume;
   object.volume = volume;
   object.sculpt_paint = paint;
   sculpt::BrushSettings clay;
   clay.brush = sculpt::Brush::ClayBuildup;
   clay.radius_mm = 3.0f;
   clay.strength = 1.0f;
   sculpt::Stroke grow(volume, clay);
   for (int pass = 0; pass < 4; ++pass)
   {
      grow.moveTo({0.0f, 0.0f, -ball_radius});
      grow.moveTo({0.0f, 2.0f, -ball_radius});
   }
   sculpt::commitStroke(object, *volume, grow.volume());
   CHECK(object.volume->size.z > volume->size.z);
   CHECK(sculptpaint::cover(object.sculpt_paint.at(sampleAt(*object.volume, top))) > 0.95f);

   const int id = scene.insert(object, 0, 0);
   Scene loaded;
   std::string error;
   CHECK(sceneFromJson(sceneToJson(scene, library), library, loaded, error));
   const SceneObject* found = loaded.find(id);
   CHECK((found != nullptr) && found->sculpt_paint.matches(*found->volume));
   if ((found != nullptr) && found->sculpt_paint.matches(*found->volume))
   {
      const std::uint32_t saved = found->sculpt_paint.at(sampleAt(*found->volume, top));
      CHECK(glm::length(sculptpaint::color(saved) - red) < 0.02f);
   }
}
