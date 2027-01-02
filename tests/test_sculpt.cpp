#include <algorithm>
#include <cmath>
#include <filesystem>
#include <glm/geometric.hpp>
#include <memory>
#include <utility>
#include <vector>

#include "check.h"
#include "core/scenejson.h"
#include "core/sculpt.h"
#include "core/shadertoyexport.h"
#include "core/voxelcodec.h"
#include "sculpttesthelpers.h"

namespace
{
constexpr float ball_radius = 10.0f;
constexpr float cell = 0.5f;

/// \brief a ball of ball_radius around the origin, sampled like Convert to sculpt does
std::shared_ptr<const VoxelVolume> ballVolume()
{
   return sampledBall(ball_radius, 64, cell);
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

TEST_CASE(equal_sculpts_are_saved_once)
{
   NodeLibrary library;
   library.loadEmbedded();
   Scene scene;
   SceneObject ball = scene.makeGroup("Ball", *library.findOperation(BooleanMode::Union, "sharp"));
   ball.kind = SceneObject::Kind::Volume;
   ball.volume = ballVolume();
   scene.insert(ball, 0, 0);
   const auto one = sceneToJson(scene, library).dump().size();
   auto group = scene.makeGroup("Group", *library.findOperation(BooleanMode::Union, "sharp"));
   ball.id = scene.nextId();
   ball.transform.position = glm::vec3(50.0f, 0.0f, 0.0f);
   group.children.push_back(ball);
   scene.insert(group, 0, 1);
   const auto saved = sceneToJson(scene, library);
   CHECK(saved.dump().size() < one + one / 2);

   Scene loaded;
   std::string error;
   CHECK(sceneFromJson(saved, library, loaded, error));
   const SceneObject* copy = loaded.find(ball.id);
   CHECK((copy != nullptr) && copy->volume && savedWell(*ball.volume, *copy->volume));
   CHECK(sceneToJson(loaded, library).at("objects") == saved.at("objects"));
}

TEST_CASE(sculpts_of_older_files_still_load)
{
   const auto file = std::filesystem::path(SOURCE_FOLDER) / "tests/scenes/sculpt_ball.isoform";
   if (!std::filesystem::exists(file))
   {
      return;  // the browser build's tests have no access to the source folder
   }
   NodeLibrary library;
   library.loadEmbedded();
   Scene old;
   std::string error;
   CHECK(loadScene(file, library, old, error));
   Scene again;
   CHECK(sceneFromJson(sceneToJson(old, library), library, again, error));
   const auto& before = old.root().children;
   const auto& after = again.root().children;
   CHECK(!before.empty() && before.front().volume && (after.size() == before.size()));
   CHECK(before.front().volume->distances() == after.front().volume->distances());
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

TEST_CASE(sculpt_long_move_leaves_no_gap_for_rays)
{
   // pull a thin lump far out of the top of the ball: the space beside it was measured to the ball, so it read as far
   // from any surface, and rays stepping by those distances jumped over the lump and showed it cut off and broken
   const auto volume = ballVolume();
   sculpt::BrushSettings settings;
   settings.brush = sculpt::Brush::Move;
   settings.radius_mm = 3.0f;
   const glm::vec3 top(0.0f, 0.0f, ball_radius);
   const glm::vec3 drag(0.0f, 0.0f, 14.0f);
   sculpt::Stroke stroke(volume, settings);
   stroke.moveTo(top);
   for (int step = 1; step <= 10; ++step)
   {
      stroke.drag(drag * (static_cast<float>(step) / 10.0f));
   }
   stroke.finish();
   const VoxelVolume& after = *stroke.volume();
   const glm::vec3 middle = top + drag * 0.5f;
   CHECK(after.sample(middle) < 0.0f);
   // a point 5 mm beside the middle of the lump is at most 5 mm from its surface, whichever way it is read
   for (const glm::vec3& side : {glm::vec3(5.0f, 0.0f, 0.0f), glm::vec3(0.0f, -5.0f, 0.0f), glm::vec3(-3.5f, 3.5f, 0.0f)})
   {
      CHECK(after.sample(middle + side) < 5.0f);
   }
   // the surface itself stays where the drag put it
   CHECK(std::abs(after.sample(top + drag - glm::vec3(0.0f, 0.0f, 0.5f))) < 1.0f);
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

namespace
{
/// \brief a flat slab whose top is the plane Z = 0, sampled like Convert to sculpt does at 0.3 mm cells; the grid is whole bricks.
std::shared_ptr<const VoxelVolume> flatTop()
{
   constexpr float step = 0.3f;
   const glm::ivec3 size(96, 64, 48);
   const glm::vec3 origin(-14.4f, -9.6f, -6.0f);
   std::vector<float> values(static_cast<std::size_t>(size.x) * size.y * size.z);
   std::size_t i = 0;
   for (int z = 0; z < size.z; ++z)
   {
      for (int y = 0; y < size.y; ++y)
      {
         for (int x = 0; x < size.x; ++x)
         {
            values[i++] = origin.z + static_cast<float>(z) * step;
         }
      }
   }
   return std::make_shared<const VoxelVolume>(makeVoxelVolume(size, origin, step, values));
}

/// \brief runs the same stroke along the X axis three times and returns the result.
std::shared_ptr<const VoxelVolume> threeStrokes(std::shared_ptr<const VoxelVolume> volume, const sculpt::BrushSettings& settings)
{
   for (int i = 0; i < 3; ++i)
   {
      sculpt::Stroke stroke(volume, settings);
      for (float x = -9.0f; x <= 9.0f; x += 1.0f)
      {
         stroke.moveTo({x, 0.0f, 0.0f});
      }
      stroke.finish();
      volume = stroke.volume();
   }
   return volume;
}

/// \brief returns how high the surface stands above the point (x, y, 0).
float surfaceHeight(const VoxelVolume& volume, float x, float y)
{
   float lo = -3.0f;
   float hi = 8.0f;
   for (int i = 0; i < 40; ++i)
   {
      const float mid = 0.5f * (lo + hi);
      ((volume.sample({x, y, mid}) < 0.0f) ? lo : hi) = mid;
   }
   return 0.5f * (lo + hi);
}
}  // namespace

TEST_CASE(sculpt_smooth_rounds_off_a_clay_ridge)
{
   // #183: three full-strength Smooth strokes along a Clay Buildup ridge left it as it was
   sculpt::BrushSettings clay;
   clay.brush = sculpt::Brush::ClayBuildup;
   clay.radius_mm = 4.0f;
   clay.strength = 1.0f;
   const auto ridge = threeStrokes(flatTop(), clay);
   const float ridge_height = surfaceHeight(*ridge, 0.0f, 0.0f);
   CHECK(ridge_height > 0.5f);

   sculpt::BrushSettings smooth;
   smooth.brush = sculpt::Brush::Smooth;
   smooth.radius_mm = 5.0f;
   smooth.strength = 1.0f;
   const auto smoothed = threeStrokes(ridge, smooth);
   const float smoothed_height = surfaceHeight(*smoothed, 0.0f, 0.0f);
   // the ridge is clearly lower...
   CHECK(smoothed_height < 0.75f * ridge_height);
   // ...but still there: smoothing softens a shape, it does not erase it at once
   CHECK(smoothed_height > 0.3f * ridge_height);
   // the flat surface beside the brush stays where it was
   CHECK(std::abs(surfaceHeight(*smoothed, 0.0f, 8.0f)) < 0.02f);
   CHECK(std::abs(surfaceHeight(*smoothed, 0.0f, -8.0f)) < 0.02f);
}
