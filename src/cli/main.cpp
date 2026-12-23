// isoform_cli: works with scene files without the editor window, e.g. for scripts and agents.
//   isoform_cli render <scene> --out <folder> [--views front,side,top,three_quarter] [--size 512] [--grid] [--cost] [--exact] [--matcap
//   <name>] [--matcap-tint] [--json] isoform_cli export <scene> --out <file.stl> [--resolution 0.5] [--json] isoform_cli nodes [--json]
//   isoform_cli validate <scene> [--json]
// Scenes are the editor's files (JSON). Rendering uses the viewport's renderer and generated code on a hidden window.

#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <optional>
#include <sstream>
#include <string>
#include <vector>
#include "core/revolvemesh.h"
#include "core/surfacenets.h"

#include "cli/nodelisting.h"
#include "cli/offscreencontext.h"
#include "cli/sceneviews.h"
#include "core/marchingtetrahedra.h"
#include "core/matcaps.h"
#include "core/nodelibrary.h"
#include "core/samplingregion.h"
#include "core/scenecheck.h"
#include "core/scenejson.h"
#include "core/shadergenerator.h"
#include "core/stlwriter.h"
#include "gpu/volumesampler.h"

namespace
{
using json = nlohmann::json;

constexpr int exit_problems = 1;
constexpr int exit_usage = 2;
constexpr int min_size = 16;
constexpr int max_size = 4096;
constexpr float percent = 100.0f;

constexpr auto usage_text = R"(usage:
  isoform_cli render <scene> --out <folder> [--views front,side,top,three_quarter] [--size 512] [--grid] [--cost] [--exact] [--matcap <name>] [--matcap-tint] [--json]
  isoform_cli export <scene> --out <file.stl> [--resolution 0.5] [--json]
  isoform_cli sdf-obj <scene> --part <id> [--part <id> ...] --out <file.obj> [--resolution 0.5]
  isoform_cli profile-obj <scene> --part <id> [--part <id> ...] --out <file.obj>
  isoform_cli nodes [--json]
  isoform_cli validate <scene> [--json]
Scenes are Isoform scene files (JSON). Z is up, lengths are millimetres, angles degrees.
--matcap colours every surface from a MatCap image instead of lights and materials (clay_red, white_clay,
grey_skin, dark_wax, chrome, toon); --matcap-tint tints it with each surface's material colour.
Each view is framed tightly to the model; --size is the longer image side, the other follows the model's shape.
--exact skips the stored distances; it is a check for tests and comparisons, the pictures look the same.
)";

struct Arguments
{
   std::string command;
   std::string scene;
   std::vector<int> parts;
   std::string out;
   std::string views = "front,side,top,three_quarter";
   int size = 512;
   float resolution = 0.5f;
   bool grid = false;
   bool cost = false;
   bool exact = false;
   std::string matcap;
   bool matcap_tint = false;
   bool json_output = false;
};

std::optional<Arguments> parseArguments(int argc, char** argv)
{
   if (argc < 2)
   {
      return std::nullopt;
   }
   Arguments arguments;
   arguments.command = argv[1];
   for (auto i = 2; i < argc; ++i)
   {
      const std::string argument = argv[i];
      const auto has_value = (i + 1) < argc;
      if ((argument == "--out") && has_value)
      {
         arguments.out = argv[++i];
      }
      else if (argument == "--part" &&
               (arguments.command == "revolve-obj" || arguments.command == "profile-obj" || arguments.command == "sdf-obj") && has_value)
      {
         const std::string value = argv[++i];
         int id = 0;
         const auto end = value.data() + value.size();
         auto parsed = std::from_chars(value.data(), end, id);
         if (parsed.ec != std::errc{} || parsed.ptr != end || id <= 0)
         {
            return std::nullopt;
         }
         arguments.parts.push_back(id);
      }
      else if ((argument == "--views") && has_value)
      {
         arguments.views = argv[++i];
      }
      else if ((argument == "--size") && has_value)
      {
         arguments.size = std::atoi(argv[++i]);
      }
      else if ((argument == "--resolution") && has_value)
      {
         arguments.resolution = std::strtof(argv[++i], nullptr);
      }
      else if (argument == "--grid")
      {
         arguments.grid = true;
      }
      else if (argument == "--cost")
      {
         arguments.cost = true;
      }
      else if (argument == "--exact")
      {
         arguments.exact = true;
      }
      else if ((argument == "--matcap") && has_value)
      {
         arguments.matcap = argv[++i];
      }
      else if (argument == "--matcap-tint")
      {
         arguments.matcap_tint = true;
      }
      else if (argument == "--json")
      {
         arguments.json_output = true;
      }
      else if (arguments.scene.empty() && !argument.starts_with("--"))
      {
         arguments.scene = argument;
      }
      else
      {
         std::fprintf(stderr, "unknown argument: %s\n", argument.c_str());
         return std::nullopt;
      }
   }
   return arguments;
}

