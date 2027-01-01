
#include "cli/commands.h"

#include "asset/assetexport.h"
#include "asset/uvlayoutimage.h"
#include "cli/commandhelpers.h"
#include "cli/offscreencontext.h"
#include "core/nodelibrary.h"
#include "core/revolvemesh.h"
#include "core/sculpt.h"
#include "gpu/retopologyrun.h"
#include "gpu/volumesampler.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{
constexpr int layout_image_size = 512;

/// \brief names an option that the chosen method would ignore and says what to do; empty when all of them count.
std::string optionWithoutEffect(const Arguments& arguments)
{
   const auto& options = arguments.retopology;
   const auto given = [&](const char* option) { return std::ranges::contains(arguments.retopology_given, option); };
   if (options.method != RetopologyMethod::QuadRemesh)
   {
      for (const auto* option : {"--tolerance", "--pieces", "--merged", "--weld", "--combine-materials", "--recipe"})
      {
         if (given(option))
         {
            return std::string(option) + " works with --method quads only";
         }
      }
   }
   if (given("--error") && (options.method != RetopologyMethod::Adaptive))
   {
      return "--error works with --method adaptive only";
   }
   if (given("--segments") && (options.method == RetopologyMethod::Fast))
   {
      return "--segments does not work with --method fast, which keeps no round parts";
   }
   if (!options.separate_pieces)
   {
      for (const auto* option : {"--tolerance", "--pieces", "--weld", "--combine-materials", "--recipe"})
      {
         if (given(option))
         {
            return std::string(option) + " needs one mesh per object; leave out --merged";
         }
      }
   }
   if (given("--tolerance") && (options.budget > 0))
   {
      return "--tolerance sizes the objects without a budget; leave out --budget or set it to 0";
   }
   if (options.budget == 0)
   {
      if ((options.method != RetopologyMethod::QuadRemesh) || !options.separate_pieces)
      {
         return "--budget 0 needs --method quads with one mesh per object";
      }
      if (options.recipe)
      {
         return "--recipe needs a --budget above 0";
      }
   }
   return {};
}

bool writePng(const std::string& path, const BakedImage& image)
{
   const auto bytes = encodePng(image);
   std::ofstream file(path, std::ios::binary);
   file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
   return static_cast<bool>(file);
}

/// the fill and each chart's stretch, for people
void printAutoUnwrap(const AutoUnwrapResult& layout)
{
   std::printf("Auto Unwrap: fill %.1f %%, %.2f texels per mm\n", 100.0 * layout.fill, layout.texels_per_mm);
   for (const auto& chart : layout.charts)
   {
      if (chart.flipped_triangles > 0)
      {
         std::printf("  warning: %zu triangles of %s lie mirrored in the texture\n", chart.flipped_triangles, chart.name.c_str());
      }
      std::printf(
         "  %-24s %5zu triangles  stretch %.2f  worst %.2f%s%s\n",
         chart.name.c_str(),
         chart.triangles,
         chart.stretch,
         chart.worst_stretch,
         (chart.seam_turn != 0.0f) ? "  seam moved" : "",
         chart.shares_mirror ? "  shares its twin's texels" : ""
      );
   }
}

/// export-asset: unwraps the retopology result, bakes its maps and writes a .glb or an OBJ with textures
int writeUnwrappedAsset(
   const Arguments& arguments,
   const Scene& scene,
   const NodeLibrary& library,
   const RetopologyResult& result,
   std::chrono::steady_clock::time_point started
)
{
   if (!(arguments.texture_size >= 64 && arguments.texture_size <= 16384))
   {
      std::fprintf(stderr, "--texture-size must be between 64 and 16384\n");
      return exit_usage;
   }
   const auto& request = arguments.auto_unwrap;
   std::optional<AutoUnwrapResult> layout;
   if (request.enabled)
   {
      if (!(request.padding >= 0 && request.padding <= 64))
      {
         std::fprintf(stderr, "--padding must be between 0 and 64\n");
         return exit_usage;
      }
      const AutoUnwrapOptions options{
         .pack = {.resolution = arguments.texture_size, .padding = request.padding}, .share_mirrored = request.share_mirrored
      };
      auto unwrapped = autoUnwrapPart(scene, library, arguments.parts.front(), result, options);
      if (!unwrapped)
      {
         std::fprintf(stderr, "%s\n", unwrapped.error().c_str());
         return exit_problems;
      }
      layout = std::move(*unwrapped);
      if (!request.layout_image.empty() && !writePng(request.layout_image, drawUvLayout(*layout, layout_image_size)))
      {
         std::fprintf(stderr, "could not write %s\n", request.layout_image.c_str());
         return exit_problems;
      }
   }
   const auto summary = exportTexturedAsset(
      scene, library, arguments.parts.front(), result, arguments.texture_size, arguments.out, layout ? &layout->mesh : nullptr
   );
   if (!summary)
   {
      std::fprintf(stderr, "%s\n", summary.error().c_str());
      return exit_problems;
   }
   for (const auto& warning : summary->warnings)
   {
      std::fprintf(stderr, "warning: %s\n", warning.c_str());
   }
   const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
   if (arguments.json_output)
   {
      json report{
         {"objects", summary->objects},
         {"triangles", summary->triangles},
         {"vertices", summary->vertices},
         {"source_vertices", summary->source_vertices},
         {"charts", summary->chart_count},
         {"baked_texels", summary->baked_texels},
         {"warnings", summary->warnings},
         {"texture_size", arguments.texture_size},
         {"seconds", seconds}
      };
      if (layout)
      {
         report["fill"] = layout->fill;
         report["texels_per_mm"] = layout->texels_per_mm;
         report["mirrored_triangles"] = layout->mirrored_triangles;
         report["overlapping_triangles"] = layout->overlapping_triangles;
         report["problems"] = autoUnwrapProblems(*layout);
         report["chart_stretch"] = json::array();
         for (const auto& chart : layout->charts)
         {
            report["chart_stretch"].push_back(
               {{"name", chart.name},
                {"triangles", chart.triangles},
                {"stretch", chart.stretch},
                {"worst_stretch", chart.worst_stretch},
                {"mirrored_triangles", chart.flipped_triangles},
                {"seam_turn", chart.seam_turn},
                {"shares_mirror", chart.shares_mirror}}
            );
         }
      }
      std::cout << report.dump(1) << "\n";
   }
   else
   {
      std::printf(
         "%s: %zu triangles, %u UV charts, %zu vertices (%zu before seams), %.1f s\n",
         arguments.out.c_str(),
         summary->triangles,
         summary->chart_count,
         summary->vertices,
         summary->source_vertices,
         seconds
      );
      if (layout)
      {
         printAutoUnwrap(*layout);
      }
   }
   // the file is written, but a layout that spoils the bake is not a success
   const auto problems = layout ? autoUnwrapProblems(*layout) : std::vector<std::string>{};
   if (!problems.empty())
   {
      std::fprintf(stderr, "warning: the texture will show mirrored or smeared in places:\n");
      for (const auto& problem : problems)
      {
         std::fprintf(stderr, "  %s\n", problem.c_str());
      }
      return exit_problems;
   }
   return EXIT_SUCCESS;
}
}  // namespace

