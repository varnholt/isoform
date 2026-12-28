
#include "cli/commands.h"

#include "cli/commandhelpers.h"
#include "cli/offscreencontext.h"
#include "cli/pointtext.h"
#include "core/colortext.h"
#include "core/marchingtetrahedra.h"
#include "core/nodelibrary.h"
#include "core/scenejson.h"
#include "core/sculpt.h"
#include "core/sculptmask.h"
#include "core/sculptpaint.h"
#include "gpu/retopologyrun.h"
#include "gpu/scenebounds.h"
#include "gpu/sculptbake.h"
#include "gpu/volumesampler.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <glm/common.hpp>
#include <iostream>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <utility>

namespace
{
std::optional<sculpt::Brush> brushFromName(const std::string& name)
{
   static const std::pair<const char*, sculpt::Brush> names[] = {
      {"standard", sculpt::Brush::Standard},
      {"clay", sculpt::Brush::ClayBuildup},
      {"inflate", sculpt::Brush::Inflate},
      {"smooth", sculpt::Brush::Smooth},
      {"move", sculpt::Brush::Move},
      {"flatten", sculpt::Brush::Flatten},
      {"pinch", sculpt::Brush::Pinch},
      {"dam", sculpt::Brush::DamStandard},
   };
   for (const auto& [text, brush] : names)
   {
      if (name == text)
      {
         return brush;
      }
   }
   return std::nullopt;
}

std::optional<sculpt::Falloff> falloffFromName(const std::string& name)
{
   for (int i = 0; i < sculpt::falloff_count; ++i)
   {
      std::string candidate = sculpt::falloffName(static_cast<sculpt::Falloff>(i));
      std::transform(
         candidate.begin(), candidate.end(), candidate.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); }
      );
      if (candidate == name)
      {
         return static_cast<sculpt::Falloff>(i);
      }
   }
   return std::nullopt;
}

/// returns the share of the grid's samples near the surface that the mask protects (counted half for half masked)
double maskedShare(const SparseGrid<std::uint8_t>& mask, const VoxelVolume& volume)
{
   if (!mask.matches(volume))
   {
      return 0.0;
   }
   double masked = 0.0;
   double near = 0.0;
   for (int z = 0; z < volume.size.z; ++z)
   {
      for (int y = 0; y < volume.size.y; ++y)
      {
         for (int x = 0; x < volume.size.x; ++x)
         {
            if (std::abs(volume.at({x, y, z})) <= volume.cell_size)
            {
               near += 1.0;
               masked += mask.at({x, y, z}) / 255.0;
            }
         }
      }
   }
   return (near > 0.0) ? masked / near : 0.0;
}

/// returns the share of the grid's samples near the surface that the paint covers
double paintedShare(const SparseGrid<std::uint32_t>& paint, const VoxelVolume& volume)
{
   return maskedShare(sculptpaint::channel(paint, 3), volume);
}
}  // namespace