std::optional<std::vector<SceneView>> parseViews(const std::string& list)
{
   std::vector<SceneView> views;
   std::size_t start = 0;
   while (start <= list.size())
   {
      const auto end = std::min(list.find(',', start), list.size());
      const auto name = list.substr(start, end - start);
      const auto view = sceneViewFromName(name);
      if (!view)
      {
         std::fprintf(stderr, "unknown view: %s\n", name.c_str());
         return std::nullopt;
      }
      views.push_back(*view);
      start = end + 1;
   }
   return views;
}

constexpr std::array<const char*, 4> cost_kinds = {"view_ray", "shadows", "normals_and_occlusion", "glass"};
constexpr std::size_t printed_part_costs = 15;

json costJson(const ViewCost& cost)
{
   json evaluations;
   json parts;
   for (auto kind = 0u; kind < cost_kinds.size(); ++kind)
   {
      evaluations[cost_kinds.at(kind)] = cost.evaluations.at(kind);
      parts[cost_kinds.at(kind)] = cost.parts.at(kind);
   }
   auto per_part = json::array();
   for (const auto& part : cost.per_part)
   {
      per_part.push_back({{"id", part.id}, {"name", part.name}, {"share", part.share}, {"time_share", part.time_share}});
   }
   auto per_top_part = json::array();
   for (const auto& part : cost.per_top_part)
   {
      per_top_part.push_back({{"id", part.id}, {"name", part.name}, {"share", part.share}, {"time_share", part.time_share}});
   }
   return {
      {"evaluations_per_pixel", evaluations},
      {"parts_per_pixel", parts},
      {"parts_image", cost.parts_path.generic_string()},
      {"per_top_part", per_top_part},
      {"per_part", per_part}
   };
}

void printCost(const ViewCost& cost)
{
   std::printf(
      "  scene evaluations per model pixel: view ray %.0f, shadows %.0f, normals and occlusion %.0f, glass %.0f\n",
      cost.evaluations[0],
      cost.evaluations[1],
      cost.evaluations[2],
      cost.evaluations[3]
   );
   std::printf(
      "  parts computed per model pixel:    view ray %.0f, shadows %.0f, normals and occlusion %.0f, glass %.0f\n",
      cost.parts[0],
      cost.parts[1],
      cost.parts[2],
      cost.parts[3]
   );
   std::printf("  coloured by parts computed: %s\n", cost.parts_path.generic_string().c_str());
   const auto print_parts = [](const char* heading, const std::vector<PartCost>& parts, std::size_t limit)
   {
      std::printf("  %s (share of GPU time, share of computations):\n", heading);
      for (auto i = 0u; (i < parts.size()) && (i < limit); ++i)
      {
         const auto& part = parts[i];
         std::printf("    %5.1f%%  %5.1f%%  %s (id %d)\n", part.time_share * percent, part.share * percent, part.name.c_str(), part.id);
      }
   };
   print_parts("by top-level object", cost.per_top_part, cost.per_top_part.size());
   print_parts("most expensive single parts", cost.per_part, printed_part_costs);
}

