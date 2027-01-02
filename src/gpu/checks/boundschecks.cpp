#include "gpu/checks/boundschecks.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <limits>
#include <string>
#include <vector>

#include "core/partobject.h"
#include "core/scatter.h"
#include "core/shadergenerator.h"
#include "gpu/gl.h"
#include "gpu/scenebounds.h"
#include "gpu/volumesampler.h"

namespace gpucheck
{
namespace
{
// culling checks: far-away cutters and a grid around everything
constexpr float far_offset_mm = 150.0f;
constexpr float side_offset_mm = 90.0f;
constexpr float small_radius_mm = 8.0f;
constexpr float comparison_cell_mm = 1.0f;
constexpr float near_surface_mm = 2.0f;  // distances and ids must match exactly within this band
constexpr float value_tolerance_mm = 1e-3f;
// cutter bounds check: balls of this radius, cutters much larger
constexpr float cutter_ball_radius_mm = 10.0f;
constexpr float cutter_far_radius_mm = 60.0f;
constexpr float cutter_group_offset_mm = 40.0f;
constexpr float cutter_bounds_slack_mm = 2.0f;
constexpr float cutter_floor_depth_mm = 500.0f;

// An upper bound on every sample's distance to the surface: the length of a path through the grid to the nearest sample
// next to a sign change, plus one cell, as the surface lies between two samples of different sign. Field values above it
// both it and the plain field would let rays skip the surface; values between the two are allowed, e.g. where a box
// stands in for a distance that Twist shrank.
std::vector<float> surfaceDistanceCeiling(const DistanceGrid& grid)
{
   const auto size = grid.size;
   const auto index = [&](int x, int y, int z)
   { return (static_cast<std::size_t>(z) * size.y + static_cast<std::size_t>(y)) * size.x + static_cast<std::size_t>(x); };
   const auto inside = [&](int x, int y, int z)
   { return (x >= 0) && (y >= 0) && (z >= 0) && (x < size.x) && (y < size.y) && (z < size.z); };

   std::vector<float> path(grid.values.size(), std::numeric_limits<float>::max());
   for (int z = 0; z < size.z; ++z)
   {
      for (int y = 0; y < size.y; ++y)
      {
         for (int x = 0; x < size.x; ++x)
         {
            const bool positive = grid.at(x, y, z) > 0.0f;
            for (const auto& step : {glm::ivec3(1, 0, 0), glm::ivec3(0, 1, 0), glm::ivec3(0, 0, 1)})
            {
               const auto n = glm::ivec3(x, y, z) + step;
               if (inside(n.x, n.y, n.z) && ((grid.at(n.x, n.y, n.z) > 0.0f) != positive))
               {
                  path[index(x, y, z)] = 0.0f;
                  path[index(n.x, n.y, n.z)] = 0.0f;
               }
            }
         }
      }
   }

   // two sweeps over the 26 neighbours, the half already visited in each direction
   std::vector<glm::ivec3> earlier;
   for (int dz = -1; dz <= 1; ++dz)
   {
      for (int dy = -1; dy <= 1; ++dy)
      {
         for (int dx = -1; dx <= 1; ++dx)
         {
            if ((dz < 0) || ((dz == 0) && (dy < 0)) || ((dz == 0) && (dy == 0) && (dx < 0)))
            {
               earlier.emplace_back(dx, dy, dz);
            }
         }
      }
   }
   const auto relax = [&](int x, int y, int z, int sign)
   {
      auto& value = path[index(x, y, z)];
      for (const auto& offset : earlier)
      {
         const auto n = glm::ivec3(x, y, z) + sign * offset;
         if (inside(n.x, n.y, n.z))
         {
            value = std::min(value, path[index(n.x, n.y, n.z)] + glm::length(glm::vec3(offset)));
         }
      }
   };
   for (int z = 0; z < size.z; ++z)
   {
      for (int y = 0; y < size.y; ++y)
      {
         for (int x = 0; x < size.x; ++x)
         {
            relax(x, y, z, 1);
         }
      }
   }
   for (int z = size.z - 1; z >= 0; --z)
   {
      for (int y = size.y - 1; y >= 0; --y)
      {
         for (int x = size.x - 1; x >= 0; --x)
         {
            relax(x, y, z, -1);
         }
      }
   }
   for (auto& value : path)
   {
      value = (value + 1.0f) * grid.cell_size;
   }
   return path;
}

// samples mapSurface's object id at every grid point
std::vector<float> sampleObjectIds(const GeneratedScene& scene, const DistanceGrid& grid)
{
   VolumeSampler sampler;
   std::string error;
   auto ids = grid;
   if (!sampler.initialize(error) || !sampler.sampleObjectIds(scene, ids, error))
   {
      std::printf("culling: id sampler failed:\n%s\n", error.c_str());
      return {};
   }
   return ids.values;
}

// adds a far subtracted sphere, a group whose intersecting cutter is far away and a far added sphere to the test scene
Scene cullingScene(const TestScene& test, const NodeLibrary& library)
{
   auto scene = test.scene;
   const auto& sphere_type = requireType(library, "sphere");
   const auto add_sphere = [&](const char* operation, const glm::vec3& position, int parent)
   {
      auto sphere = scene.makeShape(sphere_type, requireType(library, operation));
      setValue(sphere.shape, sphere_type, "radius", glm::vec3(small_radius_mm, 0.0f, 0.0f));
      sphere.transform.position = position;
      scene.insert(sphere, parent, static_cast<int>(scene.find(parent)->children.size()));
   };
   add_sphere("subtract_smooth", {far_offset_mm, 0.0f, 12.0f}, 0);
   const auto group =
      scene.insert(scene.makeGroup("Clipped", requireType(library, "union")), 0, static_cast<int>(scene.root().children.size()));
   add_sphere("union", {0.0f, side_offset_mm, 10.0f}, group);
   add_sphere("intersect", {-far_offset_mm, side_offset_mm, 10.0f}, group);
   add_sphere("union", {0.0f, -side_offset_mm, 10.0f}, 0);
   return scene;
}

// a ball with big cutters (a subtracted sphere and half space), a ball clipped by a large sphere, and a floor (an
// added half space) that keeps the scene as a whole from being measured, so its box is built from its members' boxes
Scene cutterScene(const NodeLibrary& library)
{
   Scene scene;
   const auto add = [&](const char* shape, const char* operation, const glm::vec3& position, float radius, int parent)
   {
      const auto& type = requireType(library, shape);
      auto object = scene.makeShape(type, requireType(library, operation));
      if (radius > 0.0f)
      {
         setValue(object.shape, type, "radius", glm::vec3(radius, 0.0f, 0.0f));
      }
      object.transform.position = position;
      scene.insert(object, parent, static_cast<int>(scene.find(parent)->children.size()));
   };
   add("sphere", "union", {0.0f, 0.0f, 0.0f}, cutter_ball_radius_mm, 0);
   add("sphere", "subtract", {cutter_far_radius_mm, 0.0f, 0.0f}, cutter_far_radius_mm, 0);
   add("half_space", "subtract", {0.0f, 0.0f, -cutter_ball_radius_mm}, 0.0f, 0);
   const auto group =
      scene.insert(scene.makeGroup("Clipped", requireType(library, "union")), 0, static_cast<int>(scene.root().children.size()));
   add("sphere", "union", {0.0f, cutter_group_offset_mm, 0.0f}, cutter_ball_radius_mm, group);
   add("sphere", "intersect", {0.0f, cutter_group_offset_mm, 0.0f}, cutter_far_radius_mm, group);
   add("half_space", "union", {0.0f, 0.0f, -cutter_floor_depth_mm}, 0.0f, 0);
   return scene;
}
}  // namespace

bool checkUnionBounds(const CheckContext& context)
{
   const auto& library = context.library;

   Scene scene;
   const auto& sphere = requireType(library, "sphere");
   const auto& add = requireType(library, "union");
   const auto a = scene.insert(scene.makeShape(sphere, add), 0, 0);
   const auto b = scene.insert(scene.makeShape(sphere, add), 0, 1);
   SceneBounds bounds;
   for (float x : {51.0f, -72.0f})
   {
      scene.find(b)->transform.position.x = x;
      bounds.measureAll(scene, library);
      const auto left = bounds.boundsOf(a);
      const auto right = bounds.boundsOf(b);
      const auto whole = bounds.sceneBounds();
      if (!left || !right || !whole || whole->min != glm::min(left->min, right->min) || whole->max != glm::max(left->max, right->max) ||
          whole->min.x > x || whole->max.x < x)
      {
         return false;
      }
   }
   scene.find(b)->visible = false;
   bounds.measureAll(scene, library);
   const auto only = bounds.boundsOf(a);
   const auto whole = bounds.sceneBounds();
   return only && whole && !bounds.boundsOf(b) && only->min == whole->min && only->max == whole->max;
}

bool checkBoundsAfterMove(const CheckContext& context)
{
   const auto& library = context.library;

   Scene scene;
   const auto& sphere = requireType(library, "sphere");
   const auto& add = requireType(library, "union");
   const auto group = scene.insert(scene.makeGroup("Group", add), 0, 0);
   const auto still = scene.insert(scene.makeShape(sphere, add), group, 0);
   const auto moved = scene.insert(scene.makeShape(sphere, add), group, 1);
   const auto apart = scene.insert(scene.makeShape(sphere, add), 0, 1);
   scene.find(moved)->transform.position.x = 40.0f;
   scene.find(apart)->transform.position.x = -40.0f;
   SceneBounds bounds;
   bounds.measureAll(scene, library);

   // the user drags one sphere before the boxes are measured again
   scene.find(moved)->transform.position.z = 25.0f;
   const ObjectBoundsMap current = bounds.currentBounds(scene, library);
   const bool kept = current.contains(still) && current.contains(apart);
   const bool dropped = !current.contains(moved) && !current.contains(group);
   std::printf("bounds after a move: others kept %s, moved and its group dropped %s\n", kept ? "yes" : "no", dropped ? "yes" : "no");
   return kept && dropped;
}

// a posed skeleton (the timeline turns its balls) is measured again, so culling never cuts off a swung limb (#163)
// a ring reaching out of the first search cube, with nothing near its centre, is still found by the larger cubes
bool checkBoundsAroundGap(const CheckContext& context)
{
   constexpr float ring_radius_mm = 1000.0f;
   constexpr float tube_radius_mm = 100.0f;
   const auto& library = context.library;
   Scene scene;
   const auto& torus = requireType(library, "torus");
   auto ring = scene.makeShape(torus, requireType(library, "union"));
   setValue(ring.shape, torus, "radius1", glm::vec3(ring_radius_mm, 0.0f, 0.0f));
   setValue(ring.shape, torus, "radius2", glm::vec3(tube_radius_mm, 0.0f, 0.0f));
   scene.insert(std::move(ring), 0, 0);
   SceneBounds bounds;
   bounds.measureAll(scene, library);
   const auto box = bounds.sceneBounds();
   const bool found = box && (box->max.x >= ring_radius_mm) && (box->min.x <= -ring_radius_mm);
   std::printf("bounds around a gap: ring found %s\n", found ? "yes" : "no");
   return found;
}

// a twisted and bent rod keeps its box when it stands where the first search cube ends
bool checkBoundsOfFarBend(const CheckContext& context)
{
   constexpr float height_mm = 1006.0f;
   constexpr float length_mm = 300.0f;
   constexpr float max_size_mm = 400.0f;
   const auto& library = context.library;
   Scene scene;
   const auto& add = requireType(library, "union");
   const auto& bend = requireType(library, "bend");
   const auto& twist = requireType(library, "twist");
   auto bent = scene.makeGroup("Bent", add);
   bent.transform.position.z = height_mm;
   bent.modifiers.push_back(NodeInstance::fromType(bend));
   setValue(bent.modifiers.back(), bend, "span", glm::vec3(length_mm, 0.0f, 0.0f));
   auto twisted = scene.makeGroup("Twisted", add);
   twisted.transform.rotation_degrees.y = 90.0f;
   twisted.modifiers.push_back(NodeInstance::fromType(twist));
   setValue(twisted.modifiers.back(), twist, "height", glm::vec3(length_mm, 0.0f, 0.0f));
   auto rod = scene.makeShape(requireType(library, "skeleton"), add);
   rod.shape.balls = {
      {{0.0f, 0.0f, 10.0f}, 10.0f, -1},
      {{0.0f, 0.0f, length_mm}, 10.0f, 0},
   };
   rod.transform.position.x = 12.0f;
   const auto bent_id = scene.insert(std::move(bent), 0, 0);
   const auto twisted_id = scene.insert(std::move(twisted), bent_id, 0);
   scene.insert(std::move(rod), twisted_id, 0);
   SceneBounds bounds;
   bounds.measureAll(scene, library);
   const auto box = bounds.sceneBounds();
   const auto size = box ? box->max - box->min : glm::vec3(0.0f);
   const bool found = box && (size.x > 0.5f * length_mm) && (std::max({size.x, size.y, size.z}) < max_size_mm);
   std::printf("bounds of a far bend: %.1f x %.1f x %.1f mm, found %s\n", size.x, size.y, size.z, found ? "yes" : "no");
   return found;
}

bool checkReliefSides(const CheckContext& context)
{
   constexpr float strength_mm = 2.0f;
   constexpr float slack_mm = 0.4f;
   const auto& library = context.library;
   const auto& displacement = requireType(library, "pattern_displacement");
   const auto measure = [&](float strength, bool on_group)
   {
      Scene scene;
      const auto& add = requireType(library, "union");
      auto plate = scene.makeShape(requireType(library, "chamfer_box"), add);
      applyRelief(plate, requireType(library, "tread_plate"), library);
      setValue(plate.modifiers.back(), displacement, "strength", glm::vec3(strength, 0.0f, 0.0f));
      auto group = scene.makeGroup("Group", add);
      if (on_group)
      {
         group.modifiers = std::move(plate.modifiers);
         plate.modifiers.clear();
      }
      const auto group_id = scene.insert(std::move(group), 0, 0);
      scene.insert(std::move(plate), group_id, 0);
      SceneBounds bounds;
      bounds.measureAll(scene, library);
      return bounds.sceneBounds();
   };
   bool passed = true;
   for (const bool on_group : {false, true})
   {
      const auto plain = measure(0.0f, on_group);
      const auto raised = measure(strength_mm, on_group);
      if (!plain || !raised)
      {
         return false;
      }
      const auto below = plain->min - raised->min;
      const auto above = raised->max - plain->max;
      std::printf(
         "relief on a %s: grows %.2f %.2f %.2f below, %.2f %.2f %.2f above\n",
         on_group ? "group" : "plate",
         below.x,
         below.y,
         below.z,
         above.x,
         above.y,
         above.z
      );
      // relief makes the measured box a little looser on every side, so the top is compared with the other sides
      const auto [least, most] = std::minmax({below.x, below.y, below.z, above.x, above.y});
      passed = passed && (most - least < slack_mm) && (most < 0.5f * strength_mm) && (std::abs(above.z - most - strength_mm) < slack_mm);
   }
   return passed;
}

bool checkBoundsAfterPose(const CheckContext& context)
{
   constexpr float arm_length_mm = 50.0f;
   constexpr float swung_reach_mm = 40.0f;
   const auto& library = context.library;
   Scene scene;
   auto object = scene.makeShape(requireType(library, "skeleton"), requireType(library, "union"));
   object.shape.balls = {
      {{0.0f, 0.0f, 0.0f}, 10.0f, -1},
      {{0.0f, 0.0f, arm_length_mm}, 6.0f, 0},
   };
   const auto arm = scene.insert(object, 0, 0);
   SceneBounds bounds;
   bounds.measureAll(scene, library);

   // the timeline turns the root ball, which swings the arm from pointing up to pointing sideways
   scene.find(arm)->shape.balls[0].rotation_degrees.x = 90.0f;
   const bool dropped = !bounds.currentBounds(scene, library).contains(arm);
   bounds.measureAll(scene, library);
   const auto box = bounds.boundsOf(arm);
   const bool swung = box.has_value() && (std::max(-box->min.y, box->max.y) > swung_reach_mm) && (box->max.z < swung_reach_mm);
   std::printf("bounds after a pose: stale box dropped %s, new box follows the arm %s\n", dropped ? "yes" : "no", swung ? "yes" : "no");
   return dropped && swung;
}

// an opened scene shows how many of its objects are measured while the viewport waits for them (#168)
bool checkMeasuringProgress(const CheckContext& context)
{
   constexpr int object_count = 3;
   const auto& library = context.library;
   Scene scene;
   for (int i = 0; i < object_count; ++i)
   {
      const auto id = scene.insert(scene.makeShape(requireType(library, "sphere"), requireType(library, "union")), 0, i);
      scene.find(id)->transform.position.x = static_cast<float>(i) * 30.0f;
   }
   SceneBounds bounds;
   bounds.update(scene, library, 0.0f);
   const auto started = bounds.progress();
   bounds.measureAll(scene, library);
   const auto done = bounds.progress();
   const bool counted = (started.total == object_count) && (started.measured < object_count) && (done.total == object_count) &&
                        (done.measured == object_count);
   std::printf(
      "measuring progress: %d of %d after the first step, %d of %d at the end (%s)\n",
      started.measured,
      started.total,
      done.measured,
      done.total,
      counted ? "right" : "wrong"
   );
   return counted;
}

// what only cuts must never make the scene's box bigger
bool checkCutterBounds(const CheckContext& context)
{
   const auto& library = context.library;

   std::string error;
   if (!loadGlFunctions(error))
   {
      std::printf("cutter bounds: initialize failed:\n%s\n", error.c_str());
      return false;
   }
   SceneBounds bounds;
   bounds.measureAll(cutterScene(library), library);
   const auto box = bounds.sceneBounds();
   const auto reach = cutter_ball_radius_mm + cutter_bounds_slack_mm;
   const auto held = box.has_value() && glm::all(glm::greaterThanEqual(box->min, glm::vec3(-reach))) &&
                     glm::all(glm::lessThanEqual(box->max, glm::vec3(reach, cutter_group_offset_mm + reach, reach)));
   std::printf("cutter bounds: cutters left out of the scene box: %s\n", held ? "yes" : "no");
   bounds.update(Scene(), library, 0.0f);
   const bool empty = bounds.isComplete() && !bounds.sceneBounds() && bounds.objectBounds().empty();
   std::printf("empty bounds: complete immediately with no stale boxes: %s\n", empty ? "yes" : "no");
   return held && empty;
}

bool checkCulling(const CheckContext& context)
{
   const auto& test = context.test;
   const auto& library = context.library;

   VolumeSampler sampler;
   std::string error;
   if (!sampler.initialize(error))
   {
      std::printf("culling: initialize failed:\n%s\n", error.c_str());
      return false;
   }
   const auto scene = cullingScene(test, library);
   SceneBounds bounds;
   const auto start = std::chrono::steady_clock::now();
   bounds.measureAll(scene, library);
   const auto milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
   std::printf("culling: measured %zu objects in %.1f ms\n", bounds.objectBounds().size(), milliseconds);

   const auto plain = generateSceneCode(scene, library, ParameterBinding::Live);
   const auto culled = generateSceneCode(scene, library, ParameterBinding::Live, &bounds.objectBounds());
   DistanceGrid reference;
   reference.cell_size = comparison_cell_mm;
   reference.origin = glm::vec3(-far_offset_mm - 2.0f * small_radius_mm, -side_offset_mm - 2.0f * small_radius_mm, -small_radius_mm);
   reference.size = glm::ivec3((-2.0f * reference.origin) / comparison_cell_mm) + 1;
   reference.size.z = static_cast<int>(4.0f * twist_height_mm / comparison_cell_mm);
   auto skipped = reference;
   if (!sampler.sample(plain, reference, error) || !sampler.sample(culled, skipped, error))
   {
      std::printf("culling: sampling failed:\n%s\n", error.c_str());
      return false;
   }
   const auto plain_ids = sampleObjectIds(plain, reference);
   const auto culled_ids = sampleObjectIds(culled, reference);
   if (plain_ids.empty() || culled_ids.empty())
   {
      return false;
   }

   const auto ceiling = surfaceDistanceCeiling(reference);
   std::size_t sign_changes = 0;
   std::size_t value_changes = 0;
   std::size_t id_changes = 0;
   std::size_t near_samples = 0;
   std::size_t overshooting_values = 0;
   for (std::size_t i = 0; i < reference.values.size(); ++i)
   {
      const auto a = reference.values[i];
      const auto b = skipped.values[i];
      sign_changes += ((a > 0.0f) != (b > 0.0f)) ? 1 : 0;
      overshooting_values += (b > std::max(a, ceiling[i]) + value_tolerance_mm) ? 1 : 0;
      if (std::abs(a) < near_surface_mm)
      {
         ++near_samples;
         value_changes += (std::abs(a - b) > value_tolerance_mm) ? 1 : 0;
         id_changes += (plain_ids[i] != culled_ids[i]) ? 1 : 0;
      }
   }
   std::printf(
      "culling: %zu samples, %zu near the surface; sign changes %zu, near-surface distance changes %zu, id changes %zu, "
      "values above the plain field and the distance to the surface %zu\n",
      reference.values.size(),
      near_samples,
      sign_changes,
      value_changes,
      id_changes,
      overshooting_values
   );
   return (sign_changes == 0) && (value_changes == 0) && (id_changes == 0) && (overshooting_values == 0) && (near_samples > 0);
}

// A Scatter Field only looks at the copies near a point, so its distance must never be larger than the way to the surface:
// from sparse fields to ones so dense that the copies have to be drawn smaller, tilted, on hills with a gap in the ground.
bool checkFieldDistances(const CheckContext& context)
{
   const auto& library = context.library;
   const NodeType* add = library.findOperation(BooleanMode::Union, "sharp");
   Scene scene;
   const int ball = scene.insert(scene.makeShape(*library.find("sphere"), *add), 0, 0);
   const int block = scene.insert(scene.makeShape(*library.find("box"), *add), 0, 1);
   setValue(scene.find(ball)->shape, *library.find("sphere"), "radius", glm::vec3(3.0f));
   const NodeType& box = *library.find("box");
   setValue(scene.find(block)->shape, box, "box_length", glm::vec3(9.0f));
   setValue(scene.find(block)->shape, box, "width", glm::vec3(3.0f));
   setValue(scene.find(block)->shape, box, "height", glm::vec3(4.0f));

   scatter::Field field;
   field.originals.push_back({ball, glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, 3.0f))});
   field.originals.push_back({block, scene.find(block)->transform.toParent()});
   field.room = glm::vec2(5.0f, 6.0f);
   field.ground = HeightGrid{.columns = 17, .rows = 17, .origin = glm::vec2(-40.0f), .spacing = glm::vec2(5.0f), .heights = {}};
   for (int i = 0; i < 17 * 17; ++i)
   {
      const float height = 6.0f * std::sin(0.8f * static_cast<float>(i % 17)) * std::cos(0.6f * static_cast<float>(i / 17));
      field.ground.heights.push_back((i == 100) ? HeightGrid::no_ground : height);
   }
   scatter::Settings settings;
   settings.area = {.shape = scatter::AreaShape::Circle, .center = glm::vec2(0.0f), .size = glm::vec2(80.0f), .soft_edge_mm = 15.0f};
   settings.min_size = 0.5f;
   settings.max_size = 1.5f;
   settings.tilt_degrees = 60.0f;

   VolumeSampler sampler;
   std::string error;
   auto safe = sampler.initialize(error);
   for (const float density : {5.0f, 60.0f, 400.0f, 4000.0f})
   {
      field.density = density;
      Scene alone = scene;
      const int id = scatter::insertField(alone, field, settings, *add, library);
      alone.remove(ball);
      alone.remove(block);
      DistanceGrid grid;
      grid.cell_size = comparison_cell_mm;
      grid.origin = glm::vec3(-60.0f, -60.0f, -20.0f);
      grid.size = glm::ivec3(glm::vec3(120.0f, 120.0f, 50.0f) / comparison_cell_mm) + 1;
      if (!safe || (id == 0) || !sampler.sample(generateSceneCode(alone, library, ParameterBinding::Live), grid, error))
      {
         std::printf("field distances: sampling failed:\n%s\n", error.c_str());
         return false;
      }
      const auto ceiling = surfaceDistanceCeiling(grid);
      std::size_t inside = 0;
      std::size_t overshooting = 0;
      for (std::size_t i = 0; i < grid.values.size(); ++i)
      {
         inside += (grid.values[i] < 0.0f) ? 1 : 0;
         overshooting += (grid.values[i] > ceiling[i] + value_tolerance_mm) ? 1 : 0;
      }
      std::printf("field distances: %.0f per 100 x 100 mm, %zu samples inside, %zu too large\n", density, inside, overshooting);
      safe = safe && (inside > 0) && (overshooting == 0);
   }
   return safe;
}
}  // namespace gpucheck
