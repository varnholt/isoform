#include "cli/commandhelpers.h"
#include "cli/offscreencontext.h"
#include "core/nodelibrary.h"
#include "core/samplingregion.h"
#include "core/shadergenerator.h"
#include "cpusdf/cpunode.h"
#include "cpusdf/cpuscene.h"
#include "gpu/volumesampler.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

/// compares the CPU distance of objects (src/cpusdf) with the GPU's sampled map() on a coarse grid, and fails when a
/// point differs by more than the tolerance: 1e-3 mm plus float rounding, which grows with the size of the numbers
/// (a scene metres across rounds by more than a thousandth of a millimetre on the GPU alone), plus the texture unit's
/// blending precision for sculpt volumes (CpuObjectSdf::filterTolerance).
/// Objects the CPU cannot evaluate yet are listed as skipped and do not fail the check.
/// Without a GPU it prints "no GPU, skipped" and returns no_gpu_exit_code.
/// usage: isoform_cli cpu-sdf-compare <scene> [object id ...]  (no ids: every object directly under the root)
namespace
{
constexpr int no_gpu_exit_code = 77;
}

int runCpuSdfCompare(int argc, char** argv, const NodeLibrary& library)
{
   if (argc < 3)
   {
      std::fprintf(stderr, "usage: isoform_cli cpu-sdf-compare <scene> [object id ...]\n");
      return EXIT_FAILURE;
   }
   auto loaded = loadAndCheck(argv[2], library);
   if (!loaded.loaded)
   {
      printProblems(loaded.problems);
      return EXIT_FAILURE;
   }
   std::vector<int> ids;
   for (int i = 3; i < argc; ++i)
   {
      ids.push_back(std::atoi(argv[i]));
   }
   if (ids.empty())
   {
      for (const auto& child : loaded.scene.root().children)
      {
         if (child.visible && (child.kind != SceneObject::Kind::Light))
         {
            ids.push_back(child.id);
         }
      }
   }
   std::printf("C++ nodes: %zu\n", glslcpu::cpuNodeCount());
   std::string error;
   OffscreenContext context;
   VolumeSampler sampler;
   if (!context.create(error) || !sampler.initialize(error))
   {
      // without a GPU there is nothing to compare with: the check is skipped (tests/cli_cpu_sdf_compare.cmake)
      std::printf("no GPU, skipped: %s\n", error.c_str());
      return no_gpu_exit_code;
   }
   double worst_all = 0.0;
   int failed = 0;
   for (const int id : ids)
   {
      const auto* object = loaded.scene.find(id);
      CpuObjectSdf cpu(loaded.scene, library, id);
      if (!cpu.valid())
      {
         std::printf("%4d %-28s skipped: %s\n", id, object ? object->name.c_str() : "?", cpu.errors().front().c_str());
         continue;
      }
      const auto code = generateObjectCode(loaded.scene, library, id);
      const auto bounds = sampler.findBounds(code, surfaceSearchBox(loaded.scene), error);
      if (!bounds)
      {
         std::printf("%4d no surface found\n", id);
         continue;
      }
      auto box = *bounds;
      const auto size = box.max - box.min;
      const float pad = 0.15f * std::max(size.x, std::max(size.y, size.z));
      box.min -= pad;
      box.max += pad;
      const float cell = std::max(size.x + 2 * pad, std::max(size.y + 2 * pad, size.z + 2 * pad)) / 48.0f;
      DistanceGrid grid = gridAround(box, cell);
      if (!sampler.sample(code, grid, error))
      {
         std::printf("%4d sampling failed: %s\n", id, error.c_str());
         ++failed;
         continue;
      }
      const auto started = std::chrono::steady_clock::now();
      double worst = 0.0;
      double worst_near = 0.0;
      double worst_excess = 0.0;  // the most a point is beyond its tolerance
      std::size_t near_count = 0;
      for (int z = 0; z < grid.size.z; ++z)
      {
         for (int y = 0; y < grid.size.y; ++y)
         {
            for (int x = 0; x < grid.size.x; ++x)
            {
               const glm::vec3 point = grid.origin + grid.cell_size * glm::vec3(x, y, z);
               const float gpu = grid.at(x, y, z);
               const double difference = std::abs(double(cpu.distance(point)) - gpu);
               worst = std::max(worst, difference);
               const float magnitude = std::max(std::abs(point.x), std::max(std::abs(point.y), std::abs(point.z))) + std::abs(gpu);
               worst_excess = std::max(worst_excess, difference - (1e-3 + 1e-6 * double(magnitude) + double(cpu.filterTolerance())));
               if (std::abs(gpu) < 2.0f * grid.cell_size)
               {
                  worst_near = std::max(worst_near, difference);
                  ++near_count;
               }
            }
         }
      }
      const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
      worst_all = std::max(worst_all, worst);
      if (worst_excess > 0.0)
      {
         ++failed;
      }
      std::printf(
         "%4d %-28s %8zu points, max |cpu-gpu| %.2e mm (near surface: %.2e mm over %zu points), cell %.3f mm, cpu %.2f us/point%s\n",
         id,
         object->name.c_str(),
         grid.values.size(),
         worst,
         worst_near,
         near_count,
         grid.cell_size,
         1e6 * seconds / double(grid.values.size()),
         (worst_excess > 0.0) ? "  OVER TOLERANCE" : ""
      );
   }
   std::printf("worst difference over all objects: %.2e mm\n", worst_all);
   if (failed > 0)
   {
      std::printf("%d object(s) over tolerance\n", failed);
      return EXIT_FAILURE;
   }
   return EXIT_SUCCESS;
}