/// converts a part to a sculpt object and applies the strokes given on the command line
int runSculpt(const Arguments& arguments, const NodeLibrary& library)
{
   if ((arguments.parts.size() != 1) || arguments.out.empty())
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
   Scene& scene = loaded.scene;
   const int id = arguments.parts.front();
   const SceneObject* part = scene.find(id);
   if (part == nullptr)
   {
      std::fprintf(stderr, "no part with id %d\n", id);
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
   const auto clock = std::chrono::steady_clock::now;
   const auto milliseconds = [](auto duration) { return std::chrono::duration<double, std::milli>(duration).count(); };
   double convert_ms = 0.0;
   if (part->kind != SceneObject::Kind::Volume)
   {
      const auto start = clock();
      if (!convertToSculpt(sampler, scene, library, id, arguments.resolution_given ? arguments.resolution : 0.0f, error))
      {
         std::fprintf(stderr, "%s\n", error.c_str());
         return exit_problems;
      }
      convert_ms = milliseconds(clock() - start);
   }

   SceneObject& object = *scene.find(id);
   const glm::mat4 to_object = glm::inverse(scene.worldMatrix(id));
   const auto local = [&](const glm::vec3& point) { return glm::vec3(to_object * glm::vec4(point, 1.0f)); };
   sculpt::BrushSettings settings;
   glm::vec3 paint_color(1.0f);
   int strokes = 0;
   int dabs = 0;
   double sculpt_ms = 0.0;
   double slowest_dab_ms = 0.0;
   std::optional<sculpt::Stroke> last_stroke;
   for (const auto& [option, value] : arguments.sculpt_steps)
   {
      const auto bad = [&]()
      {
         std::fprintf(stderr, "bad value for %s: %s\n", option.c_str(), value.c_str());
         return exit_usage;
      };
      if (option == "--brush")
      {
         const auto brush = brushFromName(value);
         if (!brush)
         {
            return bad();
         }
         settings.brush = *brush;
      }
      else if (option == "--radius")
      {
         settings.radius_mm = std::strtof(value.c_str(), nullptr);
         if (!(settings.radius_mm > 0.0f))
         {
            return bad();
         }
      }
      else if (option == "--strength")
      {
         settings.strength = std::strtof(value.c_str(), nullptr);
      }
      else if (option == "--falloff")
      {
         const auto falloff = falloffFromName(value);
         if (!falloff)
         {
            return bad();
         }
         settings.falloff = *falloff;
      }
      else if (option == "--invert")
      {
         settings.invert = !settings.invert;
      }
      else if (option == "--symmetry")
      {
         settings.symmetry =
            glm::bvec3(value.find('x') != std::string::npos, value.find('y') != std::string::npos, value.find('z') != std::string::npos);
      }
      else if (option == "--layer")
      {
         SculptLayers& layers = object.sculpt_layers;
         layers.active = (value == "base") ? -1 : sculptlayers::find(layers, value);
         if ((value != "base") && (layers.active < 0))
         {
            sculptlayers::add(layers, object.volume, value);
         }
      }
      else if ((option == "--layer-strength") || (option == "--layer-visible") || (option == "--merge-layer"))
      {
         SculptLayers& layers = object.sculpt_layers;
         if (layers.active < 0)
         {
            std::fprintf(stderr, "%s needs a --layer before it\n", option.c_str());
            return exit_usage;
         }
         if (option == "--layer-strength")
         {
            sculptlayers::setStrength(layers, object.volume, layers.active, std::strtof(value.c_str(), nullptr));
         }
         else if (option == "--layer-visible")
         {
            sculptlayers::setVisible(layers, object.volume, layers.active, value != "0");
         }
         else
         {
            sculptlayers::merge(layers, object.volume, layers.active);
         }
      }
      else if (option == "--mask-stroke")
      {
         if (!object.sculpt_mask.matches(*object.volume))
         {
            object.sculpt_mask = SparseGrid<std::uint8_t>::matching(*object.volume);
         }
         sculptmask::MaskStroke stroke(object.volume, settings);
         const auto points = parsePointList(value);
         if (!points)
         {
            return bad();
         }
         for (const auto& point : *points)
         {
            stroke.moveTo(object.sculpt_mask, local(point));
         }
      }
      else if (option == "--color")
      {
         // "#ff8800" or "srgb:255,136,0" as in a colour picker, or linear "r,g,b" as a material's colour
         const auto color = colortext::parseColor(value);
         if (!color)
         {
            return bad();
         }
         paint_color = glm::clamp(*color, glm::vec3(0.0f), glm::vec3(1.0f));
      }
      else if (option == "--paint-stroke")
      {
         sculptpaint::PaintStroke stroke(object.volume, settings, paint_color);
         const auto points = parsePointList(value);
         if (!points)
         {
            return bad();
         }
         for (const auto& point : *points)
         {
            stroke.moveTo(object.sculpt_paint, local(point), object.sculpt_mask);
         }
      }
      else if (option == "--paint")
      {
         if (value == "fill")
         {
            object.sculpt_paint = sculptpaint::filled(object.sculpt_paint, *object.volume, paint_color, object.sculpt_mask);
         }
         else if (value == "clear")
         {
            object.sculpt_paint = {};
         }
         else
         {
            return bad();
         }
      }
      else if (option == "--mask")
      {
         const VoxelVolume& volume = *object.volume;
         if (value == "invert")
         {
            object.sculpt_mask = sculptmask::inverted(object.sculpt_mask, volume);
         }
         else if (value == "clear")
         {
            object.sculpt_mask = {};
         }
         else if (value == "blur")
         {
            object.sculpt_mask = sculptmask::blurred(object.sculpt_mask, volume);
         }
         else if (value == "cavity")
         {
            object.sculpt_mask = sculptmask::fromCavity(volume);
         }
         else if (value == "edges")
         {
            object.sculpt_mask = sculptmask::fromEdges(volume);
         }
         else if (value.starts_with("facing:"))
         {
            const auto direction = parsePoint(value.substr(7));
            if (!direction || (glm::length(*direction) == 0.0f))
            {
               return bad();
            }
            object.sculpt_mask = sculptmask::fromFacing(volume, glm::mat3(to_object) * *direction);
         }
         else
         {
            return bad();
         }
      }
      else if (option == "--stroke")
      {
         sculptlayers::prepareStroke(object.sculpt_layers, object.volume);
         sculpt::Stroke stroke(object.volume, settings, object.sculpt_mask);
         const auto points = parsePointList(value);
         if (!points)
         {
            return bad();
         }
         for (const auto& point : *points)
         {
            const int before = stroke.dabCount();
            const auto start = clock();
            stroke.moveTo(local(point));
            const double spent = milliseconds(clock() - start);
            sculpt_ms += spent;
            if (stroke.dabCount() > before)
            {
               slowest_dab_ms = std::max(slowest_dab_ms, spent / (stroke.dabCount() - before));
            }
         }
         const auto before = object.volume;
         sculpt::commitStroke(object, *before, stroke.volume());
         dabs += stroke.dabCount();
         ++strokes;
         last_stroke.emplace(std::move(stroke));
      }
      else if (option == "--drag")
      {
         const auto offset = parsePoint(value);
         if (!offset || !last_stroke || (last_stroke->settings().brush != sculpt::Brush::Move))
         {
            return bad();
         }
         const auto start = clock();
         last_stroke->drag(glm::vec3(to_object * glm::vec4(*offset, 0.0f)));
         last_stroke->finish();
         const double spent = milliseconds(clock() - start);
         sculpt_ms += spent;
         slowest_dab_ms = std::max(slowest_dab_ms, spent);
         const auto before = object.volume;
         sculpt::commitStroke(object, *before, last_stroke->volume());
         ++dabs;
      }
   }

   if (!saveToolScene(arguments.out, scene, library, error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   const VoxelVolume& volume = *object.volume;
   json layers = json::array();
   for (const SculptLayer& layer : object.sculpt_layers.layers)
   {
      layers.push_back({{"name", layer.name}, {"strength", layer.strength}, {"visible", layer.visible}});
   }
   if (arguments.json_output)
   {
      std::cout << json{
                      {"ok", true},
                      {"grid", {volume.size.x, volume.size.y, volume.size.z}},
                      {"cell_size_mm", volume.cell_size},
                      {"convert_ms", convert_ms},
                      {"strokes", strokes},
                      {"dabs", dabs},
                      {"sculpt_ms", sculpt_ms},
                      {"slowest_dab_ms", slowest_dab_ms},
                      {"layers", layers},
                      {"masked_share", maskedShare(object.sculpt_mask, volume)},
                      {"painted_share", paintedShare(object.sculpt_paint, volume)},
                      {"paint_color", colortext::hexFromLinear(paint_color)},
                   }
                      .dump(1)
                << "\n";
   }
   else
   {
      std::printf(
         "grid %d x %d x %d, cell %.3g mm; converted in %.0f ms; %d strokes, %d dabs in %.1f ms (slowest dab %.2f ms)\n",
         volume.size.x,
         volume.size.y,
         volume.size.z,
         volume.cell_size,
         convert_ms,
         strokes,
         dabs,
         sculpt_ms,
         slowest_dab_ms
      );
   }
   return EXIT_SUCCESS;
}