/// runs the Retopology panel's reduction on one part or group and writes the polygons as OBJ
int runRetopologyCommand(const Arguments& arguments, const NodeLibrary& library)
{
   const auto asset_format = (arguments.command == "export-asset") && arguments.out.ends_with(".glb");
   if ((arguments.parts.size() != 1) || !(arguments.out.ends_with(".obj") || asset_format))
   {
      std::fprintf(stderr, "%s", usage_text);
      return exit_usage;
   }
   if (const auto problem = optionWithoutEffect(arguments); !problem.empty())
   {
      std::fprintf(stderr, "%s\n", problem.c_str());
      return exit_usage;
   }
   auto loaded = loadAndCheck(arguments.scene, library);
   if (!loaded.loaded || !loaded.problems.empty())
   {
      printProblems(loaded.problems);
      return exit_problems;
   }
   const int id = arguments.parts.front();
   auto options = arguments.retopology;
   options.cell_size = arguments.resolution;
   if (!loaded.scene.find(id) || !(options.cell_size >= 0.02f && options.cell_size <= 100.f) || !(options.deviation > 0) ||
       !(options.crease >= 5 && options.crease <= 120))
   {
      std::fprintf(stderr, "invalid part or retopology settings\n");
      return exit_usage;
   }
   OffscreenContext context;
   VolumeSampler sampler;
   std::string error;
   if (!context.create(error) || !sampler.initialize(error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   const auto started = std::chrono::steady_clock::now();
   auto prepared = prepareRetopology(loaded.scene, library, id, options, sampler);
   if (!prepared)
   {
      std::fprintf(stderr, "%s\n", prepared.error().c_str());
      return exit_problems;
   }
   auto result = std::holds_alternative<RetopologyResult>(*prepared) ? std::move(std::get<RetopologyResult>(*prepared))
                                                                     : runRetopology(std::get<RetopologyJob>(std::move(*prepared)));
   if (!result)
   {
      std::fprintf(stderr, "%s\n", result.error().c_str());
      return exit_problems;
   }
   if (arguments.command == "export-asset")
   {
      return writeUnwrappedAsset(arguments, loaded.scene, library, *result, started);
   }
   const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
   if (const auto saved = saveObjWithMaterials(arguments.out, loaded.scene, library, result->parts(id)); !saved)
   {
      std::fprintf(stderr, "%s\n", saved.error().c_str());
      return exit_problems;
   }
   const auto triangles = result->mesh->faces.size() - result->quads;
   const auto runtime = triangles + 2 * result->quads;
   if (arguments.json_output)
   {
      auto report = json{
         {"quads", result->quads},
         {"triangles", triangles},
         {"runtime_triangles", runtime},
         {"budget", options.budget},
         {"sampled_faces", result->sampledFaces},
         {"profile_parts", result->profiles.size()},
         {"profile_segments", result->segments},
         {"constrained", result->constrained},
         {"pieces", result->pieces.size()},
         {"note", result->note},
         {"seconds", seconds}
      };
      if (options.recipe)
      {
         report["recipe_share"] = result->recipe_share;
         report["recipe_fallbacks"] = json::array();
         for (const auto& [name, reason] : result->recipe_fallbacks)
         {
            report["recipe_fallbacks"].push_back(json{{"object", name}, {"reason", reason}});
         }
      }
      std::cout << report.dump(1) << "\n";
   }
   else
   {
      const auto limit = options.budget ? " / " + std::to_string(options.budget) : std::string();
      std::printf(
         "%s: %zu quads, %zu triangles, runtime %zu%s, %.1f s\n",
         arguments.out.c_str(),
         result->quads,
         triangles,
         runtime,
         limit.c_str(),
         seconds
      );
      if (!result->note.empty())
      {
         std::printf("%s\n", result->note.c_str());
      }
   }
   return EXIT_SUCCESS;
}
