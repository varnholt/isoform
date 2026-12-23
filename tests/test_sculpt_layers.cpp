#include <glm/geometric.hpp>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "core/scenejson.h"
#include "core/sculpt.h"
#include "core/sculptlayers.h"

namespace
{
constexpr float ball_radius = 10.0f;

std::shared_ptr<const VoxelVolume> layerBall()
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

/// \brief sculpts a bump on top of the ball into the active layer, as the editor does; the bump grows the grid upward.
void sculptBump(SculptLayers& layers, std::shared_ptr<const VoxelVolume>& volume)
{
   sculptlayers::prepareStroke(layers, volume);
   sculpt::BrushSettings settings;
   settings.brush = sculpt::Brush::ClayBuildup;
   settings.radius_mm = 3.0f;
   settings.strength = 1.0f;
   sculpt::Stroke stroke(volume, settings);
   for (int pass = 0; pass < 4; ++pass)
   {
      stroke.moveTo({-2.0f, 0.0f, ball_radius});
      stroke.moveTo({2.0f, 0.0f, ball_radius});
   }
   const auto before = volume;
   sculptlayers::recordStroke(layers, volume, *before, stroke.volume());
}

float heightAtTop(const VoxelVolume& volume)
{
   return ball_radius - volume.sample({0.0f, 0.0f, ball_radius});
}
}  // namespace

// a user hides, weakens and saves a layer: hiding gives back the sculpt without it, the strength scales the change,
// and the scene file keeps both
TEST_CASE(sculpt_layer_shows_hides_and_scales_its_strokes)
{
   std::shared_ptr<const VoxelVolume> volume = layerBall();
   SculptLayers layers;
   sculptlayers::add(layers, volume, "Bump");
   sculptBump(layers, volume);
   const float full = heightAtTop(*volume);
   CHECK(full > 1.0f);
   CHECK(volume->size.z > 48);  // the bump grew the grid, and the layer grew with it

   sculptlayers::setVisible(layers, volume, 0, false);
   CHECK(std::abs(heightAtTop(*volume) - ball_radius) < 0.01f);
   CHECK(std::abs(volume->sample({0.0f, 0.0f, ball_radius})) < 0.01f);

   sculptlayers::setVisible(layers, volume, 0, true);
   sculptlayers::setStrength(layers, volume, 0, 0.5f);
   const float half = heightAtTop(*volume);
   CHECK((half > ball_radius + 0.3f * (full - ball_radius)) && (half < ball_radius + 0.7f * (full - ball_radius)));

   NodeLibrary library;
   library.loadEmbedded();
   Scene scene;
   SceneObject object = scene.makeGroup("Ball", *library.findOperation(BooleanMode::Union, "sharp"));
   object.kind = SceneObject::Kind::Volume;
   object.volume = volume;
   object.sculpt_layers = layers;
   const int id = scene.insert(object, 0, 0);
   Scene loaded;
   std::string error;
   CHECK(sceneFromJson(sceneToJson(scene, library), library, loaded, error));
   const SceneObject* found = loaded.find(id);
   CHECK((found != nullptr) && (found->sculpt_layers.layers.size() == 1));
   if ((found != nullptr) && (found->sculpt_layers.layers.size() == 1))
   {
      CHECK(found->sculpt_layers.layers[0].name == "Bump");
      CHECK(std::abs(heightAtTop(*found->volume) - half) < 0.05f);
   }

   // merging keeps the look and leaves a plain sculpt
   sculptlayers::merge(layers, volume, 0);
   CHECK(layers.layers.empty() && !layers.base);
   CHECK(std::abs(heightAtTop(*volume) - half) < 0.01f);
}
