#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <memory>
#include <utility>
#include <vector>

#include "check.h"
#include "core/scenejson.h"
#include "core/sculpt.h"
#include "core/shadertoyexport.h"
#include "core/voxelcodec.h"

namespace
{
constexpr float ball_radius = 10.0f;
constexpr float cell = 0.5f;

/// \brief a ball of ball_radius around the origin, sampled like Convert to sculpt does
std::shared_ptr<const VoxelVolume> ballVolume()
{
   const glm::ivec3 size(64);
   const glm::vec3 origin(-16.0f);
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

/// \brief returns the largest difference between two volumes of the same grid, near the surface (within 4 cells) and
/// farther out.
std::pair<float, float> savedDifference(const VoxelVolume& a, const VoxelVolume& b)
{
   std::pair<float, float> largest{0.0f, 0.0f};
   for (int z = 0; z < a.size.z; ++z)
   {
      for (int y = 0; y < a.size.y; ++y)
      {
         for (int x = 0; x < a.size.x; ++x)
         {
            const float difference = std::abs(a.at({x, y, z}) - b.at({x, y, z}));
            float& slot = (std::abs(a.at({x, y, z})) <= 4.0f * a.cell_size) ? largest.first : largest.second;
            slot = std::max(slot, difference);
         }
      }
   }
   return largest;
}

/// \brief true when a saved and loaded volume is as close to the original as the file format promises.
bool savedWell(const VoxelVolume& original, const VoxelVolume& loaded)
{
   const auto [near_surface, far_out] = savedDifference(original, loaded);
   return (original.size == loaded.size) && (near_surface <= original.cell_size / 256.0f) && (far_out <= original.cell_size / 8.0f);
}

float largestDifference(const VoxelVolume& a, const VoxelVolume& b, const glm::vec3& center, float within, bool inside)
{
   float largest = 0.0f;
   for (int z = 0; z < a.size.z; ++z)
   {
      for (int y = 0; y < a.size.y; ++y)
      {
         for (int x = 0; x < a.size.x; ++x)
         {
            const glm::vec3 point = a.origin + glm::vec3(x, y, z) * a.cell_size;
            if ((glm::length(point - center) <= within) == inside)
            {
               largest = std::max(largest, std::abs(a.at({x, y, z}) - b.sample(point)));
            }
         }
      }
   }
   return largest;
}
}  // namespace

TEST_CASE(sculpt_volume_survives_save_and_load)
{
   const auto volume = ballVolume();
   const auto loaded = voxelcodec::decode(voxelcodec::encode(*volume), volume->size, volume->origin, volume->cell_size);
   CHECK(loaded.has_value());
   if (loaded)
   {
      CHECK(savedWell(*volume, *loaded));
   }
   // damaged data is refused instead of read
   std::string damaged = voxelcodec::encode(*volume);
   damaged.resize(damaged.size() / 2);
   CHECK(!voxelcodec::decode(damaged, volume->size, volume->origin, volume->cell_size).has_value());
}

TEST_CASE(sculpt_object_survives_scene_file)
{
   NodeLibrary library;
   library.loadEmbedded();
   Scene scene;
   SceneObject object = scene.makeGroup("Ball", *library.findOperation(BooleanMode::Union, "sharp"));
   object.kind = SceneObject::Kind::Volume;
   object.volume = ballVolume();
   object.transform.position = glm::vec3(5.0f, 6.0f, 7.0f);
   const int id = scene.insert(object, 0, 0);

   Scene loaded;
   std::string error;
   CHECK(sceneFromJson(sceneToJson(scene, library), library, loaded, error));
   const SceneObject* found = loaded.find(id);
   CHECK((found != nullptr) && (found->kind == SceneObject::Kind::Volume) && found->volume);
   if ((found != nullptr) && found->volume)
   {
      CHECK(found->transform.position == object.transform.position);
      CHECK(savedWell(*object.volume, *found->volume));
   }
}

TEST_CASE(sculpt_stroke_changes_only_the_brush_region)
{
   const auto volume = ballVolume();
   sculpt::BrushSettings settings;
   settings.brush = sculpt::Brush::Standard;
   settings.radius_mm = 3.0f;
   sculpt::Stroke stroke(volume, settings);
   const glm::vec3 top(0.0f, 0.0f, ball_radius);
   stroke.moveTo(top);
   stroke.moveTo(top + glm::vec3(2.0f, 0.0f, 0.0f));
   const VoxelVolume& after = *stroke.volume();
   CHECK(stroke.dabCount() > 1);
   // the surface rose at the stroke
   CHECK(after.sample(top) < volume->sample(top) - 0.05f);
   // nothing changed far from it; the repair of distances may reach a few cells past the brush
   const float reach = settings.radius_mm + 2.0f + 4.0f * cell;
   CHECK(largestDifference(*volume, after, top, reach, false) == 0.0f);
   // the volume before the stroke is untouched, so undo can keep it
   CHECK(volume->sample(top) == 0.0f);
}

TEST_CASE(sculpt_smooth_and_symmetry)
{
   const auto volume = ballVolume();
   sculpt::BrushSettings settings;
   settings.brush = sculpt::Brush::DamStandard;
   settings.radius_mm = 3.0f;
   settings.symmetry = glm::bvec3(true, false, false);
   const glm::vec3 side(ball_radius * 0.6f, 0.0f, ball_radius * 0.8f);
   sculpt::Stroke stroke(volume, settings);
   stroke.moveTo(side);
   const VoxelVolume& cut = *stroke.volume();
   // a crease on both sides of the X mirror plane
   CHECK(cut.sample(side) > 0.05f);
   CHECK(std::abs(cut.sample(side) - cut.sample(side * glm::vec3(-1.0f, 1.0f, 1.0f))) < 0.01f);

   settings.brush = sculpt::Brush::Smooth;
   settings.symmetry = glm::bvec3(false);
   settings.strength = 1.0f;
   sculpt::Stroke smooth(stroke.volume(), settings);
   for (int i = 0; i < 6; ++i)
   {
      smooth.moveTo(side);
      smooth.moveTo(side + glm::vec3(0.0f, 0.01f * (i + 1), 0.0f));
   }
   CHECK(std::abs(smooth.volume()->sample(side)) < std::abs(cut.sample(side)));
}

TEST_CASE(sculpt_objects_are_left_out_of_shadertoy_with_a_note)
{
   NodeLibrary library;
   library.loadEmbedded();
   Scene scene;
   SceneObject object = scene.makeGroup("Ball", *library.findOperation(BooleanMode::Union, "sharp"));
   object.kind = SceneObject::Kind::Volume;
   object.volume = ballVolume();
   scene.insert(object, 0, 0);
   const std::string code = exportShadertoy(scene, library, {});
   CHECK(code.find("sampler3D") == std::string::npos);
   CHECK(code.find("Left out: sculpt object \"Ball\"") != std::string::npos);
}

TEST_CASE(sculpt_long_move_pulls_a_broad_lump)
{
   // grab the top of the ball with a 3 mm brush and pull it up three brush radii
   const auto volume = ballVolume();
   sculpt::BrushSettings settings;
   settings.brush = sculpt::Brush::Move;
   settings.radius_mm = 3.0f;
   const glm::vec3 top(0.0f, 0.0f, ball_radius);
   const glm::vec3 drag(0.0f, 0.0f, 9.0f);
   sculpt::Stroke stroke(volume, settings);
   stroke.moveTo(top);
   stroke.drag(drag);
   const VoxelVolume& after = *stroke.volume();
   // the grabbed point follows the mouse, and the area half a radius around it comes along most of the way (the
   // falloff there is 0.56), instead of a thin horn
   CHECK(after.sample(top + drag - glm::vec3(0.0f, 0.0f, 0.5f)) < 0.0f);
   CHECK(after.sample(top + glm::vec3(1.5f, 0.0f, 4.5f)) < 0.0f);
   CHECK(after.sample(top + glm::vec3(0.0f, -1.5f, 4.5f)) < 0.0f);
   // the far side of the ball stays where it was
   CHECK(std::abs(after.sample({0.0f, 0.0f, -ball_radius})) < 0.01f);
}

TEST_CASE(sculpt_fast_stroke_builds_up_like_a_slow_one)
{
   // the same stroke over the top of the ball, once in small mouse moves and once in two jumps of many dabs each
   sculpt::BrushSettings settings;
   settings.radius_mm = 4.0f;
   const auto top = [](float x) { return glm::vec3(x, 0.0f, std::sqrt(ball_radius * ball_radius - x * x)); };
   sculpt::Stroke slow(ballVolume(), settings);
   for (float x = -6.0f; x <= 6.0f; x += 0.25f)
   {
      slow.moveTo(top(x));
   }
   sculpt::Stroke fast(ballVolume(), settings);
   fast.moveTo(top(-6.0f));
   fast.moveTo(top(0.0f));
   fast.moveTo(top(6.0f));
   CHECK(fast.dabCount() > 4);
   // the ridge rises evenly and about as high; dabs placed on the surface from before the jump would sit under the
   // clay the earlier ones added and build up in waves
   float lowest = 1e9f;
   float highest = -1e9f;
   for (float x = -4.0f; x <= 4.0f; x += 0.5f)
   {
      const glm::vec3 probe = top(x) + glm::vec3(0.0f, 0.0f, 0.5f);
      const float difference = fast.volume()->sample(probe) - slow.volume()->sample(probe);
      CHECK(std::abs(difference) < 0.045f);
      lowest = std::min(lowest, difference);
      highest = std::max(highest, difference);
   }
   CHECK(highest - lowest < 0.025f);
}
