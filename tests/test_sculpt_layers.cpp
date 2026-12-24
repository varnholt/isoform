#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "core/scenejson.h"
#include "core/sculpt.h"
#include "core/sculptlayers.h"
#include "sculpttesthelpers.h"

namespace
{
constexpr float ball_radius = 10.0f;

std::shared_ptr<const VoxelVolume> layerBall()
{
   return sampledBall(ball_radius, 48, 0.5f);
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

// a user carves a deep groove into a layer, saves and opens the file again: the groove comes back as it was, not
// faint and grainy (#167)
TEST_CASE(sculpt_layer_with_deep_groove_survives_scene_file)
{
   std::shared_ptr<const VoxelVolume> volume = layerBall();
   SculptLayers layers;
   sculptlayers::add(layers, volume, "Groove");
   sculptlayers::prepareStroke(layers, volume);
   sculpt::BrushSettings settings;
   settings.brush = sculpt::Brush::Standard;
   settings.invert = true;
   settings.radius_mm = 4.0f;
   settings.strength = 1.0f;
   sculpt::Stroke stroke(volume, settings);
   for (int pass = 0; pass < 40; ++pass)
   {
      stroke.moveTo({-3.0f, 0.0f, ball_radius});
      stroke.moveTo({3.0f, 0.0f, ball_radius});
   }
   const auto before = volume;
   sculptlayers::recordStroke(layers, volume, *before, stroke.volume());
   const float depth = ball_radius - heightAtTop(*volume);
   // three cells deep: samples near the groove lie more than four cells from the base's surface, where the file used
   // to keep only coarse steps
   CHECK(depth > 3.0f * volume->cell_size);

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
   CHECK((found != nullptr) && found->volume && (found->volume->size == volume->size));
   if ((found == nullptr) || !found->volume || (found->volume->size != volume->size))
   {
      return;
   }
   // near the sculpted surface the loaded distances match to a fraction of a cell, so its shading looks the same
   float largest = 0.0f;
   for (int z = 0; z < volume->size.z; ++z)
   {
      for (int y = 0; y < volume->size.y; ++y)
      {
         for (int x = 0; x < volume->size.x; ++x)
         {
            const float original = volume->at({x, y, z});
            if (std::abs(original) <= 2.0f * volume->cell_size)
            {
               largest = std::max(largest, std::abs(original - found->volume->at({x, y, z})));
            }
         }
      }
   }
   CHECK(largest <= volume->cell_size / 100.0f);
}

// a user saves a plain sculpt and opens it again the next day: its distances come back exactly, also far from today's
// surface, so a deep stroke made after opening carves into the same shape as before saving, not a grainy one (#167)
TEST_CASE(sculpt_reopened_is_exact_far_from_the_surface)
{
   const auto ball = layerBall();
   NodeLibrary library;
   library.loadEmbedded();
   Scene scene;
   SceneObject object = scene.makeGroup("Ball", *library.findOperation(BooleanMode::Union, "sharp"));
   object.kind = SceneObject::Kind::Volume;
   object.volume = ball;
   const int id = scene.insert(object, 0, 0);
   Scene loaded;
   std::string error;
   CHECK(sceneFromJson(sceneToJson(scene, library), library, loaded, error));
   const SceneObject* found = loaded.find(id);
   CHECK((found != nullptr) && found->volume && (found->volume->size == ball->size));
   if ((found == nullptr) || !found->volume || (found->volume->size != ball->size))
   {
      return;
   }
   float largest = 0.0f;
   for (int z = 0; z < ball->size.z; ++z)
   {
      for (int y = 0; y < ball->size.y; ++y)
      {
         for (int x = 0; x < ball->size.x; ++x)
         {
            largest = std::max(largest, std::abs(ball->at({x, y, z}) - found->volume->at({x, y, z})));
         }
      }
   }
   CHECK(largest <= ball->cell_size / 256.0f);
}
