#include "gpu/checks/boundschecks.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <glm/geometric.hpp>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#include "core/shadergenerator.h"
#include "gpu/gl.h"
#include "gpu/measuringprocesses.h"
#include "gpu/scenebounds.h"
#include "gpu/shaderprogram.h"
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

// samples mapSurface's object id at every grid point into a buffer
std::vector<float> sampleObjectIds(const GeneratedScene& scene, const DistanceGrid& grid)
{
   constexpr auto id_sampler_code = R"(
layout(local_size_x = 64) in;
layout(std430, binding = 1) writeonly buffer SampledIds
{
   float ids[];
};
uniform vec3 u_origin;
uniform float u_cell_size;
uniform ivec3 u_size;
void main()
{
   int index = int(gl_GlobalInvocationID.x);
   if (index >= u_size.x * u_size.y * u_size.z)
   {
      return;
   }
   ivec3 k = ivec3(index % u_size.x, (index / u_size.x) % u_size.y, index / (u_size.x * u_size.y));
   ids[index] = mapSurface(u_origin + vec3(k) * u_cell_size).object_id;
}
)";
   constexpr int group_size = 64;
   ShaderProgram program;
   std::string log;
   if (!program.buildCompute({"#version 450\n", scene.code, id_sampler_code}, log))
   {
      std::printf("culling: id sampler failed:\n%s\n", log.c_str());
      return {};
   }
   const auto count = static_cast<std::size_t>(grid.size.x) * static_cast<std::size_t>(grid.size.y) * static_cast<std::size_t>(grid.size.z);
   GLuint buffers[2] = {0, 0};
   glCreateBuffers(2, buffers);
   glNamedBufferData(
      buffers[0],
      static_cast<GLsizeiptr>(std::max<std::size_t>(scene.parameters.size(), 1) * sizeof(float)),
      scene.parameters.empty() ? nullptr : scene.parameters.data(),
      GL_DYNAMIC_DRAW
   );
   glNamedBufferData(buffers[1], static_cast<GLsizeiptr>(count * sizeof(float)), nullptr, GL_DYNAMIC_READ);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buffers[0]);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, buffers[1]);
   glProgramUniform3f(program.id(), program.uniformLocation("u_origin"), grid.origin.x, grid.origin.y, grid.origin.z);
   glProgramUniform1f(program.id(), program.uniformLocation("u_cell_size"), grid.cell_size);
   glProgramUniform3i(program.id(), program.uniformLocation("u_size"), grid.size.x, grid.size.y, grid.size.z);
   glUseProgram(program.id());
   glDispatchCompute(static_cast<GLuint>((count + group_size - 1) / group_size), 1, 1);
   glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
   std::vector<float> ids(count);
   glGetNamedBufferSubData(buffers[1], 0, static_cast<GLsizeiptr>(count * sizeof(float)), ids.data());
   glUseProgram(0);
   glDeleteBuffers(2, buffers);
   return ids;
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

bool checkMeasuringProcesses(const CheckContext& context)
{
   const auto& library = context.library;
   const Scene scene = cutterScene(library);
   SceneBounds here;
   here.measureAll(scene, library);

   MeasuringProcesses::shared().start(1);
   if (!MeasuringProcesses::shared().isAvailable())
   {
      std::printf("measuring processes: none started\n");
      return false;
   }
   SceneBounds elsewhere;
   const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
   while (!elsewhere.isComplete() && (std::chrono::steady_clock::now() < deadline))
   {
      elsewhere.update(scene, library, 1.0f);
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
   }
   const auto& expected = here.objectBounds();
   const auto& measured = elsewhere.objectBounds();
   bool same = elsewhere.isComplete() && MeasuringProcesses::shared().isAvailable() && (expected.size() == measured.size());
   for (const auto& [id, box] : expected)
   {
      const auto found = measured.find(id);
      same = same && (found != measured.end()) && (glm::distance(box.min, found->second.min) < value_tolerance_mm) &&
             (glm::distance(box.max, found->second.max) < value_tolerance_mm);
   }
   std::printf("measuring processes: %zu boxes, the same as measured here: %s\n", measured.size(), same ? "yes" : "no");
   return same;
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
}  // namespace gpucheck
