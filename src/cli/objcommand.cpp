
#include "cli/commands.h"

#include "cli/commandhelpers.h"
#include "cli/offscreencontext.h"
#include "core/nodelibrary.h"
#include "core/revolvemesh.h"
#include "core/samplingregion.h"
#include "core/sculpt.h"
#include "core/shadergenerator.h"
#include "core/surfacenets.h"
#include "gpu/retopologyrun.h"
#include "gpu/surfacesampler.h"
#include "gpu/volumesampler.h"

#include <algorithm>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <ostream>
#include <sstream>
#include <string>
#include <utility>

namespace
{
std::expected<size_t, std::string>
sampleParts(std::ostream& out, const Scene& scene, const NodeLibrary& library, const Arguments& args, const std::string& mtl)
{
   if (!(args.resolution >= 0.01f && args.resolution <= 100.f))
   {
      return std::unexpected("Invalid grid spacing");
   }
   OffscreenContext context;
   VolumeSampler sampler;
   std::string error;
   if (!context.create(error) || !sampler.initialize(error))
   {
      return std::unexpected(error);
   }
   out << "mtllib " << mtl << "\n";
   ObjWriter writer;
   size_t count = 0;
   const auto search = surfaceSearchBox(scene);
   for (int id : args.parts)
   {
      auto* part = scene.find(id);
      if (!part || std::count(args.parts.begin(), args.parts.end(), id) > 1)
      {
         return std::unexpected("Unknown or duplicate part");
      }
      auto code = generateObjectCode(scene, library, id);
      if (!code.errors.empty())
      {
         return std::unexpected(code.errors.front());
      }
      auto bounds = sampler.findBounds(code, search, error);
      if (!bounds)
      {
         return std::unexpected(part->name + ": no bounds " + error);
      }
      const float step = args.resolution;
      auto grid = gridAround(*bounds, step);
      if (sampleCount(grid) > 80000000)
      {
         return std::unexpected(part->name + ": too many samples");
      }
      if (!sampler.sample(code, grid, error))
      {
         return std::unexpected(error);
      }
      size_t adjusted = 0;
      auto m = surfaceNets(std::move(grid), &adjusted);
      if (adjusted)
      {
         std::cerr << part->name << ": adjusted " << adjusted << " ambiguous samples\n";
      }
      if (!m)
      {
         return std::unexpected(part->name + ": " + m.error());
      }
      if (!writer.append(out, *m, glm::mat4(1), id, part->name, true))
      {
         return std::unexpected(part->name + ": invalid geometry");
      }
      std::cerr << part->name << " " << step << " mm, " << m->faces.size() << " quads\n";
      count += m->faces.size();
   }
   return count;
}
}  // namespace

int runPartsObj(const Arguments& arguments, const NodeLibrary& library)
{
   if (arguments.scene.empty() || arguments.parts.empty() || !arguments.out.ends_with(".obj"))
   {
      std::cerr << usage_text;
      return exit_usage;
   }
   auto loaded = loadAndCheck(arguments.scene, library);
   if (!loaded.loaded || !loaded.problems.empty())
   {
      printProblems(loaded.problems);
      return exit_problems;
   }
   std::ostringstream data;
   auto mtl = std::filesystem::path(arguments.out).replace_extension(".mtl");
   auto count = arguments.command == "sdf-obj" ? sampleParts(data, loaded.scene, library, arguments, mtl.filename().string())
                                               : writeRevolvedParts(data, loaded.scene, arguments.parts, 48, mtl.filename().string());
   if (!count)
   {
      std::cerr << count.error() << "\n";
      return exit_problems;
   }
   std::ofstream materials(mtl);
   writePartMaterials(materials, loaded.scene, library, arguments.parts);
   materials.close();
   if (!materials)
   {
      std::cerr << "Could not write MTL\n";
      return exit_problems;
   }
   std::ofstream file(arguments.out);
   file << data.str();
   file.close();
   if (!file)
   {
      std::cerr << "Could not write OBJ\n";
      return exit_problems;
   }
   std::cout << *count << " quads\n";
   return EXIT_SUCCESS;
}
