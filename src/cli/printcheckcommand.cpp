
#include "cli/commands.h"

#include "cli/commandhelpers.h"
#include "cli/offscreencontext.h"
#include "core/marchingtetrahedra.h"
#include "core/nodelibrary.h"
#include "core/printcheck.h"
#include "core/samplingregion.h"
#include "core/sculpt.h"
#include "core/shadergenerator.h"
#include "gpu/surfacesampler.h"
#include "gpu/volumesampler.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace
{
json regionsJson(const std::vector<printcheck::Region>& regions, bool thin)
{
   json result = json::array();
   for (const auto& region : regions)
   {
      json entry{
         {"area_mm2", region.area_mm2},
         {"centre_mm", {region.centre.x, region.centre.y, region.centre.z}},
         {"bounds_mm", {{region.low.x, region.low.y, region.low.z}, {region.high.x, region.high.y, region.high.z}}}
      };
      if (thin)
      {
         entry["thinnest_mm"] = region.thinnest_mm;
      }
      result.push_back(entry);
   }
   return result;
}

void printRegions(const char* heading, const std::vector<printcheck::Region>& regions, bool thin)
{
   constexpr std::size_t printed_regions = 10;
   std::printf("%s: %zu patches\n", heading, regions.size());
   for (std::size_t i = 0; i < std::min(regions.size(), printed_regions); ++i)
   {
      const auto& region = regions[i];
      std::printf("  %8.2f mm2 around (%.1f, %.1f, %.1f)", region.area_mm2, region.centre.x, region.centre.y, region.centre.z);
      if (thin)
      {
         std::printf(", thinnest %.2f mm", region.thinnest_mm);
      }
      std::printf("\n");
   }
}
}  // namespace

/// samples the scene like export does and reports its overhangs and thin walls (core/printcheck.h)
int runPrintCheck(const Arguments& arguments, const NodeLibrary& library)
{
   constexpr float default_resolution = 0.2f;
   const float resolution = arguments.resolution_given ? arguments.resolution : default_resolution;
   if ((resolution < min_resolution_mm) || (resolution > max_resolution_mm) || (arguments.print_limits.min_wall_mm <= 0.0f))
   {
      std::fprintf(stderr, "%s", usage_text);
      return exit_usage;
   }
   auto loaded = loadAndCheck(arguments.scene, library);
   if (!loaded.loaded)
   {
      printProblems(loaded.problems);
      return exit_problems;
   }
   std::string error;
   OffscreenContext context;
   VolumeSampler sampler;
   if (!context.create(error) || !sampler.initialize(error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   const GeneratedScene code = generateSceneCode(loaded.scene, library, ParameterBinding::Baked);
   const auto bounds = sampler.findBounds(code, surfaceSearchBox(loaded.scene), error);
   if (!bounds.has_value())
   {
      std::fprintf(stderr, "%s\n", error.empty() ? "the scene has no surface to check" : error.c_str());
      return exit_problems;
   }
   DistanceGrid grid = gridAround(*bounds, resolution);
   if (sampleCount(grid) > max_samples)
   {
      std::fprintf(stderr, "the grid would have %.0f million samples: use a coarser --resolution\n", sampleCount(grid) / 1.0e6);
      return exit_problems;
   }
   Mesh mesh;
   if (!sampler.mesh(code, grid, mesh, error))
   {
      std::fprintf(stderr, "could not sample the shape: %s\n", error.c_str());
      return exit_problems;
   }
   const auto report = printcheck::check(mesh, grid, arguments.print_limits);
   const auto status = loaded.problems.empty() ? EXIT_SUCCESS : exit_problems;
   if (arguments.json_output)
   {
      std::cout << json{{"min_wall_mm", arguments.print_limits.min_wall_mm},
                        {"overhang_degrees", arguments.print_limits.overhang_degrees},
                        {"resolution_mm", resolution},
                        {"plate_z_mm", report.plate_z},
                        {"surface_area_mm2", report.surface_area_mm2},
                        {"overhang_area_mm2", report.overhang_area_mm2},
                        {"thin_wall_area_mm2", report.thin_area_mm2},
                        {"overhangs", regionsJson(report.overhangs, false)},
                        {"thin_walls", regionsJson(report.thin_walls, true)},
                        {"problems", loaded.problems}}
                       .dump(1)
                << "\n";
      return status;
   }
   printProblems(loaded.problems);
   std::printf(
      "surface %.1f mm2, build plate at Z %.2f mm, checked at %.2f mm resolution\n", report.surface_area_mm2, report.plate_z, resolution
   );
   std::printf("overhang beyond %.0f degrees: %.1f mm2\n", arguments.print_limits.overhang_degrees, report.overhang_area_mm2);
   printRegions("overhangs", report.overhangs, false);
   std::printf("walls thinner than %.2f mm: %.1f mm2 (both sides count)\n", arguments.print_limits.min_wall_mm, report.thin_area_mm2);
   printRegions("thin walls", report.thin_walls, true);
   return status;
}
