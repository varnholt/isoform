#include "gpu/checks/meshchecks.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "core/marchingtetrahedra.h"
#include "core/outlinecurve.h"
#include "core/remesh.h"
#include "core/retopology.h"
#include "core/samplingregion.h"
#include "core/shadergenerator.h"
#include "core/skeleton.h"
#include "gpu/volumesampler.h"

namespace gpucheck
{
namespace
{
constexpr float mesh_cell_size_mm = 0.5f;
constexpr int large_grid_samples = 512;
constexpr float search_half_extent_mm = 200.0f;
// the twisted test scene is about 85 mm across; a box much larger means the twist's halo was taken for surface
constexpr float twist_search_half_extent_mm = 2000.0f;
constexpr float twisted_scene_max_size_mm = 120.0f;
constexpr float reference_cell_mm = 1.0f;
constexpr float reference_half_extent_mm = 100.0f;
// outline check: a U of this size, extruded this high
constexpr float outline_size_mm = 30.0f;
constexpr float outline_height_mm = 10.0f;
constexpr float outline_convex_rounding_mm = 6.0f;
constexpr float outline_concave_rounding_mm = 4.0f;
constexpr float outline_tolerance_mm = 1e-3f;
}  // namespace

bool checkVolumeSlabs(const CheckContext& context)
{
   (void)context;
   VolumeSampler sampler;
   std::string error;
   GeneratedScene plane;
   plane.code = "float map(vec3 p) { return p.z; }\n";
   DistanceGrid grid;
   grid.origin = glm::vec3(0, 0, -7);
   grid.cell_size = 0.5f;
   grid.size = {256, 256, 131};
   if (!sampler.initialize(error) || !sampler.sample(plane, grid, error))
   {
      std::printf("slab sampling failed: %s\n", error.c_str());
      return false;
   }
   for (int z = 0; z < grid.size.z; ++z)
   {
      if (grid.at(0, 0, z) != grid.origin.z + z * grid.cell_size)
      {
         std::printf("wrong sample at layer %d\n", z);
         return false;
      }
   }
   return true;
}

bool checkMesh(const CheckContext& context)
{
   const auto& test = context.test;
   const auto& library = context.library;

   VolumeSampler sampler;
   std::string error;
   if (!sampler.initialize(error))
   {
      std::printf("mesh: initialize failed:\n%s\n", error.c_str());
      return false;
   }

   const auto generated = generateSceneCode(test.scene, library, ParameterBinding::Live);
   const Bounds search{glm::vec3(-search_half_extent_mm), glm::vec3(search_half_extent_mm)};
   const auto bounds = sampler.findBounds(generated, search, error);
   if (!bounds)
   {
      std::printf("mesh: no bounds found%s%s\n", error.empty() ? "" : ": ", error.c_str());
      return false;
   }
   std::printf(
      "mesh: bounds (%.2f, %.2f, %.2f) to (%.2f, %.2f, %.2f) mm\n",
      bounds->min.x,
      bounds->min.y,
      bounds->min.z,
      bounds->max.x,
      bounds->max.y,
      bounds->max.z
   );

   DistanceGrid grid;
   grid.cell_size = mesh_cell_size_mm;
   grid.origin = bounds->min;
   grid.size = glm::ivec3(glm::ceil((bounds->max - bounds->min) / grid.cell_size)) + 1;
   if (!sampler.sample(generated, grid, error))
   {
      std::printf("mesh: sampling failed:\n%s\n", error.c_str());
      return false;
   }
   const auto mesh = polygonize(grid);

   auto previewGrid = gridAround(*bounds, 2.f);
   Mesh source;
   if (!sampler.mesh(generated, previewGrid, source, error))
   {
      std::printf("Retopology sampling failed: %s\n", error.c_str());
      return false;
   }
   const auto before = source.triangleCount();
   auto reduced = remesh(previewGrid, {before / 2, 40.f, 2}, std::move(source));
   if (!reduced)
   {
      std::printf("Retopology failed: %s\n", reduced.error().c_str());
      return false;
   }
   const auto paired = pairTriangles(reduced->mesh);
   if (!paired || !paired->triangulate().isWatertight() || reduced->mesh.triangleCount() >= before)
   {
      std::printf("Retopology failed to produce a smaller closed mesh\n");
      return false;
   }
   std::printf("Retopology: %zu to %zu triangles, %zu faces\n", before, reduced->mesh.triangleCount(), paired->faces.size());

   // Exercise the same selected-object path as the editor with a narrow neck and a flared cap.
   Scene deck;
   auto stick = deck.makeShape(requireType(library, "steam_deck_stick"), requireType(library, "union"));
   const glm::vec3 centre(102.8f, 34.5f, 0.f);
   stick.transform.position = centre;
   const int stickId = deck.insert(stick, 0, 0);
   auto field = generateObjectCode(deck, library, stickId);
   auto region = sampler.findBounds(field, surfaceSearchBox(deck), error);
   if (!region)
   {
      return false;
   }
   auto stickGrid = gridAround(*region, 0.5f);
   Mesh raw;
   if (!sampler.mesh(field, stickGrid, raw, error))
   {
      return false;
   }
   auto result = remesh(stickGrid, {8000, 40.f, 2}, std::move(raw));
   if (!result)
   {
      std::printf("Stick reduction failed: %s\n", result.error().c_str());
      return false;
   }
   float neck = 0, lip = 0;
   for (auto point : result->mesh.positions)
   {
      const auto p = point - centre;
      const float radius = glm::length(glm::vec2(p));
      if (p.z > 6.f && p.z < 7.5f)
      {
         neck = std::max(neck, radius);
      }
      if (p.z > 9.f && p.z < 10.f)
      {
         lip = std::max(lip, radius);
      }
   }
   std::printf("Stick retopology: %zu triangles, neck %.3f mm, lip %.3f mm\n", result->mesh.triangleCount(), neck, lip);
   const auto faces = pairTriangles(result->mesh);
   if (!faces || !faces->triangulate().isWatertight() || std::abs(neck - 4.7285f) > 0.25f || std::abs(lip - 8.05f) > 0.5f)
   {
      return false;
   }

   // the largest grid the exporter offers must work too; it is sampled in slabs
   DistanceGrid large;
   large.size = glm::ivec3(large_grid_samples);
   large.origin = bounds->min;
   large.cell_size = std::max({bounds->max.x - bounds->min.x, bounds->max.y - bounds->min.y, bounds->max.z - bounds->min.z}) /
                     static_cast<float>(large_grid_samples - 1);
   const auto start = std::chrono::steady_clock::now();
   const auto large_ok = sampler.sample(generated, large, error);
   const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
   std::printf("mesh: %d^3 grid sampled: %s in %.2f s\n", large_grid_samples, large_ok ? "ok" : error.c_str(), seconds);
   std::printf(
      "mesh: grid %d x %d x %d, %zu triangles, watertight: %s, volume %.1f mm^3\n",
      grid.size.x,
      grid.size.y,
      grid.size.z,
      mesh.triangleCount(),
      mesh.isWatertight() ? "yes" : "no",
      mesh.volume()
   );
   return true;
}

bool checkTwistBounds(const CheckContext& context)
{
   const auto& test = context.test;
   const auto& library = context.library;

   VolumeSampler sampler;
   std::string error;
   if (!sampler.initialize(error))
   {
      std::printf("twist bounds: initialize failed:\n%s\n", error.c_str());
      return false;
   }
   const auto generated = generateSceneCode(test.scene, library, ParameterBinding::Live);
   const auto start = std::chrono::steady_clock::now();
   const auto box =
      sampler.findBounds(generated, Bounds{glm::vec3(-twist_search_half_extent_mm), glm::vec3(twist_search_half_extent_mm)}, error);
   const auto milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
   if (!box)
   {
      std::printf("twist bounds: nothing found %s\n", error.c_str());
      return false;
   }

   DistanceGrid grid;
   grid.cell_size = reference_cell_mm;
   grid.origin = glm::vec3(-reference_half_extent_mm);
   grid.size = glm::ivec3(static_cast<int>(2.0f * reference_half_extent_mm / reference_cell_mm) + 1);
   if (!sampler.sample(generated, grid, error))
   {
      std::printf("twist bounds: reference sampling failed:\n%s\n", error.c_str());
      return false;
   }
   auto all_inside_held = true;
   for (int z = 0; z < grid.size.z; z++)
   {
      for (int y = 0; y < grid.size.y; y++)
      {
         for (int x = 0; x < grid.size.x; x++)
         {
            const auto position = grid.origin + glm::vec3(x, y, z) * grid.cell_size;
            const auto held = glm::all(glm::greaterThanEqual(position, box->min)) && glm::all(glm::lessThanEqual(position, box->max));
            all_inside_held = all_inside_held && ((grid.at(x, y, z) > 0.0f) || held);
         }
      }
   }
   const auto size = box->max - box->min;
   const auto tight = std::max({size.x, size.y, size.z}) < twisted_scene_max_size_mm;
   std::printf(
      "twist bounds: %.1f x %.1f x %.1f mm in %.1f ms, holds every inside sample: %s, tight: %s\n",
      size.x,
      size.y,
      size.z,
      milliseconds,
      all_inside_held ? "yes" : "no",
      tight ? "yes" : "no"
   );
   return all_inside_held && tight;
}

bool checkOutlineDistances(const CheckContext& context)
{
   const auto& library = context.library;

   VolumeSampler sampler;
   std::string error;
   if (!sampler.initialize(error))
   {
      std::printf("outline: initialize failed:\n%s\n", error.c_str());
      return false;
   }
   struct Expected
   {
      float x;
      float y;
      float distance;
   };
   struct Case
   {
      const char* name;
      std::vector<glm::vec3> points;
      std::vector<Expected> expected;
   };
   const float smooth = outlinecurve::smooth;
   // the convex fillet's circle has its centre at (24, 6), the concave one's at (16, 14)
   std::vector<Case> cases = {
      {"Bezier",
       {{0, 6, 0}, {10, -2, outlinecurve::handle}, {20, -2, outlinecurve::handle}, {30, 6, 0}, {30, 30, 0}, {0, 30, 0}},
       {{15, 0, 0}, {15, -2, 2}, {15, 30, 0}}},
      {"U",
       {
          {0.0f, 0.0f, 0.0f},
          {outline_size_mm, 0.0f, outline_convex_rounding_mm},
          {outline_size_mm, outline_size_mm, 0.0f},
          {20.0f, outline_size_mm, 0.0f},
          {20.0f, 10.0f, outline_concave_rounding_mm},
          {10.0f, 10.0f, 0.0f},
          {10.0f, outline_size_mm, 0.0f},
          {0.0f, outline_size_mm, 0.0f},
       },
       {
          {5.0f, 15.0f, -5.0f},                                            // left arm
          {15.0f, 20.0f, 5.0f},                                            // the notch between the arms
          {15.0f, 5.0f, -5.0f},                                            // the bar joining the arms
          {25.0f, 35.0f, 5.0f},                                            // above the right arm
          {29.0f, 1.0f, std::sqrt(50.0f) - outline_convex_rounding_mm},    // cut off by the convex fillet
          {19.0f, 11.0f, outline_concave_rounding_mm - std::sqrt(18.0f)},  // filled in by the concave fillet
       }},
      {"leaf",
       {
          {0.0f, 0.0f, 0.0f},
          {20.0f, 2.0f, smooth},
          {34.0f, 14.0f, smooth},
          {36.0f, 30.0f, outline_convex_rounding_mm},
          {20.0f, 26.0f, smooth},
          {14.0f, 20.0f, smooth},
          {6.0f, 18.0f, smooth},
       },
       {
          {20.0f, 2.0f, 0.0f},  // smooth points lie on the outline
          {34.0f, 14.0f, 0.0f},
          {14.0f, 20.0f, 0.0f},
       }},
      // the toy plane's cowling: corners rounded as far as they go leave straight pieces that rounding makes bend
      // ever so slightly, which once flipped the sign of half the plane on the GPU
      {"cowling",
       {
          {0.0f, 0.0f, 0.0f},
          {36.0f, 0.0f, 1.0f},
          {39.0f, 2.5f, 1.5f},
          {39.0f, 6.0f, 1.5f},
          {36.8f, 8.0f, 1.0f},
          {35.6f, 11.0f, 999.0f},
          {31.0f, 18.0f, 999.0f},
          {25.0f, 26.0f, 999.0f},
          {22.5f, 28.5f, 1.5f},
          {0.0f, 28.5f, 0.0f},
       },
       {}},
   };
   const auto& extrude_type = requireType(library, "extrude");
   auto ok = true;
   auto steepest = 0.0f;
   auto largest_difference = 0.0f;
   for (auto& outline : cases)
   {
      for (const auto order : {"one way", "reversed"})
      {
         Scene scene;
         auto object = scene.makeShape(requireType(library, "outline"), requireType(library, "union"));
         object.shape.points = outline.points;
         auto extrude = NodeInstance::fromType(extrude_type);
         setValue(extrude, extrude_type, "height", glm::vec3(outline_height_mm, 0.0f, 0.0f));
         object.modifiers.push_back(extrude);
         scene.insert(object, 0, 0);

         DistanceGrid grid;
         grid.cell_size = 1.0f;
         grid.origin = glm::vec3(-5.0f, -5.0f, 0.5f * outline_height_mm);
         grid.size = glm::ivec3(46, 46, 1);
         if (!sampler.sample(generateSceneCode(scene, library, ParameterBinding::Live), grid, error))
         {
            std::printf("outline: sampling failed:\n%s\n", error.c_str());
            return false;
         }
         const auto at = [&](float x, float y)
         { return grid.at(static_cast<int>(x - grid.origin.x), static_cast<int>(y - grid.origin.y), 0); };
         for (const auto& point : outline.expected)
         {
            const auto distance = at(point.x, point.y);
            if (std::abs(distance - point.distance) > outline_tolerance_mm)
            {
               std::printf(
                  "outline %s (%s): at (%.0f, %.0f) %.3f mm, expected %.3f\n",
                  outline.name,
                  order,
                  point.x,
                  point.y,
                  distance,
                  point.distance
               );
               ok = false;
            }
         }
         // the extrusion's mid height is half its height from the caps, so deeper inside it reads that instead
         const auto pieces = outlinecurve::pieces(outline.points);
         for (int y = 0; y < grid.size.y; ++y)
         {
            for (int x = 0; x < grid.size.x; ++x)
            {
               const glm::vec2 position = glm::vec2(grid.origin) + glm::vec2(x, y) * grid.cell_size;
               const auto expected = std::max(outlinecurve::signedDistance(pieces, position), -0.5f * outline_height_mm);
               largest_difference = std::max(largest_difference, std::abs(grid.at(x, y, 0) - expected));
            }
         }
         for (int y = 0; y < grid.size.y; ++y)
         {
            for (int x = 0; x + 1 < grid.size.x; ++x)
            {
               steepest = std::max(steepest, std::abs(grid.at(x + 1, y, 0) - grid.at(x, y, 0)));
               steepest = std::max(steepest, std::abs(grid.at(y, x + 1, 0) - grid.at(y, x, 0)));
            }
         }
         std::reverse(outline.points.begin(), outline.points.end());
      }
   }
   ok = ok && (steepest <= 1.0f + outline_tolerance_mm) && (largest_difference <= outline_tolerance_mm);
   std::printf(
      "outline: signs and distances %s, steepest change %.4f per mm, largest difference to the editor's outline %.4f mm\n",
      ok ? "right" : "WRONG",
      steepest,
      largest_difference
   );
   return ok;
}

bool checkSkeletonDistances(const CheckContext& context)
{
   constexpr float tolerance_mm = 1e-3f;
   constexpr float blend_mm = 4.0f;
   const auto& library = context.library;
   VolumeSampler sampler;
   std::string error;
   if (!sampler.initialize(error))
   {
      std::printf("skeleton: initialize failed:\n%s\n", error.c_str());
      return false;
   }
   const auto& type = requireType(library, "skeleton");
   Scene scene;
   auto object = scene.makeShape(type, requireType(library, "union"));
   object.shape.balls = {
      {{0.0f, 0.0f, 0.0f}, 12.0f, -1},
      {{0.0f, 0.0f, 30.0f}, 8.0f, 0},
      {{0.0f, 5.0f, 55.0f}, 4.0f, 1},
      {{25.0f, 0.0f, 5.0f}, 6.0f, 0},
      {{-25.0f, 0.0f, 5.0f}, 6.0f, 0},
      {{2.0f, 0.0f, 0.0f}, 3.0f, 0},
   };
   setValue(object.shape, type, "blend", glm::vec3(blend_mm, 0.0f, 0.0f));
   const auto balls = object.shape.balls;
   scene.insert(object, 0, 0);

   DistanceGrid grid;
   grid.cell_size = 1.5f;
   grid.origin = glm::vec3(-40.0f, -20.0f, -20.0f);
   grid.size = glm::ivec3(54, 27, 54);
   if (!sampler.sample(generateSceneCode(scene, library, ParameterBinding::Live), grid, error))
   {
      std::printf("skeleton: sampling failed:\n%s\n", error.c_str());
      return false;
   }
   auto largest_difference = 0.0f;
   for (int z = 0; z < grid.size.z; ++z)
   {
      for (int y = 0; y < grid.size.y; ++y)
      {
         for (int x = 0; x < grid.size.x; ++x)
         {
            const glm::vec3 position = grid.origin + glm::vec3(x, y, z) * grid.cell_size;
            largest_difference = std::max(largest_difference, std::abs(grid.at(x, y, z) - skeleton::distance(balls, blend_mm, position)));
         }
      }
   }
   // neighbouring samples never differ by more than their spacing, so marching can trust the distance
   auto steepest = 0.0f;
   for (int z = 0; z < grid.size.z; ++z)
   {
      for (int y = 0; y < grid.size.y; ++y)
      {
         for (int x = 0; x + 1 < grid.size.x; ++x)
         {
            steepest = std::max(steepest, std::abs(grid.at(x + 1, y, z) - grid.at(x, y, z)) / grid.cell_size);
         }
      }
   }
   const bool ok = (largest_difference <= tolerance_mm) && (steepest <= 1.0f + tolerance_mm);
   std::printf(
      "skeleton: largest difference to the CPU distance %.5f mm, steepest change %.4f per mm (%s)\n",
      largest_difference,
      steepest,
      ok ? "right" : "WRONG"
   );
   return ok;
}
}  // namespace gpucheck
