
#include "cli/commands.h"

#include "cli/commandhelpers.h"
#include "cli/offscreencontext.h"
#include "cli/plugincommands.h"
#include "core/marchingtetrahedra.h"
#include "core/nodelibrary.h"
#include "core/printmesh.h"
#include "core/samplingregion.h"
#include "core/sculpt.h"
#include "core/shadergenerator.h"
#include "core/stlwriter.h"
#include "gpu/gl.h"
#include "gpu/surfacesampler.h"
#include "gpu/volumesampler.h"

#include <cstdio>
#include <cstdlib>
#include <glm/common.hpp>
#include <iostream>
#include <nlohmann/json.hpp>
#include <string>

int runExport(const Arguments& arguments, const NodeLibrary& library)
{
   if (arguments.out.empty() || (arguments.resolution < min_resolution_mm) || (arguments.resolution > max_resolution_mm))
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
   if (!context.create(error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   VolumeSampler sampler;
   if (!sampler.initialize(error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   // live values: long point lists and texts are more than a shader's constant data holds
   const GeneratedScene code = generateSceneCode(loaded.scene, library, ParameterBinding::Live, nullptr, oneOffLayout(loaded.scene));
   const auto bounds = sampler.findBounds(code, surfaceSearchBox(loaded.scene), error);
   if (!bounds.has_value())
   {
      std::fprintf(stderr, "%s\n", error.empty() ? "the scene has no surface to export" : error.c_str());
      return exit_problems;
   }

   DistanceGrid grid = gridAround(*bounds, arguments.resolution);
   if (sampleCount(grid) > max_samples)
   {
      std::fprintf(stderr, "the grid would have %.0f million samples: use a coarser --resolution\n", sampleCount(grid) / 1.0e6);
      return exit_problems;
   }
   Mesh mesh;
   printmesh::Report repair;
   if (!sampler.printMesh(code, grid, mesh, error, &repair))
   {
      std::fprintf(stderr, "could not sample the shape: %s\n", error.c_str());
      return exit_problems;
   }
   if (mesh.triangleCount() == 0)
   {
      std::fprintf(stderr, "the shape produced no triangles\n");
      return exit_problems;
   }
   const bool written = (arguments.format.empty() || (arguments.format == "stl"))
                           ? writeStl(arguments.out, mesh, error)
                           : writeWithPlugin(pluginFolderOrDefault(arguments.plugin_folder), arguments.format, mesh, arguments.out, error);
   if (!written)
   {
      std::fprintf(stderr, "could not write %s: %s\n", arguments.out.c_str(), error.c_str());
      return exit_problems;
   }

   // The size comes from the mesh, so it is the model's own size and not the sampled box around it.
   glm::vec3 low(mesh.positions.front());
   glm::vec3 high(low);
   for (const auto& point : mesh.positions)
   {
      low = glm::min(low, point);
      high = glm::max(high, point);
   }
   const glm::vec3 size = high - low;
   // the file is written, but objects the shader left out are missing from it: scripts must notice
   const auto status = loaded.problems.empty() ? EXIT_SUCCESS : exit_problems;
   if (arguments.json_output)
   {
      std::cout << json{{"path", arguments.out},
                        {"triangles", mesh.triangleCount()},
                        {"watertight", mesh.isWatertight()},
                        {"shells", printmesh::countShells(mesh)},
                        {"solids", printmesh::countSolids(mesh)},
                        {"crossing_triangles", repair.crossing_triangles},
                        {"repair",
                         {{"samples_filled", repair.samples_filled},
                          {"vertices_split", repair.vertices_split},
                          {"loose_shells_removed", repair.loose_shells_removed},
                          {"vertices_moved", repair.vertices_moved}}},
                        {"volume_mm3", mesh.volume()},
                        {"bounds_mm", {{low.x, low.y, low.z}, {high.x, high.y, high.z}}},
                        {"size_mm", {size.x, size.y, size.z}},
                        {"problems", loaded.problems}}
                       .dump(1)
                << "\n";
      return status;
   }
   printProblems(loaded.problems);
   std::printf(
      "%s: %zu triangles, %s\n", arguments.out.c_str(), mesh.triangleCount(), mesh.isWatertight() ? "watertight" : "not watertight"
   );
   std::printf("size: %.2f x %.2f x %.2f mm (X, Y, Z)\n", size.x, size.y, size.z);
   return status;
}