json boundsJson(const Bounds& bounds)
{
   const auto size = bounds.max - bounds.min;
   return {
      {"min", {bounds.min.x, bounds.min.y, bounds.min.z}},
      {"max", {bounds.max.x, bounds.max.y, bounds.max.z}},
      {"size", {size.x, size.y, size.z}},
   };
}

/// a scene file read and checked: the scene, plus every problem the check, the loader and the generator found
struct LoadedScene
{
   Scene scene;
   std::vector<std::string> problems;
   bool loaded = false;
};

LoadedScene loadAndCheck(const std::string& path, const NodeLibrary& library)
{
   LoadedScene result;
   std::ifstream stream(path, std::ios::binary);
   if (!stream)
   {
      result.problems.push_back("cannot open " + path);
      return result;
   }
   const auto data = json::parse(stream, nullptr, false);
   if (data.is_discarded())
   {
      result.problems.push_back(path + " is not valid JSON");
      return result;
   }
   result.problems = checkSceneJson(data, library);
   std::string error;
   result.loaded = sceneFromJson(data, library, result.scene, error);
   if (!result.loaded)
   {
      result.problems.push_back(error);
      return result;
   }
   for (const auto& message : generateSceneCode(result.scene, library, ParameterBinding::Live).errors)
   {
      result.problems.push_back(message);
   }
   return result;
}

void printProblems(const std::vector<std::string>& problems)
{
   for (const auto& problem : problems)
   {
      std::printf("problem: %s\n", problem.c_str());
   }
}

int runNodes(const Arguments& arguments, const NodeLibrary& library)
{
   if (arguments.json_output)
   {
      std::cout << nodeListingJson(library).dump(1) << "\n";
   }
   else
   {
      std::cout << nodeListingText(library);
   }
   return EXIT_SUCCESS;
}

int runValidate(const Arguments& arguments, const NodeLibrary& library)
{
   const auto loaded = loadAndCheck(arguments.scene, library);
   if (arguments.json_output)
   {
      std::cout << json{{"ok", loaded.problems.empty()}, {"problems", loaded.problems}}.dump(1) << "\n";
   }
   else
   {
      printProblems(loaded.problems);
      std::printf("%s\n", loaded.problems.empty() ? "ok" : "the scene has problems");
   }
   return loaded.problems.empty() ? EXIT_SUCCESS : exit_problems;
}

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

int runRender(const Arguments& arguments, const NodeLibrary& library)
{
   const auto views = parseViews(arguments.views);
   if (!arguments.matcap.empty() && !isMatcap(arguments.matcap))
   {
      std::fprintf(stderr, "unknown MatCap: %s\n", arguments.matcap.c_str());
      return exit_usage;
   }
   if (!views || arguments.out.empty() || (arguments.size < min_size) || (arguments.size > max_size))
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
   SceneRenderOptions options;
   options.views = *views;
   options.size = arguments.size;
   options.show_grid = arguments.grid;
   options.cost = arguments.cost;
   options.exact = arguments.exact;
   options.matcap = arguments.matcap;
   options.matcap_tint = arguments.matcap_tint;
   options.folder = arguments.out;
   options.file_prefix = std::filesystem::path(arguments.scene).stem().string();
   SceneRenderResult result;
   if (!renderSceneViews(loaded.scene, library, options, result, error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }

   // a view that shows nothing means the model is empty or out of frame: report it, so scripts notice
   for (const auto& view : result.views)
   {
      if (view.coverage <= 0.0f)
      {
         loaded.problems.push_back(std::string("the ") + sceneViewName(view.view) + " view shows nothing");
      }
   }
   const auto status = loaded.problems.empty() ? EXIT_SUCCESS : exit_problems;

   if (arguments.json_output)
   {
      auto views_json = json::array();
      for (const auto& view : result.views)
      {
         json view_json{
            {"view", sceneViewName(view.view)}, {"path", view.path.generic_string()}, {"coverage", view.coverage}, {"seconds", view.seconds}
         };
         if (view.cost)
         {
            view_json["cost"] = costJson(*view.cost);
         }
         views_json.push_back(view_json);
      }
      json output{{"views", views_json}, {"problems", loaded.problems}};
      output["bounds_mm"] = result.bounds ? boundsJson(*result.bounds) : json();
      std::cout << output.dump(1) << "\n";
      return status;
   }
   printProblems(loaded.problems);
   if (result.bounds)
   {
      const auto size = result.bounds->max - result.bounds->min;
      std::printf("size: %.1f x %.1f x %.1f mm (X, Y, Z)\n", size.x, size.y, size.z);
   }
   if (result.bake)
   {
      std::printf(
         "stored distance field: %zu bricks, samples %.3f mm apart, %.2f s\n",
         result.bake->bricks,
         result.bake->sample_spacing_mm,
         result.bake->seconds
      );
   }
   for (const auto& view : result.views)
   {
      std::printf(
         "%s: %s (model covers %.0f%%, drawn in %.2f s)\n",
         sceneViewName(view.view),
         view.path.generic_string().c_str(),
         view.coverage * percent,
         view.seconds
      );
      if (view.cost)
      {
         printCost(*view.cost);
      }
   }
   return status;
}

// More samples than this would need several gigabytes; the editor's dialog warns at the same size.
constexpr double max_samples = 512.0e6;
constexpr float min_resolution_mm = 0.05f;
constexpr float max_resolution_mm = 10.0f;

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
   const GeneratedScene code = generateSceneCode(loaded.scene, library, ParameterBinding::Baked);
   const auto bounds = sampler.findBounds(code, surfaceSearchBox(loaded.scene), error);
   if (!bounds.has_value())
   {
      std::fprintf(stderr, "the scene has no surface to export: %s\n", error.c_str());
      return exit_problems;
   }

   DistanceGrid grid = gridAround(*bounds, arguments.resolution);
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
   if (mesh.triangleCount() == 0)
   {
      std::fprintf(stderr, "the shape produced no triangles\n");
      return exit_problems;
   }
   if (!writeStl(arguments.out, mesh, error))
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
}  // namespace

