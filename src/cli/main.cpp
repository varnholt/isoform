// isoform_cli: works with scene files without the editor window, e.g. for scripts and agents.
//   isoform_cli render <scene> --out <folder> [--views front,side,top,three_quarter] [--size 512] [--grid] [--json]
//   isoform_cli export <scene> --out <file.stl> [--resolution 0.5] [--json]
//   isoform_cli nodes [--json]
//   isoform_cli validate <scene> [--json]
// Scenes are the editor's files (JSON). Rendering uses the viewport's renderer and generated code on a hidden window.

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <vector>

#include "cli/nodelisting.h"
#include "cli/offscreencontext.h"
#include "cli/sceneviews.h"
#include "core/marchingtetrahedra.h"
#include "core/nodelibrary.h"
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
  isoform_cli render <scene> --out <folder> [--views front,side,top,three_quarter] [--size 512] [--grid] [--json]
  isoform_cli export <scene> --out <file.stl> [--resolution 0.5] [--json]
  isoform_cli nodes [--json]
  isoform_cli validate <scene> [--json]
Scenes are Isoform scene files (JSON). Z is up, lengths are millimetres, angles degrees.
Each view is framed tightly to the model; --size is the longer image side, the other follows the model's shape.
)";

struct Arguments
{
   std::string command;
   std::string scene;
   std::string out;
   std::string views = "front,side,top,three_quarter";
   int size = 512;
   float resolution = 0.5f;
   bool grid = false;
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

int runRender(const Arguments& arguments, const NodeLibrary& library)
{
   const auto views = parseViews(arguments.views);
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
         views_json.push_back({{"view", sceneViewName(view.view)}, {"path", view.path.generic_string()}, {"coverage", view.coverage}});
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
   for (const auto& view : result.views)
   {
      std::printf("%s: %s (model covers %.0f%%)\n", sceneViewName(view.view), view.path.generic_string().c_str(), view.coverage * percent);
   }
   return status;
}

// Cells of empty space around the shape, so the mesh closes instead of running into the grid border.
constexpr int border_cells = 2;
// Room around the objects to search for the surface, in millimetres.
constexpr float search_margin_mm = 300.0f;
constexpr float min_resolution_mm = 0.05f;
constexpr float max_resolution_mm = 10.0f;

void collectOrigins(const Scene& scene, const SceneObject& group, Bounds& box)
{
   for (const auto& child : group.children)
   {
      if (!child.visible)
      {
         continue;
      }
      // Lights stand far from the model and have no surface; counting them would make the search box huge.
      if (child.kind != SceneObject::Kind::Light)
      {
         const auto transform = scene.worldMatrix(child.id);
         const glm::vec3 origin(transform[3]);
         box.min = glm::min(box.min, origin);
         box.max = glm::max(box.max, origin);
      }
      collectOrigins(scene, child, box);
   }
}

Bounds searchBox(const Scene& scene)
{
   Bounds box{glm::vec3(0.0f), glm::vec3(0.0f)};
   collectOrigins(scene, scene.root(), box);
   box.min -= glm::vec3(search_margin_mm);
   box.max += glm::vec3(search_margin_mm);
   return box;
}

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
   const auto bounds = sampler.findBounds(code, searchBox(loaded.scene), error);
   if (!bounds.has_value())
   {
      std::fprintf(stderr, "the scene has no surface to export: %s\n", error.c_str());
      return exit_problems;
   }

   DistanceGrid grid;
   grid.cell_size = arguments.resolution;
   grid.origin = bounds->min - glm::vec3(static_cast<float>(border_cells) * arguments.resolution);
   const glm::vec3 extent = bounds->max - bounds->min;
   for (int axis = 0; axis < 3; ++axis)
   {
      grid.size[axis] = static_cast<int>(std::ceil(extent[axis] / arguments.resolution)) + 1 + 2 * border_cells;
   }
   if (!sampler.sample(code, grid, error))
   {
      std::fprintf(stderr, "could not sample the shape: %s\n", error.c_str());
      return exit_problems;
   }
   const Mesh mesh = polygonize(grid);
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
   if (arguments.json_output)
   {
      std::cout << json{{"path", arguments.out},
                        {"triangles", mesh.triangleCount()},
                        {"watertight", mesh.isWatertight()},
                        {"volume_mm3", mesh.volume()},
                        {"bounds_mm", {{low.x, low.y, low.z}, {high.x, high.y, high.z}}},
                        {"size_mm", {size.x, size.y, size.z}}}
                       .dump(1)
                << "\n";
      return EXIT_SUCCESS;
   }
   std::printf("%s: %zu triangles, %s\n", arguments.out.c_str(), mesh.triangleCount(), mesh.isWatertight() ? "watertight" : "not watertight");
   std::printf("size: %.2f x %.2f x %.2f mm (X, Y, Z)\n", size.x, size.y, size.z);
   return EXIT_SUCCESS;
}
}  // namespace

int main(int argc, char** argv)
{
   const auto arguments = parseArguments(argc, argv);
   const auto needs_scene = arguments && ((arguments->command == "render") || (arguments->command == "export") || (arguments->command == "validate"));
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
