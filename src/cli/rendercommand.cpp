
#include "cli/commands.h"

#include "cli/commandhelpers.h"
#include "cli/offscreencontext.h"
#include "cli/sceneviews.h"
#include "core/marchingtetrahedra.h"
#include "core/matcaps.h"
#include "core/nodelibrary.h"
#include "gpu/gl.h"
#include "gpu/retopologyrun.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <vector>

namespace
{
constexpr int min_size = 16;

constexpr int max_size = 4096;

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
}  // namespace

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
   loaded.scene.animation.time_of_day = arguments.time_of_day.value_or(loaded.scene.animation.time_of_day);
   if (arguments.time || arguments.time_of_day)
   {
      animation::apply(loaded.scene, library, animation::sceneTime(loaded.scene.animation, arguments.time.value_or(0.0f)));
   }

   arguments.sky.applyTo(loaded.scene.picture.sky);
   arguments.water.applyTo(loaded.scene.picture.water);

   std::string error;
   OffscreenContext context;
   if (!context.create(error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   SceneRenderOptions options;
   options.views = *views;
   options.turntable_frames = arguments.turntable_frames;
   options.yaw_degrees = arguments.yaw_degrees;
   options.pitch_degrees = arguments.pitch_degrees;
   options.frame = arguments.frame;
   options.size = arguments.size;
   options.show_grid = arguments.grid;
   options.cost = arguments.cost;
   options.surface_check = arguments.surface_check;
   options.surface_check_mm = arguments.surface_check_mm;
   options.print_check = arguments.print_check;
   options.print_limits = arguments.print_limits;
   options.exact = arguments.exact;
   options.path_trace.passes = arguments.path_trace_passes;
   auto& look = options.path_trace.look;
   look = loaded.scene.picture;
   look.exposure = arguments.exposure.value_or(look.exposure);
   look.vignette = arguments.vignette.value_or(look.vignette);
   look.denoise = arguments.denoise.value_or(look.denoise);
   look.shutter = arguments.shutter.value_or(look.shutter);
   if (!arguments.haze.empty())
   {
      look.haze_color = {arguments.haze[0], arguments.haze[1], arguments.haze[2]};
      look.haze_per_meter = arguments.haze[3];
   }
   for (const auto& f : arguments.flares)
   {
      look.flares.push_back({{f[0], f[1], f[2]}, {f[3], f[4], f[5]}, f[6]});
   }
   options.time = arguments.time.value_or(0.0f);
   options.film_frames = arguments.film_frames;
   options.film_fps = arguments.film_fps;
   if (!arguments.free_camera.empty())
   {
      options.camera = shotCameraFrom(arguments.free_camera);
   }
   else if ((arguments.path_trace_passes > 0) && !arguments.frame)
   {
      options.camera = cameraAt(loaded.scene.animation.camera, animation::sceneTime(loaded.scene.animation, options.time));
   }
   if (options.camera && !arguments.lens.empty())
   {
      options.camera->lens_radius_mm = arguments.lens[0];
      options.camera->focus_mm = arguments.lens[1];
   }
   options.matcap = arguments.matcap;
   options.matcap_tint = arguments.matcap_tint;
   options.guides = arguments.guides;
   options.size_reference_object = arguments.parts.empty() ? 0 : arguments.parts.front();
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
         loaded.problems.push_back(std::string("the ") + view.name + " view shows nothing");
      }
   }
   const auto status = loaded.problems.empty() ? EXIT_SUCCESS : exit_problems;

   if (arguments.json_output)
   {
      auto views_json = json::array();
      for (const auto& view : result.views)
      {
         json view_json{{"view", view.name}, {"path", view.path.generic_string()}, {"coverage", view.coverage}, {"seconds", view.seconds}};
         if (!view.guides_path.empty())
         {
            view_json["guides"] = view.guides_path.generic_string();
         }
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
         view.name.c_str(),
         view.path.generic_string().c_str(),
         view.coverage * percent,
         view.seconds
      );
      if (!view.guides_path.empty())
      {
         std::printf("  with guides: %s\n", view.guides_path.generic_string().c_str());
      }
      if (view.cost)
      {
         printCost(*view.cost);
      }
   }
   return status;
}