int main(int argc, char** argv)
{
   const auto arguments = parseArguments(argc, argv);
   const auto needs_scene =
      arguments && ((arguments->command == "render") || (arguments->command == "export") || (arguments->command == "validate"));
   if (!arguments || (needs_scene && arguments->scene.empty()))
   {
      std::fprintf(stderr, "%s", usage_text);
      return exit_usage;
   }

   NodeLibrary library;
   for (const auto& message : library.loadEmbedded())
   {
      std::fprintf(stderr, "library: %s\n", message.c_str());
   }

   if (arguments->command == "revolve-obj" || arguments->command == "profile-obj" || arguments->command == "sdf-obj")
   {
      if (arguments->scene.empty() || arguments->parts.empty() || !arguments->out.ends_with(".obj"))
      {
         std::cerr << usage_text;
         return exit_usage;
      }
      auto loaded = loadAndCheck(arguments->scene, library);
      if (!loaded.loaded || !loaded.problems.empty())
      {
         printProblems(loaded.problems);
         return exit_problems;
      }
      std::ostringstream data;
      auto mtl = std::filesystem::path(arguments->out).replace_extension(".mtl");
      auto count = arguments->command == "sdf-obj" ? sampleParts(data, loaded.scene, library, *arguments, mtl.filename().string())
                                                   : writeRevolvedParts(data, loaded.scene, arguments->parts, 48, mtl.filename().string());
      if (!count)
      {
         std::cerr << count.error() << "\n";
         return exit_problems;
      }
      std::ofstream materials(mtl);
      writePartMaterials(materials, loaded.scene, library, arguments->parts);
      materials.close();
      if (!materials)
      {
         std::cerr << "Could not write MTL\n";
         return exit_problems;
      }
      std::ofstream file(arguments->out);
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
   if (arguments->command == "nodes")
   {
      return runNodes(*arguments, library);
   }
   if (arguments->command == "validate")
   {
      return runValidate(*arguments, library);
   }
   if (arguments->command == "render")
   {
      return runRender(*arguments, library);
   }
   if (arguments->command == "export")
   {
      return runExport(*arguments, library);
   }
   std::fprintf(stderr, "%s", usage_text);
   return exit_usage;
}
